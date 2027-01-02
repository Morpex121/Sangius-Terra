// WATER-1: lazy SPH core implementation. Pure math, no UObject.
// Invariants (tests, not options): merge conserves mass, volume (overlap
// subtracted once - the crown lesson +35.7 kg), impulse sum m*v; energy and
// thermal go to the ledger; buoyancy is untouched by merge; density/pressure
// stay continuous across grain boundaries (no popping).
#include "Runes/WaterSphCore.h"
#include "Runes/WaterSphNeighbors.h"
#include "AM/AMSphHydroCandidate.h"
#include "Runes/FinalRdRows.h"
#include "Math/VectorRegister.h"
#include "Materials/MaterialProfile.h"
#include <cmath>
#include "Misc/ScopeExit.h"

namespace WaterSph
{
static constexpr float WaterSphPi = 3.14159265358979323846f;

float Poly6W(float DistCm, float H)
{
    if (DistCm < 0.f || DistCm >= H) { return 0.f; }
    const float T = 315.f / (64.f * WaterSphPi * FMath::Pow(H, 9.f));
    const float Q = (H * H - DistCm * DistCm);
    return T * Q * Q * Q;
}

FVector Poly6GradW(const FVector& Diff, float H)
{
    const float Dist = Diff.Size();
    if (Dist <= KINDA_SMALL_NUMBER || Dist >= H) { return FVector::ZeroVector; }
    const float T = -945.f / (32.f * WaterSphPi * FMath::Pow(H, 9.f));
    const float Q = (H * H - Dist * Dist);
    return T * Q * Q * Diff;
}

void FCore::HashMix(uint64& Hash, uint64 Bits)
{
    Hash ^= Bits + 0x9E3779B97F4A7C15ull + (Hash << 6) + (Hash >> 2);
}

uint64 FCore::HashState() const
{
    return MechanicsHash(true);
}

uint64 FCore::MechanicsHash(bool Extended) const
{
    uint64 H = 1469598103934665603ull; // FNV-1a offset basis
    auto MixF = [&H](float F) { uint32 B; FMemory::Memcpy(&B, &F, sizeof(B)); HashMix(H, B); };
    auto MixD = [&H](double D) { uint64 B; FMemory::Memcpy(&B, &D, sizeof(B)); HashMix(H, B); };
    auto MixV = [&](const FVector& V) { MixF(V.X); MixF(V.Y); MixF(V.Z); };
    MixF(ActiveCenter.X); MixF(ActiveCenter.Y); MixF(ActiveCenter.Z);
    MixF(ActiveRadiusCm);
    MixD(Volume.MassKg); MixF(Volume.DensityKgM3); MixF(Volume.SurfaceZCm);
    MixD(Volume.TemperatureK);
    HashMix(H, Volume.bFrozen ? 1ull : 0ull);
    HashMix(H, Volume.bWellMixed ? 1ull : 0ull);
    HashMix(H, bThawPending ? 1ull : 0ull);
    HashMix(H, static_cast<uint64>(PeakSleepCells));
    MixD(SleepLossJ); MixD(SleepLossP); MixD(SleepLossL);
    if(PendingLiquidS!=0. || LiquidFrameRemainingS!=0.)
    {
        MixD(PendingLiquidS);
        MixD(LiquidFrameRemainingS);
    }
    if(Params.bViscousBed || BedLossJ!=0.)
    {
        HashMix(H,Params.bViscousBed?1ull:0ull);
        MixD(BedLossJ);
        MixD(BedImpulse.X); MixD(BedImpulse.Y); MixD(BedImpulse.Z);
        MixD(BedMoment.X); MixD(BedMoment.Y); MixD(BedMoment.Z);
    }
    if(Extended)
    {
        auto MixExact=[&](const FVector& A){ MixD(A.X); MixD(A.Y); MixD(A.Z); };
        HashMix(H,NextId);
        MixD(WallLossJ); MixD(WallCorrectionJ);
        MixExact(WallImpulse); MixExact(WallMoment);
        MixD(EntryWork); MixD(EntryLoss); MixExact(EntryImpulse);
        MixD(LiquidFieldJ); MixExact(LiquidFieldP); MixExact(LiquidFieldL);
        MixD(RejectedLiquidS);
        HashMix(H,FieldHistory.Num()-HistoryHead);
        for(int32 I=HistoryHead;I<FieldHistory.Num();++I)
        {
            const auto& Span=FieldHistory[I];
            MixD(Span.Seconds);
            HashMix(H,Span.Sources.Num());
            for(const auto& Field:Span.Sources)
            {
                MixExact(Field.CenterCm);
                MixD(Field.MuM3S2); MixD(Field.RadiusCm);
            }
        }
    }
    const auto& Cells = FrozenCells.IsEmpty() ? Particles : FrozenCells;
    const int32 N = Cells.Num();
    HashMix(H, static_cast<uint64>(N));
    for (int32 i = 0; i < N; ++i)
    {
        const FParticle& P = Cells[i];
        HashMix(H, P.Id);
        HashMix(H, static_cast<uint64>(P.RegionId));
        MixV(P.Pos); MixV(P.Vel);
        MixF(P.MassKg); MixF(P.RadiusCm); MixF(P.DensityKgM3);
        MixF(P.PressurePa); MixF(P.EnergyJ); MixD(P.TemperatureK);
        HashMix(H, static_cast<uint64>(P.Tier));
        HashMix(H, static_cast<uint64>(P.LowEnergyFrames));
        HashMix(H, static_cast<uint64>(P.CooldownFrames));
    }
    return H;
}

ETier FCore::TierAt(const FVector& Pos) const
{
    if (ActiveRadiusCm > 0.f && FVector::Dist(Pos, ActiveCenter) <= ActiveRadiusCm)
    {
        return ETier::LocalActive;
    }
    return ETier::Far;
}

float FCore::GrainRadiusForTier(ETier Tier) const
{
    switch (Tier)
    {
    case ETier::LocalActive: return Params.GrainRadiusNearCm;
    case ETier::Far: return Params.GrainRadiusFarCm;
    default: return Params.GrainRadiusFarCm;
    }
}

void FCore::SetActiveCenter(const FVector& Pos, float RadiusCm)
{
    ActiveCenter = Pos;
    ActiveRadiusCm = RadiusCm;
}

void FCore::SetLakeBulk(const FVolume& Vol)
{
    // Only the uniform part of this lake follows the bulk material owner.
    // A real thermal front has an independent temperature and stays resolved.
    const double OldK=Volume.TemperatureK;
    SetVolume(Vol);
    if(Volume.bFrozen || OldK==Volume.TemperatureK || Particles.IsEmpty()) return;
    static const FMaterialProfile LiquidWater=MakeWaterProfile();
    if(!(OldK>LiquidWater.MeltingPoint_K && OldK<LiquidWater.BoilingPoint_K &&
         Volume.TemperatureK>LiquidWater.MeltingPoint_K && Volume.TemperatureK<LiquidWater.BoilingPoint_K)) return;
    for(auto& Grain:Particles)
        if(Grain.TemperatureK==OldK) Grain.TemperatureK=Volume.TemperatureK;
}

void FCore::SetVolume(const FVolume& Vol)
{
    if (!FrozenCells.IsEmpty())
    {
        // Only a phase transaction may detach the resolved fraction.
        if (!Vol.bFrozen || Vol.MassKg!=Volume.MassKg) { ++Refusals; return; }
        for (auto& G:FrozenCells) G.TemperatureK=Vol.TemperatureK;
    }
    bThawPending = Volume.bFrozen && !Vol.bFrozen;
    Volume = Vol;
}

void FCore::SetBoundary(const FBox& InBoundary)
{
    Boundary = InBoundary;
    bHasBoundary = InBoundary.IsValid != 0;
}

// Reconstruct the resolved bottom layer with cloud-in-cell deposition.
// This is a closure for supported liquid, not a second mass reservoir.
// For a no-slip bed and stress-free top, the depth-averaged laminar
// velocity obeys du/dt = -3 nu u / depth^2. Integrate the sink exactly.
void FCore::TransferBedShear(double Dt)
{
    if(!bHasBoundary || !(Dt>0.) || !(Params.Viscosity>0.f) || Particles.IsEmpty()) return;
    const double Rho=Volume.DensityKgM3>0.f?Volume.DensityKgM3:Params.RestDensityKgM3;
    const double Pitch=2.*Params.GrainRadiusNearCm;
    const FVector Span=Boundary.GetSize();
    if(!(Rho>0. && Pitch>0. && Span.X>0. && Span.Y>0.) ||
        FMath::Max(Span.X,Span.Y)/Pitch>1.e8) return;
    const int32 Nx=FMath::Max(1,FMath::CeilToInt(Span.X/Pitch));
    const int32 Ny=FMath::Max(1,FMath::CeilToInt(Span.Y/Pitch));
    const double Dx=Span.X/Nx,Dy=Span.Y/Ny;
    const double KgPerM=Rho*Dx*Dy*1.e-4;
    const double NuDt=double(Params.Viscosity)*Dt/Rho;
    if(!(KgPerM>0. && NuDt>0.) || !FMath::IsFinite(KgPerM+NuDt)) return;
    BedIndex.Reset();
    BedDepth.Reset();
    BedRows.Reset();
    auto Supported=[this](const FParticle& P)
    {
        return P.MassKg>0 && P.RadiusCm>0 && P.Vel.Z==0. &&
            P.Pos.Z<=Boundary.Min.Z+P.RadiusCm && !P.Pos.ContainsNaN();
    };
    auto Visit=[&](const FVector& Pos,auto&& Fn)
    {
        const double X=FMath::Clamp((Pos.X-Boundary.Min.X)/Dx-.5,0.,double(Nx-1));
        const double Y=FMath::Clamp((Pos.Y-Boundary.Min.Y)/Dy-.5,0.,double(Ny-1));
        const int32 I=FMath::FloorToInt(X),J=FMath::FloorToInt(Y);
        const double U=X-I,V=Y-J;
        Fn(FIntPoint(I,J),(1.-U)*(1.-V));
        if(U>0.) Fn(FIntPoint(I+1,J),U*(1.-V));
        if(V>0.) Fn(FIntPoint(I,J+1),(1.-U)*V);
        if(U>0. && V>0.) Fn(FIntPoint(I+1,J+1),U*V);
    };
    for(int32 I=0;I<Particles.Num();++I)
    {
        const auto& P=Particles[I];
        if(!Supported(P)) continue;
        // Stationary fluid adds to film thickness but needs no velocity update.
        FBedRow* Row=nullptr;
        if(P.Vel.X!=0. || P.Vel.Y!=0.)
        {
            Row=&BedRows.AddDefaulted_GetRef();
            Row->Particle=I;
        }
        Visit(P.Pos,[&](FIntPoint Key,double W)
        {
            const int32 Slot=BedIndex.FindOrAdd(Key,BedDepth.Num());
            if(Slot==BedDepth.Num()) BedDepth.Add(0.);
            BedDepth[Slot]+=W*P.MassKg/KgPerM;
            if(Row)
            {
                Row->Cell[Row->Count]=Slot;
                Row->Weight[Row->Count++]=W;
            }
        });
    }
    // Depth is cell-local. Apply the shear law on the same control volumes
    // that received the mass, then gather the surviving tangential momentum.
    // Averaging depths before evaluating 1/H^2 hides thin peripheral films.
    // BedDepth is scratch, reused for the dimensionless response of each cell.
    for(double& H:BedDepth)
    {
        if(!(H>0.) || !FMath::IsFinite(H)) return;
        H=std::exp(-3.*NuDt/(H*H));
    }
    for(const FBedRow& Row:BedRows)
    {
        auto& P=Particles[Row.Particle];
        double Retained=0.,Weight=0.;
        for(int32 J=0;J<Row.Count;++J)
        {
            Retained+=Row.Weight[J]*BedDepth[Row.Cell[J]];
            Weight+=Row.Weight[J];
        }
        if(!(Weight>0.)) continue;
        const double Factor=Retained/Weight;
        const FVector Before(P.Vel.X,P.Vel.Y,0.);
        P.Vel.X*=Factor;
        P.Vel.Y*=Factor;
        const FVector After(P.Vel.X,P.Vel.Y,0.);
        const FVector Reaction=(Before-After)*(.01*P.MassKg);
        BedImpulse+=Reaction;
        BedMoment+=FVector::CrossProduct(P.Pos*.01,Reaction);
        BedLossJ+=.00005*P.MassKg*(Before.SizeSquared()-After.SizeSquared());
        P.EnergyJ=static_cast<float>(.00005*P.MassKg*P.Vel.SizeSquared()+
            .0001*P.MassKg*Params.GravityCmS2*FMath::Max(P.Pos.Z,0.));
    }
}

int32 FCore::ResolveBoundary()
{
    return ResolveCells(Particles);
}

int32 FCore::ResolveCells(TArray<FParticle>& Cells,double IntegratedS,bool Solid)
{
    if (!bHasBoundary) { return 0; }
    bWakeDirty=true;
    int32 Hits = 0;
    const float Rest = Params.BoundaryRestitution;
    // WATER-2-STAB: a supported / persistent low-speed contact does NOT bounce
    // (e -> 0, the wall supports the grain). Only a real impact - closing speed
    // >= WakeImpactSpeedCmS - keeps the canon restitution e = 0.2. With a
    // bouncing floor the reflection fixed point e*g*dt/(1+e) = 2.72 cm/s is
    // above MicroSpeedCmS = 1, so REST was unreachable in the full path.
    const float ImpactMin = Params.WakeImpactSpeedCmS;
    auto ResolveAxis = [&](FVector::FReal& PosC, FVector::FReal& VelC, FVector::FReal WallMin, FVector::FReal WallMax, FVector::FReal R)
    {
        if (PosC < WallMin + R)
        {
            PosC = WallMin + R;
            if (VelC < 0.f)
            {
                ++Hits;
                const FVector::FReal In = -VelC;
                VelC = (In >= ImpactMin) ? In * Rest : 0.f;
            }
        }
        if (PosC > WallMax - R)
        {
            PosC = WallMax - R;
            if (VelC > 0.f)
            {
                ++Hits;
                const FVector::FReal In = VelC;
                VelC = (In >= ImpactMin) ? -In * Rest : 0.f;
            }
        }
    };
    for (FParticle& P : Cells)
    {
        const FVector StartPos=P.Pos,StartVel=P.Vel;
        ResolveAxis(P.Pos.X, P.Vel.X, Boundary.Min.X, Boundary.Max.X, P.RadiusCm);
        ResolveAxis(P.Pos.Y, P.Vel.Y, Boundary.Min.Y, Boundary.Max.Y, P.RadiusCm);
        ResolveAxis(P.Pos.Z, P.Vel.Z, Boundary.Min.Z, Boundary.Max.Z, P.RadiusCm);
        if(StartPos!=P.Pos)
        {
            const double M=P.MassKg;
            WallImpulse+=(StartVel-P.Vel)*(.01*M);
            WallMoment+=(FVector::CrossProduct(StartPos,StartVel)-FVector::CrossProduct(P.Pos,P.Vel))*(.0001*M);
            // Tangential bed shear follows in a separate pass.
            const double FreeFall=-double(Params.GravityCmS2)*IntegratedS;
            const double FromZ=StartPos.Z-(Solid?.5:1.)*FreeFall*IntegratedS;
            // Pure support balances weight at zero vertical displacement.
            // Retain its impulse without counting a new impact every substep.
            const bool Supported=IntegratedS>0. && P.Vel.Z==0. && StartVel.Z==FreeFall &&
                P.Pos.Z==Boundary.Min.Z+P.RadiusCm && FMath::Abs(FromZ-P.Pos.Z)<1.e-8;
            const double Lost=Supported ? StartVel.SizeSquared2D()-P.Vel.SizeSquared2D() :
                StartVel.SizeSquared()-P.Vel.SizeSquared();
            WallLossJ+=.00005*M*Lost;
            if(!Supported)
                WallCorrectionJ+=.0001*M*Params.GravityCmS2*(FMath::Max(0.,P.Pos.Z)-FMath::Max(0.,StartPos.Z));
        }
        P.EnergyJ=static_cast<float>(MechanicalJ(P));
    }
    return Hits;
}

uint64 FCore::AddParticle(const FVector& Pos, const FVector& Vel, float MassKg, ETier Tier)
{
    if (!FrozenCells.IsEmpty() || Particles.Num() >= HardParticleLimit) { ++Refusals; return 0; }
    FParticle P;
    P.Pos = Pos;
    P.Vel = Vel;
    P.MassKg = MassKg;
    P.RadiusCm = GrainRadiusForTier(Tier);
    P.DensityKgM3 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    P.PressurePa = 0.f;
    P.EnergyJ = 0.5f * MassKg * Vel.SizeSquared() / 10000.f; // kg*(cm/s)^2 -> J (1 J = 1 kg m^2/s^2 = 1e-4 kg cm^2/s^2... stored in kg*cm^2/s^2, /1e4 = J)
    P.TemperatureK = Volume.TemperatureK > 0.f ? Volume.TemperatureK : WaterRefTemperatureK; // inherited from the volume, carried on
    P.Tier = static_cast<int32>(Tier);
    P.Id = NextId++;
    GuardMassRadius(MassKg, P.RadiusCm, TEXT("AddParticle"));
    Particles.Add(P);
    bWakeDirty=true;
    return P.Id;
}

// WATER-2-STAB invariant: mass/step/radius must be consistent with rho0.
// Lattice grain m = rho0*dx^3 (dx = r, h = 2*dx) has rho_self = 0.196*rho0 (the
// neighbours complete it to ~rho0); the isolated self-kernel convention gives
// ~1.0*rho0; the sphere volume 4/3*pi*r^3 gives 4.19*rho0 -> Tait P explodes
// (the WATER-2-FIX Q1 defect: 0.5 kg at r=2 cm = 12.2*rho0, vmax 4303 cm/s).
// Guard = counter + throttled Error log. NEVER a clamp of rho or v.
void FCore::GuardMassRadius(float MassKg, float RadiusCm, const TCHAR* Caller)
{
    if (MassKg <= KINDA_SMALL_NUMBER || RadiusCm <= KINDA_SMALL_NUMBER) { return; }
    const float Rho0 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float RhoSelf = MassKg * Poly6W(0.f, 2.f * RadiusCm) * 1e6f;
    if (RhoSelf > 8.f * Rho0 || RhoSelf < 0.05f * Rho0)
    {
        ++MassGuardViolations;
        if (MassGuardLogs < 16)
        {
            ++MassGuardLogs;
            // Warning, not Error: the automation framework fails a test on any
            // Error log, and legacy fixtures still spawn 0.5/1/2 kg grains at r=2.
            // The assert lives in the tests via MassConsistencyViolations().
            UE_LOG(LogTemp, Warning, TEXT("WaterSph mass/radius inconsistent (%s): m=%.6f kg r=%.3f cm -> rho_self=%.1f kg/m3 vs rho0=%.1f (lattice m=rho0*dx^3, dx=r)"),
                Caller, MassKg, RadiusCm, RhoSelf, Rho0);
        }
    }
}

// Same SI acoustic, transport and viscous bounds in live water and fixed steps.
// A coarse neighbour cannot increase the step allowed by the smallest cell.
double FCore::LiquidStepLimit(bool Live,FBox* OccupiedCm,double* MinSupportM) const
{
    const double Rho0=Params.RestDensityKgM3;
    if(!(Rho0>0. && Params.PolyGamma>0.f && Params.StiffnessPa>0.f && Params.Viscosity>=0.f)) return 0.;
    AmSph::FParams Eos;
    Eos.BPa=Params.StiffnessPa;
    Eos.Gamma=Params.PolyGamma;
    Eos.Rho0KgM3=Rho0;
    double H=MAX_dbl,V=0.,Rho=Rho0;
    for(const auto& P:Particles)
    {
        if(!(P.RadiusCm>0.f && P.DensityKgM3>0.f) || P.Vel.ContainsNaN() ||
           P.Pos.ContainsNaN() || !FMath::IsFinite(P.PressurePa)) return 0.;
        if(OccupiedCm) *OccupiedCm+=P.Pos;
        H=FMath::Min(H,.02*P.RadiusCm);
        V=FMath::Max(V,.01*P.Vel.Size());
        Rho=FMath::Max(Rho,double(P.DensityKgM3));
    }
    const double Sound=AmSph::FCandidateCore::SoundSpeed(Eos,Rho);
    if(!(Sound>0.) || !FMath::IsFinite(Sound) || Particles.IsEmpty()) return 0.;
    const double Nu=Params.Viscosity/Rho0;
    if(MinSupportM) *MinSupportM=H;
    const double Acoustic=.4*H/(Live?Sound+V:FMath::Max(Sound,V));
    return Nu>0.?FMath::Min(Acoustic,.125*H*H/Nu):Acoustic;
}

// The step loop recomputes the stability limit after each force update.

uint64 FCore::AddLatticeGrain(const FVector& Pos, const FVector& Vel, float DxCm, ETier Tier)
{
    const float Rho0 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float M = Rho0 * DxCm * DxCm * DxCm * 1e-6f; // m = rho0*dx^3 (kg), NOT 4/3*pi*r^3
    const uint64 Id = AddParticle(Pos, Vel, M, Tier);
    if (!Id) return 0;
    Particles.Last().RadiusCm = DxCm; // r = dx -> h = 2*dx
    return Id;
}

float FCore::PressureOf(float DensityKgM3) const
{
    const float Rho = FMath::Max(DensityKgM3, KINDA_SMALL_NUMBER);
    const float R0 = Params.RestDensityKgM3;
    const float GaugePa=Params.StiffnessPa * (FMath::Pow(Rho / R0, Params.PolyGamma) - 1.f);
    // RD2 open basin: a partial support kernel near air or the REST edge
    // must not pull free liquid into a tensile clump. Keep the unbounded
    // Tait law in isolated domains. Do not edit density, velocity or CFL.
    const bool FreeSurface=bHasBoundary && Volume.Bounds.IsValid && !Volume.bFrozen;
    return static_cast<float>(AmSph::FCandidateCore::ApplyPressureBoundary(GaugePa,FreeSurface));
}

void FCore::ComputeDensityPressure()
{
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Brute) { ReferenceDensity(); return; }
    #endif
    FFinalRdRows Grid(Particles,false,Probe,Params);
    const int32 N = Particles.Num();
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        const float H = 2.f * Pit.RadiusCm;
        float Rho = Pit.MassKg * Poly6W(0.f, H);
        const auto Row=Grid.Row(i);
        auto AddDensity=[&](int32 j,float Distance)
        {
            if(i==j) return;
            const auto& Pj=Particles[j];
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(0,i,j,Distance < 2.f*Pj.RadiusCm);
#endif
            Rho+=Pj.MassKg*Poly6W(Distance,2.f*Pj.RadiusCm);
        };
        int32 K=0;
        // AM vectorized RD-2 OP_SQRT f64. UE selects AVX or two SSE lanes.
        // Keep scalar accumulation order, including mixed support radii.
        if(bVectorDistances)
        {
            DistanceBatches+=Row.Num()/4;
            for(;K+4<=Row.Num();K+=4)
            {
                double D[4];
                for(int32 L=0;L<4;++L) D[L]=(Pit.Pos-Particles[Row[K+L]].Pos).SizeSquared();
                VectorStore(VectorSqrt(VectorLoad(D)),D);
                for(int32 L=0;L<4;++L) AddDensity(Row[K+L],float(D[L]));
            }
        }
        for(;K<Row.Num();++K) AddDensity(Row[K],float((Pit.Pos-Particles[Row[K]].Pos).Size()));
        // kg/cm^3 -> kg/m^3 (1 m^3 = 1e6 cm^3)
        Pit.DensityKgM3 = Rho * 1e6f;
        Pit.PressurePa = PressureOf(Pit.DensityKgM3);
    }
}

