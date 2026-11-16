#include "CreatureDropComponent.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Runes/HealthComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CreatureDropTests
{
    static UWorld* CreateWorld()
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        if (World)
        {
            World->InitializeActorsForPlay(FURL());
            World->BeginPlay();
        }
        return World;
    }

    static UCreatureDefinition* MakeDefinition(FName MaterialId, float Chance, int32 MinCount, int32 MaxCount)
    {
        UCreatureDefinition* Definition = NewObject<UCreatureDefinition>(GetTransientPackage());
        FCreatureDrop Drop;
        Drop.MaterialId = MaterialId;
        Drop.Chance = Chance;
        Drop.MinCount = MinCount;
        Drop.MaxCount = MaxCount;
        Definition->Drops.Add(Drop);
        return Definition;
    }

    static ACreatureMaterialDrop* KillAndFindDrop(
        UWorld* World,
        UCreatureDefinition* Definition,
        AActor* Killer,
        AActor*& OutCreature,
        int32& OutDropCount)
    {
        OutCreature = World->SpawnActor<AActor>();
        check(OutCreature);

        UHealthComponent* Health = NewObject<UHealthComponent>(OutCreature);
        OutCreature->AddInstanceComponent(Health);
        Health->RegisterComponent();

        UCreatureDropComponent* DropComponent = NewObject<UCreatureDropComponent>(OutCreature);
        DropComponent->Definition = Definition;
        DropComponent->SetKiller(Killer);
        OutCreature->AddInstanceComponent(DropComponent);
        DropComponent->RegisterComponent();
        if (!OutCreature->HasActorBegunPlay())
        {
            OutCreature->DispatchBeginPlay();
        }

        Health->ApplyDamage(Health->MaxHealth);

        ACreatureMaterialDrop* Result = nullptr;
        OutDropCount = 0;
        for (TActorIterator<ACreatureMaterialDrop> It(World); It; ++It)
        {
            if (It->GetOwner() == OutCreature)
            {
                Result = *It;
                ++OutDropCount;
            }
        }
        return Result;
    }

    static void CheckConstraint(
        FAutomationTestBase& Test,
        UWorld* World,
        FName MaterialId,
        EProcessingConstraint ExpectedConstraint,
        FName RequiredTag)
    {
        Test.TestEqual(
            *FString::Printf(TEXT("%s uses its canonical processing constraint"), *MaterialId.ToString()),
            static_cast<int32>(UCreatureDropConstraintLibrary::ResolveConstraint(MaterialId)),
            static_cast<int32>(ExpectedConstraint));

        constexpr int32 ExpectedCount = 7;
        UCreatureDefinition* Definition = MakeDefinition(MaterialId, 1.0f, ExpectedCount, ExpectedCount);
        AActor* UntaggedKiller = World->SpawnActor<AActor>();
        AActor* TaggedKiller = World->SpawnActor<AActor>();
        TaggedKiller->Tags.Add(RequiredTag);

        AActor* RawCreature = nullptr;
        int32 RawDropCount = 0;
        ACreatureMaterialDrop* RawDrop = KillAndFindDrop(
            World, Definition, UntaggedKiller, RawCreature, RawDropCount);
        if (Test.TestNotNull(*FString::Printf(TEXT("%s drops without the required tag"), *MaterialId.ToString()), RawDrop))
        {
            Test.TestEqual(*FString::Printf(TEXT("%s spawns exactly one raw drop"), *MaterialId.ToString()), RawDropCount, 1);
            Test.TestEqual(*FString::Printf(TEXT("%s falls back to one raw unit"), *MaterialId.ToString()), RawDrop->Count, 1);
            Test.TestTrue(*FString::Printf(TEXT("%s is marked as raw fallback"), *MaterialId.ToString()), RawDrop->bRawFallback);
            Test.TestEqual(*FString::Printf(TEXT("%s keeps its material identity"), *MaterialId.ToString()), RawDrop->MaterialId, MaterialId);
        }

        AActor* FullCreature = nullptr;
        int32 FullDropCount = 0;
        ACreatureMaterialDrop* FullDrop = KillAndFindDrop(
            World, Definition, TaggedKiller, FullCreature, FullDropCount);
        if (Test.TestNotNull(*FString::Printf(TEXT("%s drops with the required tag"), *MaterialId.ToString()), FullDrop))
        {
            Test.TestEqual(*FString::Printf(TEXT("%s spawns exactly one full drop"), *MaterialId.ToString()), FullDropCount, 1);
            Test.TestEqual(*FString::Printf(TEXT("%s grants the full rolled count"), *MaterialId.ToString()), FullDrop->Count, ExpectedCount);
            Test.TestFalse(*FString::Printf(TEXT("%s is not raw fallback with the tag"), *MaterialId.ToString()), FullDrop->bRawFallback);
            Test.TestEqual(*FString::Printf(TEXT("%s keeps its full material identity"), *MaterialId.ToString()), FullDrop->MaterialId, MaterialId);
        }

        RawCreature->Destroy();
        FullCreature->Destroy();
        if (RawDrop)
        {
            RawDrop->Destroy();
        }
        if (FullDrop)
        {
            FullDrop->Destroy();
        }
        UntaggedKiller->Destroy();
        TaggedKiller->Destroy();
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureDropChanceTest,
    "Game.Creature.DropChance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureDropChanceTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    UWorld* World = CreatureDropTests::CreateWorld();
    if (!TestNotNull(TEXT("Drop chance world created"), World))
    {
        return false;
    }

    constexpr int32 TrialCount = 1000;
    constexpr float DropChance = 0.25f;
    constexpr int32 MinimumExpectedDrops = 180;
    constexpr int32 MaximumExpectedDrops = 320;
    UCreatureDefinition* Definition = CreatureDropTests::MakeDefinition(TEXT("Iron"), DropChance, 1, 1);
    AActor* Killer = World->SpawnActor<AActor>();
    FMath::RandInit(0xC0FFEE);

    int32 DeathCount = 0;
    int32 SpawnedDropCount = 0;
    int32 TotalDropActors = 0;
    int32 InvalidDropCount = 0;
    for (int32 Trial = 0; Trial < TrialCount; ++Trial)
    {
        AActor* Creature = nullptr;
        int32 DropActorsForCreature = 0;
        ACreatureMaterialDrop* Drop = CreatureDropTests::KillAndFindDrop(
            World, Definition, Killer, Creature, DropActorsForCreature);
        if (Creature->FindComponentByClass<UHealthComponent>()->IsDead())
        {
            ++DeathCount;
        }
        TotalDropActors += DropActorsForCreature;
        if (Drop)
        {
            ++SpawnedDropCount;
            if (Drop->Count != 1 || Drop->bRawFallback || Drop->MaterialId != TEXT("Iron"))
            {
                ++InvalidDropCount;
            }
            Drop->Destroy();
        }
        Creature->Destroy();
    }

    TestEqual(TEXT("Every trial kills a fresh creature"), DeathCount, TrialCount);
    TestEqual(TEXT("Every successful roll spawns exactly one drop actor"), TotalDropActors, SpawnedDropCount);
    TestEqual(TEXT("Unconstrained drops retain count, material, and non-raw state"), InvalidDropCount, 0);
    TestTrue(
        *FString::Printf(
            TEXT("25%% drop chance over 1000 deaths stays in the statistical interval [%d, %d], observed %d"),
            MinimumExpectedDrops,
            MaximumExpectedDrops,
            SpawnedDropCount),
        SpawnedDropCount >= MinimumExpectedDrops && SpawnedDropCount <= MaximumExpectedDrops);

    Killer->Destroy();
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureDropBlockedByConstraintTest,
    "Game.Creature.DropBlockedByConstraint",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureDropBlockedByConstraintTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    UWorld* World = CreatureDropTests::CreateWorld();
    if (!TestNotNull(TEXT("Drop constraint world created"), World))
    {
        return false;
    }

    CreatureDropTests::CheckConstraint(
        *this, World, TEXT("TearSilver"), EProcessingConstraint::RequiresIsa, TEXT("Magic.Isa"));
    CreatureDropTests::CheckConstraint(
        *this, World, TEXT("AncientAlloy"), EProcessingConstraint::WillOnly, TEXT("Magic.Will"));

    World->DestroyWorld(false);
    return true;
}

#endif
