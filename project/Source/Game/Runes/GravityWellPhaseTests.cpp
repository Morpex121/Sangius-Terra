#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Materials/MaterialStateComponent.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneWellPhaseClock,"Game.Runes.WellPhaseClock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneWellPhaseClock::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("RuneWellPhaseClock"));
    UWorld* W=Fixture.Get();
    auto* Target=W->SpawnActor<AActor>();
    CreatureFightFixture::AnchorLocation(Target,FVector::ZeroVector);
    auto* M=NewObject<UMaterialStateComponent>(Target);
    M->Profile=MakeIronProfile();
    M->MassKg=2.f;
    M->RegisterComponent();
    auto* P=URunePhysicsComponent::AddToActor(Target,EMaterialType::Metal,0.f);
    auto& Bulk=M->Profile;
    const float Cp=Bulk.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    Bulk.LatentHeatFusion_JPerKg=250000.f;
    Bulk.InternalEnergy_J=M->MassKg*(Cp*Bulk.MeltingPoint_K+.5f*Bulk.LatentHeatFusion_JPerKg);
    M->ApplyHeatEnergy(0.f);
    const float Initial=Bulk.InternalEnergy_J;
    TestNearlyEqual(TEXT("partial melt"),Bulk.SolidFraction,.5f,.001f);
    auto* Well=AGravityWellActor::SpawnWell(W,FVector::ZeroVector,
        RunePhysicsTuning::CosmicRadiusUU(10.f),2500.f,8.f,FString(),1);
    if (!TestNotNull(TEXT("star well"),Well)) return false;
    if (!Well->HasActorBegunPlay()) Well->DispatchBeginPlay();
    P->SetStellarField(-9.81f,293.f,.5f,0.f);
    Well->Tick(.1f);
    TestEqual(TEXT("no heating at zero time"),Bulk.InternalEnergy_J,Initial);
    P->SetStellarField(-9.81f,293.f,.5f,.5f);
    Well->Tick(.1f);
    TestNearlyEqual(TEXT("half speed latent heat"),Bulk.InternalEnergy_J-Initial,M->MassKg*Cp*10.f,1.f);
    TestNearlyEqual(TEXT("melt plateau held"),Bulk.Temperature_K,Bulk.MeltingPoint_K,.01f);
    TestTrue(TEXT("liquid fraction grew"),Bulk.SolidFraction<.5f && Bulk.SolidFraction>0.f);
    const float After=Bulk.InternalEnergy_J;
    Target->SetActorHiddenInGame(true);
    Well->Tick(.1f);
    TestEqual(TEXT("hidden source cannot absorb heat"),Bulk.InternalEnergy_J,After);
    return true;
}
#endif
