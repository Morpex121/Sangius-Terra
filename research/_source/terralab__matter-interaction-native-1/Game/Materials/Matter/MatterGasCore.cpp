// MATTER-INTERACTION-NATIVE-1: isothermal multi-species gas control-volume chain.
#include "Materials/Matter/MatterGasCore.h"

namespace MatterNative
{
static int32 MatterNativeGasSpeciesIndex(const TArray<FName>& Species, FName Name)
{
    for (int32 i = 0; i < Species.Num(); ++i)
    {
        if (Species[i] == Name)
        {
            return i;
        }
    }
    return INDEX_NONE;
}

static double MatterNativeGasPartialPressure(const FMatterGasVolume& Volume, double Moles, double TemperatureK)
{
    return Moles * MatterNativeGasConstant * TemperatureK / Volume.VolumeM3;
}

FMatterResult FMatterGasChain::Configure(const TArray<FName>& InSpecies, const TArray<FMatterGasVolume>& InVolumes, double InConductanceMolPerPaS)
{
    if (InSpecies.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("species list empty"));
    }
    for (int32 i = 0; i < InSpecies.Num(); ++i)
    {
        if (InSpecies[i].IsNone())
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("empty species name"));
        }
        for (int32 j = i + 1; j < InSpecies.Num(); ++j)
        {
            if (InSpecies[i] == InSpecies[j])
            {
                return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("duplicate species"));
            }
        }
    }
    if (!MatterNativeFinite(InConductanceMolPerPaS))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("conductance"));
    }
    if (InConductanceMolPerPaS < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("negative conductance"));
    }
    if (InVolumes.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidVolume, TEXT("no volumes"));
    }

    TArray<FMatterGasVolume> NewVolumes;
    NewVolumes.SetNum(InVolumes.Num());
    for (int32 v = 0; v < InVolumes.Num(); ++v)
    {
        const FMatterGasVolume& Source = InVolumes[v];
        if (!MatterNativeFinite(Source.VolumeM3) || !MatterNativeFinite(Source.TemperatureK))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("gas volume"));
        }
        if (Source.VolumeM3 <= 0.0 || Source.TemperatureK <= 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidVolume, TEXT("volume/T must be positive"));
        }
        for (const FMatterNamedAmount& Entry : Source.Moles)
        {
            if (MatterNativeGasSpeciesIndex(InSpecies, Entry.Name) == INDEX_NONE)
            {
                return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("unknown species in volume"));
            }
            if (!MatterNativeFinite(Entry.Amount))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("moles"));
            }
            if (Entry.Amount < 0.0)
            {
                return FMatterResult::Refuse(EMatterRefusal::NegativeMass, TEXT("initial moles"));
            }
        }
        FMatterGasVolume& Target = NewVolumes[v];
        Target.VolumeM3 = Source.VolumeM3;
        Target.TemperatureK = Source.TemperatureK;
        Target.bFixed = Source.bFixed;
        Target.Moles.Reset();
        for (const FName& SpeciesName : InSpecies)
        {
            const double Amount = MatterNativeGetAmount(Source.Moles, SpeciesName);
            if (Amount < 0.0)
            {
                return FMatterResult::Refuse(EMatterRefusal::NegativeMass, TEXT("initial moles"));
            }
            Target.Moles.Add(MatterNativeNamedAmount(SpeciesName, Amount));
        }
    }

    Species = InSpecies;
    Volumes = MoveTemp(NewVolumes);
    ConductanceMolPerPaS = InConductanceMolPerPaS;
    Generation = 1;
    AppliedEvents.Reset();
    Ledger.Reset();
    BoundaryNetMol.Reset();
    for (const FName& SpeciesName : Species)
    {
        BoundaryNetMol.Add(MatterNativeNamedAmount(SpeciesName, 0.0));
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterGasChain::Validate() const
{
    if (Species.Num() == 0 || Volumes.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidVolume, TEXT("gas chain not configured"));
    }
    if (!MatterNativeFinite(ConductanceMolPerPaS) || ConductanceMolPerPaS < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("conductance"));
    }
    for (const FMatterGasVolume& Volume : Volumes)
    {
        if (!MatterNativeFinite(Volume.VolumeM3) || !MatterNativeFinite(Volume.TemperatureK) || Volume.VolumeM3 <= 0.0 || Volume.TemperatureK <= 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidVolume, TEXT("gas volume"));
        }
        for (const FName& SpeciesName : Species)
        {
            const double* Found = MatterNativeFindAmount(Volume.Moles, SpeciesName);
            if (!Found || !MatterNativeFinite(*Found))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("gas moles"));
            }
            // Negative moles are allowed only inside the explicit negative_mass_accept
            // mutant path; normal production state must remain non-negative.
            if (*Found < 0.0 && Mutant != EMatterMutantMode::NegativeMassAccept)
            {
                return FMatterResult::Refuse(EMatterRefusal::NegativeMass, TEXT("gas moles"));
            }
        }
    }
    return FMatterResult::Ok();
}

