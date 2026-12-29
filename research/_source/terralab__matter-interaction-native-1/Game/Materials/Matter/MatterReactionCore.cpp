// MATTER-INTERACTION-NATIVE-1: reaction ledger and abstract fire cascade implementation.
#include "Materials/Matter/MatterReactionCore.h"

namespace MatterNative
{
static double MatterNativeAtomicMassG(FName Element)
{
    static const FName Carbon(TEXT("C"));
    static const FName Hydrogen(TEXT("H"));
    static const FName Oxygen(TEXT("O"));
    static const FName Nitrogen(TEXT("N"));
    if (Element == Carbon) return 12.011;
    if (Element == Hydrogen) return 1.008;
    if (Element == Oxygen) return 15.999;
    if (Element == Nitrogen) return 14.007;
    return 0.0;
}

static FMatterSpeciesDef MatterNativeMakeSpeciesDef(const TCHAR* Name, const TArray<FMatterElementCount>& Atoms, double MolarCp)
{
    FMatterSpeciesDef Def;
    Def.Name = FName(Name);
    Def.Atoms = Atoms;
    Def.MolarCpJPerMolK = MolarCp;
    double Grams = 0.0;
    for (const FMatterElementCount& Atom : Atoms)
    {
        Grams += static_cast<double>(Atom.Count) * MatterNativeAtomicMassG(Atom.Element);
    }
    Def.MolarMassKgPerMol = Grams * 1e-3;
    return Def;
}

static FMatterElementCount MatterNativeElement(FName Element, int32 Count)
{
    FMatterElementCount Out;
    Out.Element = Element;
    Out.Count = Count;
    return Out;
}

static FMatterResult MatterNativeValidateMoles(const FMatterChemistryData& Chemistry, const TArray<FMatterNamedAmount>& Moles)
{
    for (const FMatterNamedAmount& Entry : Moles)
    {
        if (!Chemistry.FindSpecies(Entry.Name))
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("unknown species"));
        }
        if (!MatterNativeFinite(Entry.Amount))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("moles"));
        }
        if (Entry.Amount < 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("moles"));
        }
    }
    return FMatterResult::Ok();
}

const FMatterSpeciesDef* FMatterChemistryData::FindSpecies(FName Name) const
{
    for (const FMatterSpeciesDef& Def : SpeciesDefs)
    {
        if (Def.Name == Name)
        {
            return &Def;
        }
    }
    return nullptr;
}

const FMatterSpeciesDef* FMatterChemistryData::FindSpeciesByIndex(int32 Index) const
{
    return (Index >= 0 && Index < SpeciesDefs.Num()) ? &SpeciesDefs[Index] : nullptr;
}

int32 FMatterChemistryData::SpeciesIndex(FName Name) const
{
    for (int32 i = 0; i < SpeciesOrder.Num(); ++i)
    {
        if (SpeciesOrder[i] == Name)
        {
            return i;
        }
    }
    return INDEX_NONE;
}

TArray<FMatterNamedAmount> FMatterChemistryData::ElementTotals(const TArray<FMatterNamedAmount>& Moles) const
{
    TArray<FMatterNamedAmount> Totals;
    for (const FName& ElementName : Elements)
    {
        Totals.Add(MatterNativeNamedAmount(ElementName, 0.0));
    }
    for (const FMatterNamedAmount& Entry : Moles)
    {
        const FMatterSpeciesDef* Def = FindSpecies(Entry.Name);
        if (!Def)
        {
            continue;
        }
        for (const FMatterElementCount& Atom : Def->Atoms)
        {
            double* Total = MatterNativeFindAmount(Totals, Atom.Element);
            if (Total)
            {
                *Total += Entry.Amount * static_cast<double>(Atom.Count);
            }
        }
    }
    return Totals;
}

double FMatterChemistryData::MassKg(const TArray<FMatterNamedAmount>& Moles) const
{
    double Total = 0.0;
    for (const FMatterNamedAmount& Entry : Moles)
    {
        const FMatterSpeciesDef* Def = FindSpecies(Entry.Name);
        if (Def)
        {
            Total += Entry.Amount * Def->MolarMassKgPerMol;
        }
    }
    return Total;
}

