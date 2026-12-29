#include "Runes/WaterSphNeighbors.h"

// One inelastic normal impulse on entry. Subsequent contacts use CoupleDrag.
// An impulse along the line of mass centres has no net
// torque; each grain receives the same change in velocity, retaining shear.
bool WaterSph::FCore::CoupleEntry(const FBox& BoundsCm,const FVector& ComCm,const FVector& VelocityCmS,
    double BodyKg,FVector& BodyImpulseKgCmS,FNeighborGrid* Grid)
{
    BodyImpulseKgCmS=FVector::ZeroVector;
    if(Volume.bFrozen || Particles.IsEmpty() || !BoundsCm.IsValid || BoundsCm.Min.ContainsNaN() ||
       BoundsCm.Max.ContainsNaN() || ComCm.ContainsNaN() || VelocityCmS.ContainsNaN() ||
       !(BodyKg>0.) || !FMath::IsFinite(BodyKg) || VelocityCmS.Z>=0.) return false;
    TArray<int32,TInlineAllocator<64>> Hit;
    FVector Centre=FVector::ZeroVector,Mean=FVector::ZeroVector;
    double Kg=0.;
    const auto* Row=Grid?&Grid->ContactRow(BoundsCm):nullptr;
    const int32 Count=Row?Row->Num():Particles.Num();
    for(int32 Cursor=0;Cursor<Count;++Cursor)
    {
        const int32 I=Row?(*Row)[Cursor]:Cursor;
        const auto& P=Particles[I];
        if(BoundsCm.ComputeSquaredDistanceToPoint(P.Pos)>FMath::Square(2.*P.RadiusCm)) continue;
        if(!(P.MassKg>0.) || P.Pos.ContainsNaN() || P.Vel.ContainsNaN()) return false;
        Hit.Add(I);
        Kg+=P.MassKg;
        Centre+=(P.Pos-ComCm)*P.MassKg;
        Mean+=P.Vel*P.MassKg;
    }
    if(!(Kg>0.) || Centre.Z>=0.) return false;
    const FVector Normal=Centre.GetSafeNormal();
    const double Closing=FVector::DotProduct(VelocityCmS-Mean/Kg,Normal);
    if(!(Closing>=Params.WakeImpactSpeedCmS && Closing>0.)) return false;
    const double J=Closing/(1./BodyKg+1./Kg);
    const FVector Impulse=Normal*J;
    const FVector DV=Impulse/Kg;
    const double Work=.0001*FVector::DotProduct(Impulse,VelocityCmS-Impulse*(.5/BodyKg));
    const double Loss=.00005*J*Closing;
    if(!FMath::IsFinite(EntryWork+Work) || !FMath::IsFinite(EntryLoss+Loss) ||
       (EntryImpulse+Impulse*.01).ContainsNaN()) return false;
    for(int32 I:Hit)
    {
        auto Trial=Particles[I];
        Trial.Vel+=DV;
        if(Trial.Vel.ContainsNaN() || !(MechanicalJ(Trial)<=MAX_flt)) return false;
    }
    for(int32 I:Hit)
    {
        auto& P=Particles[I];
        P.Vel+=DV;
        P.EnergyJ=static_cast<float>(MechanicalJ(P));
        P.LowEnergyFrames=0;
        P.CooldownFrames=Params.SleepCooldownFrames;
    }
    EntryWork+=Work;
    EntryLoss+=Loss;
    EntryImpulse+=Impulse*.01;
    BodyImpulseKgCmS=-Impulse;
    return true;
}

// Sequential central impulses conserve angular momentum without needing the
// Chaos inertia tensor. Stage the entire exchange before mutating any grain.
// True includes local water moving with the body (no still-water fallback).
bool WaterSph::FCore::CoupleDrag(const FBox& BoundsCm,const FVector& ComCm,const FVector& VelocityCmS,
    double BodyKg,double RateTimesDt,FVector& BodyImpulseKgCmS,FNeighborGrid* Grid)
{
    BodyImpulseKgCmS=FVector::ZeroVector;
    if(Volume.bFrozen || !BoundsCm.IsValid || BoundsCm.Min.ContainsNaN() || BoundsCm.Max.ContainsNaN() ||
        ComCm.ContainsNaN() || VelocityCmS.ContainsNaN() || !(BodyKg>0.) || !(RateTimesDt>0.) ||
        !FMath::IsFinite(BodyKg+RateTimesDt)) return false;
    struct FDragPair { int32 Index; FVector Axis; FVector NewVel; };
    TArray<FDragPair,TInlineAllocator<32>> Pairs;
    double Kg=0.;
    const auto* Row=Grid?&Grid->ContactRow(BoundsCm):nullptr;
    const int32 Count=Row?Row->Num():Particles.Num();
    for(int32 Cursor=0;Cursor<Count;++Cursor)
    {
        const int32 I=Row?(*Row)[Cursor]:Cursor;
        const auto& P=Particles[I];
        if(BoundsCm.ComputeSquaredDistanceToPoint(P.Pos)>FMath::Square(2.*P.RadiusCm)) continue;
        if(!(P.MassKg>0.) || P.Pos.ContainsNaN() || P.Vel.ContainsNaN()) return false;
        const FVector Axis=(P.Pos-ComCm).GetSafeNormal();
        if(Axis.IsZero()) continue;
        Pairs.Add(FDragPair{I,Axis,P.Vel});
        Kg+=P.MassKg;
    }
    if(!(Kg>0.)) return false;
    FVector Total=FVector::ZeroVector;
    double Loss=0.;
    for(auto& Pair:Pairs)
    {
        const auto& P=Particles[Pair.Index];
        const double Inv=1./BodyKg+1./double(P.MassKg);
        const double Relative=FVector::DotProduct(VelocityCmS-Total/BodyKg-P.Vel,Pair.Axis);
        // Share the drag coefficient by mass. Exact exponential relaxation
        // of each pair prevents velocity reversal even for very light cells.
        const double Relax=1.-FMath::Exp(-RateTimesDt*(BodyKg+P.MassKg)/Kg);
        const double J=Relative*Relax/Inv;
        const FVector Impulse=Pair.Axis*J;
        Pair.NewVel+=Impulse/double(P.MassKg);
        Total+=Impulse;
        Loss+=.0001*J*(Relative-.5*J*Inv);
        auto Trial=P;
        Trial.Vel=Pair.NewVel;
        if(Trial.Vel.ContainsNaN() || !(MechanicalJ(Trial)<=MAX_flt)) return false;
    }
    const double Work=.0001*FVector::DotProduct(Total,VelocityCmS-Total*(.5/BodyKg));
    if(!FMath::IsFinite(EntryWork+Work) || !FMath::IsFinite(EntryLoss+Loss) ||
        (EntryImpulse+Total*.01).ContainsNaN()) return false;
    for(const auto& Pair:Pairs)
    {
        auto& P=Particles[Pair.Index];
        if(P.Vel==Pair.NewVel) continue;
        P.Vel=Pair.NewVel;
        P.EnergyJ=static_cast<float>(MechanicalJ(P));
        if(P.Vel.SizeSquared()>FMath::Square(double(Params.MicroSpeedCmS))) P.LowEnergyFrames=0;
    }
    EntryWork+=Work;
    EntryLoss+=Loss;
    EntryImpulse+=Total*.01;
    BodyImpulseKgCmS=-Total;
    return true;
}
