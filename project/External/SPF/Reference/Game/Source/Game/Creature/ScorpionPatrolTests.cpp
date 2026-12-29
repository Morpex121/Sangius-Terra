// CR4 gate Game.Creature.ScorpionPatrol: the Ossuary Scorpion fights by canon
// (BESTIARY-CANON.md 3.1, CR4 "patrol + ranged attack"): loops its waypoints,
// acquires targets only inside the detection radius, stands and shoots bone
// fragments at range, and its tail strike carries the Whispering Bones curse.

#include "CreatureFightTestFixtures.h"

#include "CreatureGameplayTags.h"
#include "ScorpionBehaviorComponent.h"
#include "Combat/StatusEffectComponent.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

static int32 ScorpionPatrolCountShards(UWorld* World)
{
    int32 Count = 0;
    for (TActorIterator<ACreatureBoneShard> It(World); It; ++It)
    {
        ++Count;
    }
    return Count;
}

static ACreatureBoneShard* ScorpionPatrolFindShard(UWorld* World)
{
    for (TActorIterator<ACreatureBoneShard> It(World); It; ++It)
    {
        return *It;
    }
    return nullptr;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureScorpionPatrolTest,
    "Game.Creature.ScorpionPatrol",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureScorpionPatrolTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("ScorpionPatrolWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Scorpion patrol world created"), World))
    {
        return false;
    }

    UCreatureDefinition* Definition = CreatureFightFixture::FindDefinition(TEXT("OssuaryScorpion"));
    if (!TestNotNull(TEXT("Canonical OssuaryScorpion definition exists"), Definition))
    {
        return false;
    }
    TestEqual(TEXT("Scorpion origin is Distorted"), static_cast<int32>(Definition->Origin), static_cast<int32>(ECreatureOrigin::Distorted));
    TestTrue(TEXT("Order magic breaks the bone bonds"), Definition->Resistance.FindRef(EElement::Order) > 1.0f);
    TestTrue(TEXT("Death school feeds the distorted creature"), Definition->Resistance.FindRef(EElement::Death) < 0.0f);

    UHealthComponent* ScorpionHealth = nullptr;
    AActor* Scorpion = CreatureFightFixture::SpawnWithHealth(World, FVector::ZeroVector, 100.0f, ScorpionHealth);
    if (!TestNotNull(TEXT("Scorpion spawned"), Scorpion))
    {
        return false;
    }
    UScorpionBehaviorComponent* Behavior = CreatureFightFixture::AddComponent<UScorpionBehaviorComponent>(
        Scorpion, [Definition](UScorpionBehaviorComponent* C)
        {
            C->Definition = Definition;
            C->bAutoStart = false;
            C->PatrolPoints = { FVector(600.0f, 0.0f, 0.0f), FVector(600.0f, 600.0f, 0.0f) };
        });

    // Patrol loop: walk to waypoint 0, advance, walk to waypoint 1, wrap.
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol step 1 moves toward waypoint 0 at 300 uu/s"), Scorpion->GetActorLocation(), FVector(300.0f, 0.0f, 0.0f));
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol reaches waypoint 0"), Scorpion->GetActorLocation(), FVector(600.0f, 0.0f, 0.0f));
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Arrival advances the patrol index"), Behavior->GetPatrolIndex(), 1);
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol step moves toward waypoint 1"), Scorpion->GetActorLocation(), FVector(600.0f, 300.0f, 0.0f));
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol reaches waypoint 1"), Scorpion->GetActorLocation(), FVector(600.0f, 600.0f, 0.0f));
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol loops back to waypoint 0"), Behavior->GetPatrolIndex(), 0);
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Patrol walks the loop again"), Scorpion->GetActorLocation(), FVector(600.0f, 300.0f, 0.0f));
    TestEqual(TEXT("Scorpion is patrolling"), static_cast<int32>(Behavior->GetScorpionState()), static_cast<int32>(EScorpionBehaviorState::Patrolling));

    // No omniscience: a target outside the detection radius is ignored, patrol continues.
    UHealthComponent* FarHealth = nullptr;
    AActor* FarTarget = CreatureFightFixture::SpawnWithHealth(World, FVector(5000.0f, 0.0f, 0.0f), 100.0f, FarHealth);
    if (!TestNotNull(TEXT("Far target spawned"), FarTarget))
    {
        return false;
    }
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Distant target does not break the patrol"), Scorpion->GetActorLocation(), FVector(600.0f, 0.0f, 0.0f));
    TestEqual(TEXT("No shard fired at an undetected target"), ScorpionPatrolCountShards(World), 0);

    // Engagement at range: target inside detection (600 uu), outside tail range (150 uu).
    FarTarget->SetActorLocation(FVector(600.0f, -600.0f, 0.0f));
    Behavior->UpdateBehavior(0.1f);
    TestEqual(TEXT("Scorpion engages"), static_cast<int32>(Behavior->GetScorpionState()), static_cast<int32>(EScorpionBehaviorState::Engaging));
    TestEqual(TEXT("Scorpion stands its ground while engaging"), Scorpion->GetActorLocation(), FVector(600.0f, 0.0f, 0.0f));
    TestEqual(TEXT("One bone shard fired"), ScorpionPatrolCountShards(World), 1);
    Behavior->UpdateBehavior(0.1f);
    TestEqual(TEXT("Ranged cooldown blocks an immediate second shot"), ScorpionPatrolCountShards(World), 1);

    ACreatureBoneShard* Shard = ScorpionPatrolFindShard(World);
    if (!TestNotNull(TEXT("Bone shard exists"), Shard))
    {
        return false;
    }
    Shard->UpdateFlight(0.1f);
    Shard->UpdateFlight(0.1f);
    TestEqual(TEXT("Shard in flight has not hit yet"), FarHealth->GetHealth(), 100.0f);
    Shard->UpdateFlight(0.1f);
    Shard->UpdateFlight(0.1f);
    TestEqual(TEXT("Bone shard hit deals its damage at range"), FarHealth->GetHealth(), 80.0f);
    TestEqual(TEXT("Shard dissipates after the hit"), ScorpionPatrolCountShards(World), 0);

    // Cooldown cycle fires again; a dead target returns the scorpion to patrol.
    Behavior->UpdateBehavior(2.0f);
    TestEqual(TEXT("Cooldown elapsed: second shard fired"), ScorpionPatrolCountShards(World), 1);
    ACreatureBoneShard* SecondShard = ScorpionPatrolFindShard(World);
    FarHealth->ApplyDamage(100.0f);
    TestTrue(TEXT("Target died"), FarHealth->IsDead());
    if (SecondShard)
    {
        SecondShard->UpdateFlight(0.1f);
    }
    TestEqual(TEXT("Shard loses its dead target and dissipates"), ScorpionPatrolCountShards(World), 0);
    Behavior->UpdateBehavior(0.1f);
    TestEqual(TEXT("Dead target: back to patrolling"), static_cast<int32>(Behavior->GetScorpionState()), static_cast<int32>(EScorpionBehaviorState::Patrolling));

    // Tail strike inside 150 uu: direct damage + Curse of Whispering Bones, no shard.
    UHealthComponent* VictimHealth = nullptr;
    AActor* Victim = CreatureFightFixture::SpawnWithHealth(World, FVector(700.0f, 0.0f, 0.0f), 100.0f, VictimHealth);
    if (!TestNotNull(TEXT("Tail victim spawned"), Victim))
    {
        return false;
    }
    UStatusEffectComponent* VictimStatus = CreatureFightFixture::AddComponent<UStatusEffectComponent>(
        Victim, [](UStatusEffectComponent*) {});
    Behavior->UpdateBehavior(0.1f);
    TestEqual(TEXT("Tail strike deals its damage"), VictimHealth->GetHealth(), 85.0f);
    TestTrue(TEXT("Tail strike applies the Whispering Bones curse"), VictimStatus->HasStatus(CreatureGameplayTags::WhisperingBones()));
    TestEqual(TEXT("Curse is timed"), VictimStatus->GetRemainingDuration(CreatureGameplayTags::WhisperingBones()), 10.0f, 0.01f);
    TestEqual(TEXT("Tail range uses no shard"), ScorpionPatrolCountShards(World), 0);
    return true;
}

#endif