double FMatterChemistryData::HeatCapacityJK(const TArray<FMatterNamedAmount>& Moles) const
{
    double Capacity = 0.0;
    for (const FMatterNamedAmount& Entry : Moles)
    {
        const FMatterSpeciesDef* Def = FindSpecies(Entry.Name);
        if (Def)
        {
            Capacity += Entry.Amount * Def->MolarCpJPerMolK;
        }
    }
    return FMath::Max(Capacity, 1e-12);
}

FMatterChemistryData MatterNativeMakeMethaneChemistryData()
{
    static const FName C(TEXT("C"));
    static const FName H(TEXT("H"));
    static const FName O(TEXT("O"));
    static const FName N(TEXT("N"));
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));
    static const FName N2(TEXT("N2"));

    FMatterChemistryData Data;
    Data.SpeciesOrder.Add(CH4);
    Data.SpeciesOrder.Add(O2);
    Data.SpeciesOrder.Add(CO2);
    Data.SpeciesOrder.Add(H2O);
    Data.SpeciesOrder.Add(N2);
    Data.Elements.Add(C);
    Data.Elements.Add(H);
    Data.Elements.Add(O);
    Data.Elements.Add(N);

    TArray<FMatterElementCount> Ch4Atoms;
    Ch4Atoms.Add(MatterNativeElement(C, 1));
    Ch4Atoms.Add(MatterNativeElement(H, 4));
    TArray<FMatterElementCount> O2Atoms;
    O2Atoms.Add(MatterNativeElement(O, 2));
    TArray<FMatterElementCount> Co2Atoms;
    Co2Atoms.Add(MatterNativeElement(C, 1));
    Co2Atoms.Add(MatterNativeElement(O, 2));
    TArray<FMatterElementCount> H2oAtoms;
    H2oAtoms.Add(MatterNativeElement(H, 2));
    H2oAtoms.Add(MatterNativeElement(O, 1));
    TArray<FMatterElementCount> N2Atoms;
    N2Atoms.Add(MatterNativeElement(N, 2));

    Data.SpeciesDefs.Add(MatterNativeMakeSpeciesDef(TEXT("CH4"), Ch4Atoms, 35.7));
    Data.SpeciesDefs.Add(MatterNativeMakeSpeciesDef(TEXT("O2"), O2Atoms, 29.4));
    Data.SpeciesDefs.Add(MatterNativeMakeSpeciesDef(TEXT("CO2"), Co2Atoms, 37.1));
    Data.SpeciesDefs.Add(MatterNativeMakeSpeciesDef(TEXT("H2O"), H2oAtoms, 33.6));
    Data.SpeciesDefs.Add(MatterNativeMakeSpeciesDef(TEXT("N2"), N2Atoms, 29.1));
    return Data;
}

FMatterResult FMatterReactionReactor::Init(const TArray<FMatterNamedAmount>& InitialMoles)
{
    if (Chemistry.SpeciesOrder.Num() == 0)
    {
        // Local default fixture (CH4/O2/CO2/H2O/N2); callers may pre-set a custom fixture.
        Chemistry = MatterNativeMakeMethaneChemistryData();
    }
    FMatterResult MolesCheck = MatterNativeValidateMoles(Chemistry, InitialMoles);
    if (!MolesCheck.IsOk())
    {
        return MolesCheck;
    }
    TArray<FMatterNamedAmount> NewMoles;
    for (const FName& SpeciesName : Chemistry.SpeciesOrder)
    {
        NewMoles.Add(MatterNativeNamedAmount(SpeciesName, MatterNativeGetAmount(InitialMoles, SpeciesName)));
    }
    Moles = MoveTemp(NewMoles);
    Generation = 1;
    AppliedEvents.Reset();
    HeatTotalJ = 0.0;
    TotalExtentMol = 0.0;
    Mutant = EMatterMutantMode::None;
    return FMatterResult::Ok();
}