void FCore::StepForces(float DtS)
{
    bWakeDirty=true;
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Brute) { ReferenceForces(DtS); return; }
    #endif
    FFinalRdRows Grid(Particles,true,Probe,Params);
    const int32 N = Particles.Num();
#if WITH_DEV_AUTOMATION_TESTS
    const double PressureStart=Probe.Timed?FPlatformTime::Seconds():0.;
#endif
    TArray<FVector>& Accel=ForceScratch;
    Accel.SetNumUninitialized(N,EAllowShrinking::No);
    for (int32 i = 0; i < N; ++i)
    {
        Accel[i] = FVector(0.f, 0.f, -Params.GravityCmS2);
    }
    for (int32 i = 0; i < N; ++i)
    {
        const FParticle& Pit = Particles[i];
        const float H = 2.f * Pit.RadiusCm;
        for (const int32 j : Grid.PressureRow(i,Params.GravityCmS2))
        {
            // Trace mode records both directed neighbours. The solver needs one distance.
#if WITH_DEV_AUTOMATION_TESTS
            if (i==j || (j<i && !Probe.Count)) continue;
#else
            if (j<=i) continue;
#endif
            const FParticle& Pj = Particles[j];
            const FVector Diff = Pit.Pos - Pj.Pos;
            const float Dist = Diff.Size();
            const float Hj = 2.f * Pj.RadiusCm;
            const float PairH = FMath::Max(H, Hj);
            const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(1,i,j,InSupport);
#endif
            if (j<=i || !InSupport) continue;
            // Each pair contributes once. Incoming lower indices precede the
            // higher ones, preserving ascending neighbour order per particle.
            // P/rho^2 has length dimension five. Poly6GradW uses cm^-4,
            // so convert m^5 to cm^5 before applying mass in kg.
            constexpr float CmPerMetre = 100.f;
            constexpr float M5ToCm5 = CmPerMetre*CmPerMetre*CmPerMetre*CmPerMetre*CmPerMetre;
            const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
            const FVector Gradient = Poly6GradW(Diff,PairH);
            if (Pit.MassKg==Pj.MassKg)
            {
                // Equal inertia: cancel one mass analytically, retaining
                // the calibrated lattice arithmetic without two divisions.
                const FVector Common = Pit.MassKg * POverRho * Gradient;
                Accel[i] -= Common;
                Accel[j] += Common;
            }
            else if (Pit.MassKg>0 && Pj.MassKg>0)
            {
                const FVector Force = Gradient * (double(Pit.MassKg)*Pj.MassKg*POverRho);
                Accel[i] -= Force / double(Pit.MassKg);
                Accel[j] += Force / double(Pj.MassKg);
            }
        }
    }
