#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsF1ContractTest,
    "Game.Runes.Physics.F1_Contracts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsF1ContractTest::RunTest(const FString& Parameters)
{
    TestNearlyEqual(TEXT("m to cm"), RunePhysicsTuning::MetersToUECm(1.0f), 100.0f, 1e-6f);
    TestNearlyEqual(TEXT("cm to m"), RunePhysicsTuning::UECmToMeters(100.0f), 1.0f, 1e-6f);
    TestNearlyEqual(TEXT("m/s to cm/s"), RunePhysicsTuning::MetersPerSecondToUECmPerSecond(3.0f), 300.0f, 1e-6f);

    const FRuneBodyGeometry Body = FRuneBodyGeometry::Resolve(FVector(100.0f, 200.0f, 50.0f), 1000.0f);
    TestTrue(TEXT("geometry finite/nonnegative"), Body.IsFiniteNonNegative());
    TestNearlyEqual(TEXT("volume rhoV volume"), Body.VolumeM3, 1.0f, 1e-6f);
    TestNearlyEqual(TEXT("mass rhoV"), Body.MassKg, 1000.0f, 1e-3f);

    const FRuneBodyGeometry Override = FRuneBodyGeometry::Resolve(FVector::ZeroVector, 500.0f, 2.0f);
    TestTrue(TEXT("override selected"), Override.bUsedVolumeOverride);
    TestNearlyEqual(TEXT("override mass"), Override.MassKg, 1000.0f, 1e-3f);
    TestTrue(TEXT("invalid inputs use fallback diagnostic"), FRuneBodyGeometry::Resolve(FVector::ZeroVector, 0.0f).bUsedSafeFallback);

    FEnergyLedger Ledger;
    Ledger.EMagicInputJ = 100.0f;
    Ledger.DeltaEThermalJ = 25.0f;
    Ledger.EKineticJ = 25.0f;
    Ledger.EFractureJ = 10.0f;
    Ledger.EChargeEquivalentJ = 5.0f;
    Ledger.ELossJ = 35.0f;
    TestTrue(TEXT("ledger finite/nonnegative"), Ledger.IsFiniteNonNegative());
    TestNearlyEqual(TEXT("ledger residual"), Ledger.ConservationResidualJ(), 0.0f, 1e-3f);
    TestTrue(TEXT("ledger conserved"), Ledger.IsConserved());

    Ledger.ELossJ = -1.0f;
    TestFalse(TEXT("negative loss rejected"), Ledger.IsFiniteNonNegative());
    return true;
}
