#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainCompetingHorizonsTest, "Game.Terrain.CompetingHorizons",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainCompetingHorizonsTest::RunTest(const FString&)
{
    // Match the exact same actor geometry with reversed coordinator order.
    // The smaller hole first wins a common body, then must surrender its
    // entire aggregate when the larger hole absorbs it.
    for (int32 Order = 0; Order < 2; ++Order)
    {
        CreatureFightFixture::FWorld Fixture(Order ? TEXT("TerraSmallFirst") : TEXT("TerraLargeFirst"));
        UWorld* W = Fixture.Get();
        auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
        auto* Coordinator = W->GetSubsystem<URunePhysicsWorldSubsystem>();
        if (!Mode || !Coordinator) { AddError(TEXT("Missing TerraLab coordinator")); return false; }
        Mode->StartPlay();
        Mode->Tick(.26f);
        Mode->Tick(.26f);
        AActor* Large = nullptr;
        AActor* Small = nullptr;
        AActor* Fuel = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (!It->ActorHasTag(TEXT("TerraTarget"))) { continue; }
            if (It->ActorHasTag(TEXT("Granite"))) { Large = *It; }
            if (It->ActorHasTag(TEXT("Acacia")) && It->GetActorLocation().X < 800.) { Small = *It; }
            if (It->ActorHasTag(TEXT("Basalt"))) { Fuel = *It; }
        }
        if (!Large || !Small || !Fuel) { AddError(TEXT("Missing test targets")); return false; }
        auto* Big = Large->FindComponentByClass<URunePhysicsComponent>();
        auto* Little = Small->FindComponentByClass<URunePhysicsComponent>();
        auto* Food = Fuel->FindComponentByClass<UMaterialStateComponent>();
        if (!Big || !Little || !Food) { AddError(TEXT("Missing target components")); return false; }
        const float FeedKg = Food->GetMassKg();
        const FVector Origin(-2200., 0., 900.);
        auto Move = [&](AActor* Body, double Offset)
        {
            Body->SetActorLocation(Origin + FVector(Offset,0,0), false, nullptr, ETeleportType::TeleportPhysics);
        };
        // Isolate the three bodies from the grove and each other until the
        // real coordinator has initialized the mass-dependent radii.
        Move(Large, 0.);
        Move(Small, 950.);
        Move(Fuel, -950.);
        Coordinator->UnregisterComponent(Big);
        Coordinator->UnregisterComponent(Little);
        Coordinator->RegisterComponent(Order ? Little : Big);
        Coordinator->RegisterComponent(Order ? Big : Little);
        const int32 Count = Coordinator->GetRegisteredComponentCount();
        for (AActor* Body : {Large, Small})
        {
            FRune Rune;
            Rune.Id = ERuneId::Cosmos;
            Rune.Magnitude = 1.f;
            FRuneCastContext Context;
            Context.CastDirection = FVector::ForwardVector;
            Context.HitPosition = Body->GetActorLocation();
            URuneMatrix::CastChainAtActorDetailed(Body, {Rune}, Context);
        }
        const float Dt = RunePhysicsTuning::FixedStepSeconds;
        Coordinator->Tick(Dt);
        if (!TestTrue(TEXT("two independent Cosmos horizons"), !Fuel->IsHidden() && !Large->IsHidden()
            && !Small->IsHidden() && Big->GetStellarState().CosmicPhase == ECosmicState::BlackHole
            && Little->GetStellarState().CosmicPhase == ECosmicState::BlackHole)) { return false; }
        const float BigKg = Big->GetStellarState().AggregatedMassKg;
        const float LittleKg = Little->GetStellarState().AggregatedMassKg;
        const double BigR = Big->GetMagicHorizonM() * 100.;
        const double LittleR = Little->GetMagicHorizonM() * 100.;
        const double Separation = .88 * BigR + .70 * LittleR;
        if (!TestTrue(TEXT("disjoint centres and overlapping horizons"), BigR > LittleR && LittleR > 0.
            && Separation > BigR && Separation < BigR + LittleR && FeedKg > 0.f
            && LittleKg + FeedKg < BigKg)) { return false; }
        Move(Small, Separation);
        Move(Fuel, .88 * BigR);
        const double InsideBig = FVector::Dist(Fuel->GetActorLocation(), Large->GetActorLocation()) / BigR;
        const double InsideSmall = FVector::Dist(Fuel->GetActorLocation(), Small->GetActorLocation()) / LittleR;
        TestTrue(TEXT("shared body deeper in smaller horizon"), InsideSmall < InsideBig && InsideBig < 1.);
        Coordinator->Tick(Dt);
        if (!TestTrue(TEXT("one capture before merge"), Fuel->IsHidden() && !Fuel->GetActorEnableCollision()
            && !Food->IsRegistered() && !Small->IsHidden() && !Large->IsHidden())) { return false; }
        TestEqual(TEXT("one retirement"), Coordinator->GetRegisteredComponentCount(), Count - 1);
        TestNearlyEqual(TEXT("shallower horizon gains nothing"), Big->GetStellarState().AggregatedMassKg, BigKg, .01f);
        TestNearlyEqual(TEXT("deeper horizon gains entire fuel mass"), Little->GetStellarState().AggregatedMassKg,
            LittleKg + FeedKg, .01f);

        Move(Small, .1 * LittleR);
        Coordinator->Tick(Dt);
        if (!TestTrue(TEXT("larger horizon survives mutual capture"), !Large->IsHidden() && Small->IsHidden()
            && !Small->GetActorEnableCollision())) { return false; }
        const float Expected = BigKg + LittleKg + FeedKg;
        TestEqual(TEXT("two retirements"), Coordinator->GetRegisteredComponentCount(), Count - 2);
        TestNearlyEqual(TEXT("merged mass includes absorbed fuel"), Big->GetStellarState().AggregatedMassKg, Expected, .01f);
        Coordinator->Tick(Dt);
        TestNearlyEqual(TEXT("no repeated capture"), Big->GetStellarState().AggregatedMassKg, Expected, .01f);
        TestEqual(TEXT("solver membership stable"), Coordinator->GetRegisteredComponentCount(), Count - 2);
        AddInfo(FString::Printf(TEXT("SmallFirst=%d d/R %.3f vs %.3f, kg %.4f + %.4f + %.4f -> %.4f"),
            Order, InsideSmall, InsideBig, BigKg, LittleKg, FeedKg, Big->GetStellarState().AggregatedMassKg));
        Big->ReleaseFieldControllers();
    }
    return true;
}
#endif
