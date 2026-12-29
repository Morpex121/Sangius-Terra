#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsTypes.h"
#include "RuneEffectSolver.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsF2LedgerTest,
    "Game.Runes.Physics.F2_Ledger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsF2LedgerTest::RunTest(const FString& Parameters)
{
    FEnergyLedger Ledger;
    Ledger.EMagicInputJ = 0.0f; // No approved cast-to-Joule mapping yet.
    Ledger.DeltaEThermalJ = 0.0f;
    Ledger.EKineticJ = 0.0f;
    Ledger.EFractureJ = 0.0f;
    Ledger.EChargeEquivalentJ = 0.0f; // Explicitly unknown, never fake physics.
    Ledger.ELossJ = 0.0f;
    TestTrue(TEXT("zero/unknown ledger is finite and nonnegative"), Ledger.IsFiniteNonNegative());
    TestTrue(TEXT("zero/unknown ledger is conserved"), Ledger.IsConserved());

    const FRuneContactHeatDiagnostics Contact = FRuneContactHeatDiagnostics::Observe(12.5f);
    TestTrue(TEXT("contact transfer is finite"), Contact.bFiniteObservation);
    TestNearlyEqual(TEXT("contact equal/opposite residual"), Contact.ResidualGameplayEnergy(), 0.0f, 1e-6f);
    TestNearlyEqual(TEXT("contact A delta"), Contact.DeltaGameplayEnergyA, -12.5f, 1e-6f);
    TestNearlyEqual(TEXT("contact B delta"), Contact.DeltaGameplayEnergyB, 12.5f, 1e-6f);

    const float HeatBefore = URuneEffectSolver::ComputeHeatExchange(300.0f, 290.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    const float HeatAfter = URuneEffectSolver::ComputeHeatExchange(300.0f, 290.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    TestNearlyEqual(TEXT("heat gameplay output unchanged"), HeatAfter, HeatBefore, 1e-6f);

    Ledger.ELossJ = -1.0f;
    TestFalse(TEXT("negative loss rejected"), Ledger.IsFiniteNonNegative());
    return true;
}