#if WITH_DEV_AUTOMATION_TESTS
    const double ViscStart=Probe.Timed?FPlatformTime::Seconds():0.;
    if (Probe.Timed) Probe.Pressure+=ViscStart-PressureStart;
#endif
    // Simple explicit viscosity via Laplacian-free pairwise damping (stable at fixed dt):
    for (int32 i = 0; i < N; ++i)
    {
        for (const int32 j : Grid.Row(i))
        {
            if (j<=i) continue;
            const FVector Diff = Particles[i].Pos - Particles[j].Pos;
            const float Dist = Diff.Size();
            const float H = 2.f * FMath::Max(Particles[i].RadiusCm, Particles[j].RadiusCm);
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(2,i,j,Dist>KINDA_SMALL_NUMBER && Dist<H);
#endif
            if (Dist < H && Dist > KINDA_SMALL_NUMBER)
            {
                const FVector Rel = Particles[j].Vel - Particles[i].Vel;
                const float W = Poly6W(Dist, H);
                const FVector Damp = Params.Viscosity * 10.f * W * Rel; // tuned lump
                Accel[i] += Damp / FMath::Max(Particles[i].MassKg, KINDA_SMALL_NUMBER);
                Accel[j] -= Damp / FMath::Max(Particles[j].MassKg, KINDA_SMALL_NUMBER);
            }
        }
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Timed) Probe.Viscosity+=FPlatformTime::Seconds()-ViscStart;
    if (Probe.Capture) Probe.Accel=Accel;
    if (Probe.Observe) Probe.Observe(DtS,Particles,Accel);
    const double IntegrationStart=Probe.Timed?FPlatformTime::Seconds():0.;
