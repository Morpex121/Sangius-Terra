#include "Runes/WaterSphCore.h"

namespace WaterSph
{
void FCore::AuditPhaseCell(const FParticle& Cell,bool Freezing)
{
    FLedgerEntry E;
    // Historical event labels denote the mass crossing the volume boundary.
    E.Event=Freezing ? TEXT("SleepToVolume") : TEXT("WakeFromVolume");
    E.MassKg=Cell.MassKg;
    E.VolumeCm3=E.MassKg*1.e6/Volume.DensityKgM3;
    E.ImpulseKgCmS=E.MassKg*Cell.Vel.Size();
    E.EnergyJ=.00005*E.MassKg*Cell.Vel.SizeSquared();
    E.EnthalpyJ=(Freezing ? 1. : -1.)*E.MassKg*Params.LatentFusionJPerKg;
    E.TemperatureK=Cell.TemperatureK;
    E.Count=1;
    LedgerEntries.Add(E);
}

int32 FCore::FreezeMovingPatch(const FVolume& Ice)
{
    if (!Ice.bFrozen || Volume.bFrozen || !FrozenCells.IsEmpty() || Particles.IsEmpty() ||
        Particles.Num()>HardParticleLimit || Ice.MassKg!=Volume.MassKg || !(Ice.DensityKgM3>0) ||
        !FMath::IsFinite(Ice.TemperatureK) || Ice.TemperatureK<0) return -1;
    double Mass=0;
    for (const auto& G:Particles)
    {
        if (!(G.MassKg>0) || G.Pos.ContainsNaN() || G.Vel.ContainsNaN()) return -1;
        Mass+=G.MassKg;
    }
    if (!FMath::IsFinite(Mass+Ice.MassKg)) return -1;
    // All checks precede publication. No callbacks or second particle allocation.
    LedgerEntries.Reserve(LedgerEntries.Num()+Particles.Num());
    Volume=Ice;
    Volume.MassKg+=Mass;
    Search.Valid=false;
    FrozenCells=MoveTemp(Particles);
    bWakeDirty=true;
    Probe.bReady=false;
    bThawPending=false;
    for (auto& G:FrozenCells)
    {
        G.TemperatureK=Volume.TemperatureK;
        AuditPhaseCell(G,true);
    }
    ++VfxStats.FreezeEvents;
    return FrozenCells.Num();
}

int32 FCore::ThawMovingPatch(double TemperatureK)
{
    if (!Volume.bFrozen || FrozenCells.IsEmpty() || !Particles.IsEmpty() ||
        !FMath::IsFinite(TemperatureK) || TemperatureK<0) return -1;
    double Mass=0;
    for (const auto& G:FrozenCells) Mass+=G.MassKg;
    if (Mass>Volume.MassKg) return -1;
    LedgerEntries.Reserve(LedgerEntries.Num()+FrozenCells.Num());
    Volume.MassKg-=Mass;
    Volume.bFrozen=false;
    Volume.TemperatureK=TemperatureK;
    bThawPending=false;
    Search.Valid=false;
    Particles=MoveTemp(FrozenCells);
    bWakeDirty=true;
    Probe.bReady=false;
    for (auto& G:Particles)
    {
        G.TemperatureK=TemperatureK;
        G.LowEnergyFrames=0;
        G.CooldownFrames=Params.SleepCooldownFrames;
        AuditPhaseCell(G,false);
    }
    ++VfxStats.ThawEvents;
    return Particles.Num();
}

void FCore::StepIce(float DtS)
{
    if (!(DtS>0) || !Volume.bFrozen || FrozenCells.IsEmpty()) return;
    // Independent solid parcels. Only gravity and the existing basin reaction.
    for (auto& G:FrozenCells)
    {
        // Exact constant-acceleration flight before unilateral contact.
        const double DeltaVz=-double(Params.GravityCmS2)*DtS;
        G.Pos+=G.Vel*DtS;
        G.Pos.Z+=.5*DeltaVz*DtS;
        G.Vel.Z+=DeltaVz;
    }
    ResolveCells(FrozenCells,DtS,true);
    for (auto& G:FrozenCells)
        G.EnergyJ=.00005*G.MassKg*G.Vel.SizeSquared()
            +.0001*G.MassKg*Params.GravityCmS2*FMath::Max(0.,G.Pos.Z);
}
}
