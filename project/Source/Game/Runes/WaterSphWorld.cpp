#include "Runes/WaterSphCore.h"
#include "AM/AMSphHydroCandidate.h"
#include "AM/AMNumericalCore.h"
#include "Serialization/Archive.h"
#include <cmath>

void WaterSph::FCore::CompactLiveReceipts()
{
    if(LedgerEntries.Num()<=2*HardParticleLimit) return;
    const int32 Retire=LedgerEntries.Num()-HardParticleLimit;
    for(int32 I=0;I<Retire;++I)
        if(LedgerEntries[I].Event==TEXT("SleepToVolume")) ++ArchivedSleepReceipts;
    LedgerEntries.RemoveAt(0,Retire,EAllowShrinking::No);
}

int32 WaterSph::FCore::SleepReceiptCount() const
{
    int64 Count=ArchivedSleepReceipts;
    for(const auto& Entry:LedgerEntries)
        if(Entry.Event==TEXT("SleepToVolume")) ++Count;
    return int32(FMath::Min<int64>(Count,MAX_int32));
}

// A world frame supplies the immutable basin geometry. Decode only into a
// staging core, and replace the live core after the lake has restored its ice.
bool WaterSph::FCore::SerializeLiquid(FArchive& Ar,double& TotalKg)
{
    if(!bHasBoundary || (Volume.bFrozen ? !Particles.IsEmpty() : !FrozenCells.IsEmpty())) return false;
    // v7/v8 preserve the public receipt counter without serializing an unbounded
    // history. v1-v6 predate this field and restart the count on load.
    uint32 Tag=Volume.bFrozen ? 0x53504838 : 0x53504837;
    int32 Count=Volume.bFrozen ? FrozenCells.Num() : Particles.Num();
    FVector Min=Boundary.Min,Max=Boundary.Max;
    float Rho=Volume.DensityKgM3,Surface=Volume.SurfaceZCm;
    Ar<<Tag<<Count<<Min<<Max<<Rho<<Surface;
    if(Ar.IsError() || (Tag<0x53504831 || Tag>0x53504838) || Count<0 || Count>HardParticleLimit ||
        Min!=Boundary.Min || Max!=Boundary.Max || Rho!=Volume.DensityKgM3 ||
        Surface!=Volume.SurfaceZCm || !(Rho>0)) return false;
    Ar<<Volume.MassKg<<Volume.TemperatureK<<Volume.bWellMixed<<NextId<<ActiveCenter<<ActiveRadiusCm;
    Ar<<bThawPending<<PeakSleepCells<<SleepLossJ<<SleepLossP<<SleepLossL;
    Ar<<Params.bViscousBed<<BedImpulse<<BedMoment<<BedLossJ;
    Ar<<PendingLiquidS<<LiquidFrameRemainingS<<LiquidFieldJ<<LiquidFieldP<<LiquidFieldL;
    if(!FMath::IsFinite(LiquidFieldJ) || LiquidFieldP.ContainsNaN() || LiquidFieldL.ContainsNaN()) return false;
    if(!FMath::IsFinite(PendingLiquidS+LiquidFrameRemainingS) || PendingLiquidS<0 ||
        LiquidFrameRemainingS<0 || LiquidFrameRemainingS>Params.FixedDtS ||
        LiquidFrameRemainingS>PendingLiquidS+1.e-10) return false;
    if(Ar.IsError() || !NextId || NextId==MAX_uint64 || ActiveCenter.ContainsNaN() ||
        BedImpulse.ContainsNaN() || BedMoment.ContainsNaN() ||
        !(Volume.MassKg>=0 && Volume.TemperatureK>0 && ActiveRadiusCm>=0 &&
          SleepLossJ>=0 && SleepLossP>=0 && SleepLossL>=0 && BedLossJ>=0) ||
        PeakSleepCells<0 || PeakSleepCells>HardParticleLimit ||
        !FMath::IsFinite(Volume.MassKg+Volume.TemperatureK+ActiveRadiusCm+SleepLossJ+SleepLossP+SleepLossL+BedLossJ)) return false;
    if(Ar.IsLoading())
    {
        WakeRecipients.Reset();
        Volume.bFrozen=Tag==0x53504832 || Tag==0x53504834 || Tag==0x53504836 || Tag==0x53504838;
        Particles.SetNum(Volume.bFrozen ? 0 : Count);
        FrozenCells.SetNum(Volume.bFrozen ? Count : 0);
        Search=FSearchState{};
        Probe.bReady=false;
        bComparedRows=false;
        WakeCells.Reset(32.);
        IndexedSlots=0;
        bWakeDirty=true;
        LedgerEntries.Reset();
        ArchivedSleepReceipts=0;
    }
    TSet<uint64> Ids;
    TArray<double,TInlineAllocator<128>> Masses;
    Masses.Reserve(Count);
    auto& Cells=Volume.bFrozen ? FrozenCells : Particles;
    for(auto& P:Cells)
    {
        Ar<<P.Pos<<P.Vel<<P.MassKg<<P.RadiusCm<<P.DensityKgM3<<P.PressurePa<<P.EnergyJ;
        Ar<<P.TemperatureK<<P.Tier<<P.LowEnergyFrames<<P.CooldownFrames<<P.Id<<P.RegionId;
        if(Ar.IsError() || P.Pos.ContainsNaN() || P.Vel.ContainsNaN() ||
            !P.Id || P.Id>=NextId || Ids.Contains(P.Id) ||
            !(P.MassKg>0 && P.RadiusCm>0 && P.DensityKgM3>0 && P.TemperatureK>0) ||
            !FMath::IsFinite(P.TemperatureK+P.MassKg+P.RadiusCm+P.DensityKgM3+P.PressurePa+P.EnergyJ) ||
            P.Tier<0 || P.Tier>static_cast<int32>(ETier::Far) ||
            P.LowEnergyFrames<0 || P.CooldownFrames<0) return false;
        Ids.Add(P.Id);
        Masses.Add(P.MassKg);
    }
    // Frozen cells retain motion but their mass already belongs to the reservoir.
    const double ResolvedKg=Masses.IsEmpty()?0.:AmNumerical::SumNeumaier(Masses.GetData(),Masses.Num());
    if(Volume.bFrozen && ResolvedKg>Volume.MassKg) return false;
    TotalKg=Volume.MassKg+(Volume.bFrozen ? 0. : ResolvedKg);
    if(!ArchiveFields(Ar,Tag<=0x53504832)) return false;
    const bool Extended=Tag>=0x53504835;
    if(Extended)
    {
        Ar<<WallImpulse<<WallMoment<<WallLossJ<<WallCorrectionJ;
        Ar<<EntryImpulse<<EntryWork<<EntryLoss;
        if(EntryImpulse.ContainsNaN() || !FMath::IsFinite(EntryWork+EntryLoss) || !(EntryLoss>=0.)) return false;
        if(Ar.IsError() || WallImpulse.ContainsNaN() || WallMoment.ContainsNaN() ||
            !(WallLossJ>=0.) || !FMath::IsFinite(WallLossJ+WallCorrectionJ)) return false;
    }
    else
    {
        WallImpulse=WallMoment=EntryImpulse=FVector::ZeroVector;
        EntryLoss=EntryWork=0.;
        WallLossJ=WallCorrectionJ=0.;
    }
    uint64 State=MechanicsHash(Extended);
    if(Tag>=0x53504837)
    {
        int32 Receipts=Ar.IsLoading()?0:SleepReceiptCount();
        Ar<<Receipts;
        if(Ar.IsError() || Receipts<0) return false;
        if(Ar.IsLoading()) ArchivedSleepReceipts=Receipts;
        HashMix(State,uint64(Receipts));
    }
    const uint64 Expected=State;
    Ar<<State;
    return !Ar.IsError() && State==Expected && FMath::IsFinite(TotalKg);
}

