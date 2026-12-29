#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"

namespace TerraCosmicFixture
{
    static AActor* Find(UWorld* World, FName Id)
    {
        for (TActorIterator<AActor> It(World); It; ++It)
            if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(Id)) return *It;
        return nullptr;
    }
    static void CastRune(AActor* Target, ERuneId Id)
    {
        FRune Rune; Rune.Id = Id; Rune.Magnitude = 1.f;
        FRuneCastContext Context;
        Context.CastDirection = FVector::ForwardVector;
        Context.HitPosition = Target->GetActorLocation();
        URuneMatrix::CastChainAtActorDetailed(Target, {Rune}, Context);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraStellarBulkTest, "Game.Terrain.StellarBulk",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraStellarBulkTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraStellarBulk"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    auto* Copper = TerraCosmicFixture::Find(W, TEXT("Copper"));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    auto* P = Copper->FindComponentByClass<URunePhysicsComponent>();
    auto* S = Copper->FindComponentByClass<UMaterialStateComponent>();
    if (!P || !S) { AddError(TEXT("missing material or physics")); return false; }
    auto& Bulk = S->Profile;
    const float Dt = RunePhysicsTuning::FixedStepSeconds;
    TerraCosmicFixture::CastRune(Copper, ERuneId::TheOne);
    TestTrue(TEXT("TheOne seeds Star"), P->GetStellarState().CosmicPhase == ECosmicState::Star);
    Bulk.AddHeatEnergy(0.f, S->GetMassKg());
    const float Initial = Bulk.InternalEnergy_J;
    const float PrivateJ = P->GetMaterialProfile().InternalEnergy_J;
    bool Plateau = false;
    for (int32 I=0; I<180 && Bulk.SolidFraction>0.f; ++I)
    {
        P->TickStellarPhysics(Dt);
        if (Bulk.SolidFraction > 0.f && Bulk.SolidFraction < 1.f)
        {
            Plateau = true;
            TestNearlyEqual(TEXT("latent heat at melt point"), Bulk.Temperature_K, Bulk.MeltingPoint_K, .01f);
        }
    }
    TestTrue(TEXT("partial melt observed"), Plateau);
    TestTrue(TEXT("fully molten"), Bulk.SolidFraction == 0.f);
    const float StarJ = P->GetMagicInjectionJ(TEXT("Star"));
    TestTrue(TEXT("stellar joules close"), StarJ>0.f && FMath::Abs(Bulk.InternalEnergy_J-Initial-StarJ)<1.e-5f*StarJ);
    TestEqual(TEXT("no duplicate private deposit"), P->GetMaterialProfile().InternalEnergy_J, PrivateJ);
    TerraCosmicFixture::CastRune(Copper, ERuneId::Chaos);
    const float BeforeNova = Bulk.InternalEnergy_J;
    P->TickStellarPhysics(Dt);
    const float NovaJ = P->GetMagicInjectionJ(TEXT("Supernova"));
    TestTrue(TEXT("Chaos heats bulk"), NovaJ>0.f && Bulk.InternalEnergy_J-BeforeNova == NovaJ);
    TestEqual(TEXT("separate energy sources"), P->GetMagicInjectionJ(TEXT("Star")), StarJ);
    AddInfo(FString::Printf(TEXT("Copper star=%.1f J nova=%.1f J solid=%.4f T=%.2f"),StarJ,NovaJ,Bulk.SolidFraction,Bulk.Temperature_K));
    P->ReleaseFieldControllers();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraHorizonTest, "Game.Terrain.CatalogHorizon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraHorizonTest::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraHorizon"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    Mode->StartPlay(); Mode->Tick(.26f); Mode->Tick(.26f);
    auto* Granite = TerraCosmicFixture::Find(W,TEXT("Granite"));
    auto* Basalt = TerraCosmicFixture::Find(W,TEXT("Basalt"));
    auto* Coordinator = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!Granite || !Basalt || !Coordinator) { AddError(TEXT("missing fixture")); return false; }
    auto* Hole = Granite->FindComponentByClass<URunePhysicsComponent>();
    auto* Feed = Basalt->FindComponentByClass<URunePhysicsComponent>();
    auto* State = Basalt->FindComponentByClass<UMaterialStateComponent>();
    if (!Hole || !Feed || !State) { AddError(TEXT("missing components")); return false; }
    const FVector Origin(-2200,0,800);
    CastChecked<UPrimitiveComponent>(Basalt->GetRootComponent())->SetSimulatePhysics(false);
    Granite->SetActorLocation(Origin,false,nullptr,ETeleportType::TeleportPhysics);
    Basalt->SetActorLocation(Origin+FVector(900,0,0));
    TestEqual(TEXT("anchored body has no Chaos mass"), Feed->GetBodyMassKg(), 0.f);
    const float Mass = State->GetMassKg();
    TerraCosmicFixture::CastRune(Granite, ERuneId::Cosmos);
    const float Dt = RunePhysicsTuning::FixedStepSeconds;
    Coordinator->Tick(Dt);
    const float Before = Hole->GetStellarState().AggregatedMassKg;
    const float Radius = Hole->GetMagicHorizonM()*100.f;
    TestTrue(TEXT("outside intact"), Radius>0.f && Radius<900.f && !Basalt->IsHidden());
    const int32 Count = Coordinator->GetRegisteredComponentCount();
    Basalt->SetActorLocation(Granite->GetActorLocation()+FVector(Radius*.5f,0,0));
    Coordinator->Tick(Dt);
    TestTrue(TEXT("capture removes body"), Basalt->IsHidden() && !Basalt->GetActorEnableCollision());
    TestEqual(TEXT("solver retired one body"), Coordinator->GetRegisteredComponentCount(), Count-1);
    TestFalse(TEXT("captured material left thermal and reaction registries"), State->IsRegistered());
    Coordinator->Tick(Dt);
    TestNearlyEqual(TEXT("adds catalogue mass once"), Hole->GetStellarState().AggregatedMassKg, Before+Mass, .01f);
    AddInfo(FString::Printf(TEXT("Horizon kg %.3f + %.3f -> %.3f"),Before,Mass,Hole->GetStellarState().AggregatedMassKg));
    Hole->ReleaseFieldControllers();
    return true;
}
#endif
