// MATTER-INTERACTION-NATIVE-1: automation tests for read-only/proposed adapters and
// frozen fixture provenance. SOURCE-ONLY candidate: tests are NOT RUN in this session.
#include "Materials/Matter/MatterAdapters.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/FieldState.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace MatterNativeAdapterTest
{
static MatterNative::FMatterEnthalpyMaterial MatterNativeAdapterWaterMaterial()
{
    using namespace MatterNative;
    FMatterEnthalpyMaterial Mat;
    Mat.CpSolid = 2217.0;
    Mat.CpLiquid = 4217.0;
    Mat.CpGas = 2067.0;
    Mat.Tm = 273.15;
    Mat.Tb = 373.15;
    Mat.Lf = 350016.0;
    Mat.Lv = 2350080.0;
    return Mat;
}

static MatterNative::FMatterCouplingRequest MatterNativeAdapterRequest(uint64 Id, int64 TickId, int32 NodeId, uint32 Generation)
{
    using namespace MatterNative;
    FMatterCouplingRequest Req;
    Req.RequestId = Id;
    Req.Generation = Generation;
    Req.TickId = TickId;
    Req.StableNodeId = NodeId;
    Req.Kind = FName(TEXT("MatterHeatRequest"));
    Req.TimestampS = 12.5;
    Req.Payload = 100.0;
    return Req;
}
} // namespace MatterNativeAdapterTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeAdapterContractsTest, "Game.Materials.Matter.AdapterContracts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeAdapterContractsTest::RunTest(const FString&)
{
    using namespace MatterNative;

    // --- Material provider: water blocked unless explicitly allowed; generic profiles convert.
    FMaterialProfile StoneProfile = MakeStoneProfile();
    FMatterEnthalpyMaterial Material;
    FMatterResult StoneBuild = MatterNativeBuildEnthalpyMaterial(StoneProfile, false, Material);
    TestTrue(TEXT("adapter stone profile converts"), StoneBuild.IsOk() && FMath::Abs(Material.Tm - 1700.0) < 1e-9);
    FMaterialProfile WoodProfile = MakeWoodProfile();
    FMatterResult WoodBuild = MatterNativeBuildEnthalpyMaterial(WoodProfile, false, Material);
    TestTrue(TEXT("adapter decomposes material unsupported"), WoodBuild.Code == EMatterRefusal::Unsupported);
    FMaterialProfile WaterProfile = MakeWaterProfile();
    FMatterResult WaterBlocked = MatterNativeBuildEnthalpyMaterial(WaterProfile, false, Material);
    TestTrue(TEXT("adapter water profile blocked by default"), WaterBlocked.Code == EMatterRefusal::Unsupported);
    FMatterResult WaterExplicit = MatterNativeBuildEnthalpyMaterial(WaterProfile, true, Material);
    TestTrue(TEXT("adapter water profile readable only with explicit override"), WaterExplicit.IsOk() && Material.Lf > 0.0);

    FMatterWaterProfileDecision Decision;
    FMatterResult Unratified = MatterNativeResolveWaterEnthalpyMaterial(Decision, nullptr, Material);
    TestTrue(TEXT("water decision unratified refused"), Unratified.Code == EMatterRefusal::Unsupported);
    Decision.bRatified = true;
    Decision.Authority = EMatterWaterPropertyAuthority::UnresolvedBlocked;
    FMatterResult BlockedAuthority = MatterNativeResolveWaterEnthalpyMaterial(Decision, nullptr, Material);
    TestTrue(TEXT("water authority unresolved refused"), BlockedAuthority.Code == EMatterRefusal::Unsupported);
    Decision.Authority = EMatterWaterPropertyAuthority::FixtureTextbook;
    FMatterResult FixtureWater = MatterNativeResolveWaterEnthalpyMaterial(Decision, nullptr, Material);
    TestTrue(TEXT("explicit fixture water authority yields RD fixture"),
        FixtureWater.IsOk() && FMath::Abs(Material.Tm - 273.15) < 1e-12 && FMath::Abs(Material.Lf - 350016.0) < 1e-9);
    Decision.Authority = EMatterWaterPropertyAuthority::CsvCatalog;
    FMatterResult CatalogWater = MatterNativeResolveWaterEnthalpyMaterial(Decision, nullptr, Material);
    TestTrue(TEXT("explicit CSV catalog water authority yields catalog"),
        CatalogWater.IsOk() && FMath::Abs(Material.Tm - 273.0) < 1e-9 && FMath::Abs(Material.Lf - 350016.0) < 1e-9);
    Decision.Authority = EMatterWaterPropertyAuthority::LegacyProfile;
    FMatterResult LegacyWater = MatterNativeResolveWaterEnthalpyMaterial(Decision, &WaterProfile, Material);
    TestTrue(TEXT("explicit legacy water profile authority yields profile"), LegacyWater.IsOk());

    // --- Field source: one combination, medium-dependent deposit, explicit coverage semantics.
    FFieldState Field;
    Field.Temperature = 293.15f;
    Field.ThermalShock = 10.0f;
    Field.bThermalShockRequested = true;
    Field.ThermalShockMultiplier = 2.0f;
    FEnvironmentState Env;
    Env.Material = EMaterialType::Stone;
    Env.DensityKgPerM3 = 2700.0f;
    Env.SpecificHeatJPerKgK = 769.0f;
    Env.ConductivityWPerMK = 2.5f;
    FMatterFieldSourceSpec Spec;
    FMatterResult Capture = MatterNativeCaptureFieldSource(Field, Env, Spec);
    TestTrue(TEXT("field source snapshot captured"), Capture.IsOk() && Spec.MediumMaterialRaw == static_cast<int32>(EMaterialType::Stone));
    FMatterFieldDeposit DepositStone;
    FMatterFieldDeposit DepositMetal;
    FMatterResult ResolveStone = MatterNativeResolveFieldDeposit(Spec, EMatterFieldCoverage::Full, 1000.0, 1.0, nullptr, DepositStone);
    FMatterFieldSourceSpec MetalSpec = Spec;
    MetalSpec.SpecificHeatJPerKgK = 518.0;
    FMatterResult ResolveMetal = MatterNativeResolveFieldDeposit(MetalSpec, EMatterFieldCoverage::Full, 1000.0, 1.0, nullptr, DepositMetal);
    TestTrue(TEXT("same field deposit differs between media"),
        ResolveStone.IsOk() && ResolveMetal.IsOk()
        && FMath::Abs(DepositStone.TemperatureDeltaK - 1000.0 / 769.0) <= 1e-12
        && FMath::Abs(DepositMetal.TemperatureDeltaK - 1000.0 / 518.0) <= 1e-12
        && FMath::Abs(DepositStone.TemperatureDeltaK - DepositMetal.TemperatureDeltaK) > 1e-3);
    TestTrue(TEXT("full coverage sets volumetric flag and shock scales"),
        DepositStone.bVolumetric && !DepositStone.bNeedsBoundarySplit && FMath::Abs(DepositStone.ThermalShockK - 20.0) <= 1e-12);

    FMatterFieldDeposit DepositPartial;
    MatterNativeResolveFieldDeposit(Spec, EMatterFieldCoverage::Partial, 500.0, 1.0, nullptr, DepositPartial);
    TestTrue(TEXT("partial coverage requests boundary split"), DepositPartial.bNeedsBoundarySplit && !DepositPartial.bVolumetric);
    FMatterFieldDeposit DepositOutside;
    FMatterResult OutsideResult = MatterNativeResolveFieldDeposit(Spec, EMatterFieldCoverage::Outside, 500.0, 1.0, nullptr, DepositOutside);
    TestTrue(TEXT("outside coverage is explicit no-op"),
        OutsideResult.IsOk() && DepositOutside.bOutsideNoOp && DepositOutside.QFieldJ == 0.0 && DepositOutside.TemperatureDeltaK == 0.0);

    const FMatterEnthalpyMaterial WaterFixture = MatterNativeAdapterTest::MatterNativeAdapterWaterMaterial();
    FMatterFieldSourceSpec WaterSpec = Spec;
    WaterSpec.FieldTemperatureK = 273.15;
    WaterSpec.SpecificHeatJPerKgK = 4217.0;
    FMatterFieldDeposit DepositPhase;
    FMatterResult PhaseResult = MatterNativeResolveFieldDeposit(WaterSpec, EMatterFieldCoverage::Full, 100000.0, 1.0, &WaterFixture, DepositPhase);
    TestTrue(TEXT("phase plateau crossing flagged for water fixture"), PhaseResult.IsOk() && DepositPhase.bPhaseCrossing);

    FMatterFieldDeposit BadDeposit;
    FMatterResult BadQ = MatterNativeResolveFieldDeposit(Spec, EMatterFieldCoverage::Full, FMath::Sqrt(-1.0), 1.0, nullptr, BadDeposit);
    TestTrue(TEXT("nonfinite field deposit rejected"), BadQ.Code == EMatterRefusal::NonFiniteInput);
    FMatterResult BadMass = MatterNativeResolveFieldDeposit(Spec, EMatterFieldCoverage::Full, 1000.0, -1.0, nullptr, BadDeposit);
    TestTrue(TEXT("negative field mass rejected"), BadMass.Code == EMatterRefusal::InvalidArgument);

    // --- Contact conductance: SI series conductance vs explicit calibrated game scale.
    FMatterContactThermalInput Contact;
    Contact.AreaM2 = 1.0;
    Contact.ConductivityA_WmK = 2.0;
    Contact.ConductivityB_WmK = 2.5;
    Contact.LengthA_M = 0.1;
    Contact.LengthB_M = 0.1;
    double Conductance = 0.0;
    FMatterResult Series = MatterNativeSeriesConductanceSI(Contact, Conductance);
    TestTrue(TEXT("SI series conductance exact"),
        Series.IsOk() && FMath::Abs(Conductance - 1.0 / (0.1 / 2.0 + 0.1 / 2.5)) <= 1e-12);
    FMatterThermalCalibration Calibration;
    TestTrue(TEXT("calibration default is SI, scale constant unchanged"),
        !Calibration.bUseCalibratedGameScale && Calibration.ThermalConductionScale == 20000.0);
    Calibration.bUseCalibratedGameScale = true;
    FMatterResult Calibrated = MatterNativeContactConductance(Contact, Calibration, Conductance);
    TestTrue(TEXT("explicit calibrated conductance mirrors existing formula"),
        Calibrated.IsOk() && FMath::Abs(Conductance - 20000.0 * 2.0 * 1.0) <= 1e-9);

    // --- SMS property update is a proposal only; profile is not modified.
    FMaterialProfile ProposalProfile = MakeStoneProfile();
    ProposalProfile.Temperature_K = 300.0f;
    const float BeforeTemperature = ProposalProfile.Temperature_K;
    FMatterSmsPropertyUpdateProposal SmsProposal;
    FMatterResult SmsResult = MatterNativeBuildSmsPropertyProposal(ProposalProfile, DepositStone, SmsProposal);
    TestTrue(TEXT("SMS proposal built without touching profile"),
        SmsResult.IsOk() && SmsProposal.bProposedOnly && ProposalProfile.Temperature_K == BeforeTemperature
        && FMath::Abs(SmsProposal.TemperatureK - (300.0 + DepositStone.TemperatureDeltaK)) <= 1e-9);

    // --- Dormant owner API commit adapter (no production call site).
    UMaterialStateComponent* Component = NewObject<UMaterialStateComponent>();
    Component->MassKg = 500.0f;
    Component->Profile = MakeStoneProfile();
    Component->Profile.Temperature_K = 300.0f;
    Component->ApplyHeatEnergy(0.0f);
    const float EnergyBefore = Component->Profile.InternalEnergy_J;
    FMatterResult Commit = MatterNativeCommitHeatToState(Component, 1000000.0, true);
    const float EnergyAfter = Component->Profile.InternalEnergy_J;
    TestTrue(TEXT("owner API commit raises stored energy and temperature"),
        Commit.IsOk() && FMath::IsFinite(EnergyAfter) && EnergyAfter > EnergyBefore && Component->Profile.Temperature_K > 300.0f);
    FMatterResult CommitNull = MatterNativeCommitHeatToState(nullptr, 1000.0, false);
    TestTrue(TEXT("null commit target rejected"), CommitNull.Code == EMatterRefusal::InvalidTarget);
    FMatterResult CommitBad = MatterNativeCommitHeatToState(Component, FMath::Sqrt(-1.0), false);
    TestTrue(TEXT("nonfinite commit rejected without mutation"),
        CommitBad.Code == EMatterRefusal::NonFiniteInput && Component->Profile.InternalEnergy_J == EnergyAfter);

    // --- WMS/ARS snapshot DTOs are read-only proposals, legacy save preserved.
    FMatterGasChain Chain;
    TArray<FName> Species;
    Species.Add(FName(TEXT("N2")));
    TArray<FMatterGasVolume> Volumes;
    FMatterGasVolume Volume;
    Volume.VolumeM3 = 1.0;
    Volume.TemperatureK = 300.0;
    Volume.Moles.Add(MatterNativeNamedAmount(FName(TEXT("N2")), 2.0));
    Volumes.Add(Volume);
    Chain.Configure(Species, Volumes, 1e-4);
    FMatterWmsSnapshotDto GasDto;
    FMatterResult GasSnapshot = MatterNativeBuildWmsGasSnapshot(Chain, 0, TEXT("gas-0"), 7, GasDto);
    TestTrue(TEXT("WMS gas snapshot DTO is non-persistable proposal"),
        GasSnapshot.IsOk() && GasDto.Kind == TEXT("GAS_CONTROL_VOLUME") && !GasDto.bPersistable
        && GasDto.bPreserveLegacySave && GasDto.Revision == 7 && GasDto.TemperatureK == 300.0);
    FMatterResult GasBadRevision = MatterNativeBuildWmsGasSnapshot(Chain, 0, TEXT("gas-0"), -1, GasDto);
    TestTrue(TEXT("WMS snapshot negative revision rejected"), GasBadRevision.Code == EMatterRefusal::InvalidArgument);

    FMatterPhaseCV PhaseCV;
    PhaseCV.MassKg = 1.0;
    PhaseCV.Material = WaterFixture;
    PhaseCV.H_J = WaterFixture.CpSolid * 250.0;
    FMatterWmsSnapshotDto PhaseDto;
    FMatterResult PhaseSnapshot = MatterNativeBuildWmsPhaseSnapshot(PhaseCV, TEXT("cv-0"), 3, PhaseDto);
    TestTrue(TEXT("WMS phase snapshot DTO built"),
        PhaseSnapshot.IsOk() && PhaseDto.Kind == TEXT("PHASE_CONTROL_VOLUME") && !PhaseDto.bPersistable
        && PhaseDto.MassKg == 1.0 && FMath::Abs(PhaseDto.TemperatureK - 250.0) <= 1e-9);
    FMatterArsVisualSnapshot ArsSnapshot;
    FMatterResult ArsResult = MatterNativeBuildArsVisualSnapshot(PhaseCV, TEXT("cv-0"), 3, ArsSnapshot);
    TestTrue(TEXT("ARS visual snapshot is read-only"),
        ArsResult.IsOk() && ArsSnapshot.bReadOnly && !ArsSnapshot.bMutatesPhysics && ArsSnapshot.Phase == TEXT("Solid"));

    // --- SAR/SPF advisory budget proposal: no actuator, no schema-match claim.
    FMatterSarBudgetProposal Budget = MatterNativeBuildSarBudgetProposal();
    TestTrue(TEXT("SAR budget proposal advisory only"),
        Budget.SoftBudgetMs == 2.0 && Budget.HardBudgetMs == 4.0 && Budget.MaxActiveChunksPerFrame == 64
        && Budget.EventQueueCap == 4096 && Budget.EventsPerFrameCap == 512
        && !Budget.bActuatorGranted && !Budget.bSchemaMatchClaimed && !Budget.bDistanceOnlyCulling && !Budget.bStoredEnergyDropping);
    FMatterSarWorkUnitProposal Work = MatterNativeMapWorkToSarProposal(1000, 4, 2.5);
    TestTrue(TEXT("SAR work mapping is advisory without actuator"),
        Work.bAdvisoryOnly && !Work.bActuator && FMath::Abs(Work.EstimatedMatterMs - 2.5) <= 1e-12);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeCouplingMailboxTest, "Game.Materials.Matter.CouplingMailbox",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeCouplingMailboxTest::RunTest(const FString&)
{
    using namespace MatterNative;
    FMatterLocalCouplingMailbox Mailbox;
    Mailbox.QueueCap = 4;
    Mailbox.MaxDrainPerFrame = 2;
    Mailbox.CurrentGeneration = 1;

    FMatterResult E1 = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(1, 5, 3, 1));
    FMatterResult E2 = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(2, 5, 1, 1));
    FMatterResult E3 = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(3, 4, 9, 1));
    TestTrue(TEXT("coupling enqueue accepted"), E1.IsOk() && E2.IsOk() && E3.IsOk() && Mailbox.NumPending() == 3);
    const uint64 HashBeforeReject = Mailbox.StateHash();
    FMatterResult Dup = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(2, 5, 1, 1));
    TestTrue(TEXT("coupling duplicate request rejected"), Dup.Code == EMatterRefusal::DuplicateEvent);
    FMatterResult Stale = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(9, 5, 1, 2));
    TestTrue(TEXT("coupling stale generation rejected"), Stale.Code == EMatterRefusal::StaleEvent);
    TestTrue(TEXT("coupling rejections leave mailbox hash unchanged"), Mailbox.StateHash() == HashBeforeReject);
    FMatterResult E4 = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(4, 6, 0, 1));
    TestTrue(TEXT("coupling fourth request accepted"), E4.IsOk() && Mailbox.NumPending() == 4);
    FMatterResult Full = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(5, 7, 0, 1));
    TestTrue(TEXT("coupling queue cap rejects with QueueFull"), Full.Code == EMatterRefusal::QueueFull);

    TArray<FMatterCouplingResponse> Responses;
    int32 Backlog = 0;
    const int32 CountA = Mailbox.DrainFrame(2, Responses, Backlog);
    TestTrue(TEXT("coupling drain budget 2 returns stable order"),
        CountA == 2 && Responses.Num() == 2 && Backlog == 2
        && Responses[0].RequestId == 3 && Responses[1].RequestId == 2
        && Responses[0].TickId == 4 && Responses[1].TickId == 5);
    const int32 CountB = Mailbox.DrainFrame(10, Responses, Backlog);
    TestTrue(TEXT("coupling second drain returns remaining in stable order"),
        CountB == 2 && Responses.Num() == 2 && Backlog == 0
        && Responses[0].RequestId == 1 && Responses[1].RequestId == 4
        && Responses[0].StableNodeId == 3 && Responses[1].StableNodeId == 0);
    TestTrue(TEXT("coupling drained frontier advanced"), Mailbox.LastDrainedTickId == 6);
    FMatterResult OldTick = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(6, 5, 1, 1));
    TestTrue(TEXT("coupling old tick rejected"), OldTick.Code == EMatterRefusal::OutOfOrder);
    FMatterResult DrainedDup = Mailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(3, 8, 1, 1));
    TestTrue(TEXT("coupling drained duplicate id rejected"), DrainedDup.Code == EMatterRefusal::DuplicateEvent);

    // Generation advance between enqueue and drain refuses stale response without state write.
    FMatterLocalCouplingMailbox GenerationMailbox;
    GenerationMailbox.CurrentGeneration = 1;
    GenerationMailbox.Enqueue(MatterNativeAdapterTest::MatterNativeAdapterRequest(10, 1, 1, 1));
    GenerationMailbox.CurrentGeneration = 2;
    int32 GenBacklog = 0;
    GenerationMailbox.DrainFrame(10, Responses, GenBacklog);
    TestTrue(TEXT("coupling stale request refused at drain"),
        Responses.Num() == 1 && Responses[0].Result.Code == EMatterRefusal::StaleEvent && GenBacklog == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatterNativeFrozenFixtureTest, "Game.Materials.Matter.FrozenSpecFixture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatterNativeFrozenFixtureTest::RunTest(const FString&)
{
    const FString Path = FPaths::ProjectDir() / TEXT("docs/MATTER-INTERACTION-NATIVE-1/FIXTURES.json");
    FString Content;
    const bool bLoaded = FFileHelper::LoadFileToString(Content, *Path);
    TestTrue(TEXT("port fixture JSON is readable"), bLoaded);
    if (!bLoaded)
    {
        return false;
    }
    TestTrue(TEXT("fixture schema is frozen matter-interaction-native-1.fixtures.v1"),
        Content.Contains(TEXT("\"schema\": \"matter-interaction-native-1.fixtures.v1\"")));
    TestTrue(TEXT("fixture status FROZEN"), Content.Contains(TEXT("\"status\": \"FROZEN\"")));
    const TCHAR* Ids[9] = { TEXT("E1"), TEXT("E2"), TEXT("E3"), TEXT("E4"), TEXT("E5"), TEXT("E6"), TEXT("E7"), TEXT("E8"), TEXT("E9") };
    for (int32 i = 0; i < 9; ++i)
    {
        TestTrue(FString::Printf(TEXT("fixture declares %s"), Ids[i]),
            Content.Contains(FString::Printf(TEXT("\"%s\""), Ids[i])));
    }
    TestTrue(TEXT("fixture carries amended E2 duration 1200 s"), Content.Contains(TEXT("\"t_s\": 1200.0")));
    TestTrue(TEXT("fixture carries amended E5 steps 20000"), Content.Contains(TEXT("\"steps\": 20000")));
    TestTrue(TEXT("fixture carries CL-03 methane molar mass"), Content.Contains(TEXT("\"CH4\": 16.043")));
    TestTrue(TEXT("fixture records RD provenance SHA"), Content.Contains(TEXT("becf3ed7768305ee001b4a19493574fd937ed30e")));
    return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