#endif
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        Pit.Vel += Accel[i] * DtS;
        Pit.Pos += Pit.Vel * DtS;
        Pit.EnergyJ = 0.5f * Pit.MassKg * Pit.Vel.SizeSquared() * 1e-4f
            + Pit.MassKg * Params.GravityCmS2 * FMath::Max(Pit.Pos.Z, 0.f) * 1e-4f; // J
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Timed) Probe.Integration+=FPlatformTime::Seconds()-IntegrationStart; // excludes diagnostics
#endif
}

int32 FCore::MergePair(int32 A, int32 B)
{
    if (A < 0 || B < 0 || A >= Particles.Num() || B >= Particles.Num() || A == B) { return -1; }
    FParticle& Pa = Particles[A];
    FParticle& Pb = Particles[B];
    const float M = Pa.MassKg + Pb.MassKg;
    if (M <= KINDA_SMALL_NUMBER) { return -1; }
    // Impulse conservation: sum m*v.
    const FVector V = Pa.Vel == Pb.Vel ? Pa.Vel : (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel) / M;
    // Independent mass parcels have disjoint reference volumes even when
    // their kernels overlap. ComputeDensityPressure resolves compression.
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float Vm = M / (Rho * 1e-6f); // cm^3, as in SplitGrain
    const float Rm = FMath::Pow(Vm, 1.f / 3.f);
    // Avoid scaling the world origin by the rounded float mass ratio.
    const FVector Pos = Pa.Pos + (Pb.Pos-Pa.Pos)*(Pb.MassKg/(double(Pa.MassKg)+Pb.MassKg));
    const double Ea=.00005*Pa.MassKg*Pa.Vel.SizeSquared();
    const double Eb=.00005*Pb.MassKg*Pb.Vel.SizeSquared();
    const double EBefore=Ea+Eb;
    const float EAfter = 0.5f * M * V.SizeSquared() * 1e-4f;
    const float DeltaE=static_cast<float>(EBefore-.00005*M*V.SizeSquared()); // only relative motion dissipates
    const double Tm = Pa.TemperatureK + (Pb.TemperatureK - Pa.TemperatureK)
        * (double(Pb.MassKg) / (double(Pa.MassKg) + Pb.MassKg));

    FLedgerEntry E;
    E.Event = TEXT("Merge");
    E.MassKg = M;
    E.VolumeCm3 = Vm;
    E.ImpulseKgCmS = (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel).Size();
    E.EnergyJ = EAfter;
    E.DeltaEnergyJ = DeltaE;
    E.TemperatureK = Tm;
    E.Count = 2;
    LedgerEntries.Add(E);

    Pa.Pos = Pos;
    Pa.Vel = V;
    Pa.MassKg = M;
    Pa.RadiusCm = Rm;
    Pa.TemperatureK = Tm;
    Pa.DensityKgM3 = M / (Vm * 1e-6f);
    Pa.PressurePa = PressureOf(Pa.DensityKgM3); // continuous across the boundary: rho from conserved V
    Pa.EnergyJ=static_cast<float>(MechanicalJ(Pa));
    Pa.Tier = FMath::Max(Pa.Tier, Pb.Tier);
    Pa.CooldownFrames = FMath::Max(Pa.CooldownFrames, Pb.CooldownFrames);
    GuardMassRadius(Pa.MassKg, Pa.RadiusCm, TEXT("MergePair")); // merged (m, r) must stay consistent with rho0
    Particles.RemoveAt(B);
    bWakeDirty=true;
    return B<A?A-1:A;
}