FMatterResult FMatterReactionReactor::Validate() const
{
    if (Chemistry.SpeciesOrder.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("reactor not initialized"));
    }
    if (!MatterNativeFinite(HeatTotalJ) || !MatterNativeFinite(TotalExtentMol))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("reactor ledger"));
    }
    for (const FName& SpeciesName : Chemistry.SpeciesOrder)
    {
        const double* Found = MatterNativeFindAmount(Moles, SpeciesName);
        if (!Found || !MatterNativeFinite(*Found))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("reactor moles"));
        }
    }
    return FMatterResult::Ok();
}

uint64 FMatterReactionReactor::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixInt64(static_cast<int64>(Generation));
    for (const FName& SpeciesName : Chemistry.SpeciesOrder)
    {
        Hash.MixDouble(MatterNativeGetAmount(Moles, SpeciesName));
    }
    Hash.MixDouble(HeatTotalJ);
    Hash.MixDouble(TotalExtentMol);
    return Hash.Finish();
}

FMatterResult FMatterReactionReactor::ApplyMethane(double MaxExtent, const FString& EventId, uint32 InGeneration, double& OutExtent)
{
    OutExtent = 0.0;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (InGeneration != Generation && Mutant != EMatterMutantMode::StaleEventApply)
    {
        return FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("reactor event generation"));
    }
    if (AppliedEvents.Contains(EventId))
    {
        return FMatterResult::Refuse(EMatterRefusal::DuplicateEvent, TEXT("reactor event id"));
    }
    if (!MatterNativeFinite(MaxExtent))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("max_extent"));
    }
    if (MaxExtent < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("max_extent"));
    }
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));

    const double NCh4 = MatterNativeGetAmount(Moles, CH4);
    const double NO2 = MatterNativeGetAmount(Moles, O2);
    double Extent = FMath::Min(MaxExtent, NCh4);
    Extent = FMath::Min(Extent, NO2 / 2.0);
    Extent = FMath::Max(0.0, Extent);
    const bool bDoubleHeat = (Mutant == EMatterMutantMode::DoubleHeat || Mutant == EMatterMutantMode::DoubleApplyHeat);
    if (Extent > 0.0)
    {
        const double NewCh4 = NCh4 - Extent;
        const double NewO2 = NO2 - 2.0 * Extent;
        const double NewCo2 = MatterNativeGetAmount(Moles, CO2) + Extent;
        const double NewH2o = (Mutant == EMatterMutantMode::ReactionWithoutElements)
            ? MatterNativeGetAmount(Moles, H2O)
            : MatterNativeGetAmount(Moles, H2O) + 2.0 * Extent;
        const double Q = (bDoubleHeat ? 2.0 : 1.0) * Extent * Chemistry.QMethanePerMolJ;
        // Commit all fields only after every value was computed finite.
        MatterNativeSetAmount(Moles, CH4, NewCh4);
        MatterNativeSetAmount(Moles, O2, NewO2);
        MatterNativeSetAmount(Moles, CO2, NewCo2);
        MatterNativeSetAmount(Moles, H2O, NewH2o);
        HeatTotalJ += Q;
        TotalExtentMol += Extent;
    }
    AppliedEvents.Add(EventId);
    OutExtent = Extent;
    return FMatterResult::Ok();
}

FMatterResult FMatterReactionReactor::AddHeatDirect(double QJ, const FString& EventId, uint32 InGeneration)
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (InGeneration != Generation && Mutant != EMatterMutantMode::StaleEventApply)
    {
        return FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("reactor heat generation"));
    }
    if (AppliedEvents.Contains(EventId))
    {
        return FMatterResult::Refuse(EMatterRefusal::DuplicateEvent, TEXT("reactor heat event"));
    }
    if (!MatterNativeFinite(QJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("heat_j"));
    }
    if (QJ < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("heat_j"));
    }
    HeatTotalJ += QJ;
    AppliedEvents.Add(EventId);
    return FMatterResult::Ok();
}

