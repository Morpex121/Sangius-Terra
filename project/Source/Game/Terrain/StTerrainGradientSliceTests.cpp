#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/SliceRouter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainGradientSliceTest, "Game.Terrain.GradientSlice",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainGradientSliceTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraGradientSlice"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    auto* Coordinator = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Mode || !Coordinator) { AddError(TEXT("Missing TerraLab mode or coordinator")); return false; }
    Mode->StartPlay();
    Mode->Tick(.26f);
    Mode->Tick(.26f);
    AActor* Granite = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(TEXT("Granite")))
        {
            Granite = *It;
            break;
        }
    }
    if (!TestTrue(TEXT("Registered TerraLab granite"), SliceRouter::IsProcedural(Granite))) { return false; }
    auto* State = Granite->FindComponentByClass<UMaterialStateComponent>();
    auto* Physics = Granite->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Granite->GetRootComponent());
    if (!State || !Physics || !Root) { AddError(TEXT("Granite components missing")); return false; }

    // One closed energy cycle on the actual catalog profile. Both pulses
    // are equal in joules. Only the spatial distribution changes.
    State->ApplyHeatEnergy(0.f);
    State->UpdateThermalNodes(.016f);
    const auto& Profile = State->Profile;
    const float Mass = State->GetMassKg();
    const float StartJ = Profile.InternalEnergy_J;
    const float StartK = Profile.Temperature_K;
    const float PulseJ = Mass * (Profile.EnthalpyJPerKgAtTemperature(StartK + 240.f)
        - Profile.EnthalpyJPerKgAtTemperature(StartK));
    TestTrue(TEXT("Solid catalog granite"), Profile.MaterialName == TEXT("Granite")
        && State->GetPhase() == EMaterialPhase::Solid && Profile.GetTensileStrengthPa() > 0.f
        && Mass > 0.f && StartJ > 0.f && PulseJ > 0.f);
    const float Dt = RunePhysicsTuning::FixedStepSeconds;
    State->ApplyVolumetricHeatEnergy(PulseJ);
    State->UpdateThermalNodes(.25f);
    TestNearlyEqual(TEXT("Bulk reaches requested temperature"), Profile.Temperature_K, StartK + 240.f, .01f);
    TestNearlyEqual(TEXT("Uniformly heated surface"), State->SurfaceTemperatureK, Profile.Temperature_K, .01f);
    TestNearlyEqual(TEXT("Uniformly heated core"), State->CoreTemperatureK, Profile.Temperature_K, .01f);
    TestFalse(TEXT("Uniform heating gives no shock"), State->bThermalShock);
    TestEqual(TEXT("Zero stress under uniform heating"), State->GetThermalShockStressPa(), 0.f);
    Coordinator->Tick(Dt);
    TestTrue(TEXT("Hot body holds"), !Physics->IsImpactFractured() && !Granite->IsHidden()
        && Root->IsSimulatingPhysics() && SliceRouter::IsProcedural(Granite));

    State->ApplyHeatEnergy(-PulseJ);
    const float BeforeNodesJ = Profile.InternalEnergy_J;
    for (int32 I = 0; I < 4; ++I) { State->UpdateThermalNodes(.25f); }
    TestEqual(TEXT("Thermal nodes add no energy"), Profile.InternalEnergy_J, BeforeNodesJ);
    TestTrue(TEXT("Heat cycle closes"), FMath::Abs(BeforeNodesJ - StartJ) <= StartJ * 1.e-6f);
    TestNearlyEqual(TEXT("Bulk returns to initial temperature"), Profile.Temperature_K, StartK, .01f);
    const float SurfaceK = State->SurfaceTemperatureK;
    const float CoreK = State->CoreTemperatureK;
    const float Stress = State->GetThermalShockStressPa();
    TestTrue(TEXT("Surface cooling exceeds granite tensile stress"), SurfaceK < CoreK
        && Stress > Profile.GetTensileStrengthPa() && State->bThermalShock);
    TestFalse(TEXT("Gradient decision alone has not retired source"), Granite->IsHidden());

    // Consume the decision on exactly one production fixed step and check
    // children at birth, before gravity or further thermal ticks act on them.
    Coordinator->Tick(Dt);
    TestTrue(TEXT("Gradient fracture retires the original body"), Physics->IsImpactFractured()
        && Granite->IsHidden() && !Root->IsSimulatingPhysics() && !Root->IsCollisionEnabled()
        && !SliceRouter::IsProcedural(Granite));
    int32 Parts = 0;
    double BornKg = 0., BornJ = 0., AllocatedJ = 0.;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsA<ARuneVoxelBlock>() || It->ActorHasTag(TEXT("SliceKerfChip")))
        {
            AddError(TEXT("Unexpected voxel or kerf chip in gradient fracture"));
        }
        if (!It->ActorHasTag(TEXT("SliceImpactPiece"))) { continue; }
        ++Parts;
        auto* Child = It->FindComponentByClass<UMaterialStateComponent>();
        auto* Piece = It->FindComponentByClass<USlicePieceComponent>();
        auto* Body = Cast<UPrimitiveComponent>(It->GetRootComponent());
        if (!Child || !Piece || !Body) { AddError(TEXT("Incomplete SLICE child")); return false; }
        TestTrue(TEXT("Live physical granite piece"), !It->IsHidden() && SliceRouter::IsProcedural(*It)
            && Body->IsSimulatingPhysics() && Body->IsCollisionEnabled() && Child->GetMassKg() > 0.f
            && Child->Profile.MaterialName == TEXT("Granite") && It->FindComponentByClass<URunePhysicsComponent>());
        TestTrue(TEXT("Thermal nodes inherited"), Child->bThermalNodesInitialized);
        TestNearlyEqual(TEXT("Surface inherited"), Child->SurfaceTemperatureK, SurfaceK, .01f);
        TestNearlyEqual(TEXT("Core inherited"), Child->CoreTemperatureK, CoreK, .01f);
        TestNearlyEqual(TEXT("Bulk inherited"), Child->Profile.Temperature_K, StartK, .01f);
        BornKg += Child->GetMassKg();
        BornJ += Child->Profile.InternalEnergy_J;
        AllocatedJ += Piece->EnergyJ;
    }
    TestEqual(TEXT("Two SLICE impact pieces"), Parts, 2);
    TestTrue(TEXT("No kerf loss"), FMath::Abs(BornKg - Mass) <= Mass * 1.e-6);
    TestTrue(TEXT("Allocated energy closes"), FMath::Abs(AllocatedJ - BeforeNodesJ) <= BeforeNodesJ * 1.e-6);
    TestTrue(TEXT("Live enthalpies close"), FMath::Abs(BornJ - BeforeNodesJ) <= BeforeNodesJ * 1.e-6);
    AddInfo(FString::Printf(TEXT("Granite surface/core %.2f/%.2f K stress=%.3f MPa pieces=%d kg %.6f->%.6f J %.2f->%.2f"),
        SurfaceK, CoreK, Stress * 1.e-6f, Parts, Mass, BornKg, BeforeNodesJ, BornJ));
    return true;
}
#endif
