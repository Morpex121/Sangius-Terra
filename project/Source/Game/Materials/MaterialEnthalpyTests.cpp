#if WITH_DEV_AUTOMATION_TESTS
#include "Materials/MaterialProfile.h"
#include "Materials/TerraWaterCatalog.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Data/MaterialData.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

// MAT-H1: энтальпийная модель со скрытой теплотой плавления/испарения.
// Единицы: Дж, кг, К; удельная энтальпия — Дж/кг с репером h=0 при 0 K твёрдой фазы.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialEnthalpyWaterBoilingTest, "Game.Materials.Enthalpy.WaterBoilingPlateau",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialEnthalpyWaterBoilingTest::RunTest(const FString&)
{
    UMaterialStateComponent* Component = NewObject<UMaterialStateComponent>();
    Component->MassKg = 1.f;
    Component->Profile = MakeWaterProfile();
    Component->Profile.Temperature_K = TerraWaterCatalog::t_boil; // ровно точка кипения, жидкость
    Component->ApplyHeatEnergy(0.f); // ленивая инициализация энергии из температуры

    const float LatentV = Component->Profile.LatentHeatVaporization_JPerKg;
    TestTrue(TEXT("water profile carries canonical latent heat of vaporization"),
        FMath::IsNearlyEqual(LatentV, TerraWaterCatalog::latent_vaporization, 1.f));

    // Половина скрытой теплоты: температура обязана держаться на плато кипения.
    Component->ApplyHeatEnergy(0.5f * LatentV);
    TestTrue(TEXT("temperature stays at boiling point while latent heat is only half supplied"),
        Component->Profile.Temperature_K <= TerraWaterCatalog::t_boil);
    TestTrue(TEXT("temperature is pinned exactly at boiling on the plateau"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K, TerraWaterCatalog::t_boil, 0.01f));
    TestEqual(TEXT("phase stays liquid during boiling plateau"), Component->Profile.Phase, EMaterialPhase::Liquid);

    // Досдаём плато плюс запас, эквивалентный 5 K пара (canonical cp_gas).
    Component->ApplyHeatEnergy(0.5f * LatentV + TerraWaterCatalog::specific_heat_gas * 5.f);
    TestEqual(TEXT("phase is gas once full latent heat is supplied"), Component->Profile.Phase, EMaterialPhase::Gas);
    TestTrue(TEXT("steam keeps heating past the boiling point"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K,
            TerraWaterCatalog::t_boil + 5.f, 0.05f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialEnthalpyReversibilityTest, "Game.Materials.Enthalpy.FreezingCondensationReversible",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialEnthalpyReversibilityTest::RunTest(const FString&)
{
    UMaterialStateComponent* Component = NewObject<UMaterialStateComponent>();
    Component->MassKg = 1.f;
    Component->Profile = MakeWaterProfile();
    Component->Profile.Temperature_K = 300.f;
    Component->ApplyHeatEnergy(0.f);
    const float Energy0 = Component->Profile.InternalEnergy_J;
    const auto EnergyClose = [](float A, float B) {
        return FMath::Abs(A - B) <= 1.e-4f * FMath::Max(FMath::Abs(A), FMath::Abs(B));
    };

    // Замерзание: остудить жидкость до Tmelt, забрать полное Lf и уйти на 10 K ниже.
    const float FreezeOut = TerraWaterCatalog::specific_heat_liquid * (300.f - TerraWaterCatalog::t_melt) +
        TerraWaterCatalog::latent_fusion + TerraWaterCatalog::specific_heat_solid * 10.f;
    Component->ApplyHeatEnergy(-FreezeOut);
    TestTrue(TEXT("water is solid 10 K below melting after full freezing energy"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K,
            TerraWaterCatalog::t_melt - 10.f, 0.05f));
    TestEqual(TEXT("phase is solid below melting point"), Component->Profile.Phase, EMaterialPhase::Solid);

    // Возврат той же энергии возвращает точно исходное состояние — без потерь.
    Component->ApplyHeatEnergy(FreezeOut);
    TestTrue(TEXT("melting returns the water to its exact initial temperature"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K, 300.f, 0.05f));
    TestEqual(TEXT("phase is liquid again after full melting"), Component->Profile.Phase, EMaterialPhase::Liquid);
    TestTrue(TEXT("freezing/melting roundtrip conserves internal energy"),
        EnergyClose(Component->Profile.InternalEnergy_J, Energy0));

    // Конденсация: 300 K -> t_boil+5 K пар -> обратно. Энергия снова симметрична.
    const float VaporizeOut = TerraWaterCatalog::specific_heat_liquid * (TerraWaterCatalog::t_boil - 300.f) +
        TerraWaterCatalog::latent_vaporization + TerraWaterCatalog::specific_heat_gas * 5.f;
    Component->ApplyHeatEnergy(VaporizeOut);
    TestEqual(TEXT("phase is gas after full vaporization energy"), Component->Profile.Phase, EMaterialPhase::Gas);
    TestTrue(TEXT("steam reaches 5 K above boiling"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K,
            TerraWaterCatalog::t_boil + 5.f, 0.05f));

    Component->ApplyHeatEnergy(-VaporizeOut);
    TestTrue(TEXT("condensation returns the water to its exact initial temperature"),
        FMath::IsNearlyEqual(Component->Profile.Temperature_K, 300.f, 0.05f));
    TestEqual(TEXT("phase is liquid again after full condensation"), Component->Profile.Phase, EMaterialPhase::Liquid);
    TestTrue(TEXT("vaporization/condensation roundtrip conserves internal energy"),
        EnergyClose(Component->Profile.InternalEnergy_J, Energy0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialEnthalpyExchangeConservationTest, "Game.Materials.Enthalpy.ExchangeConservesEnergy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialEnthalpyExchangeConservationTest::RunTest(const FString&)
{
    // MAT-C2: мир и WorldContext — по проверенной идиоме hybrid gravity-тестов:
    // transient world в TStrongObjectPtr + зарегистрированный FWorldContext,
    // иначе UWorld::Tick падает на GetWorldContextFromWorldChecked.
    const UWorld::InitializationValues Settings = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(true);
    TStrongObjectPtr<UWorld> WorldHolder(UWorld::CreateWorld(EWorldType::Game, false, TEXT("EnthalpyExchange"),
        GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
    UWorld* World = WorldHolder.Get();
    if (!TestNotNull(TEXT("Test world created"), World)) return false;
    if (!GEngine)
    {
        AddError(TEXT("engine context unavailable"));
        return false;
    }
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(World);
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); };

    // MAT-C2: обмен требует реального контакта Chaos — горячий камень лежит
    // на холодной плите в resting contact, а шаги физики кормят контактный граф
    // между вызовами PropagateHeat.
    AActor* HotActor = World->SpawnActor<AActor>();
    AActor* ColdActor = World->SpawnActor<AActor>();
    UBoxComponent* HotShape = NewObject<UBoxComponent>(HotActor);
    UBoxComponent* ColdShape = NewObject<UBoxComponent>(ColdActor);
    HotActor->SetRootComponent(HotShape);
    ColdActor->SetRootComponent(ColdShape);
    HotShape->SetBoxExtent(FVector(20.f, 20.f, 20.f));
    ColdShape->SetBoxExtent(FVector(20.f, 20.f, 20.f));
    HotShape->SetMobility(EComponentMobility::Movable);
    ColdShape->SetMobility(EComponentMobility::Movable);
    HotShape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    ColdShape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    HotShape->SetCollisionObjectType(ECC_PhysicsBody);
    ColdShape->SetCollisionObjectType(ECC_PhysicsBody);
    HotShape->SetCollisionResponseToAllChannels(ECR_Block);
    ColdShape->SetCollisionResponseToAllChannels(ECR_Block);
    HotShape->RegisterComponent();
    ColdShape->RegisterComponent();
    HotShape->SetSimulatePhysics(true);
    ColdActor->SetActorLocation(FVector(0.f, 0.f, 0.f));
    HotActor->SetActorLocation(FVector(0.f, 0.f, 39.f));

    UMaterialStateComponent* Hot = NewObject<UMaterialStateComponent>(HotActor);
    UMaterialStateComponent* Cold = NewObject<UMaterialStateComponent>(ColdActor);
    HotActor->AddInstanceComponent(Hot);
    ColdActor->AddInstanceComponent(Cold);
    Hot->RegisterComponent();
    Cold->RegisterComponent();
    Hot->Profile = MakeStoneProfile();
    Cold->Profile = MakeStoneProfile();
    Hot->Profile.Temperature_K = 900.f;
    Cold->Profile.Temperature_K = Cold->AmbientTemperatureK;

    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal))
    {
        World->DestroyWorld(false);
        return false;
    }

    // Авторитетная энергия — InternalEnergy_J: плато делают её единственным
    // согласованным источником истины, температура — производная.
    Hot->ApplyHeatEnergy(0.f);
    Cold->ApplyHeatEnergy(0.f);
    const float EnergyBefore = Hot->Profile.InternalEnergy_J + Cold->Profile.InternalEnergy_J;
    const auto EnergyClose = [](float A, float B) {
        return FMath::Abs(A - B) <= 1.e-4f * FMath::Max(FMath::Abs(A), FMath::Abs(B));
    };

    const float Dt = 1.f / 30.f;
    const auto StepPhysics = [World, Dt](float Seconds) {
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        FPhysScene_Chaos* Scene = World->GetPhysicsScene();
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < Steps; ++i)
        {
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                // Proven Runes-fixture idiom: explicit scene frame advances the
                // Chaos solver; World->Tick alone froze steps at 1 (MAT-C2).
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene)
        {
            Scene->WaitSolverTasks();
        }
    };

    Thermal->PropagateHeat();
    StepPhysics(0.5f);

    for (int32 Tick = 0; Tick < 40; ++Tick)
    {
        StepPhysics(0.25f);
        Thermal->PropagateHeat();
    }

    const float EnergyAfter = Hot->Profile.InternalEnergy_J + Cold->Profile.InternalEnergy_J;
    TestTrue(TEXT("pair exchange conserves total internal energy"), EnergyClose(EnergyBefore, EnergyAfter));
    TestTrue(TEXT("cold stone heated by the hot one"), Cold->Profile.Temperature_K > 400.f);
    TestTrue(TEXT("heat still flowed from hot to cold"), Hot->Profile.Temperature_K > Cold->Profile.Temperature_K);
    TestTrue(TEXT("hot stone did not heat itself up"), Hot->Profile.Temperature_K <= 900.f);
    TestTrue(TEXT("stones stay solid while exchanging heat"),
        Hot->Profile.Phase == EMaterialPhase::Solid && Cold->Profile.Phase == EMaterialPhase::Solid);
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialEnthalpyProfileDataFlowTest, "Game.Materials.Enthalpy.ProfileDataFlow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialEnthalpyProfileDataFlowTest::RunTest(const FString&)
{
    // Параметры проходят сквозь UMaterialData -> ToProfile без сравнения имён.
    TMap<FString, FString> Row;
    Row.Add(TEXT("id"), TEXT("TestOre"));
    Row.Add(TEXT("phystype"), TEXT("Stone"));
    Row.Add(TEXT("density"), TEXT("2500"));
    Row.Add(TEXT("cp"), TEXT("910"));
    Row.Add(TEXT("cp_s"), TEXT("900"));
    Row.Add(TEXT("cp_l"), TEXT("1001"));
    Row.Add(TEXT("cp_g"), TEXT("1002"));
    Row.Add(TEXT("lf"), TEXT("15000"));
    Row.Add(TEXT("lv"), TEXT("88000"));

    UMaterialData* Imported = NewObject<UMaterialData>();
    TestTrue(TEXT("importer accepts the full row"), UMaterialData::ImportFromRow(Imported, Row));
    TestTrue(TEXT("imported specific heat"), FMath::IsNearlyEqual(Imported->HeatCapacity, 900.f)); // F2a: HeatCapacity=specific_heat_solid/cp_s, legacy cp не источник
    TestTrue(TEXT("imported solid heat capacity"), FMath::IsNearlyEqual(Imported->SpecificHeatSolid, 900.f));
    TestTrue(TEXT("imported latent heat of fusion"), FMath::IsNearlyEqual(Imported->LatentHeatFusion, 15000.f));
    TestTrue(TEXT("imported latent heat of vaporization"), FMath::IsNearlyEqual(Imported->LatentHeatVaporization, 88000.f));

    const FMaterialProfile Profile = Imported->ToProfile();
    TestTrue(TEXT("ToProfile passes specific heat through"), FMath::IsNearlyEqual(Profile.HeatCapacity_JkgK, 900.f)); // F2a: cp_s 900
    TestTrue(TEXT("ToProfile passes solid heat capacity through"),
        FMath::IsNearlyEqual(Profile.SpecificHeatSolid_JkgK, 900.f));
    TestTrue(TEXT("ToProfile passes liquid heat capacity through"),
        FMath::IsNearlyEqual(Profile.SpecificHeatLiquid_JkgK, 1001.f));
    TestTrue(TEXT("ToProfile passes gas heat capacity through"),
        FMath::IsNearlyEqual(Profile.SpecificHeatGas_JPerKgK, 1002.f));
    TestTrue(TEXT("ToProfile passes latent heat of fusion through"),
        FMath::IsNearlyEqual(Profile.LatentHeatFusion_JPerKg, 15000.f));
    TestTrue(TEXT("ToProfile passes latent heat of vaporization through"),
        FMath::IsNearlyEqual(Profile.LatentHeatVaporization_JPerKg, 88000.f));

    // Явный fallback: без данных в ассете профиль получает дефолты FMaterialProfile
    // (наследование к HeatCapacity), а не значения «по имени» материала.
    UMaterialData* Bare = NewObject<UMaterialData>();
    Bare->MaterialId = FName(TEXT("Water"));
    Bare->HeatCapacity = 4186.f;
    const FMaterialProfile Fallback = Bare->ToProfile();
    TestTrue(TEXT("no name-based lookup: Water-named asset without data gets zero latent heat"),
        Fallback.LatentHeatFusion_JPerKg == 0.f && Fallback.LatentHeatVaporization_JPerKg == 0.f);
    TestTrue(TEXT("phase heat capacity falls back to the base heat capacity"),
        FMath::IsNearlyEqual(Fallback.GetSpecificHeatForPhase(EMaterialPhase::Liquid), 4186.f));

    // Отсутствующие колонки cp/lf/lv в строке — documented fallback 840/0.
    TMap<FString, FString> SparseRow;
    SparseRow.Add(TEXT("id"), TEXT("SparseOre"));
    SparseRow.Add(TEXT("phystype"), TEXT("Stone"));
    UMaterialData* Sparse = NewObject<UMaterialData>();
    TestTrue(TEXT("importer accepts a sparse row"), UMaterialData::ImportFromRow(Sparse, SparseRow));
    TestTrue(TEXT("missing cp falls back to 840"), FMath::IsNearlyEqual(Sparse->HeatCapacity, 840.f));
    TestTrue(TEXT("missing latent heats stay zero"), Sparse->LatentHeatFusion == 0.f && Sparse->LatentHeatVaporization == 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialEnthalpyMassSourceTest, "Game.Materials.Enthalpy.MassSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialEnthalpyMassSourceTest::RunTest(const FString&)
{
    // Явная масса: один источник массы на компоненте, энергия делит пропорционально.
    UMaterialStateComponent* Light = NewObject<UMaterialStateComponent>();
    Light->MassKg = 1.f;
    Light->Profile = MakeWaterProfile();
    Light->Profile.Temperature_K = 300.f;
    UMaterialStateComponent* Heavy = NewObject<UMaterialStateComponent>();
    Heavy->MassKg = 2.f;
    Heavy->Profile = MakeWaterProfile();
    Heavy->Profile.Temperature_K = 300.f;

    const float HeatIn = 4217.f * 10.f; // 1 кг вода: ровно +10 K (B2 cp 4217 SI CSV)
    Light->ApplyHeatEnergy(HeatIn);
    Heavy->ApplyHeatEnergy(HeatIn);
    TestTrue(TEXT("1 kg water heats 10 K for 42170 J"),
        FMath::IsNearlyEqual(Light->Profile.Temperature_K, 310.f, 0.05f));
    TestTrue(TEXT("2 kg water heats 5 K for the same energy"),
        FMath::IsNearlyEqual(Heavy->Profile.Temperature_K, 305.f, 0.05f));

    // Производная масса: объём примитива (50 cm extent -> 1 m^3) x плотность воды.
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world created"), World)) return false;
    AActor* Actor = World->SpawnActor<AActor>();
    UBoxComponent* Shape = NewObject<UBoxComponent>(Actor);
    Actor->SetRootComponent(Shape);
    Shape->SetBoxExtent(FVector(50.f, 50.f, 50.f));
    Shape->RegisterComponent();

    UMaterialStateComponent* Derived = NewObject<UMaterialStateComponent>(Actor);
    Actor->AddInstanceComponent(Derived);
    Derived->RegisterComponent();
    Derived->Profile = MakeWaterProfile();
    TestTrue(TEXT("mass derives from primitive volume times density"),
        FMath::IsNearlyEqual(Derived->GetMassKg(), 1000.f, 1.e-3f));
    World->DestroyWorld(false);
    return true;
}
#endif