double FMatterGasChain::PartialPressure(int32 Index, FName SpeciesName) const
{
    if (Index < 0 || Index >= Volumes.Num())
    {
        return 0.0;
    }
    const FMatterGasVolume& Volume = Volumes[Index];
    return MatterNativeGasPartialPressure(Volume, MatterNativeGetAmount(Volume.Moles, SpeciesName), Volume.TemperatureK);
}

double FMatterGasChain::Pressure(int32 Index) const
{
    if (Index < 0 || Index >= Volumes.Num())
    {
        return 0.0;
    }
    const FMatterGasVolume& Volume = Volumes[Index];
    double Total = 0.0;
    for (const FName& SpeciesName : Species)
    {
        Total += MatterNativeGasPartialPressure(Volume, MatterNativeGetAmount(Volume.Moles, SpeciesName), Volume.TemperatureK);
    }
    return Total;
}

double FMatterGasChain::TotalMoles(FName SpeciesName, bool bIncludeFixed) const
{
    double Total = 0.0;
    for (const FMatterGasVolume& Volume : Volumes)
    {
        if (bIncludeFixed || !Volume.bFixed)
        {
            Total += MatterNativeGetAmount(Volume.Moles, SpeciesName);
        }
    }
    return Total;
}

double FMatterGasChain::BoundaryNet(FName SpeciesName) const
{
    return MatterNativeGetAmount(BoundaryNetMol, SpeciesName);
}

uint64 FMatterGasChain::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixInt64(static_cast<int64>(Generation));
    Hash.MixInt64(static_cast<int64>(Volumes.Num()));
    for (const FMatterGasVolume& Volume : Volumes)
    {
        Hash.MixDouble(Volume.VolumeM3);
        Hash.MixDouble(Volume.TemperatureK);
        Hash.MixBool(Volume.bFixed);
        for (const FName& SpeciesName : Species)
        {
            Hash.MixDouble(MatterNativeGetAmount(Volume.Moles, SpeciesName));
        }
    }
    return Hash.Finish();
}

FMatterResult FMatterGasChain::Inject(int32 Index, FName SpeciesName, double DeltaMol, const FString& EventId, uint32 InGeneration)
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (InGeneration != Generation)
    {
        return FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("event generation"));
    }
    if (AppliedEvents.Contains(EventId))
    {
        return FMatterResult::Refuse(EMatterRefusal::DuplicateEvent, TEXT("event id"));
    }
    if (!MatterNativeFinite(DeltaMol))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("delta_mol"));
    }
    if (DeltaMol < 0.0 && Mutant != EMatterMutantMode::NegativeMassAccept)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeMass, TEXT("negative injection amount"));
    }
    if (MatterNativeGasSpeciesIndex(Species, SpeciesName) == INDEX_NONE || Index < 0 || Index >= Volumes.Num() || Volumes[Index].bFixed)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("gas target"));
    }

    double* Moles = MatterNativeFindAmount(Volumes[Index].Moles, SpeciesName);
    if (!Moles)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("species slot missing"));
    }
    const double NewMoles = *Moles + DeltaMol;
    if (!MatterNativeFinite(NewMoles))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("moles overflow"));
    }
    // Commit point (single mutation).
    *Moles = NewMoles;
    AppliedEvents.Add(EventId);
    FMatterGasLedgerEntry Entry;
    Entry.EventId = EventId;
    Entry.Node = Index;
    Entry.Species = SpeciesName;
    Entry.DeltaMol = DeltaMol;
    Ledger.Add(Entry);
    return FMatterResult::Ok();
}

