// MATTER-INTERACTION-NATIVE-1: adapters implementation (dormant proposals).
#include "Materials/Matter/MatterAdapters.h"

#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/TerraWaterCatalog.h"
#include "Runes/FieldState.h"

namespace MatterNative
{
static double MatterNativeEnthalpyAtTemperature(const FMatterEnthalpyMaterial& Material, double TemperatureK)
{
    if (TemperatureK <= Material.Tm)
    {
        return Material.CpSolid * TemperatureK;
    }
    if (TemperatureK <= Material.Tb)
    {
        return Material.HMeltEnd() + Material.CpLiquid * (TemperatureK - Material.Tm);
    }
    return Material.HBoilEnd() + Material.CpGas * (TemperatureK - Material.Tb);
}

static bool MatterNativeCouplingRequestLess(const FMatterCouplingRequest& A, const FMatterCouplingRequest& B)
{
    if (A.TickId != B.TickId)
    {
        return A.TickId < B.TickId;
    }
    if (A.StableNodeId != B.StableNodeId)
    {
        return A.StableNodeId < B.StableNodeId;
    }
    return A.RequestId < B.RequestId;
}

FMatterResult MatterNativeBuildEnthalpyMaterial(const FMaterialProfile& Profile, bool bAllowUnratifiedWater, FMatterEnthalpyMaterial& OutMaterial)
{
    if (Profile.bDecomposesInsteadOfMelting)
    {
        return FMatterResult::Refuse(EMatterRefusal::Unsupported, TEXT("decomposes instead of melting: liquid interval not representable"));
    }
    static const FName WaterName(TEXT("Water"));
    if (Profile.MaterialName == WaterName && !bAllowUnratifiedWater)
    {
        return FMatterResult::Refuse(EMatterRefusal::Unsupported, TEXT("WATER_PROFILE_UNRATIFIED"));
    }
    FMatterEnthalpyMaterial Out;
    Out.CpSolid = static_cast<double>(Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid));
    Out.CpLiquid = static_cast<double>(Profile.GetSpecificHeatForPhase(EMaterialPhase::Liquid));
    Out.CpGas = static_cast<double>(Profile.GetSpecificHeatForPhase(EMaterialPhase::Gas));
    Out.Tm = static_cast<double>(Profile.MeltingPoint_K);
    Out.Tb = static_cast<double>(Profile.BoilingPoint_K);
    Out.Lf = static_cast<double>(Profile.LatentHeatFusion_JPerKg);
    Out.Lv = static_cast<double>(Profile.LatentHeatVaporization_JPerKg);
    FMatterResult Check = Out.Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    OutMaterial = Out;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeResolveWaterEnthalpyMaterial(const FMatterWaterProfileDecision& Decision, const FMaterialProfile* LegacyProfile, FMatterEnthalpyMaterial& OutMaterial)
{
    if (!Decision.bRatified || Decision.Authority == EMatterWaterPropertyAuthority::UnresolvedBlocked)
    {
        return FMatterResult::Refuse(EMatterRefusal::Unsupported, TEXT("WATER_PROFILE_OPEN: not ratified, activation refused"));
    }
    if (Decision.Authority == EMatterWaterPropertyAuthority::FixtureTextbook)
    {
        FMatterEnthalpyMaterial Fixture;
        Fixture.CpSolid = 2217.0;
        Fixture.CpLiquid = 4217.0;
        Fixture.CpGas = 2067.0;
        Fixture.Tm = 273.15;
        Fixture.Tb = 373.15;
        Fixture.Lf = 350016.0;
        Fixture.Lv = 2350080.0;
        FMatterResult Check = Fixture.Validate();
        if (!Check.IsOk())
        {
            return Check;
        }
        OutMaterial = Fixture;
        return FMatterResult::Ok();
    }
    if (Decision.Authority == EMatterWaterPropertyAuthority::CsvCatalog)
    {
        FMatterEnthalpyMaterial Catalog;
        Catalog.CpSolid = static_cast<double>(TerraWaterCatalog::specific_heat_solid);
        Catalog.CpLiquid = static_cast<double>(TerraWaterCatalog::specific_heat_liquid);
        Catalog.CpGas = static_cast<double>(TerraWaterCatalog::specific_heat_gas);
        Catalog.Tm = static_cast<double>(TerraWaterCatalog::t_melt);
        Catalog.Tb = static_cast<double>(TerraWaterCatalog::t_boil);
        Catalog.Lf = static_cast<double>(TerraWaterCatalog::latent_fusion);
        Catalog.Lv = static_cast<double>(TerraWaterCatalog::latent_vaporization);
        FMatterResult Check = Catalog.Validate();
        if (!Check.IsOk())
        {
            return Check;
        }
        OutMaterial = Catalog;
        return FMatterResult::Ok();
    }
    if (Decision.Authority == EMatterWaterPropertyAuthority::LegacyProfile)
    {
        if (!LegacyProfile)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("legacy water profile missing"));
        }
        return MatterNativeBuildEnthalpyMaterial(*LegacyProfile, true, OutMaterial);
    }
    return FMatterResult::Refuse(EMatterRefusal::Unsupported, TEXT("unknown water authority"));
}