int32 FCore::SplitGrain(int32 A, uint32 Seed)
{
    if (A < 0 || A >= Particles.Num()) { return -1; }
    FParticle& Pa = Particles[A];
    if (Pa.MassKg <= 2.f * KINDA_SMALL_NUMBER || Pa.RadiusCm > Params.SplitRadiusMaxCm) { return -1; }
    if (Particles.Num() >= HardParticleLimit) { ++Refusals; return -1; }
    FRandomStream Rng(Seed);
    FVector Dir = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f));
    if (Dir.IsNearlyZero()) { Dir = FVector::UpVector; }
    Dir.Normalize();
    const float M2 = Pa.MassKg * 0.5f;
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float V2 = M2 / (Rho * 1e-6f);
    const float R2 = FMath::Pow(V2, 1.f / 3.f); // lattice cell edge, not sphere radius (WATER-2-LEDGER)
    const float Sep = Pa.RadiusCm * 0.5f;

    FParticle Pb = Pa;
    Pb.Id = NextId++;
    Pb.MassKg = M2;
    Pb.RadiusCm = R2;
    Pb.TemperatureK = Pa.TemperatureK; // T carried, not re-hardcoded
    Pb.Pos = Pa.Pos + Dir * Sep;
    // Impulse conserved: each half keeps half the momentum -> same velocity.
    // Split kinetic energy is ledgered (thermal), so no popping in E either.
    const float EBefore=static_cast<float>(.00005*Pa.MassKg*Pa.Vel.SizeSquared());
    Pa.MassKg = M2;
    Pa.RadiusCm = R2;
    Pa.Pos = Pa.Pos - Dir * Sep;
    Pa.DensityKgM3 = M2 / (V2 * 1e-6f);
    Pa.PressurePa = PressureOf(Pa.DensityKgM3);
    Pb.DensityKgM3 = Pa.DensityKgM3;
    Pb.PressurePa = Pa.PressurePa;
    Pa.EnergyJ = 0.5f * M2 * Pa.Vel.SizeSquared() * 1e-4f;
    Pb.EnergyJ = 0.5f * M2 * Pb.Vel.SizeSquared() * 1e-4f;

    FLedgerEntry E;
    E.Event = TEXT("Split");
    E.MassKg = Pa.MassKg + Pb.MassKg;
    E.VolumeCm3 = 2.f * V2;
    E.ImpulseKgCmS = (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel).Size();
    E.EnergyJ = Pa.EnergyJ + Pb.EnergyJ;
    E.DeltaEnergyJ = EBefore - E.EnergyJ;
    E.TemperatureK = Pa.TemperatureK;
    E.Count = 2;
    LedgerEntries.Add(E);

    Pa.EnergyJ=static_cast<float>(MechanicalJ(Pa));
    Pb.EnergyJ=static_cast<float>(MechanicalJ(Pb));
    Particles.Add(Pb);
    bWakeDirty=true;
    return Particles.Num() - 1;
}


