#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/SliceRouter.h"
#include "Runes/RunePhysicsWorldSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraPhaseMechanics, "Game.Terrain.PhaseMechanics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraPhaseMechanics::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraPhaseMechanics"));
    auto* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    AActor *Copper = nullptr, *Tree = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("TerraTarget"))) continue;
        if (It->ActorHasTag(TEXT("Copper"))) Copper = *It;
        if (It->ActorHasTag(TEXT("Acacia"))) Tree = *It;
    }
    auto* Solver = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Copper || !Tree || !Solver) { AddError(TEXT("missing grove")); return false; }
    const int32 Count = Solver->GetRegisteredComponentCount();
    for (AActor* Body : {Copper,Tree})
    {
        auto* S = Body->FindComponentByClass<UMaterialStateComponent>();
        if (!S || !SliceRouter::IsProcedural(Body)) { AddError(TEXT("missing physical target")); return false; }
        auto& P = S->Profile;
        S->ApplyVolumetricHeatEnergy(0.f);
        const float Initial = P.InternalEnergy_J;
        const float Mass = S->GetMassKg();
        const float Start = Mass * P.MeltingPoint_K * P.GetSpecificHeatForPhase(EMaterialPhase::Solid);
        const float End = Start + Mass * P.LatentHeatFusion_JPerKg;
        if (Body == Copper)
        {
            S->ApplyVolumetricHeatEnergy((Start+End)*.5f - Initial);
            TestNearlyEqual(TEXT("partial copper"),P.SolidFraction,.5f,.001f);
            TestFalse(TEXT("bulk heating has no stress"),S->EvaluateThermalShock());
            S->SurfaceTemperatureK += 200.f;
            TestTrue(TEXT("solid network carries thermal stress"),S->EvaluateThermalShock());
        }
        S->ApplyHeatEnergy(End * 1.05f - P.InternalEnergy_J);
        TestTrue(TEXT("melt or decomposition"), P.Phase == (Body==Copper ? EMaterialPhase::Liquid : EMaterialPhase::Gas));
        TestFalse(TEXT("clears previous fracture decision"),S->bThermalShock);
        TestEqual(TEXT("no solid tensile stress"),S->GetThermalShockStressPa(),0.f);
        TestFalse(TEXT("no solid fracture"),S->ShouldFracture(P.FractureThreshold+100.f));
        const float Hot = P.InternalEnergy_J;
        TestFalse(TEXT("cannot slice"),SliceRouter::TrySlice(Body,Body->GetActorLocation(),FVector::UpVector,11.f));
        TestFalse(TEXT("cannot impact-break"),SliceRouter::TryImpact(Body,FVector::UpVector));
        TestTrue(TEXT("preserves source"), !Body->IsHidden() && S->IsRegistered() && SliceRouter::IsProcedural(Body));
        TestEqual(TEXT("no children"),Solver->GetRegisteredComponentCount(),Count);
        TestEqual(TEXT("no energy cost"),P.InternalEnergy_J,Hot);
        AddInfo(FString::Printf(TEXT("Phase guard %s T=%.2f K solid=%.3f"),*P.MaterialName.ToString(),P.Temperature_K,P.SolidFraction));
        if (Body==Copper)
        {
            S->ApplyHeatEnergy(Initial-Hot);
            TestTrue(TEXT("re-solidified"),P.Phase==EMaterialPhase::Solid && P.SolidFraction==1.f);
        }
    }
    TestTrue(TEXT("same copper cuts after cooling"),SliceRouter::TrySlice(Copper,Copper->GetActorLocation(),FVector::UpVector,11.f));
    return true;
}
#endif