FMatterResult MatterNativeSeriesConductanceSI(const FMatterContactThermalInput& In, double& OutConductanceWK)
{
    OutConductanceWK = 0.0;
    if (!MatterNativeFinite(In.AreaM2) || !MatterNativeFinite(In.ConductivityA_WmK) || !MatterNativeFinite(In.ConductivityB_WmK)
        || !MatterNativeFinite(In.LengthA_M) || !MatterNativeFinite(In.LengthB_M))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("contact input"));
    }
    if (In.AreaM2 <= 0.0 || In.ConductivityA_WmK < 0.0 || In.ConductivityB_WmK < 0.0 || In.LengthA_M < 0.0 || In.LengthB_M < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("contact geometry"));
    }
    if (In.ConductivityA_WmK == 0.0 || In.ConductivityB_WmK == 0.0)
    {
        OutConductanceWK = 0.0;
        return FMatterResult::Ok();
    }
    const double Resistance = In.LengthA_M / (In.ConductivityA_WmK * In.AreaM2)
        + In.LengthB_M / (In.ConductivityB_WmK * In.AreaM2);
    if (Resistance <= 0.0)
    {
        // Zero thickness: not a physical series resistance; refuse rather than invent infinity.
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("zero series length"));
    }
    OutConductanceWK = 1.0 / Resistance;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeContactConductance(const FMatterContactThermalInput& In, const FMatterThermalCalibration& Calibration, double& OutConductanceWK)
{
    if (!Calibration.bUseCalibratedGameScale)
    {
        return MatterNativeSeriesConductanceSI(In, OutConductanceWK);
    }
    OutConductanceWK = 0.0;
    if (!MatterNativeFinite(In.AreaM2) || !MatterNativeFinite(In.ConductivityA_WmK) || !MatterNativeFinite(In.ConductivityB_WmK)
        || !MatterNativeFinite(Calibration.ThermalConductionScale))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("calibrated contact input"));
    }
    if (In.AreaM2 < 0.0 || In.ConductivityA_WmK < 0.0 || In.ConductivityB_WmK < 0.0 || Calibration.ThermalConductionScale < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("calibrated contact bounds"));
    }
    // Mirrors UThermalPropagationSubsystem::ApplyPair conductance term:
    // G_cal = ThermalConductionScale * min(kA, kB) * AreaM2 (W/K).
    OutConductanceWK = Calibration.ThermalConductionScale * FMath::Min(In.ConductivityA_WmK, In.ConductivityB_WmK) * In.AreaM2;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeCaptureFieldSource(const FFieldState& Field, const FEnvironmentState& Env, FMatterFieldSourceSpec& OutSpec)
{
    FMatterFieldSourceSpec Spec;
    Spec.FieldTemperatureK = static_cast<double>(Field.Temperature);
    Spec.ThermalShockK = static_cast<double>(Field.ThermalShock);
    Spec.bThermalShockRequested = Field.bThermalShockRequested;
    Spec.ThermalShockMultiplier = static_cast<double>(Field.ThermalShockMultiplier);
    Spec.LightFlux = static_cast<double>(Field.LightFlux);
    Spec.Entropy = static_cast<double>(Field.Entropy);
    Spec.MediumMaterialRaw = static_cast<int32>(Env.Material);
    Spec.Humidity = static_cast<double>(Env.Humidity);
    Spec.GameplayHeatCapacity = static_cast<double>(Env.GetHeatCapacity());
    Spec.GameplayConductivity = static_cast<double>(Env.GetConductivity());
    Spec.DensityKgPerM3 = static_cast<double>(Env.DensityKgPerM3);
    Spec.SpecificHeatJPerKgK = static_cast<double>(Env.SpecificHeatJPerKgK);
    Spec.ConductivityWPerMK = static_cast<double>(Env.ConductivityWPerMK);
    Spec.MaterialBrittleness = static_cast<double>(Env.MaterialBrittleness);
    Spec.FractureThreshold = static_cast<double>(Env.FractureThreshold);
    if (!MatterNativeFinite(Spec.FieldTemperatureK) || !MatterNativeFinite(Spec.ThermalShockK)
        || !MatterNativeFinite(Spec.ThermalShockMultiplier) || !MatterNativeFinite(Spec.LightFlux)
        || !MatterNativeFinite(Spec.Entropy) || !MatterNativeFinite(Spec.Humidity)
        || !MatterNativeFinite(Spec.GameplayHeatCapacity) || !MatterNativeFinite(Spec.GameplayConductivity)
        || !MatterNativeFinite(Spec.DensityKgPerM3) || !MatterNativeFinite(Spec.SpecificHeatJPerKgK)
        || !MatterNativeFinite(Spec.ConductivityWPerMK) || !MatterNativeFinite(Spec.MaterialBrittleness)
        || !MatterNativeFinite(Spec.FractureThreshold))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("field/environment snapshot"));
    }
    OutSpec = Spec;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeResolveFieldDeposit(const FMatterFieldSourceSpec& Spec, EMatterFieldCoverage Coverage,
    double QFieldJ, double MassKg, const FMatterEnthalpyMaterial* MaterialForPhase, FMatterFieldDeposit& OutDeposit)
{
    OutDeposit = FMatterFieldDeposit();
    if (!MatterNativeFinite(QFieldJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("QFieldJ"));
    }
    if (!MatterNativeFinite(MassKg))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("mass_kg"));
    }
    if (MassKg <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("mass_kg must be positive"));
    }
    if (!MatterNativeFinite(Spec.SpecificHeatJPerKgK) || !MatterNativeFinite(Spec.DensityKgPerM3)
        || !MatterNativeFinite(Spec.ThermalShockK) || !MatterNativeFinite(Spec.ThermalShockMultiplier)
        || !MatterNativeFinite(Spec.FieldTemperatureK))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("field source spec"));
    }
    if (Spec.SpecificHeatJPerKgK <= 0.0 || Spec.DensityKgPerM3 <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidMaterial, TEXT("medium cp/density"));
    }
    if (Coverage == EMatterFieldCoverage::Outside)
    {
        OutDeposit.bOutsideNoOp = true;
        OutDeposit.EffectiveHeatCapacityJK = MassKg * Spec.SpecificHeatJPerKgK;
        return FMatterResult::Ok();
    }
    const double Capacity = MassKg * Spec.SpecificHeatJPerKgK;
    if (!MatterNativeFinite(Capacity) || Capacity <= 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidCapacity, TEXT("field heat capacity"));
    }
    const double Delta = QFieldJ / Capacity;
    if (!MatterNativeFinite(Delta))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("field delta T"));
    }
    FMatterFieldDeposit Deposit;
    Deposit.QFieldJ = QFieldJ;
    Deposit.EffectiveHeatCapacityJK = Capacity;
    Deposit.TemperatureDeltaK = Delta;
    Deposit.ThermalShockK = Spec.ThermalShockK * (Spec.bThermalShockRequested ? Spec.ThermalShockMultiplier : 1.0);
    Deposit.bVolumetric = (Coverage == EMatterFieldCoverage::Full);
    Deposit.bNeedsBoundarySplit = (Coverage == EMatterFieldCoverage::Partial);
    if (MaterialForPhase)
    {
        FMatterResult MaterialCheck = MaterialForPhase->Validate();
        if (!MaterialCheck.IsOk())
        {
            return MaterialCheck;
        }
        const double H0 = MatterNativeEnthalpyAtTemperature(*MaterialForPhase, Spec.FieldTemperatureK);
        const double H1 = H0 + QFieldJ / MassKg;
        if (H1 < 0.0)
        {
            return FMatterResult::Refuse(EMatterRefusal::NegativeEnthalpy, TEXT("field deposit below 0 K reference"));
        }
        double Fusion = 0.0;
        double Vapor = 0.0;
        FMatterResult LatentCheck = MatterNativeLatentMoved(*MaterialForPhase, H0, H1, Fusion, Vapor);
        if (!LatentCheck.IsOk())
        {
            return LatentCheck;
        }
        Deposit.bPhaseCrossing = (Fusion + Vapor) > 0.0;
    }
    OutDeposit = Deposit;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeBuildSmsPropertyProposal(const FMaterialProfile& Profile, const FMatterFieldDeposit& Deposit, FMatterSmsPropertyUpdateProposal& OutProposal)
{
    if (!MatterNativeFinite(Deposit.TemperatureDeltaK) || !MatterNativeFinite(Deposit.ThermalShockK))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("sms deposit"));
    }
    FMatterSmsPropertyUpdateProposal Proposal;
    Proposal.bProposedOnly = true;
    Proposal.MaterialName = Profile.MaterialName.ToString();
    Proposal.TemperatureK = static_cast<double>(Profile.Temperature_K) + Deposit.TemperatureDeltaK;
    Proposal.TemperatureDeltaK = Deposit.TemperatureDeltaK;
    Proposal.ThermalShockK = Deposit.ThermalShockK;
    Proposal.DensityKgPerM3 = static_cast<double>(Profile.Density_kgm3);
    Proposal.SpecificHeatJPerKgK = static_cast<double>(Profile.HeatCapacity_JkgK);
    Proposal.ConductivityWPerMK = static_cast<double>(Profile.ThermalConductivity_WmK);
    Proposal.LatentHeatFusionJPerKg = static_cast<double>(Profile.LatentHeatFusion_JPerKg);
    Proposal.LatentHeatVaporizationJPerKg = static_cast<double>(Profile.LatentHeatVaporization_JPerKg);
    if (Proposal.TemperatureK < 0.0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeTemperature, TEXT("sms proposal temperature"));
    }
    OutProposal = Proposal;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeCommitHeatToState(UMaterialStateComponent* Component, double DeltaJ, bool bVolumetric)
{
    if (!Component)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("material state component"));
    }
    if (!MatterNativeFinite(DeltaJ))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("commit delta J"));
    }
    const float DeltaFloat = static_cast<float>(DeltaJ);
    if (!FMath::IsFinite(DeltaFloat))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("commit float overflow"));
    }
    if (bVolumetric)
    {
        Component->ApplyVolumetricHeatEnergy(DeltaFloat);
    }
    else
    {
        Component->ApplyHeatEnergy(DeltaFloat);
    }
    return FMatterResult::Ok();
}