bool FMatterGasChain::StableSubstepLimit(const TArray<FIntPoint>& Edges, double StabilityBound, double& OutLimit) const
{
    bool bAny = false;
    double Limit = 0.0;
    for (const FIntPoint& Edge : Edges)
    {
        const FMatterGasVolume& Vi = Volumes[Edge.X];
        const FMatterGasVolume& Vj = Volumes[Edge.Y];
        if (Vi.bFixed && Vj.bFixed)
        {
            continue;
        }
        const double K = ConductanceMolPerPaS * MatterNativeGasConstant * (
            (Vi.bFixed ? 0.0 : Vi.TemperatureK / Vi.VolumeM3)
            + (Vj.bFixed ? 0.0 : Vj.TemperatureK / Vj.VolumeM3));
        if (K > 0.0)
        {
            const double Candidate = StabilityBound / K;
            Limit = bAny ? FMath::Min(Limit, Candidate) : Candidate;
            bAny = true;
        }
    }
    OutLimit = Limit;
    return bAny && Limit > 0.0;
}

FMatterResult FMatterGasChain::StepInternal(const TArray<FIntPoint>& Edges, double DtS, double StabilityBound, int32& OutSubsteps)
{
    OutSubsteps = 0;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (!MatterNativeFinite(DtS))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("dt"));
    }
    if (DtS < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("dt"));
    }
    if (!MatterNativeFinite(StabilityBound) || StabilityBound <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("stability bound"));
    }
    for (const FIntPoint& Edge : Edges)
    {
        if (Edge.X < 0 || Edge.X >= Volumes.Num() || Edge.Y < 0 || Edge.Y >= Volumes.Num() || Edge.X == Edge.Y)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("gas edge index"));
        }
    }
    if (Edges.Num() == 0 || DtS == 0.0)
    {
        return FMatterResult::Ok();
    }
    double Limit = 0.0;
    if (!StableSubstepLimit(Edges, StabilityBound, Limit))
    {
        return FMatterResult::Ok();
    }
    const double Ratio = DtS / Limit;
    if (!MatterNativeFinite(Ratio) || Ratio > 1000000.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("substep limit"));
    }
    const int32 SubstepCount = FMath::Max(1, MatterNativeCeilToInt(Ratio - 1e-12));
    const double H = DtS / static_cast<double>(SubstepCount);

    // Transactional substep loop on local copies; commit only after all substeps pass.
    TArray<FMatterGasVolume> WorkVolumes = Volumes;
    TArray<FMatterNamedAmount> WorkBoundary = BoundaryNetMol;
    const int32 SpeciesCount = Species.Num();
    TArray<double> Delta;
    Delta.SetNum(Volumes.Num() * SpeciesCount);

    for (int32 Substep = 0; Substep < SubstepCount; ++Substep)
    {
        for (int32 i = 0; i < Delta.Num(); ++i)
        {
            Delta[i] = 0.0;
        }
        for (const FIntPoint& Edge : Edges)
        {
            const FMatterGasVolume& Vi = WorkVolumes[Edge.X];
            const FMatterGasVolume& Vj = WorkVolumes[Edge.Y];
            for (int32 s = 0; s < SpeciesCount; ++s)
            {
                const double Ni = MatterNativeGetAmount(Vi.Moles, Species[s]);
                const double Nj = MatterNativeGetAmount(Vj.Moles, Species[s]);
                double Dn = ConductanceMolPerPaS * (
                    MatterNativeGasPartialPressure(Vi, Ni, Vi.TemperatureK)
                    - MatterNativeGasPartialPressure(Vj, Nj, Vj.TemperatureK)) * H;
                if (Dn > 0.0)
                {
                    Dn = FMath::Min(Dn, Ni);
                }
                else if (Dn < 0.0)
                {
                    Dn = FMath::Max(Dn, -Nj);
                }
                Delta[Edge.X * SpeciesCount + s] -= Dn;
                Delta[Edge.Y * SpeciesCount + s] += Dn;
                if (Vi.bFixed && !Vj.bFixed)
                {
                    double* Bound = MatterNativeFindAmount(WorkBoundary, Species[s]);
                    if (Bound)
                    {
                        *Bound += Dn;
                    }
                }
                else if (Vj.bFixed && !Vi.bFixed)
                {
                    double* Bound = MatterNativeFindAmount(WorkBoundary, Species[s]);
                    if (Bound)
                    {
                        *Bound -= Dn;
                    }
                }
            }
        }
        for (int32 v = 0; v < WorkVolumes.Num(); ++v)
        {
            if (WorkVolumes[v].bFixed)
            {
                continue;
            }
            for (int32 s = 0; s < SpeciesCount; ++s)
            {
                const double Before = MatterNativeGetAmount(WorkVolumes[v].Moles, Species[s]);
                const double After = Before + Delta[v * SpeciesCount + s];
                if (!MatterNativeFinite(After))
                {
                    return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("gas step"));
                }
                if (After < -1e-15)
                {
                    return FMatterResult::Refuse(EMatterRefusal::NegativeMass, TEXT("negative moles after conservative update"));
                }
                double Clamped = After;
                if (Clamped < 0.0)
                {
                    Clamped = 0.0;
                }
                double* Slot = MatterNativeFindAmount(WorkVolumes[v].Moles, Species[s]);
                if (!Slot)
                {
                    return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("species slot missing"));
                }
                *Slot = Clamped;
            }
        }
    }

    Volumes = MoveTemp(WorkVolumes);
    BoundaryNetMol = MoveTemp(WorkBoundary);
    OutSubsteps = SubstepCount;
    return FMatterResult::Ok();
}

