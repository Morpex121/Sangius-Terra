#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/PlayerCharacter.h"
#include "Combat/EnemyComponent.h"
#include "Combat/SwordComponent.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelsCombatIntegrationTest,
    "Game.Levels.CombatIntegration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLevelsCombatIntegrationTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    // Unique world name: NAME_None ("Untitled") collides with leftover
    // WorldSettings from a previous test's transient world (LevelActor.cpp:586).
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("CombatIntegrationWorld"),
        GetTransientPackage(), true, ERHIFeatureLevel::Num, &Initialization);
    if (!TestNotNull(TEXT("Combat integration world created"), World))
    {
        return false;
    }

    ATestRoomPlayerCharacter* Player = World->SpawnActor<ATestRoomPlayerCharacter>(
        FVector(13000.0f, 8000.0f, 300.0f), FRotator::ZeroRotator);
    ATestRoomEnemyCharacter* Enemy = World->SpawnActor<ATestRoomEnemyCharacter>(
        FVector(13200.0f, 8000.0f, 300.0f), FRotator::ZeroRotator);
    APlayerController* PlayerController = World->SpawnActor<APlayerController>();
    if (!TestNotNull(TEXT("Player spawned"), Player)
        || !TestNotNull(TEXT("Enemy spawned near player"), Enemy)
        || !TestNotNull(TEXT("Player controller spawned"), PlayerController))
    {
        World->DestroyWorld(false);
        return false;
    }

    UHealthComponent* PlayerHealth = Player->FindComponentByClass<UHealthComponent>();
    UHealthComponent* EnemyHealth = Enemy->FindComponentByClass<UHealthComponent>();
    UEnemyComponent* EnemyAI = Enemy->FindComponentByClass<UEnemyComponent>();
    if (EnemyAI)
    {
        EnemyAI->DetectionRadius = 1000.0f;
        EnemyAI->AttackRange = 150.0f;
        EnemyAI->AttackDamage = 20.0f;
    }
    Enemy->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Enemy->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    USwordComponent* Sword = NewObject<USwordComponent>(Player);
    Player->AddInstanceComponent(Sword);
    Sword->RegisterComponent();

    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    PlayerController->DispatchBeginPlay();
    PlayerController->Possess(Player);
    if (!Player->HasActorBegunPlay()) Player->DispatchBeginPlay();
    if (!Enemy->HasActorBegunPlay()) Enemy->DispatchBeginPlay();

    TestNotNull(TEXT("Player health component available"), PlayerHealth);
    TestNotNull(TEXT("Enemy health component available"), EnemyHealth);
    TestNotNull(TEXT("EnemyComponent active"), EnemyAI);
    TestTrue(TEXT("Enemy health initialized"), EnemyHealth && EnemyHealth->GetHealth() > 0.0f);

    if (EnemyAI && EnemyHealth && PlayerHealth && Sword)
    {
        // Verify the AI transitions to chase before the player is within strike range.
        Enemy->SetActorLocation(Player->GetActorLocation() + FVector(600.0f, 0.0f, 0.0f));
        EnemyAI->UpdateAI(0.016f);
        TestTrue(TEXT("Enemy chases player within detection radius"),
            EnemyAI->GetAIState() == EEnemyAIState::Chasing);

        // At attack range, the active AI attack damages the player's HealthComponent.
        Enemy->SetActorLocation(Player->GetActorLocation() + FVector(100.0f, 0.0f, 0.0f));
        EnemyAI->AttackCooldown = 0.0f;
        const float PlayerHealthBeforeAttack = PlayerHealth->GetHealth();
        EnemyAI->UpdateAI(0.016f);
        TestTrue(TEXT("Enemy enters attack state"),
            EnemyAI->GetAIState() == EEnemyAIState::Attacking);
        TestTrue(TEXT("Enemy attack damages player"),
            PlayerHealth->GetHealth() < PlayerHealthBeforeAttack);

        // The production sword sweep uses collision; make the combat target overlap
        // its short sweep deterministically before exercising StartAttack().
        Enemy->SetActorLocation(Player->GetActorLocation() + FVector(70.0f, 0.0f, 0.0f));
        Enemy->SetActorRotation(FRotator::ZeroRotator);
        EnemyHealth->ApplyHeal(EnemyHealth->MaxHealth);
        const float EnemyHealthBeforeSword = EnemyHealth->GetHealth();
        Sword->StartAttack();
        TestTrue(TEXT("Player sword attack damages enemy"),
            EnemyHealth->GetHealth() < EnemyHealthBeforeSword);

        Sword->StartParry();
        TestTrue(TEXT("Sword parry window active"), Sword->IsParrying());
        Sword->HandleParrySuccess(Enemy);
        TestTrue(TEXT("Parry staggers enemy"), EnemyHealth->IsStaggered());
    }

    World->DestroyWorld(false);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
