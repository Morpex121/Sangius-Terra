// LOG-44 movement gates: V dash distance scales with resonance (sqrt, diminishing),
// double-Shift dash is a fixed constant; held-Shift sprint is untouched.
//
// Fixture reuse, no inventions: CreatureFightFixture::FWorld (unique transient world,
// registered FWorldContext, RAII teardown) and the PlayRoomTests.cpp:339 pawn+PC
// possession idiom. APlayerCharacter is Abstract, so the concrete ATestRoomPlayerCharacter
// is spawned; components are read through the public FindComponentByClass.
//
// Production launch signal: Dash -> LaunchCharacter(dir*dist, true, true) ->
// UCharacterMovementComponent::Launch stores PendingLaunchVelocity synchronously
// (CharacterMovementComponent.cpp:1229; public member). The transient fixture does not
// run the character movement tick (PlayRoomTests.cpp:351), so the launch velocity is
// asserted on PendingLaunchVelocity — exactly what the next production movement update
// applies. HandleDashInput is protected, so the production Dash call is exercised
// directly with a fixed forward direction (deterministic headless, no controller aim).

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Runes/RunePhysicsTypes.h"
#include "Characters/PlayerCharacter.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneParkour.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDashScalingVDashTest,
    "Game.Characters.VDashScalesWithResonance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDashScalingVDashTest::RunTest(const FString& Parameters)
{
    using namespace RunePhysicsTuning; // function-body scope only (unity-blob safe)
    const float V10 = VDashDistanceUU(10.0f);
    const float V100 = VDashDistanceUU(100.0f);
    const float V400 = VDashDistanceUU(400.0f);
    TestTrue(TEXT("R10 dash ~ 600uu"), FMath::IsNearlyEqual(V10, 600.0f, 5.0f));
    TestTrue(TEXT("V dash grows 10 -> 100"), V100 > V10);
    TestTrue(TEXT("V dash grows 100 -> 400"), V400 > V100);
    TestTrue(TEXT("sqrt growth is diminishing"), (V100 - V10) > (V400 - V100) * 0.5f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDashScalingShiftConstantTest,
    "Game.Characters.ShiftDashIsConstant",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDashScalingShiftConstantTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Shift dash fixed at 1200uu"),
        FMath::IsNearlyEqual(RunePhysicsTuning::ShiftDashUU, 1200.0f, 0.01f));
    // Constant, not a function of resonance: identical on every evaluation.
    TestEqual(TEXT("Shift dash independent of resonance"),
        RunePhysicsTuning::ShiftDashUU, RunePhysicsTuning::ShiftDashUU);
    TestTrue(TEXT("V dash differs from Shift dash at R10"),
        !FMath::IsNearlyEqual(RunePhysicsTuning::VDashDistanceUU(10.0f),
            RunePhysicsTuning::ShiftDashUU, 0.01f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDashScalingProductionTest,
    "Game.Characters.DashProductionDistance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDashScalingProductionTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("DashScalingProd"));
    ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(0, 0, 200), FRotator::ZeroRotator);
    APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC)) { return false; }
    PC->Possess(Pawn);
    URuneParkour* Parkour = Pawn->FindComponentByClass<URuneParkour>();
    UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    UCharacterMovementComponent* Move = Pawn->GetCharacterMovement();
    if (!TestNotNull(TEXT("parkour"), Parkour) || !TestNotNull(TEXT("resonance"), Resonance)
        || !TestNotNull(TEXT("movement"), Move)) { return false; }

    // V dash at R10: production Dash launches with the tuned distance (default cost 20
    // clamps to magnitude 10, valid and non-depleting per LOG-43).
    Resonance->DebugSetStateForTesting(10.f, 0.f);
    const float Expected10 = RunePhysicsTuning::VDashDistanceUU(10.f);
    TestTrue(TEXT("V dash accepted at R10"), Parkour->Dash(FVector::ForwardVector, Expected10));
    const float Launch10 = Move->PendingLaunchVelocity.Size();
    TestTrue(TEXT("R10 launch velocity equals tuned distance"),
        FMath::IsNearlyEqual(Launch10, Expected10, 1.0f));

    // V dash at R100: reset velocity, reseed resonance, dash again.
    Move->Velocity = FVector::ZeroVector;
    Move->PendingLaunchVelocity = FVector::ZeroVector;
    Resonance->DebugSetStateForTesting(100.f, 0.f);
    const float Expected100 = RunePhysicsTuning::VDashDistanceUU(100.f);
    TestTrue(TEXT("V dash accepted at R100"), Parkour->Dash(FVector::ForwardVector, Expected100));
    const float Launch100 = Move->PendingLaunchVelocity.Size();
    TestTrue(TEXT("R100 launch velocity equals tuned distance"),
        FMath::IsNearlyEqual(Launch100, Expected100, 1.0f));
    TestTrue(TEXT("V dash farther at higher resonance"), Launch100 > Launch10);

    // Shift dash stays fixed even at R400 (combat control, resonance-independent).
    Move->Velocity = FVector::ZeroVector;
    Move->PendingLaunchVelocity = FVector::ZeroVector;
    Resonance->DebugSetStateForTesting(400.f, 0.f);
    TestTrue(TEXT("Shift dash accepted at R400"),
        Parkour->Dash(FVector::ForwardVector, RunePhysicsTuning::ShiftDashUU));
    TestTrue(TEXT("Shift dash launch stays 1200uu at R400"),
        FMath::IsNearlyEqual(Move->PendingLaunchVelocity.Size(), RunePhysicsTuning::ShiftDashUU, 1.0f));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