FMatterResult FMatterGasChain::StepChain(double DtS, double StabilityBound, int32& OutSubsteps)
{
    TArray<FIntPoint> Edges;
    for (int32 i = 0; i + 1 < Volumes.Num(); ++i)
    {
        Edges.Add(FIntPoint(i, i + 1));
    }
    return StepInternal(Edges, DtS, StabilityBound, OutSubsteps);
}

FMatterResult FMatterGasChain::StepEdges(const TArray<FIntPoint>& Edges, double DtS, double StabilityBound, int32& OutSubsteps)
{
    return StepInternal(Edges, DtS, StabilityBound, OutSubsteps);
}

FMatterResult FMatterGasChain::ZoneAverageEqualize()
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    for (const FMatterGasVolume& Volume : Volumes)
    {
        if (Volume.bFixed)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("FIXED_NODE_IN_ZONE"));
        }
    }
    double TotalVolume = 0.0;
    for (const FMatterGasVolume& Volume : Volumes)
    {
        TotalVolume += Volume.VolumeM3;
    }
    if (TotalVolume <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidVolume, TEXT("total volume"));
    }
    TArray<double> TotalMolesPerSpecies;
    TotalMolesPerSpecies.SetNum(Species.Num());
    for (int32 s = 0; s < Species.Num(); ++s)
    {
        TotalMolesPerSpecies[s] = TotalMoles(Species[s], true);
    }
    for (FMatterGasVolume& Volume : Volumes)
    {
        for (int32 s = 0; s < Species.Num(); ++s)
        {
            const double Concentration = TotalMolesPerSpecies[s] / TotalVolume;
            MatterNativeSetAmount(Volume.Moles, Species[s], Concentration * Volume.VolumeM3);
        }
    }
    return FMatterResult::Ok();
}
} // namespace MatterNative