// Before forces consume the first bounded accelerated patch, compare the
// actual density result to independently gathered scalar rows. No history,
// impulses or ledger entries are copied. Any difference latches the scalar
// path on this core and recomputes the current step before it can move.
void WaterSph::FCore::CheckLiveRows()
{
    if(bComparedRows || bScalarOnly || !Probe.bReady || !bVectorDistances ||
       Particles.Num()<32 || Particles.Num()>128) return;
    FCore Reference;
    Reference.Params=Params;
    Reference.Volume=Volume;
    Reference.bHasBoundary=bHasBoundary;
    Reference.Boundary=Boundary;
    Reference.Particles=Particles;
    Reference.ComputeDensityPressure();
    bComparedRows=true;
    for(int32 I=0;I<Particles.Num();++I)
    {
        const auto& A=Particles[I];
        const auto& B=Reference.Particles[I];
        if(A.DensityKgM3==B.DensityKgM3 && A.PressurePa==B.PressurePa) continue;
        bScalarOnly=true;
        ConfigureLiveRows(false);
        ConfigureVectorDistances(false);
        ComputeDensityPressure();
        break;
    }
}

// One clock owns all live grains. No step is stretched to satisfy the CPU budget.
// Sleep hysteresis is counted at complete physical frames, not per CFL subdivision.
void WaterSph::FCore::AdvanceLiquid(double ElapsedS,int32 Budget,TConstArrayView<FLiquidAttractor> CurrentFields)
{
    if(ElapsedS<0. || !FMath::IsFinite(ElapsedS) || !(Params.FixedDtS>0)) return;
    if(Volume.bFrozen || !FrozenCells.IsEmpty()) return;
    if(Particles.IsEmpty())
    {
        ClearFieldHistory();
        return;
    }
    if(ElapsedS>0. && !QueueFields(ElapsedS,CurrentFields))
    {
        // Never overwrite outstanding forces with a later source. Keep draining the queue.
        RejectedLiquidS+=ElapsedS;
        ++Refusals;
    }
    // Reuse stencils only within the same historical field span.
    FLiquidTiles Tiles;
    for(int32 I=0;I<Budget && !Particles.IsEmpty();++I)
    {
        if(LiquidFrameRemainingS==0.)
        {
            if(PendingLiquidS+1.e-12<Params.FixedDtS || HistoryHead>=FieldHistory.Num()) break;
            LiquidFrameRemainingS=Params.FixedDtS;
        }
        if(HistoryHead>=FieldHistory.Num()) break;
        auto& Span=FieldHistory[HistoryHead];
        const TConstArrayView<FLiquidAttractor> Fields(Span.Sources.GetData(),Span.Sources.Num());
        const double DensityStart=FPlatformTime::Seconds();
        ComputeDensityPressure();
        CheckLiveRows();
        WorkTotals.DensitySec+=FPlatformTime::Seconds()-DensityStart;
        double H=0.;
        FBox Patch(ForceInit);
        double Limit=LiquidStepLimit(true,Fields.IsEmpty()?nullptr:&Patch,&H);
        if(!(Limit>0.)) return;
        double AccelBound=0.;
        for(const auto& Field:Fields)
        {
            if(Field.CenterCm.ContainsNaN() || !FMath::IsFinite(Field.MuM3S2) || !(Field.RadiusCm>0.)) return;
            const double MinR2=Patch.ComputeSquaredDistanceToPoint(Field.CenterCm);
            if(MinR2<=Field.RadiusCm*Field.RadiusCm)
                AccelBound+=FMath::Abs(Field.MuM3S2)/FMath::Max(.25,MinR2*.0001);
        }
        if(AccelBound>0.) Limit=FMath::Min(Limit,FMath::Sqrt(.4*H/AccelBound));
        // Viscous limit included by LiquidStepLimit.
        if(!(Limit>0.) || !FMath::IsFinite(Limit)) return;
        const double Target=FMath::Min3(Limit,LiquidFrameRemainingS,Span.Seconds);
        float Dt=static_cast<float>(Target);
        if(double(Dt)>Target) Dt=std::nextafter(Dt,0.f);
        if(!(Dt>0.f) || LiquidFrameRemainingS-double(Dt)==LiquidFrameRemainingS) return;
        if(!Fields.IsEmpty()) ApplyWaterFields(Particles,Fields,Dt,Tiles);
        const double ForceStart=FPlatformTime::Seconds();
        StepForces(Dt);
        const double BoundaryStart=FPlatformTime::Seconds();
        WorkTotals.ForceSec+=BoundaryStart-ForceStart;
        ResolveCells(Particles,Dt);
        WorkTotals.BoundarySec+=FPlatformTime::Seconds()-BoundaryStart;
        if(Params.bViscousBed) TransferBedShear(Dt);
        ++WorkTotals.Substeps;
        Span.Seconds-=double(Dt);
        PendingLiquidS=FMath::Max(0.,PendingLiquidS-double(Dt));
        if(Span.Seconds<=1.e-12)
        {
            PendingLiquidS=FMath::Max(0.,PendingLiquidS-Span.Seconds);
            HistorySources-=Span.Sources.Num();
            ++HistoryHead;
            Tiles.Reset();
            if(HistoryHead==FieldHistory.Num())
            {
                FieldHistory.Reset();
                HistoryHead=0;
                PendingLiquidS=0.;
            }
        }
        LiquidFrameRemainingS-=double(Dt);
        if(LiquidFrameRemainingS<=1.e-12)
        {
            LiquidFrameRemainingS=0.;
            ++WorkTotals.Steps;
            StepSleep(Params.FixedDtS);
            // Resume one bounded pass only at the end of a physical frame.
            // Neither the camera nor the render-frame budget chooses pairs.
            if(!CapsRespected()) EnforceCaps();
        }
    }
    if(Particles.IsEmpty()) ClearFieldHistory();
}