FMatterResult MatterNativeBuildWmsGasSnapshot(const FMatterGasChain& Chain, int32 VolumeIndex, const FString& EntityId, int64 Revision, FMatterWmsSnapshotDto& OutDto)
{
    FMatterResult Check = Chain.Validate();
    if (!Check.IsOk())
    {
        return Check;
    }
    if (VolumeIndex < 0 || VolumeIndex >= Chain.Volumes.Num())
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidTarget, TEXT("gas snapshot volume"));
    }
    if (EntityId.IsEmpty() || Revision < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("snapshot identity/revision"));
    }
    const FMatterGasVolume& Volume = Chain.Volumes[VolumeIndex];
    FMatterWmsSnapshotDto Dto;
    Dto.Kind = TEXT("GAS_CONTROL_VOLUME");
    Dto.EntityId = EntityId;
    Dto.Generation = Chain.Generation;
    Dto.Revision = Revision;
    Dto.VolumeM3 = Volume.VolumeM3;
    Dto.TemperatureK = Volume.TemperatureK;
    for (const FName& SpeciesName : Chain.Species)
    {
        Dto.SpeciesMoles.Add(MatterNativeNamedAmount(SpeciesName, MatterNativeGetAmount(Volume.Moles, SpeciesName)));
    }
    OutDto = Dto;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeBuildWmsPhaseSnapshot(const FMatterPhaseCV& CV, const FString& EntityId, int64 Revision, FMatterWmsSnapshotDto& OutDto)
{
    FMatterPhaseState State;
    FMatterResult Check = CV.State(State);
    if (!Check.IsOk())
    {
        return Check;
    }
    if (EntityId.IsEmpty() || Revision < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("snapshot identity/revision"));
    }
    FMatterWmsSnapshotDto Dto;
    Dto.Kind = TEXT("PHASE_CONTROL_VOLUME");
    Dto.EntityId = EntityId;
    Dto.Generation = 1;
    Dto.Revision = Revision;
    Dto.MassKg = CV.MassKg;
    Dto.TemperatureK = State.TemperatureK;
    OutDto = Dto;
    return FMatterResult::Ok();
}