FMatterResult FMatterFireCascade::Validate() const
{
    if (Chemistry.SpeciesOrder.Num() == 0 || Cells.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("cascade not initialized"));
    }
    if (!MatterNativeFinite(EdgeG_W_K) || !MatterNativeFinite(DtS) || !MatterNativeFinite(TIgnK) || !MatterNativeFinite(RateCapPerS))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("cascade parameters"));
    }
    if (EdgeG_W_K < 0.0 || DtS <= 0.0 || RateCapPerS < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("cascade parameters"));
    }
    for (const FMatterGasCell& Cell : Cells)
    {
        if (!MatterNativeFinite(Cell.VolumeM3) || Cell.VolumeM3 <= 0.0 || !MatterNativeFinite(Cell.U_J) || !MatterNativeFinite(Cell.TemperatureK))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("gas cell"));
        }
        FMatterResult MolesCheck = MatterNativeValidateMoles(Chemistry, Cell.Moles);
        if (!MolesCheck.IsOk())
        {
            return MolesCheck;
        }
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterFireCascade::Init(const FMatterChemistryData& InChemistry, const TArray<FMatterGasCell>& InCells,
    double InEdgeG_W_K, double InDtS, double InTIgnK, double InRateCapPerS)
{
    FMatterChemistryData LocalChem = InChemistry;
    TArray<FMatterGasCell> NormalizedCells = InCells;
    for (FMatterGasCell& Cell : NormalizedCells)
    {
        for (const FMatterNamedAmount& Entry : Cell.Moles)
        {
            if (!LocalChem.FindSpecies(Entry.Name))
            {
                return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("unknown species"));
            }
        }
        TArray<FMatterNamedAmount> NewMoles;
        for (const FName& SpeciesName : LocalChem.SpeciesOrder)
        {
            NewMoles.Add(MatterNativeNamedAmount(SpeciesName, MatterNativeGetAmount(Cell.Moles, SpeciesName)));
        }
        Cell.Moles = MoveTemp(NewMoles);
    }
    Chemistry = LocalChem;
    Cells = MoveTemp(NormalizedCells);
    EdgeG_W_K = InEdgeG_W_K;
    DtS = InDtS;
    TIgnK = InTIgnK;
    RateCapPerS = InRateCapPerS;
    Mutant = EMatterMutantMode::None;
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    TArray<FMatterNamedAmount> AllMoles;
    for (const FName& SpeciesName : Chemistry.SpeciesOrder)
    {
        AllMoles.Add(MatterNativeNamedAmount(SpeciesName, 0.0));
    }
    double TotalMass = 0.0;
    double TotalEnergy = 0.0;
    for (const FMatterGasCell& Cell : Cells)
    {
        for (const FName& SpeciesName : Chemistry.SpeciesOrder)
        {
            double* Slot = MatterNativeFindAmount(AllMoles, SpeciesName);
            if (Slot)
            {
                *Slot += MatterNativeGetAmount(Cell.Moles, SpeciesName);
            }
        }
        TotalMass += Chemistry.MassKg(Cell.Moles);
        TotalEnergy += CellTotalEnergyJ(Cell);
    }
    InitialElements = Chemistry.ElementTotals(AllMoles);
    InitialMassKg = TotalMass;
    InitialTotalEnergyJ = TotalEnergy;
    return FMatterResult::Ok();
}

double FMatterFireCascade::CellHeatCapacityJK(const FMatterGasCell& Cell) const
{
    return Chemistry.HeatCapacityJK(Cell.Moles);
}

double FMatterFireCascade::CellChemicalEnergyJ(const FMatterGasCell& Cell) const
{
    static const FName CH4(TEXT("CH4"));
    return MatterNativeGetAmount(Cell.Moles, CH4) * Chemistry.QMethanePerMolJ;
}

double FMatterFireCascade::CellTotalEnergyJ(const FMatterGasCell& Cell) const
{
    return Cell.U_J + CellChemicalEnergyJ(Cell);
}