int32 FCore::WakeFromVolume(const FVector& Center, float RadiusCm, int32 MaxGrains,double MaxKg)
{
    ++WorkTotals.Wakes;
    const double WakeStart=FPlatformTime::Seconds(), PriorCoarsen=WorkTotals.CoarsenSec;
    ON_SCOPE_EXIT { WorkTotals.WakeSec+=FPlatformTime::Seconds()-WakeStart-(WorkTotals.CoarsenSec-PriorCoarsen); };
    // WATER-2-LEDGER thaw: reverse of sleep/freeze. Pulls grains OUT of the REST
    // volume; mass-conserving, one WakeFromVolume ledger entry per grain, T
    // carried from the volume. Spawn mass is DERIVED from rho0 and the spawn
    // lattice spacing (m = rho0*dx^3, r = dx) - the sphere 4/3*pi*r^3 formula
    // is the landmine (4.19*rho0 self-density -> Tait P explodes). The last
    // partial grain shrinks its cell (r = cbrt(V_cell)) so it stays
    // lattice-consistent; mass is never lost.
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    if(MaxKg==0. && !Volume.bFrozen) bThawPending=false;
    if (Rho <= KINDA_SMALL_NUMBER || MaxGrains <= 0 || !(MaxKg>0.) || !FMath::IsFinite(MaxKg)) return 0;
    double Available=FMath::Min(MaxKg,Volume.MassKg);
    double PhaseKg=Available;
    if (Volume.bFrozen) { return 0; }
    const int32 Free = HardParticleLimit - Particles.Num();
    if (Free <= 0) { ++Refusals; return 0; }
    const bool bThaw = bThawPending;
    const float Dx = Params.GrainRadiusNearCm; // spawn-dx
    const double MFull = static_cast<double>(Rho) * Dx * Dx * Dx * 1e-6; // kg, lattice cell
    const double VolT = Volume.TemperatureK > 0.f ? Volume.TemperatureK : WaterRefTemperatureK;
    if(Center.ContainsNaN() || !(RadiusCm>=0.f && Dx>0.f && MFull>0. && Available>KINDA_SMALL_NUMBER) ||
       !FMath::IsFinite(double(RadiusCm)+MFull+Volume.MassKg)) return 0;
    // A circular spawn with fixed radius folds many cells onto one arc.
    // Allocate distinct lattice sites. Translate the block as a whole at a
    // basin wall rather than clamping many particles onto the same location.
    const int32 Target=FMath::Min3(MaxGrains,Free,int32(FMath::CeilToInt(FMath::Min(double(Free),Available/MFull))));
    int32 Side=1;
    while(Side*Side*Side<Target) ++Side;
    // A broad wake samples an exposed surface, not a compact voxel of water.
    // Spread it over one layer when the footprint allows it. A narrower wake
    // uses stacked cells. The support diameter limits spacing on broad surfaces.
    const int32 SurfaceSide=FMath::CeilToInt(FMath::Sqrt(double(Target)));
    const double SurfaceSpan=FMath::Sqrt(2.)*RadiusCm;
    const double Space=bHasBoundary?FMath::Min3(SurfaceSpan,Boundary.GetSize().X-2.*Dx,Boundary.GetSize().Y-2.*Dx):SurfaceSpan;
    const bool Surface=SurfaceSide>1 && Space>=(SurfaceSide-1)*double(Dx);
    if(Surface) Side=SurfaceSide;
    const double Pitch=Surface?FMath::Min(2.*Dx,Space/(Side-1)):double(Dx);
    auto Capacity=[&](double Span) -> int32
    {
        if(Span<2.*Dx) return 0;
        return 1+FMath::FloorToInt(FMath::Min(double(Target-1),(Span-2.*Dx)/Pitch));
    };
    const FVector Room=bHasBoundary?Boundary.GetSize():FVector((Target+2.)*Pitch);
    const int32 MaxX=Capacity(Room.X),MaxY=Capacity(Room.Y),MaxZ=Capacity(Room.Z);
    if(!MaxX || !MaxY || !MaxZ) { ++Refusals; return 0; }
    const int32 Radial=1+FMath::FloorToInt(FMath::Min(double(Target-1),FMath::Sqrt(2.)*RadiusCm/Pitch));
    const int32 Width=FMath::Min(Radial,FMath::Max(Side,FMath::CeilToInt(FMath::Sqrt(double(Target)/MaxZ))));
    const int32 NX=FMath::Min(Width,MaxX),NY=FMath::Min(Width,MaxY);
    const int32 NZ=FMath::Min(MaxZ,(Target+NX*NY-1)/(NX*NY));
    const FVector Extent(NX-1,NY-1,NZ-1);
    FVector Base=Center+FVector(-.5*Extent.X*Pitch,-.5*Extent.Y*Pitch,Dx);
    if(bHasBoundary)
        for(int32 Axis=0;Axis<3;++Axis)
            Base[Axis]=FMath::Clamp(Base[Axis],Boundary.Min[Axis]+Dx,Boundary.Max[Axis]-Dx-Extent[Axis]*Pitch);
    TSet<FIntVector> Taken;
    for(const auto& P:Particles)
    {
        const FVector Q=(P.Pos-Base)/Pitch;
        if(Q.ContainsNaN() || Q.GetAbsMax()>Target+1.) continue;
        Taken.Add(FIntVector(FMath::RoundToInt(Q.X),FMath::RoundToInt(Q.Y),FMath::RoundToInt(Q.Z)));
    }
    int32 Slot=0;
    int32 Spawned = 0;
    while (Spawned < Target && Available > KINDA_SMALL_NUMBER)
    {
        const double MgD = FMath::Min(MFull, Available);
        float Mg = static_cast<float>(MgD);
        // Never overdraw a partial last cell by rounding it up. Leave any
        // sub-ulp remainder in the authoritative reservoir.
        if (double(Mg) > Available) { Mg = std::nextafter(Mg, 0.f); }
        // Phase transfer uses its existing double drained-patch contract.
        // Ordinary sleep returns exactly the float mass the grain received.
        const double DebitKg=double(Mg);
        const double Melted=FMath::Min(PhaseKg,MFull);
        float Rg = Dx;
        if (MgD < MFull) { Rg = FMath::Pow(Mg / (Rho * 1e-6f), 1.f / 3.f); } // remainder cell: r = cbrt(V)
        FVector Pos=Base;
        bool Found=false;
        while(Slot<NX*NY*NZ)
        {
            const FIntVector Cell(Slot%NX,(Slot/NX)%NY,Slot/(NX*NY));
            ++Slot;
            if(Taken.Contains(Cell)) continue;
            Pos=Base+FVector(Cell.X,Cell.Y,Cell.Z)*Pitch;
            if((Pos-Center).SizeSquared2D()>double(RadiusCm)*RadiusCm+1.e-9) continue;
            Found=true;
            break;
        }
        if(!Found) { ++Refusals; break; }
        if (!AddParticle(Pos, FVector::ZeroVector, Mg, ETier::LocalActive)) break;
        if(!Spawned && bThaw) { bThawPending=false; ++VfxStats.ThawEvents; }
        Particles.Last().RadiusCm = Rg; // r = dx (full cell) or the shrunken remainder cell
        Particles.Last().TemperatureK = VolT;
        Volume.MassKg -= DebitKg;
        Available-=DebitKg;
        PhaseKg-=Melted;
        FLedgerEntry E;
        E.Event = TEXT("WakeFromVolume");
        E.MassKg = DebitKg;
        E.VolumeCm3 = DebitKg / (static_cast<double>(Rho) * 1e-6);
        E.EnthalpyJ = bThaw ? -Melted * Params.LatentFusionJPerKg : 0.;
        E.TemperatureK = VolT;
        E.Count = 1;
        LedgerEntries.Add(E);
        ++Spawned;
    }
    if (Spawned == Free && Spawned < MaxGrains && Available > KINDA_SMALL_NUMBER) ++Refusals;
    EnforceCaps(); // target may remain unresolved, remainder stays in the volume
    return Spawned;
}

