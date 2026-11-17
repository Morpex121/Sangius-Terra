#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsF3MomentumTest,
    "Game.Runes.Physics.F3_Momentum",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsF3MomentumTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("m to cm boundary"), FMath::IsNearlyEqual(RunePhysicsTuning::MetersToUECm(2.0f), 200.0f, 1e-6f));
    TestTrue(TEXT("UE impulse to SI"), FMath::IsNearlyEqual(RunePhysicsTuning::UEImpulseToSI(250.0f), 2.5f, 1e-6f));

    const FRuneMomentumDiagnostics Requested = FRuneMomentumDiagnostics::RequestedSimulatedMass(4.0f, FVector(3.0f, 0.0f, 0.0f));
    TestTrue(TEXT("requested mass finite"), Requested.IsFiniteNonNegative());
    TestTrue(TEXT("requested mass known"), Requested.bMassKnown);
    TestFalse(TEXT("async applied delta not claimed"), Requested.bAppliedDeltaKnown);

    const FRuneMomentumDiagnostics Delta = FRuneMomentumDiagnostics::FromSimulatedMass(4.0f, FVector(3.0f, 0.0f, 0.0f), FVector(2.0f, 0.0f, 0.0f));
    TestTrue(TEXT("delta-p=m*delta-v"), FMath::IsNearlyEqual(Delta.DeltaMomentumKgMs.X, 8.0f, 1e-6f));
    const FRuneMomentumDiagnostics Absolute = FRuneMomentumDiagnostics::FromMassAndVelocity(4.0f, FVector(3.0f, 0.0f, 0.0f));
    TestTrue(TEXT("p=m*v"), FMath::IsNearlyEqual(Absolute.LinearMomentumKgMs.X, 12.0f, 1e-6f));

    const FRuneMomentumDiagnostics Gravity = FRuneMomentumDiagnostics::Gravity(5.0f, FVector(0.0f, 0.0f, -2.0f), 0.5f);
    TestTrue(TEXT("gravity impulse finite"), Gravity.IsFiniteNonNegative());
    TestTrue(TEXT("gravity m*dg*dt"), FMath::IsNearlyEqual(Gravity.GravityImpulseKgMs.Z, -5.0f, 1e-6f));

    const FRuneMomentumDiagnostics Character = FRuneMomentumDiagnostics::UnknownKinematic(FVector(1.0f, 2.0f, 3.0f));
    const FRuneMomentumDiagnostics UnknownGravity = FRuneMomentumDiagnostics::UnknownGravity(FVector(0.0f, 0.0f, -2.0f));
    TestTrue(TEXT("kinematic observation finite"), Character.bFiniteObservation);
    TestTrue(TEXT("unknown gravity observation finite"), UnknownGravity.bFiniteObservation);
    TestFalse(TEXT("unknown gravity mass explicitly unknown"), UnknownGravity.bMassKnown);
    TestFalse(TEXT("kinematic mass explicitly unknown"), Character.bMassKnown);
    TestFalse(TEXT("kinematic applied momentum unavailable"), Character.bAppliedDeltaKnown);
    TestTrue(TEXT("angular seam marked not implemented"), Character.bAngularNotImplemented);

    const FRuneMomentumDiagnostics InvalidMass = FRuneMomentumDiagnostics::FromMassAndVelocity(-1.0f, FVector::ZeroVector);
    TestFalse(TEXT("negative mass rejected"), InvalidMass.IsFiniteNonNegative());
    const FRuneMomentumDiagnostics InvalidTime = FRuneMomentumDiagnostics::Gravity(1.0f, FVector::ZeroVector, -1.0f);
    TestFalse(TEXT("negative time rejected"), InvalidTime.IsFiniteNonNegative());
    return true;
}