// Solid parcels are an overlay on reservoir mass. Keep the liquid FIFO paused
// until thaw. A kick on each side of the drift samples moving ice at both ends.
void WaterSph::FCore::AdvanceMovingIce(float ElapsedS,TConstArrayView<FLiquidAttractor> Fields)
{
    if(!Volume.bFrozen || FrozenCells.IsEmpty() || !(ElapsedS>0.f) || !FMath::IsFinite(ElapsedS) ||
       !(Params.FixedDtS>0.f)) return;
    for(const auto& Field:Fields)
        if(Field.CenterCm.ContainsNaN() || !FMath::IsFinite(Field.MuM3S2) ||
           !(Field.RadiusCm>0.) || !FMath::IsFinite(Field.RadiusCm)) return;
    FLiquidTiles Tiles;
    const int32 Count=FMath::Max(1,FMath::CeilToInt(ElapsedS/Params.FixedDtS));
    const float Dt=ElapsedS/Count;
    for(int32 I=0;I<Count;++I)
    {
        if(!Fields.IsEmpty()) ApplyWaterFields(FrozenCells,Fields,.5*Dt,Tiles);
        StepIce(Dt);
        if(!Fields.IsEmpty()) ApplyWaterFields(FrozenCells,Fields,.5*Dt,Tiles);
    }
    if(!Fields.IsEmpty())
        for(auto& G:FrozenCells)
            G.EnergyJ=.00005*G.MassKg*G.Vel.SizeSquared()+
                .0001*G.MassKg*Params.GravityCmS2*FMath::Max(0.,G.Pos.Z);
}

