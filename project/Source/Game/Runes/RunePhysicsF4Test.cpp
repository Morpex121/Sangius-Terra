#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsF4FractureSnapshotTest,
    "Game.Runes.Physics.F4_FractureSnapshot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsF4FractureSnapshotTest::RunTest(const FString& Parameters)
{
    FRunePhysicsProfile Profile = FRunePhysicsProfile::FromMaterial(EMaterialType::Stone, 0.0f);
    Profile.DensityKgPerM3 = 2000.0f;

    const FRuneFractureSnapshot Snapshot = FRuneFractureSnapshot::Build(
        Profile, FVector(50.0f), 27, 30.0f, 100.0f, 160.0f);
    // CellSizeCm is the full 30 cm edge; geometry is SI-converted by Resolve: 0.3^3 m3.
    const float ExpectedCellVolume = 0.3f * 0.3f * 0.3f;
    TestTrue(TEXT("27-cell snapshot finite"), Snapshot.IsFiniteNonNegative());
    TestEqual(TEXT("canonical cell count"), Snapshot.CellCount, 27);
    TestNearlyEqual(TEXT("cell cube volume m3"), Snapshot.CellVolumeM3, ExpectedCellVolume, 1e-8f);
    // Mass is SI-derived in float precision; use a 1e-3 kg tolerance for this assertion.
    TestNearlyEqual(TEXT("cell mass kg"), Snapshot.CellMassKg, ExpectedCellVolume * 2000.0f, 1e-3f);
    TestNearlyEqual(TEXT("aggregate intact volume m3"), Snapshot.AggregateVolumeM3, 1.0f, 1e-8f);
    TestNearlyEqual(TEXT("aggregate intact mass kg"), Snapshot.AggregateMassKg, 2000.0f, 1e-4f);
    TestNearlyEqual(TEXT("total 27-cell mass"), Snapshot.TotalCellMassKg, Snapshot.CellMassKg * 27.0f, 1e-5f);
    TestNearlyEqual(TEXT("total cell mass kg"), Snapshot.TotalCellMassKg, 1458.0f, 1e-3f);
    TestTrue(TEXT("mass known"), Snapshot.bMassKnown && Snapshot.bCellMassKnown);
    TestTrue(TEXT("mass conservation remains unknown"), Snapshot.bMassConservationUnknown);
    TestTrue(TEXT("cell coverage gap is explicit"), Snapshot.bCellCoverageGap);
    TestNearlyEqual(TEXT("allocated energy is report-only min"), Snapshot.AllocatedFractureEnergyJ, 100.0f, 1e-6f);
    TestNearlyEqual(TEXT("energy loss diagnostic"), Snapshot.FractureEnergyLossJ, 60.0f, 1e-6f);
    TestTrue(TEXT("aggregate momentum remains unknown"), Snapshot.bAggregateMomentumUnknown);
    TestTrue(TEXT("angular momentum remains not implemented"), Snapshot.bAngularMomentumNotImplemented);

    const FRuneFractureSnapshot UnknownEnergy = FRuneFractureSnapshot::Build(
        Profile, FVector(50.0f), 27, 30.0f, -1.0f, 0.0f);
    TestFalse(TEXT("invalid required energy is not known"), UnknownEnergy.bRequiredEnergyKnown);
    TestFalse(TEXT("invalid energy observation is not finite"), UnknownEnergy.bFiniteObservation);
    return true;
}