void FMatterFireCascade::RecomputeCellTemperature(FMatterGasCell& Cell) const
{
    Cell.TemperatureK = Cell.U_J / CellHeatCapacityJK(Cell);
}

FMatterResult FMatterFireCascade::Step()
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));
    const int32 N = Cells.Num();
    TArray<double> Extents;
    Extents.Init(0.0, N);
    for (int32 i = 0; i < N; ++i)
    {
        const FMatterGasCell& Cell = Cells[i];
        if (Cell.TemperatureK >= TIgnK)
        {
            const double NCh4 = MatterNativeGetAmount(Cell.Moles, CH4);
            const double NO2 = MatterNativeGetAmount(Cell.Moles, O2);
            double Cap = FMath::Min(NCh4, NO2 / 2.0);
            Cap = FMath::Min(Cap, RateCapPerS * NCh4 * DtS);
            Extents[i] = FMath::Max(0.0, Cap);
        }
    }
    const bool bDoubleHeat = (Mutant == EMatterMutantMode::DoubleHeat || Mutant == EMatterMutantMode::DoubleApplyHeat);
    for (int32 i = 0; i < N; ++i)
    {
        const double Extent = Extents[i];
        if (Extent <= 0.0)
        {
            continue;
        }
        FMatterGasCell& Cell = Cells[i];
        const double NewCh4 = MatterNativeGetAmount(Cell.Moles, CH4) - Extent;
        const double NewO2 = MatterNativeGetAmount(Cell.Moles, O2) - 2.0 * Extent;
        const double NewCo2 = MatterNativeGetAmount(Cell.Moles, CO2) + Extent;
        const double NewH2o = (Mutant == EMatterMutantMode::ReactionWithoutElements)
            ? MatterNativeGetAmount(Cell.Moles, H2O)
            : MatterNativeGetAmount(Cell.Moles, H2O) + 2.0 * Extent;
        MatterNativeSetAmount(Cell.Moles, CH4, NewCh4);
        MatterNativeSetAmount(Cell.Moles, O2, NewO2);
        MatterNativeSetAmount(Cell.Moles, CO2, NewCo2);
        MatterNativeSetAmount(Cell.Moles, H2O, NewH2o);
        double Q = Chemistry.QMethanePerMolJ * Extent;
        if (bDoubleHeat)
        {
            Q *= 2.0;
        }
        Cell.U_J += Q;
        RecomputeCellTemperature(Cell);
    }
    // Archived conduction fluxes from post-reaction temperatures.
    TArray<double> DeltaU;
    DeltaU.Init(0.0, N);
    for (int32 i = 0; i + 1 < N; ++i)
    {
        const double Qi = EdgeG_W_K * (Cells[i].TemperatureK - Cells[i + 1].TemperatureK) * DtS;
        DeltaU[i] -= Qi;
        DeltaU[i + 1] += Qi;
    }
    for (int32 i = 0; i < N; ++i)
    {
        if (!MatterNativeFinite(DeltaU[i]) || !MatterNativeFinite(Cells[i].U_J + DeltaU[i]))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("cascade step"));
        }
        Cells[i].U_J += DeltaU[i];
        RecomputeCellTemperature(Cells[i]);
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterFireCascade::Run(int32 Steps, FMatterFireCascadeResult& OutResult)
{
    FMatterResult Check = Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        FMatterResult StepResult = Step();
        if (!StepResult.IsOk())
        {
            return StepResult;
        }
    }
    static const FName CH4(TEXT("CH4"));
    static const FName C(TEXT("C"));
    static const FName H(TEXT("H"));
    static const FName O(TEXT("O"));
    TArray<FMatterNamedAmount> Aggregated;
    for (const FName& SpeciesName : Chemistry.SpeciesOrder)
    {
        Aggregated.Add(MatterNativeNamedAmount(SpeciesName, 0.0));
    }
    for (const FMatterGasCell& Cell : Cells)
    {
        for (const FName& SpeciesName : Chemistry.SpeciesOrder)
        {
            double* Slot = MatterNativeFindAmount(Aggregated, SpeciesName);
            if (Slot)
            {
                *Slot += MatterNativeGetAmount(Cell.Moles, SpeciesName);
            }
        }
    }
    const TArray<FMatterNamedAmount> ElementsNow = Chemistry.ElementTotals(Aggregated);
    OutResult = FMatterFireCascadeResult();
    const FName ResidualElements[3] = { C, H, O };
    for (int32 ElementIndex = 0; ElementIndex < 3; ++ElementIndex)
    {
        const FName& ElementName = ResidualElements[ElementIndex];
        const double Now = MatterNativeGetAmount(ElementsNow, ElementName);
        const double Initial = MatterNativeGetAmount(InitialElements, ElementName);
        OutResult.ElementsRel.Add(MatterNativeNamedAmount(ElementName,
            FMath::Abs(Now - Initial) / FMath::Max(FMath::Abs(Initial), 1e-30)));
    }
    double MassNow = 0.0;
    double EnergyNow = 0.0;
    OutResult.FinalFuelConsumed.SetNum(Cells.Num());
    OutResult.FinalTemperatureK.SetNum(Cells.Num());
    for (int32 i = 0; i < Cells.Num(); ++i)
    {
        const FMatterGasCell& Cell = Cells[i];
        MassNow += Chemistry.MassKg(Cell.Moles);
        EnergyNow += CellTotalEnergyJ(Cell);
        const double FuelRatio = MatterNativeGetAmount(Cell.Moles, CH4) / FMath::Max(FuelReferenceMol, 1e-30);
        OutResult.FinalFuelConsumed[i] = FMath::Clamp(1.0 - FuelRatio, 0.0, 1.0);
        OutResult.FinalTemperatureK[i] = Cell.TemperatureK;
    }
    OutResult.MassRel = FMath::Abs(MassNow - InitialMassKg) / FMath::Max(FMath::Abs(InitialMassKg), 1e-30);
    OutResult.EnergyRel = FMath::Abs(EnergyNow - InitialTotalEnergyJ) / FMath::Max(FMath::Abs(InitialTotalEnergyJ), 1e-30);
    OutResult.TotalEnergyJ = EnergyNow;
    return FMatterResult::Ok();
}