// A1. Refresh at most once per mutation interval. Motion updates only
// crossing slots. Stable compaction rebinds survivors and retires the tail.
bool FCore::RefreshWakeCells()
{
    if(!bWakeDirty) return true;
    const double Start=FPlatformTime::Seconds();
    ON_SCOPE_EXIT { WorkTotals.IndexSec+=FPlatformTime::Seconds()-Start; };
    if(IndexedSlots==0) WakeCells.Reset(32.);
    for(int32 I=Particles.Num();I<IndexedSlots;++I) WakeCells.Remove(I);
    IndexedSlots=Particles.Num();
    MaxIndexedRadius=0.;
    for(int32 I=0;I<IndexedSlots;++I)
    {
        const auto& P=Particles[I];
        if(!(P.RadiusCm>0.f && FMath::IsFinite(P.RadiusCm)) ||
           !WakeCells.Upsert(I,P.Pos.X,P.Pos.Y,P.Pos.Z)) return false;
        MaxIndexedRadius=FMath::Max(MaxIndexedRadius,double(P.RadiusCm));
    }
    bWakeDirty=false;
    return true;
}

void FCore::WakeNear(const FVector& Pos, float RadiusCm, const FName& Reason)
{
    if(WokenCount<MAX_int32) ++WokenCount;
    ++WorkTotals.WakeRequests;
    const double Start=FPlatformTime::Seconds();
    FLedgerEntry E;
    E.Event = Reason;
    E.Count = 0;
    auto Visit=[&](int32 I)
    {
        ++WorkTotals.Scanned;
        auto& P=Particles[I];
        if (FVector::Dist(P.Pos, Pos) <= FMath::Max(RadiusCm, P.RadiusCm))
        {
            ++E.Count; // Preserve per-event receipts even for a repeated target.
            bool bRepeat=false;
            if(WakeRecipients.Num()<HardParticleLimit)
                WakeRecipients.Add(P.Id,&bRepeat);
            else if(WakeRecipients.Contains(P.Id)) bRepeat=true;
            else
            {
                // Topology churn can exceed the tracking budget before sleep.
                // Always execute the wake and keep the accounting explicit.
                ++WorkTotals.UnclassifiedHits;
                P.CooldownFrames=Params.SleepCooldownFrames;
                P.LowEnergyFrames=0;
                return;
            }
            if(bRepeat) ++WorkTotals.RepeatHits;
            else ++WorkTotals.UniqueHits;
            if(bRepeat && P.CooldownFrames==Params.SleepCooldownFrames && P.LowEnergyFrames==0)
            {
                ++WorkTotals.RedundantWrites;
                return;
            }
            P.CooldownFrames = Params.SleepCooldownFrames;
            P.LowEnergyFrames = 0;
        }
    };
    if(bUseWakeIndex && !bExternalPositions && Particles.Num()>=32 && FMath::IsFinite(RadiusCm) &&
       RefreshWakeCells() && WakeCells.Query(Pos.X,Pos.Y,Pos.Z,FMath::Max(MaxIndexedRadius,double(RadiusCm)),Visit))
        ++IndexedQueries;
    else for(int32 I=0;I<Particles.Num();++I) Visit(I);
    WorkTotals.WakeSec+=FPlatformTime::Seconds()-Start;
    WorkTotals.Hits+=E.Count;
    LedgerEntries.Add(E);
}

void FCore::NotifyImpact(float ClosingSpeedCmS, float MassKg, const FVector& Pos)
{
    if (ClosingSpeedCmS >= Params.WakeImpactSpeedCmS)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeImpact"));
    }
}

void FCore::NotifyBodyMotion(float SpeedCmS, const FVector& Pos)
{
    if (SpeedCmS >= Params.WakeBodySpeedCmS && SpeedCmS < 1e6f)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeBodyMotion"));
    }
}

void FCore::NotifyFieldDeposit(float EnergyJ, const FVector& Pos)
{
    if (EnergyJ >= Params.WakeFieldEnergyJ)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeFieldDeposit"));
    }
}

void FCore::NotifyPhaseTransition(const FVector& Pos)
{
    WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakePhaseTransition"));
}

void FCore::NotifyBoundaryChange(const FVector& Pos)
{
    WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeBoundaryChange"));
}

// NON-waking notifications: these are the anti-list. They must never create a
// wake ledger entry. Kept explicit so a caller cannot "accidentally" wake.
void FCore::NotifyCamera(const FVector&) {}
void FCore::NotifyPresence(const FVector&) {}
void FCore::NotifySupportRest(const FVector&) {}
void FCore::NotifyMicroOscillation(float AmplitudeCm, const FVector&)
{
    // Micro-oscillation below amplitude threshold: never wakes. (Even above,
    // oscillation alone is not a wake source - only the listed triggers are.)
    (void)AmplitudeCm;
}