FMatterResult MatterNativeBuildArsVisualSnapshot(const FMatterPhaseCV& CV, const FString& EntityId, int64 Revision, FMatterArsVisualSnapshot& OutSnapshot)
{
    FMatterPhaseState State;
    FMatterResult Check = CV.State(State);
    if (!Check.IsOk())
    {
        return Check;
    }
    if (EntityId.IsEmpty() || Revision < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("visual snapshot identity/revision"));
    }
    FMatterArsVisualSnapshot Snapshot;
    Snapshot.EntityId = EntityId;
    Snapshot.Revision = Revision;
    Snapshot.TemperatureK = State.TemperatureK;
    Snapshot.MassKg = CV.MassKg;
    Snapshot.Phase = MatterNativePhaseName(State.Phase);
    Snapshot.bReadOnly = true;
    Snapshot.bMutatesPhysics = false;
    OutSnapshot = Snapshot;
    return FMatterResult::Ok();
}

FMatterSarBudgetProposal MatterNativeBuildSarBudgetProposal()
{
    return FMatterSarBudgetProposal();
}

FMatterSarWorkUnitProposal MatterNativeMapWorkToSarProposal(int64 EdgeEvaluations, int32 ActiveChunks, double MicrosecondsPerEdge)
{
    FMatterSarWorkUnitProposal Proposal;
    Proposal.EdgeEvaluations = EdgeEvaluations;
    Proposal.ActiveChunks = ActiveChunks;
    if (MatterNativeFinite(MicrosecondsPerEdge) && MicrosecondsPerEdge > 0.0 && EdgeEvaluations > 0)
    {
        Proposal.EstimatedMatterMs = static_cast<double>(EdgeEvaluations) * MicrosecondsPerEdge / 1000.0;
    }
    Proposal.bAdvisoryOnly = true;
    Proposal.bActuator = false;
    return Proposal;
}