// Build a transient sparse field stencil only for occupied water cells.
// Each cell carries source indices in original order. Test the exact support
// at each particle, including cells that straddle a sphere boundary.
void WaterSph::FCore::ApplyWaterFields(TArray<FParticle>& Cells,TConstArrayView<FLiquidAttractor> Fields,double Dt,FLiquidTiles& Tiles)
{
    constexpr double Width=200.;
    for(auto& P:Cells)
    {
        const FIntVector K(FMath::FloorToInt(P.Pos.X/Width),FMath::FloorToInt(P.Pos.Y/Width),FMath::FloorToInt(P.Pos.Z/Width));
        auto* List=Tiles.Find(K);
        if(!List)
        {
            List=&Tiles.Add(K);
            const FVector Origin(double(K.X)*Width,double(K.Y)*Width,double(K.Z)*Width);
            const FBox Cell(Origin,Origin+FVector(Width));
            for(int32 I=0;I<Fields.Num();++I)
            {
                const auto& F=Fields[I];
                if(Cell.ComputeSquaredDistanceToPoint(F.CenterCm)<=F.RadiusCm*F.RadiusCm) List->Add(I);
            }
        }
        FVector DV=FVector::ZeroVector;
        for(int32 I:*List)
        {
            const auto& F=Fields[I];
            const FVector Offset=F.CenterCm-P.Pos;
            const double D2=Offset.SizeSquared();
            if(D2<1. || D2>F.RadiusCm*F.RadiusCm) continue;
            if(D2<2500.)
            {
                // Preserve the authored 0.5 m force plateau inside the well.
                DV+=Offset*(100.*Dt*F.MuM3S2/(FMath::Sqrt(D2)*.25));
                continue;
            }
            const AmNumerical::FVec3d RelativeM(-.01*Offset.X,-.01*Offset.Y,-.01*Offset.Z);
            AmNumerical::FVec3d A;
            if(AmNumerical::CentralFieldAccelF64(&RelativeM,1,F.MuM3S2,0.,&A)==AmNumerical::EStatus::Ok)
                DV+=FVector(A.X,A.Y,A.Z)*(100.*Dt);
        }
        if(DV.IsZero()) continue;
        const FVector Impulse=DV*(.01*P.MassKg);
        LiquidFieldP+=Impulse;
        LiquidFieldL+=FVector::CrossProduct(P.Pos*.01,Impulse);
        LiquidFieldJ+=FVector::DotProduct((P.Vel+DV*.5)*.01,Impulse);
        P.Vel+=DV;
    }
}
