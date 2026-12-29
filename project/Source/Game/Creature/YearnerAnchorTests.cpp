// CR4 gate Game.Creature.YearnerAnchor: the Yearner fights by canon
// (BESTIARY-CANON.md 3.2): never attacks, cannot be killed by damage, stays
// leashed to its anchor body, marks nearby living actors with timed will-loss,
// and only the anchor body's destruction lets it fade into peace - at the
// cost of a temporary will-loss side effect on the killer.

#include "CreatureFightTestFixtures.h"

#include "CreatureGameplayTags.h"
#include "YearnerBehaviorComponent.h"
#include "Combat/StatusEffectComponent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureYearnerAnchorTest,
    "Game.Creature.YearnerAnchor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureYearnerAnchorTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("YearnerAnchorWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Yearner anchor world created"), World))
    {
        return false;
    }

    UCreatureDefinition* Definition = CreatureFightFixture::FindDefinition(TEXT("Yearner"));
    if (!TestNotNull(TEXT("Canonical Yearner definition exists"), Definition))
    {
        return false;
    }
    TestTrue(TEXT("Yearner cannot be fought (bUnkillable)"), Definition->bUnkillable);
    TestEqual(TEXT("Yearner origin is Distorted"), static_cast<int32>(Definition->Origin), static_cast<int32>(ECreatureOrigin::Distorted));

    UHealthComponent* AnchorHealth = nullptr;
    AActor* AnchorBody = CreatureFightFixture::SpawnWithHealth(World, FVector::ZeroVector, 100.0f, AnchorHealth);
    UHealthComponent* GhostHealth = nullptr;
    AActor* Ghost = CreatureFightFixture::SpawnWithHealth(World, FVector(2000.0f, 0.0f, 0.0f), 100.0f, GhostHealth);
    UHealthComponent* VictimHealth = nullptr;
    AActor* Victim = CreatureFightFixture::SpawnWithHealth(World, FVector(2500.0f, 0.0f, 0.0f), 100.0f, VictimHealth);
    UHealthComponent* KillerHealth = nullptr;
    AActor* Killer = CreatureFightFixture::SpawnWithHealth(World, FVector(5000.0f, 0.0f, 0.0f), 100.0f, KillerHealth);
    if (!TestNotNull(TEXT("Anchor body spawned"), AnchorBody) || !TestNotNull(TEXT("Yearner ghost spawned"), Ghost) ||
        !TestNotNull(TEXT("Aura victim spawned"), Victim) || !TestNotNull(TEXT("Anchor killer spawned"), Killer))
    {
        return false;
    }

    UYearnerBehaviorComponent* Behavior = CreatureFightFixture::AddComponent<UYearnerBehaviorComponent>(
        Ghost, [Definition, AnchorBody](UYearnerBehaviorComponent* C)
        {
            C->Definition = Definition;
            C->AnchorBody = AnchorBody;
            C->bAutoStart = false;
            // Test tuning of the canonical "fades over a few minutes" window;
            // the assertions still prove the full fade-then-peace sequence.
            C->FadeDurationSeconds = 2.0f;
        });
    UStatusEffectComponent* VictimStatus = CreatureFightFixture::AddComponent<UStatusEffectComponent>(
        Victim, [](UStatusEffectComponent*) {});
    UStatusEffectComponent* KillerStatus = CreatureFightFixture::AddComponent<UStatusEffectComponent>(
        Killer, [](UStatusEffectComponent*) {});

    // Never attacks, never chases: even with an explicit adjacent target it
    // only drifts back toward the anchor body (2000 uu away, leash 500 uu).
    Behavior->SetTarget(Victim);
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Yearner never deals damage"), VictimHealth->GetHealth(), 100.0f);
    TestEqual(TEXT("Yearner drifts toward its anchor, not its target"), Ghost->GetActorLocation(), FVector(1850.0f, 0.0f, 0.0f));
    TestEqual(TEXT("Yearner is anchored"), static_cast<int32>(Behavior->GetYearnerState()), static_cast<int32>(EYearnerBehaviorState::Anchored));

    // Aura: timed will-loss on living actors inside the radius, not outside.
    TestTrue(TEXT("Aura applies will-loss inside the radius"), VictimStatus->HasStatus(CreatureGameplayTags::WillLoss()));
    TestEqual(TEXT("Will-loss is timed"), VictimStatus->GetRemainingDuration(CreatureGameplayTags::WillLoss()), 5.0f, 0.01f);
    TestFalse(TEXT("No will-loss outside the aura"), KillerStatus->HasStatus(CreatureGameplayTags::WillLoss()));

    // The ghost itself cannot be killed by damage.
    UCreatureCombatLibrary::ApplyElementalDamage(GhostHealth, Definition, 10000.0f, EElement::Death);
    TestFalse(TEXT("Damage cannot kill the Yearner"), GhostHealth->IsDead());
    TestEqual(TEXT("Damage does not even hurt the Yearner"), GhostHealth->GetHealth(), 100.0f);

    // Will-loss is temporary: once the victim leaves the aura it expires.
    Victim->SetActorLocation(FVector(6000.0f, 0.0f, 0.0f));
    Behavior->UpdateBehavior(0.1f);
    // Small steps: World->Tick clamps large deltas delivered to tick functions
    // (a 1.0 s call decremented only 0.4 s), so 6x1.0 s never reached the 5 s
    // duration. 60x0.1 s = 6 s of component-tick time, below any clamp.
    for (int32 Step = 0; Step < 60; ++Step)
    {
        // Tick functions and FTimerManager skip work when GFrameCounter did not
        // advance (TickTaskManager.cpp:624, TimerManager.h:466); World->Tick
        // alone never advances it (the engine loop does).
        ++GFrameCounter;
        World->Tick(ELevelTick::LEVELTICK_All, 0.1f);
    }
    TestFalse(TEXT("Will-loss expires after its duration"), VictimStatus->HasStatus(CreatureGameplayTags::WillLoss()));

    // Destroying the anchor body starts the fade (not instant death) and
    // costs the killer part of their will (temporary side effect).
    Behavior->SetAnchorKiller(Killer);
    AnchorHealth->ApplyDamage(100.0f);
    TestTrue(TEXT("Anchor body destroyed"), AnchorHealth->IsDead());
    TestFalse(TEXT("Yearner does not die instantly with the body"), GhostHealth->IsDead());
    TestEqual(TEXT("Yearner is fading"), static_cast<int32>(Behavior->GetYearnerState()), static_cast<int32>(EYearnerBehaviorState::Fading));
    TestTrue(TEXT("Anchor killer suffers the will-loss side effect"), KillerStatus->HasStatus(CreatureGameplayTags::WillLoss()));
    TestEqual(TEXT("Killer penalty is temporary (30 s)"), KillerStatus->GetRemainingDuration(CreatureGameplayTags::WillLoss()), 30.0f, 0.01f);

    // Fade takes time; only after it completes does the Yearner find peace.
    Behavior->UpdateBehavior(1.0f);
    TestFalse(TEXT("Yearner still fades before the duration elapses"), GhostHealth->IsDead());
    Behavior->UpdateBehavior(1.5f);
    TestTrue(TEXT("Yearner finds peace after fading"), GhostHealth->IsDead());
    TestEqual(TEXT("Yearner state is AtPeace"), static_cast<int32>(Behavior->GetYearnerState()), static_cast<int32>(EYearnerBehaviorState::AtPeace));

    // Peace is final.
    Behavior->UpdateBehavior(1.0f);
    TestTrue(TEXT("Peace is final"), GhostHealth->IsDead());
    TestEqual(TEXT("State stays AtPeace"), static_cast<int32>(Behavior->GetYearnerState()), static_cast<int32>(EYearnerBehaviorState::AtPeace));
    return true;
}

#endif
