#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainLabGameMode.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceMaterialMemoryTest, "Game.Levels.SliceMaterialMemory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceMaterialMemoryTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("SliceMaterialMemory"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    AActor* Copper = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
        if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(TEXT("Copper"))) Copper = *It;
    auto* Solver = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Copper || !Solver) { AddError(TEXT("missing copper or solver")); return false; }
    auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
    if (!State || !Rune) { AddError(TEXT("incomplete body")); return false; }
    auto& Mat = State->Profile;
    const float Mass = State->GetMassKg();
    State->ApplyVolumetricHeatEnergy(0.f);
    const float Target = Mass * (Mat.GetSpecificHeatForPhase(EMaterialPhase::Solid) * Mat.MeltingPoint_K
        + .5f * Mat.LatentHeatFusion_JPerKg);
    State->ApplyVolumetricHeatEnergy(Target - Mat.InternalEnergy_J);
    if (!TestNearlyEqual(TEXT("half melted"), Mat.SolidFraction, .5f, .001f)) return false;
    State->SurfaceTemperatureK += 2.f;
    Mat.OxidationLevel = .23f;
    Mat.ElectricalConductivity *= .91f;
    Mat.MagnetizationLevel = .13f;
    Rune->ApplyContactChargeDelta(8.f);
    const int32 Count = Solver->GetRegisteredComponentCount();
    MaterialLabSliceBody::FSliceCutLedger Ledger;
    TArray<AActor*> Pieces;
    if (!TestTrue(TEXT("cut"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(),
        FVector::UpVector, 11.f, &Ledger, &Pieces))) return false;
    TestFalse(TEXT("retired thermal source"), State->IsRegistered());
    TestEqual(TEXT("active solver count"), Solver->GetRegisteredComponentCount(),Count-1+Pieces.Num());
    double LiveJ = 0., LiveQ = 0.;
    AActor* Half = nullptr;
    auto CheckMaterial = [&](AActor* Body)
    {
        auto* Child = Body->FindComponentByClass<UMaterialStateComponent>();
        auto* Physics = Body->FindComponentByClass<URunePhysicsComponent>();
        if (!Child || !Physics) { AddError(TEXT("missing child components")); return; }
        TestTrue(TEXT("registered material and field eligibility"), Child->IsRegistered() && Body->ActorHasTag(TEXT("RuneCatalogBody")));
        TestTrue(TEXT("live thermal nodes"), Child->bThermalNodesInitialized);
        TestNearlyEqual(TEXT("thermal gradient"), Child->SurfaceTemperatureK-Child->CoreTemperatureK, 2.f,.01f);
        TestNearlyEqual(TEXT("phase fraction"), Child->Profile.SolidFraction, Mat.SolidFraction,.001f);
        TestEqual(TEXT("oxidation"), Child->Profile.OxidationLevel, Mat.OxidationLevel);
        TestEqual(TEXT("conductivity"), Child->Profile.ElectricalConductivity, Mat.ElectricalConductivity);
        TestEqual(TEXT("magnetization"), Child->Profile.MagnetizationLevel, Mat.MagnetizationLevel);
        LiveJ += Child->Profile.InternalEnergy_J;
        LiveQ += Physics->GetStoredCharge();
    };
    for (AActor* Body : Pieces)
    {
        CheckMaterial(Body);
        if (!Body->ActorHasTag(TEXT("SliceKerfChip"))) Half = Body;
    }
    const double DustShare = Ledger.MDustKg / Mass;
    TestTrue(TEXT("energy incl. homogeneous dust"), FMath::Abs(LiveJ + DustShare*Target - Target) < Target*1.e-5);
    TestTrue(TEXT("charge incl. homogeneous dust"), FMath::Abs(LiveQ + DustShare*8. - 8.) < .001);
    AddInfo(FString::Printf(TEXT("Copper pieces=%d energy=%.2f J live=%.2f J dust=%.2f J charge=%.6f"), Pieces.Num(),Target,LiveJ,DustShare*Target,LiveQ));
    if (!Half || !TestTrue(TEXT("impact"), SliceRouter::TryImpact(Half,FVector::UpVector))) return false;
    TestFalse(TEXT("retired impact source"),Half->FindComponentByClass<UMaterialStateComponent>()->IsRegistered());
    int32 ImpactCount = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
        if (It->ActorHasTag(TEXT("SliceImpactPiece")) && !It->IsHidden()) { CheckMaterial(*It); ++ImpactCount; }
    TestEqual(TEXT("impact children"),ImpactCount,2);
    return true;
}
#endif