void FCore::StepSleep(float DtS)
{
    if(WakeRecipients.Num()) WakeRecipients.Reset();
    ++WorkTotals.Sleeps;
    // One residual allowance per simultaneous cell, never per wake cycle.
    PeakSleepCells=FMath::Max(PeakSleepCells,FMath::Min(Particles.Num(),HardParticleLimit));
    const double SleepStart=FPlatformTime::Seconds();
    TArray<int32,TInlineAllocator<32>> Retired;
    ON_SCOPE_EXIT { WorkTotals.SleepSec+=FPlatformTime::Seconds()-SleepStart; };
    const int32 N = Particles.Num();
    for (int32 i = N - 1; i >= 0; --i)
    {
        FParticle& P = Particles[i];
        if (P.CooldownFrames > 0) { --P.CooldownFrames; }
        if (P.CooldownFrames == 0)
        {
            if (P.EnergyJ < Params.SleepEnergyJ && P.Vel.Size() < Params.MicroSpeedCmS)
            {
                if (++P.LowEnergyFrames >= Params.SleepFramesRequired)
                {
                    // Hydrostatic REST has no momentum DOFs. Bound the total
                    // approximation even across repeated low-speed withdrawals.
                    const FVector Impulse=P.Vel*(.01*P.MassKg);
                    const double K=.00005*P.MassKg*P.Vel.SizeSquared();
                    const FVector Moment=FVector::CrossProduct(P.Pos*.01,Impulse);
                    const double L=Moment.Size();
                    // A supported film retiring into a no-slip rest cell has
                    // a physical recipient for the final tangential impulse.
                    // Defer posting until the thermal merge has also accepted.
                    const bool ToBed=bHasBoundary && Params.bViscousBed && Params.Viscosity>0.f &&
                        !Volume.bFrozen && DtS>0.f && P.MassKg>0.f && P.RadiusCm>0.f &&
                        P.Vel.Z==0. && P.Pos.Z==Boundary.Min.Z+P.RadiusCm &&
                        Boundary.IsInsideOrOn(P.Pos);
                    const double ResidualK=ToBed?0.:K;
                    const double ResidualP=ToBed?0.:Impulse.Size();
                    const double ResidualL=ToBed?0.:L;
                    if (!FMath::IsFinite(K+L) || ResidualK>1.e-6 || ResidualP>1.e-4 || ResidualL>1.e-4 ||
                        SleepLossJ+ResidualK>PeakSleepCells*1.e-6 ||
                        SleepLossP+ResidualP>PeakSleepCells*1.e-4 ||
                        SleepLossL+ResidualL>PeakSleepCells*1.e-4)
                    {
                        P.LowEnergyFrames=0;
                        continue;
                    }
                    // Only the single-liquid, constant-cp domain can mix.
                    // At a phase boundary or a spatial front, retain the grain.
                    // Frozen drainage belongs to the external enthalpy path.
                    if (!Volume.bFrozen && P.TemperatureK != Volume.TemperatureK)
                    {
                        static const FMaterialProfile Water = MakeWaterProfile();
                        const auto Liquid = [](double K)
                        {
                            return K > Water.MeltingPoint_K && K < Water.BoilingPoint_K;
                        };
                        if (!Volume.bWellMixed || !Liquid(P.TemperatureK) ||
                            (Volume.MassKg > 0. && !Liquid(Volume.TemperatureK)))
                        {
                            P.LowEnergyFrames = 0;
                            continue;
                        }
                        // Sum(m*cp*T) with the same cp on both sides. Increment
                        // form preserves identical temperatures over many cycles.
                        Volume.TemperatureK = Volume.MassKg > 0.
                            ? Volume.TemperatureK + (P.TemperatureK - Volume.TemperatureK)
                                * (P.MassKg / (Volume.MassKg + P.MassKg))
                            : P.TemperatureK;
                    }
                    if(ToBed)
                    {
                        BedImpulse+=Impulse;
                        BedMoment+=Moment;
                        BedLossJ+=K;
                    }
                    else
                    {
                        SleepLossJ+=K;
                        SleepLossP+=Impulse.Size();
                        SleepLossL+=L;
                    }
                    FLedgerEntry E;
                    E.Event = TEXT("SleepToVolume");
                    E.MassKg = P.MassKg;
                    E.VolumeCm3=double(P.MassKg)*1.e6/(Volume.DensityKgM3>0.f?Volume.DensityKgM3:Params.RestDensityKgM3);
                    E.ImpulseKgCmS = P.MassKg * P.Vel.Size();
                    E.EnergyJ = P.EnergyJ;
                    E.DeltaEnergyJ=static_cast<float>(K); // receipt only, posted once to bed or residual
                    // WATER-2-LEDGER: T carried from the grain; while the volume
                    // is frozen the latent fusion goes into the ledger too.
                    E.TemperatureK = P.TemperatureK;
                    E.EnthalpyJ = Volume.bFrozen ? static_cast<double>(P.MassKg) * Params.LatentFusionJPerKg : 0.0;
                    E.Count = 1;
                    LedgerEntries.Add(E);
                    Volume.MassKg += P.MassKg; // double accumulator: no float gulping at 8e5 kg
                    Retired.Add(i);
                }
            }
            else
            {
                P.LowEnergyFrames = 0; // hysteresis reset
            }
        }
    }
    // Keep the reverse ledger order above, then compact survivors in original order.
    if(!Retired.IsEmpty())
    {
        int32 Skip=Retired.Num()-1;
        int32 Write=Retired[Skip];
        for(int32 Read=Write;Read<N;++Read)
        {
            if(Skip>=0 && Read==Retired[Skip]) { --Skip; continue; }
            Particles[Write++]=MoveTemp(Particles[Read]);
        }
        Particles.SetNum(Write,EAllowShrinking::No);
        bWakeDirty=true;
    }
    (void)DtS;
}

void FCore::Step(float DtS, uint32 Seed)
{
    if(!(DtS>0.f) || !FMath::IsFinite(DtS)) return;
    (void)Seed; // fixed iteration order, seed reserved for split jitter
    ++WorkTotals.Steps;
    const double StepStart=FPlatformTime::Seconds();
    auto DensityPass=[this]()
    {
        const double Start=FPlatformTime::Seconds();
        ComputeDensityPressure();
        WorkTotals.DensitySec+=FPlatformTime::Seconds()-Start;
    };
    DensityPass();
    // WATER-2-STAB: dynamic CFL substeps (coefficient 0.4, not 1.0). The step
    // is split so that dt_sub < 0.4*h/c(rho) etc.; fixed iteration order keeps
    // it deterministic. No rho/v clamps anywhere.
    LastSubsteps=0;
    double Remaining=DtS;
    while(Remaining>0. && !Particles.IsEmpty())
    {
        const double Limit=LiquidStepLimit(false);
        if(!(Limit>0.) || !FMath::IsFinite(Limit) || Remaining/Limit>MAX_int32)
        {
            ++Refusals;
            return;
        }
        const double Divisions=FMath::CeilToDouble(Remaining/Limit);
        float DtSub=static_cast<float>(Remaining/Divisions);
        if(double(DtSub)>Limit) DtSub=std::nextafter(DtSub,0.f);
        if(!(DtSub>0.f) || Remaining-DtSub==Remaining || LastSubsteps==MAX_int32) { ++Refusals; return; }
        Remaining-=double(DtSub);
        ++LastSubsteps;
        ++WorkTotals.Substeps;
        const double Start=FPlatformTime::Seconds();
        StepForces(DtSub);
        const double Mid=FPlatformTime::Seconds();
        ResolveCells(Particles,DtSub);
        if(Params.bViscousBed) TransferBedShear(DtSub);
        WorkTotals.ForceSec+=Mid-Start;
        WorkTotals.BoundarySec+=FPlatformTime::Seconds()-Mid;
        if(Remaining>0.) DensityPass();
    }
    // Sleep metrics are read AFTER the boundary resolve (post-contact velocity),
    // once per frame: criteria untouched (SleepEnergyJ / frames / MicroSpeedCmS).
    StepSleep(DtS);
    WorkTotals.StepSec+=FPlatformTime::Seconds()-StepStart;
}


bool FCore::CapsRespected() const
{
    return Particles.Num() <= Params.ActiveCapGlobal && Particles.Num() <= Params.ActiveCapLocal;
}

} // namespace WaterSph