FMatterResult FMatterLocalCouplingMailbox::Enqueue(const FMatterCouplingRequest& Request)
{
    if (Request.RequestId == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("request id 0"));
    }
    if (!MatterNativeFinite(Request.TimestampS) || !MatterNativeFinite(Request.Payload))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("coupling request"));
    }
    if (Request.Generation != CurrentGeneration)
    {
        return FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("coupling generation"));
    }
    if (Request.TickId < LastDrainedTickId)
    {
        return FMatterResult::Refuse(EMatterRefusal::OutOfOrder, TEXT("tick older than drained frontier"));
    }
    if (SeenRequestIds.Contains(Request.RequestId))
    {
        return FMatterResult::Refuse(EMatterRefusal::DuplicateEvent, TEXT("coupling request id"));
    }
    if (Pending.Num() >= QueueCap)
    {
        return FMatterResult::Refuse(EMatterRefusal::QueueFull, TEXT("coupling mailbox cap"));
    }
    Pending.Add(Request);
    SeenRequestIds.Add(Request.RequestId);
    return FMatterResult::Ok();
}

int32 FMatterLocalCouplingMailbox::DrainFrame(int32 BudgetOverride, TArray<FMatterCouplingResponse>& OutResponses, int32& OutBacklog)
{
    OutResponses.Reset();
    // Deterministic insertion sort by (TickId, StableNodeId, RequestId).
    for (int32 i = 1; i < Pending.Num(); ++i)
    {
        const FMatterCouplingRequest Key = Pending[i];
        int32 j = i - 1;
        while (j >= 0 && MatterNativeCouplingRequestLess(Key, Pending[j]))
        {
            Pending[j + 1] = Pending[j];
            --j;
        }
        Pending[j + 1] = Key;
    }
    const int32 Budget = BudgetOverride >= 0 ? BudgetOverride : MaxDrainPerFrame;
    const int32 Count = FMath::Min(Budget, Pending.Num());
    for (int32 i = 0; i < Count; ++i)
    {
        const FMatterCouplingRequest& Request = Pending[i];
        FMatterCouplingResponse Response;
        Response.RequestId = Request.RequestId;
        Response.TickId = Request.TickId;
        Response.StableNodeId = Request.StableNodeId;
        Response.Result = (Request.Generation == CurrentGeneration)
            ? FMatterResult::Ok()
            : FMatterResult::Refuse(EMatterRefusal::StaleEvent, TEXT("stale at drain"));
        FMatterStateHash Hash;
        Hash.MixUInt64(Request.RequestId);
        Hash.MixUInt64(static_cast<uint64>(Request.TickId));
        Hash.MixInt64(static_cast<int64>(Request.StableNodeId));
        Hash.MixDouble(Request.Payload);
        Response.StateHash = Hash.Finish();
        OutResponses.Add(Response);
        DrainedRequestIds.Add(Request.RequestId);
        if (Request.TickId > LastDrainedTickId)
        {
            LastDrainedTickId = Request.TickId;
        }
    }
    if (Count > 0)
    {
        Pending.RemoveAt(0, Count);
    }
    OutBacklog = Pending.Num();
    return Count;
}

uint64 FMatterLocalCouplingMailbox::StateHash() const
{
    FMatterStateHash Hash;
    Hash.MixInt64(static_cast<int64>(CurrentGeneration));
    Hash.MixInt64(LastDrainedTickId);
    Hash.MixInt64(static_cast<int64>(Pending.Num()));
    for (const FMatterCouplingRequest& Request : Pending)
    {
        Hash.MixUInt64(Request.RequestId);
        Hash.MixUInt64(static_cast<uint64>(Request.TickId));
        Hash.MixInt64(static_cast<int64>(Request.StableNodeId));
        Hash.MixDouble(Request.Payload);
    }
    return Hash.Finish();
}
} // namespace MatterNative
