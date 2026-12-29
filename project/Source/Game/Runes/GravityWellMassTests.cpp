#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Components/BoxComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/GravityWellActor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGravityWellMassAndExitTest, "Game.Runes.WellMassAndExit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FGravityWellMassAndExitTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("WellMassAndExit"));
    UWorld* W = Fixture.Get();
    auto* Scene = W ? W->GetPhysicsScene() : nullptr;
    if (!Scene) { AddError(TEXT("missing Chaos scene")); return false; }
    const FVector Origin(0.,0.,500.);
    const auto MakeBody = [&](double X, float MassKg) -> UBoxComponent*
    {
        auto* Owner = W->SpawnActor<AActor>();
        if (!Owner) { return nullptr; }
        auto* Body = NewObject<UBoxComponent>(Owner);
        Owner->SetRootComponent(Body);
        Body->SetMobility(EComponentMobility::Movable);
        Body->SetBoxExtent(FVector(10.));
        Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body->SetCollisionObjectType(ECC_PhysicsBody);
        Body->SetCollisionResponseToAllChannels(ECR_Block);
        Body->RegisterComponent();
        Owner->SetActorLocation(Origin + FVector(X,0.,0.));
        Body->SetEnableGravity(false);
        Body->SetLinearDamping(0.f);
        Body->SetAngularDamping(0.f);
        Body->SetSimulatePhysics(true);
        Body->SetMassOverrideInKg(NAME_None, MassKg, true);
        Body->WakeAllRigidBodies();
        return Body;
    };
    auto* Light = MakeBody(-1500., 2.f);
    auto* Heavy = MakeBody(1500., 2000.f);
    if (!Light || !Heavy || !Light->IsSimulatingPhysics() || !Heavy->IsSimulatingPhysics())
    {
        AddError(TEXT("expected two simulating bodies"));
        return false;
    }
    TestNearlyEqual(TEXT("light mass kg"), Light->GetMass(), 2.f, .001f);
    TestNearlyEqual(TEXT("heavy mass kg"), Heavy->GetMass(), 2000.f, .01f);
    auto* Well = AGravityWellActor::SpawnWell(W, Origin, 4000.f, 800.f, 8.f);
    if (!TestNotNull(TEXT("well spawned"), Well)) { return false; }
    if (!Well->HasActorBegunPlay()) { Well->DispatchBeginPlay(); }
    constexpr float Dt = 1.f / 60.f;
    const auto Step = [&]()
    {
        // Exactly one field impulse, then one real solver frame. A World
        // tick here would also tick the well and double-count its pull.
        Well->Tick(Dt);
        const FVector Gravity = FVector::ZeroVector;
        Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
        Scene->StartFrame();
        Scene->WaitPhysScenes();
        Scene->EndFrame();
        Scene->WaitSolverTasks();
    };
    const FVector V0Light = Light->GetPhysicsLinearVelocity();
    const FVector V0Heavy = Heavy->GetPhysicsLinearVelocity();
    Step();
    const FVector LightDelta = Light->GetPhysicsLinearVelocity() - V0Light;
    const FVector HeavyDelta = Heavy->GetPhysicsLinearVelocity() - V0Heavy;
    // At 15 m, 800 / 15^2 is below the 12 m/s^2 minimum. Both bodies
    // must gain 20 cm/s toward the origin irrespective of their mass.
    TestTrue(TEXT("light pulled toward center"), LightDelta.Equals(FVector(20,0,0), .01));
    TestTrue(TEXT("heavy pulled toward center"), HeavyDelta.Equals(FVector(-20,0,0), .01));
    TestTrue(TEXT("equal and opposite velocity increments"), (LightDelta + HeavyDelta).IsNearlyZero(.01));

    // Cross the boundary physically while still on the candidate list.
    // 3998 cm + (260 - 20) cm/s / 60 reaches 4002 cm in one step.
    Heavy->GetOwner()->SetActorLocation(Origin + FVector(3998,0,0), false, nullptr, ETeleportType::TeleportPhysics);
    Heavy->SetPhysicsLinearVelocity(FVector(260,0,0));
    Step();
    const FVector Exit = Heavy->GetComponentLocation();
    const FVector Coast = Heavy->GetPhysicsLinearVelocity();
    TestTrue(TEXT("last inward pull inside radius"), Coast.Equals(FVector(240,0,0), .01));
    TestTrue(TEXT("body crosses 4000 cm"), Exit.X > 4000.);
    Step();
    TestTrue(TEXT("no stale pull on first outside step"), Heavy->GetPhysicsLinearVelocity().Equals(Coast, .01));
    for (int32 I = 0; I < 32; ++I) { Step(); }
    TestTrue(TEXT("outside body coasts through regather"), Heavy->GetPhysicsLinearVelocity().Equals(Coast, .01)
        && Heavy->GetComponentLocation().X > Exit.X + 100.);
    TestTrue(TEXT("well still pulling in-range control"), IsValid(Well) && Light->GetPhysicsLinearVelocity().X > 600.);
    TestTrue(TEXT("exiting body remains active"), IsValid(Heavy->GetOwner()) && !Heavy->GetOwner()->IsHidden()
        && Heavy->IsSimulatingPhysics() && Heavy->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
    AddInfo(FString::Printf(TEXT("Well delta cm/s light=%.3f heavy=%.3f exit=%.3f cm coast=%.3f final=%.3f"),
        LightDelta.X, HeavyDelta.X, Exit.X, Coast.X, Heavy->GetPhysicsLinearVelocity().X));
    return true;
}
#endif
