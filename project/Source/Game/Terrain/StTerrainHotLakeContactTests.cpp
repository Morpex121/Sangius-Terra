#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainHotLakeContact, "Game.Terrain.HotLakeContact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainHotLakeContact::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraHotLake"));
    auto* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("mode"),Mode)) return false;
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    auto* Lake = Mode->GetLakeVolume();
    auto* Bridge = URuneShallowWaterSubsystem::Get(W);
    AActor* Rock = nullptr;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->ActorHasTag(TEXT("RuneCatalogBody")) && It->ActorHasTag(TEXT("Granite"))) Rock = *It;
    }
    if (!Lake || !Bridge || !Rock) { AddError(TEXT("missing catalog rock or lake")); return false; }
    auto* Hot = Rock->FindComponentByClass<UMaterialStateComponent>();
    auto* Water = Lake->FindComponentByClass<UMaterialStateComponent>();
    auto* A = Rock->FindComponentByClass<URunePhysicsComponent>();
    auto* B = Lake->FindComponentByClass<URunePhysicsComponent>();
    if (!Hot || !Water || !A || !B) { AddError(TEXT("missing thermal components")); return false; }
    const FBox Bounds = Bridge->SphCore().GetVolume().Bounds;
    Hot->ApplyHeat(1200.f-Hot->Profile.Temperature_K);
    const double Start = Hot->Profile.InternalEnergy_J;
    const float InitialK = Hot->Profile.Temperature_K;
    const float Step = 1.f/60.f;
    Rock->SetActorLocation(Bounds.GetCenter()+.91*Bounds.GetExtent(), false,nullptr,ETeleportType::TeleportPhysics);
    Lake->Tick(Step);
    TestTrue(TEXT("dry corner excluded"), Start == Hot->Profile.InternalEnergy_J);
    Rock->SetActorLocation(Bounds.GetCenter(),false,nullptr,ETeleportType::TeleportPhysics);
    A->SetStellarField(-9.81f,293.f,.5f,0.f);
    Lake->Tick(Step);
    TestTrue(TEXT("stopped body"), Start == Hot->Profile.InternalEnergy_J);
    A->SetStellarField(-9.81f,293.f,.5f,1.f);
    B->SetStellarField(-9.81f,293.f,.5f,0.f);
    Lake->Tick(Step);
    TestTrue(TEXT("stopped lake"), Start == Hot->Profile.InternalEnergy_J);
    B->SetStellarField(-9.81f,293.f,.5f,1.f);
    const double Bulk = Water->Profile.InternalEnergy_J;
    const double Carry = Lake->GetLocalPendingHeatJ();
    const double Magic = Lake->GetLocalThermalEnergyJ();
    Lake->Tick(Step);
    TestTrue(TEXT("immersed granite cools"), Hot->Profile.Temperature_K < InitialK &&
        Hot->Profile.Temperature_K >= Water->Profile.Temperature_K);
    TestTrue(TEXT("sub-ULP heat retained"),Lake->GetLocalPendingHeatJ() != Carry);
    for (int32 I=0; I<60; ++I) Lake->Tick(Step);
    const double Sent = Start-Hot->Profile.InternalEnergy_J;
    const double Credited = double(Water->Profile.InternalEnergy_J)-Bulk+Lake->GetLocalPendingHeatJ()-Carry;
    TestTrue(TEXT("signed heat closure"),Sent>0. && FMath::Abs(Sent-Credited)<1.e-6);
    TestTrue(TEXT("contact independent of magic"),Lake->GetLocalThermalEnergyJ()==Magic);
    AddInfo(FString::Printf(TEXT("Granite lost %.6f J, water received %.6f J, carry %.6f J"),
        Sent,Credited,Lake->GetLocalPendingHeatJ()));
    // Reverse the gradient without leaving the water. A pending request from
    // the preceding direction must never become a second source of heat.
    Hot->ApplyHeat(Water->Profile.Temperature_K-35.f-Hot->Profile.Temperature_K);
    const double ColdStart=Hot->Profile.InternalEnergy_J;
    const double WarmStart=Water->Profile.InternalEnergy_J;
    const double PendingStart=Lake->GetLocalPendingHeatJ();
    for(int32 I=0;I<60;++I) Lake->Tick(Step);
    const double Gain=double(Hot->Profile.InternalEnergy_J)-ColdStart;
    const double Loss=WarmStart-double(Water->Profile.InternalEnergy_J)+PendingStart-Lake->GetLocalPendingHeatJ();
    TestTrue(TEXT("water warms colder rock"),Gain>0. && Hot->Profile.Temperature_K<=Water->Profile.Temperature_K);
    TestTrue(TEXT("reverse exchange closes"),FMath::Abs(Gain-Loss)<1.e-6);
    TestTrue(TEXT("no magic on reverse exchange"),Lake->GetLocalThermalEnergyJ()==Magic);
    const double BeforeBedJ=Lake->GetBedHeatCreditJ();
    const double BeforeCarryJ=Lake->GetLocalPendingHeatJ();
    const double BeforeBulkJ=Water->Profile.InternalEnergy_J;
    Lake->DepositBedDissipation(.125);
    Lake->DepositBedDissipation(.375);
    Lake->DepositBedDissipation(-1.);
    const double AddedJ=double(Water->Profile.InternalEnergy_J)-BeforeBulkJ+
        (Lake->GetLocalPendingHeatJ()-BeforeCarryJ);
    TestTrue(TEXT("bed shear warms lake once"),FMath::Abs(AddedJ-.5)<1.e-6);
    TestTrue(TEXT("bed conversion recorded separately"),Lake->GetBedHeatCreditJ()-BeforeBedJ==.5);
    TestTrue(TEXT("bed work is not spell heat"),Lake->GetLocalThermalEnergyJ()==Magic);
    return true;
}
#endif
