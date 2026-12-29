#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/SliceRouter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraChipQuench,"Game.Terrain.ChipQuench",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraChipQuench::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("ChipQuench"));
    auto* W=Fixture.Get();
    auto* Mode=W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    auto* Lake=Mode->GetLakeVolume();
    auto* Fluid=URuneShallowWaterSubsystem::Get(W);
    AActor* Rock=nullptr;
    for (TActorIterator<AActor> It(W);It;++It)
        if (It->ActorHasTag(TEXT("Granite")) && It->ActorHasTag(TEXT("TerraTarget"))) Rock=*It;
    if (!Rock || !Lake || !Fluid) { AddError(TEXT("missing grove")); return false; }
    auto* State=Rock->FindComponentByClass<UMaterialStateComponent>();
    auto* Water=Lake->FindComponentByClass<UMaterialStateComponent>();
    if (!State || !Water) { AddError(TEXT("missing material")); return false; }
    const float Mass=State->GetMassKg();
    State->ApplyVolumetricHeatEnergy(Mass*(State->Profile.EnthalpyJPerKgAtTemperature(1200.f)-
        State->Profile.EnthalpyJPerKgAtTemperature(State->Profile.Temperature_K)));
    TArray<AActor*> Pieces;
    if (!TestTrue(TEXT("cut heated granite"),SliceRouter::TrySlice(Rock,Rock->GetActorLocation(),
        FVector::UpVector,11.f,nullptr,&Pieces))) return false;
    AActor* Chip=nullptr;
    for (auto* Part:Pieces) if (Part->ActorHasTag(TEXT("SliceKerfChip"))) { Chip=Part; break; }
    if (!TestNotNull(TEXT("physical chip"),Chip)) return false;
    auto* Hot=Chip->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("chip material"),Hot)) return false;
    TestNearlyEqual(TEXT("chip thermal inheritance"),Hot->Profile.Temperature_K,1200.f,.1f);
    const auto Basin=Fluid->SphCore().GetVolume().Bounds;
    const FVector Wet=Basin.GetCenter();
    const float Before=Hot->Profile.InternalEnergy_J;
    Water->ApplyHeatEnergy(0.f);
    const double WaterBefore=Water->Profile.InternalEnergy_J;
    const double Carry=Lake->GetLocalPendingHeatJ();
    Chip->SetActorLocation(Wet,false,nullptr,ETeleportType::TeleportPhysics);
    for (int32 I=0;I<60;++I) Lake->Tick(1.f/60.f);
    const double Debit=double(Before)-Hot->Profile.InternalEnergy_J;
    const double Credit=double(Water->Profile.InternalEnergy_J)-WaterBefore+Lake->GetLocalPendingHeatJ()-Carry;
    TestTrue(TEXT("chip loses heat"),Debit>0.);
    TestTrue(TEXT("surface cools first"),Hot->SurfaceTemperatureK<Hot->CoreTemperatureK);
    TestTrue(TEXT("water credit incl. carry"),FMath::Abs(Debit-Credit)<1.e-5);
    Chip->SetActorLocation(Wet+FVector(0,0,Basin.GetExtent().Z+500.),false,nullptr,ETeleportType::TeleportPhysics);
    const float Out=Hot->Profile.InternalEnergy_J;
    Lake->Tick(1.f/60.f);
    TestEqual(TEXT("leaving stops contact transfer"),Hot->Profile.InternalEnergy_J,Out);
    AddInfo(FString::Printf(TEXT("ChipQuench %.6f kg surface %.3f core %.3f K debit %.6f credit %.6f J"),
        Hot->GetMassKg(),Hot->SurfaceTemperatureK,Hot->CoreTemperatureK,Debit,Credit));
    return true;
}
#endif