void MatterNativeMakeMethaneCascade(double O2Mol, bool bHot, FMatterFireCascade& OutCascade)
{
    static const FName CH4(TEXT("CH4"));
    static const FName O2(TEXT("O2"));
    static const FName N2(TEXT("N2"));
    static const FName CO2(TEXT("CO2"));
    static const FName H2O(TEXT("H2O"));
    const FMatterChemistryData Chemistry = MatterNativeMakeMethaneChemistryData();
    TArray<FMatterGasCell> Cells;
    for (int32 i = 0; i < 12; ++i)
    {
        FMatterGasCell Cell;
        Cell.VolumeM3 = 0.001;
        Cell.Moles.Add(MatterNativeNamedAmount(CH4, 0.15));
        Cell.Moles.Add(MatterNativeNamedAmount(O2, O2Mol));
        Cell.Moles.Add(MatterNativeNamedAmount(N2, 5.0));
        Cell.Moles.Add(MatterNativeNamedAmount(CO2, 0.0));
        Cell.Moles.Add(MatterNativeNamedAmount(H2O, 0.0));
        const double Capacity = Chemistry.HeatCapacityJK(Cell.Moles);
        const double Temperature = (bHot && i == 0) ? 900.0 : 300.0;
        Cell.U_J = Capacity * Temperature;
        Cell.TemperatureK = Temperature;
        Cells.Add(Cell);
    }
    OutCascade = FMatterFireCascade();
    OutCascade.Init(Chemistry, Cells, 10.0, 0.02, 600.0, 5.0);
    OutCascade.FuelReferenceMol = 0.15;
}
} // namespace MatterNative
