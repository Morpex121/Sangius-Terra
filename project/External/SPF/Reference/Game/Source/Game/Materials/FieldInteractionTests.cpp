// FI1-FI3 fixtures after MAT-C2: contact means a real Chaos contact. Bodies
// that must exchange heat, oxidize, or ignite rest on each other in actual
// resting contacts; bodies that must not interact are placed out of reach.
// World setup follows the proven hybrid-gravity-test idiom: transient world
// rooted by TStrongObjectPtr plus a registered FWorldContext (UWorld::Tick
// asserts without one).

#include "Materials/MaterialContactReactions.h"
#include "Materials/ThermalExpansionContact.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    // RAII physics-enabled test world. Destruction order mirrors the proven
    // fixture: DestroyWorld first, then the world context.
    struct FFITestWorld
    {
        TStrongObjectPtr<UWorld> World;

        explicit FFITestWorld(const TCHAR* WorldName)
        {
            const UWorld::InitializationValues Settings = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .ShouldSimulatePhysics(true);
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
                GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
            if (GEngine && World.IsValid())
            {
                FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
                Context.SetCurrentWorld(World.Get());
            }
        }

        ~FFITestWorld()
        {
            if (World.IsValid())
            {
                World->DestroyWorld(false);
                if (GEngine)
                {
                    GEngine->DestroyWorldContext(World.Get());
                }
            }
        }

        UWorld* Get() const { return World.Get(); }
    };

    struct FFIContactBody
    {
        AActor* Actor = nullptr;
        UBoxComponent* Shape = nullptr;
        UMaterialStateComponent* Material = nullptr;
    };

    // Physics-enabled box; bSimulate=false gives an immovable static body.
    FFIContactBody FIContactSpawnBox(UWorld* World, const FVector& Location, float HalfExtentCm, bool bSimulate)
    {
        FFIContactBody Body;
        Body.Actor = World->SpawnActor<AActor>();
        Body.Shape = NewObject<UBoxComponent>(Body.Actor);
        Body.Actor->SetRootComponent(Body.Shape);
        Body.Shape->SetBoxExtent(FVector(HalfExtentCm));
        Body.Shape->SetMobility(EComponentMobility::Movable);
        Body.Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body.Shape->SetCollisionObjectType(ECC_PhysicsBody);
        Body.Shape->SetCollisionResponseToAllChannels(ECR_Block);
        Body.Shape->RegisterComponent();
        Body.Actor->SetActorLocation(Location);
        if (bSimulate)
        {
            Body.Shape->SetSimulatePhysics(true);
        }
        Body.Material = NewObject<UMaterialStateComponent>(Body.Actor);
        Body.Actor->AddInstanceComponent(Body.Material);
        Body.Material->RegisterComponent();
        return Body;
    }

    void FIContactSpawnGround(UWorld* World, const FVector& Location, const FVector& HalfExtents)
    {
        AActor* Ground = World->SpawnActor<AActor>();
        UBoxComponent* GroundShape = NewObject<UBoxComponent>(Ground);
        Ground->SetRootComponent(GroundShape);
        GroundShape->SetBoxExtent(HalfExtents);
        GroundShape->SetMobility(EComponentMobility::Movable);
        GroundShape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        GroundShape->SetCollisionObjectType(ECC_PhysicsBody);
        GroundShape->SetCollisionResponseToAllChannels(ECR_Block);
        GroundShape->RegisterComponent();
        Ground->SetActorLocation(Location);
    }

    void FIContactStepPhysics(UWorld* World, float Seconds)
    {
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        FPhysScene_Chaos* Scene = World->GetPhysicsScene();
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 i = 0; i < Steps; ++i)
        {
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                // Proven Runes-fixture idiom: World->Tick alone does not advance
                // the Chaos solver in a transient test world (MAT-C2 diagnosis:
                // steps froze at 1). Drive an explicit scene frame so resting
                // contacts stream every step.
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
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactOxidationTest, "Game.Materials.ContactOxidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactOxidationTest::RunTest(const FString&)
{
    FFITestWorld Fixture(TEXT("FIContactOxidation"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Test world created"), World)) return false;

    // Air rests on the hot iron plate in a real resting contact.
    FFIContactBody Iron = FIContactSpawnBox(World, FVector(0.f, 0.f, 0.f), 20.f, false);
    FFIContactBody Oxidiser = FIContactSpawnBox(World, FVector(0.f, 0.f, 39.f), 20.f, true);
    Iron.Material->Profile = MakeIronProfile();
    Oxidiser.Material->Profile = MakeAirProfile();
    Iron.Material->Profile.Temperature_K = 700.f;

    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    UMaterialContactReactions* Reactions = World->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)
        || !TestNotNull(TEXT("Contact reactions subsystem exists"), Reactions))
    {
        return false;
    }

    Thermal->PropagateHeat();
    FIContactStepPhysics(World, 0.5f);
    for (int32 Step = 0; Step < 120; ++Step)
    {
        FIContactStepPhysics(World, 0.25f);
        Thermal->PropagateHeat();
        Reactions->ProcessContacts();
    }
    TestTrue(TEXT("Iron oxidizes on contact"), Iron.Material->Profile.OxidationLevel > 0.1f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHeatSpreadsTest, "Game.Materials.HeatSpreads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHeatSpreadsTest::RunTest(const FString&)
{
    FFITestWorld Fixture(TEXT("FIHeatSpreads"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Test world created"), World)) return false;

    // 900 K stone resting on a cold stone plate in a real Chaos contact.
    FFIContactBody Hot = FIContactSpawnBox(World, FVector(0.f, 0.f, 39.f), 20.f, true);
    FFIContactBody Cold = FIContactSpawnBox(World, FVector(0.f, 0.f, 0.f), 20.f, false);
    Hot.Material->Profile = MakeStoneProfile();
    Cold.Material->Profile = MakeStoneProfile();
    Hot.Material->Profile.Temperature_K = 900.f;
    Cold.Material->Profile.Temperature_K = Cold.Material->AmbientTemperatureK;

    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)) return false;

    Thermal->PropagateHeat();
    FIContactStepPhysics(World, 0.5f);

    // Ten simulated seconds at the production tick rate: PropagateHeat is the
    // same entry point the world timer drives every 0.25 s, with physics steps
    // feeding the contact graph in between.
    for (int32 Tick = 0; Tick < 40; ++Tick)
    {
        FIContactStepPhysics(World, 0.25f);
        Thermal->PropagateHeat();
    }

    TestTrue(TEXT("Cold stone heated above 400 K by the 900 K stone"), Cold.Material->Profile.Temperature_K > 400.f);
    TestTrue(TEXT("Hot stone did not heat itself up"), Hot.Material->Profile.Temperature_K <= 900.f);
    TestTrue(TEXT("Heat flowed from hot to cold"), Hot.Material->Profile.Temperature_K > Cold.Material->Profile.Temperature_K);
    TestTrue(TEXT("Stones stay solid while exchanging heat"),
        Hot.Material->Profile.Phase == EMaterialPhase::Solid && Cold.Material->Profile.Phase == EMaterialPhase::Solid);

    // Zero thermal conductivity blocks the exchange: the 900 K stone carries a
    // zero-kth body in a real contact and that body still stays at ambient.
    FFIContactBody HotZero = FIContactSpawnBox(World, FVector(5000.f, 0.f, 0.f), 20.f, false);
    FFIContactBody Insulator = FIContactSpawnBox(World, FVector(5000.f, 0.f, 39.f), 20.f, true);
    HotZero.Material->Profile = MakeStoneProfile();
    Insulator.Material->Profile = MakeStoneProfile();
    Insulator.Material->Profile.ThermalConductivity_WmK = 0.f;
    HotZero.Material->Profile.Temperature_K = 900.f;
    Insulator.Material->Profile.Temperature_K = Insulator.Material->AmbientTemperatureK;

    for (int32 Tick = 0; Tick < 40; ++Tick)
    {
        FIContactStepPhysics(World, 0.25f);
        Thermal->PropagateHeat();
    }

    TestEqual(TEXT("Zero-kth body stays at ambient"), Insulator.Material->Profile.Temperature_K, Insulator.Material->AmbientTemperatureK);
    TestEqual(TEXT("Zero-kth pair partner keeps its heat"), HotZero.Material->Profile.Temperature_K, 900.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFireSpreadsTest, "Game.Materials.FireSpreads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFireSpreadsTest::RunTest(const FString&)
{
    FFITestWorld Fixture(TEXT("FIFireSpreads"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Test world created"), World)) return false;

    // Material-less static ground; contacts with it never become graph edges.
    FIContactSpawnGround(World, FVector(0.f, 0.f, -21.f), FVector(300.f, 300.f, 20.f));

    // Tower of dry wood in real face contact: A carries the initial heat, B
    // rests on A, C on B. Stone and the fuel-less log lean against A.
    FFIContactBody A = FIContactSpawnBox(World, FVector(0.f, 0.f, 18.f), 20.f, true);
    FFIContactBody B = FIContactSpawnBox(World, FVector(2.f, 1.f, 57.f), 20.f, true);
    FFIContactBody C = FIContactSpawnBox(World, FVector(4.f, 2.f, 96.f), 20.f, true);
    FFIContactBody Stone = FIContactSpawnBox(World, FVector(40.f, 0.f, 18.f), 20.f, true);
    FFIContactBody DryWood = FIContactSpawnBox(World, FVector(0.f, 40.f, 18.f), 20.f, true);

    A.Material->Profile = MakeWoodProfile();
    B.Material->Profile = MakeWoodProfile();
    C.Material->Profile = MakeWoodProfile();
    Stone.Material->Profile = MakeStoneProfile();
    DryWood.Material->Profile = MakeWoodProfile();
    A.Material->Profile.Temperature_K = 700.f;
    B.Material->Profile.Temperature_K = B.Material->AmbientTemperatureK;
    C.Material->Profile.Temperature_K = C.Material->AmbientTemperatureK;
    Stone.Material->Profile.Temperature_K = Stone.Material->AmbientTemperatureK;
    DryWood.Material->Profile.Temperature_K = DryWood.Material->AmbientTemperatureK;
    DryWood.Material->RemainingFuelSeconds = 0.f;

    UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
    UMaterialContactReactions* Reactions = World->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("Thermal propagation subsystem exists"), Thermal)
        || !TestNotNull(TEXT("Contact reactions subsystem exists"), Reactions))
    {
        return false;
    }

    // One game step: physics feeds the contact graph, reactions consume it.
    auto StepGameTime = [&]()
    {
        FIContactStepPhysics(World, 0.25f);
        Thermal->PropagateHeat();
        Reactions->ProcessContacts();
    };

    Thermal->PropagateHeat();
    FIContactStepPhysics(World, 0.5f);

    StepGameTime();
    TestTrue(TEXT("Hot wood A ignites on first contact"), A.Material->bIsBurning);
    TestTrue(TEXT("Wood B ignites from its hot neighbour"), B.Material->bIsBurning);
    TestFalse(TEXT("Wood C out of A reach has not ignited yet"), C.Material->bIsBurning);
    TestFalse(TEXT("Stone next to hot wood does not ignite"), Stone.Material->bIsBurning);
    TestFalse(TEXT("Wood without fuel does not ignite"), DryWood.Material->bIsBurning);

    StepGameTime();
    TestTrue(TEXT("Wood C ignites through burning B on the next tick"), C.Material->bIsBurning);
    TestFalse(TEXT("Stone next to flames still does not ignite"), Stone.Material->bIsBurning);
    TestFalse(TEXT("Fuel-less wood next to flames still does not ignite"), DryWood.Material->bIsBurning);

    for (int32 Tick = 0; Tick < 40; ++Tick)
    {
        StepGameTime();
    }
    TestFalse(TEXT("A goes out once its fuel is spent"), A.Material->bIsBurning);
    TestFalse(TEXT("B goes out once its fuel is spent"), B.Material->bIsBurning);
    TestFalse(TEXT("C goes out once its fuel is spent"), C.Material->bIsBurning);
    TestFalse(TEXT("Spent wood A can never re-ignite"), A.Material->Profile.bIsFlammable);
    TestFalse(TEXT("Spent wood B can never re-ignite"), B.Material->Profile.bIsFlammable);
    TestFalse(TEXT("Spent wood C can never re-ignite"), C.Material->Profile.bIsFlammable);

    for (int32 Tick = 0; Tick < 10; ++Tick)
    {
        StepGameTime();
    }
    TestFalse(TEXT("No re-ignition without fuel"),
        A.Material->bIsBurning || B.Material->bIsBurning || C.Material->bIsBurning);

    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThermalExpansionPairTest, "Game.Materials.ExpansionPair",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThermalExpansionPairTest::RunTest(const FString&)
{
    FFITestWorld Fixture(TEXT("ExpansionPair"));
    auto* W = Fixture.Get();
    auto A = FIContactSpawnBox(W,FVector::ZeroVector,20.f,true);
    auto B = FIContactSpawnBox(W,FVector(60,0,0),40.f,true);
    for (auto* Body : {&A,&B})
    {
        Body->Actor->Tags.Add(TEXT("RuneCatalogBody"));
        Body->Material->Profile = MakeIronProfile();
        Body->Shape->SetEnableGravity(false);
        Body->Shape->SetLinearDamping(0.f);
    }
    const FVector Extent = A.Shape->Bounds.BoxExtent;
    float PreviousA=-1.f, PreviousB=-1.f;
    auto Advance = [&](float Rate)
    {
        ThermalExpansionContact::Resolve(A.Material,B.Material,-FVector::ForwardVector,
            PreviousA,PreviousB,.25f,Rate);
        auto* Scene=W->GetPhysicsScene();
        const FVector ZeroGravity=FVector::ZeroVector;
        constexpr float Step=1.f/60.f;
        Scene->SetUpForFrame(&ZeroGravity,Step,0.f,1.f,Step,1,false);
        Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame();
    };
    Advance(1.f);
    A.Material->ApplyVolumetricHeatEnergy(A.Material->GetMassKg() *
        A.Material->Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid)*200.f);
    Advance(1.f);
    const double VA=A.Shape->GetPhysicsLinearVelocity().X, VB=B.Shape->GetPhysicsLinearVelocity().X;
    TestTrue(TEXT("opposed motion"), VA<0. && VB>0.);
    TestTrue(TEXT("momentum conserved"), FMath::Abs(VA*A.Shape->GetMass()+VB*B.Shape->GetMass())<.001);
    TestNearlyEqual(TEXT("virtual expansion speed"),VB-VA,
        Extent.X*A.Material->Profile.ThermalExpansion_1perK*200./.25,.0001);
    TestTrue(TEXT("shape unchanged"), A.Shape->Bounds.BoxExtent.Equals(Extent));
    A.Shape->SetPhysicsLinearVelocity(FVector::ZeroVector);
    B.Shape->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Advance(1.f);
    TestTrue(TEXT("no repeated push"),A.Shape->GetPhysicsLinearVelocity().IsNearlyZero());
    A.Material->ApplyHeat(50.f);
    Advance(0.f); Advance(1.f);
    TestTrue(TEXT("no deferred impulse"),B.Shape->GetPhysicsLinearVelocity().IsNearlyZero());
    A.Material->Profile.Phase=EMaterialPhase::Liquid;
    A.Material->Profile.Temperature_K+=100.f;
    Advance(1.f);
    TestTrue(TEXT("melt cannot push as solid"),B.Shape->GetPhysicsLinearVelocity().IsNearlyZero());
    AddInfo(FString::Printf(TEXT("Expansion velocities %.6f %.6f cm/s"),VA,VB));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FThermalPairFreezeTest, "Game.Materials.ContactClock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FThermalPairFreezeTest::RunTest(const FString&)
{
    FFITestWorld Fixture(TEXT("ContactClock"));
    auto* W=Fixture.Get();
    auto A=FIContactSpawnBox(W,FVector::ZeroVector,20.f,false);
    auto B=FIContactSpawnBox(W,FVector(0,0,39),20.f,true);
    auto* Thermal=W->GetSubsystem<UThermalPropagationSubsystem>();
    auto* Clock=URunePhysicsComponent::AddToActor(A.Actor,EMaterialType::Stone,0.f);
    if (!Thermal || !Clock) { AddError(TEXT("missing solver")); return false; }
    A.Material->Profile=MakeIronProfile();
    B.Material->Profile=MakeIronProfile();
    A.Material->Profile.Temperature_K=800.f;
    B.Material->Profile.Temperature_K=300.f;
    A.Material->ApplyHeatEnergy(0.f);
    B.Material->ApplyHeatEnergy(0.f);
    const float First=A.Material->Profile.InternalEnergy_J;
    const float Second=B.Material->Profile.InternalEnergy_J;
    Clock->SetStellarField(-9.81f,293.f,.5f,0.f);
    Thermal->PropagateHeat();
    FIContactStepPhysics(W,.5f);
    Thermal->PropagateHeat();
    TestTrue(TEXT("real Chaos contact"),Thermal->GetContactEdges().Num()>0);
    TestEqual(TEXT("source held"),A.Material->Profile.InternalEnergy_J,First);
    TestEqual(TEXT("receiver held"),B.Material->Profile.InternalEnergy_J,Second);
    Clock->SetStellarField(-9.81f,293.f,.5f,1.f);
    FIContactStepPhysics(W,.25f);
    Thermal->PropagateHeat();
    TestTrue(TEXT("conduction resumes"),A.Material->Profile.InternalEnergy_J<First &&
        B.Material->Profile.InternalEnergy_J>Second);
    return true;
}
#endif
