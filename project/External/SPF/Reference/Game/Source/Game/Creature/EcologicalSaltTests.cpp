#include "EcologicalEffectSubsystem.h"

#include "CreatureData.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/HealthComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EcologicalSaltTests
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

    static UCreatureDefinition* FindCanonicalDefinition(FName CreatureId)
    {
        for (UCreatureDefinition* Definition : UCreatureDefinition::GetCanonicalDefinitions())
        {
            if (Definition && Definition->CreatureId == CreatureId)
            {
                return Definition;
            }
        }
        return nullptr;
    }

    // UE discards the spawn transform of an actor that has no root component
    // (AActor::PostSpawnInitialize applies it only to a native scene root), and
    // GetActorLocation() then returns ZeroVector. Give test actors a plain scene
    // root so their intended location is real and the 20 m radius check is
    // exercised against actual distances instead of a collapsed origin.
    static void AnchorActorLocation(AActor* Actor, const FVector& Location)
    {
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
    }

    static AActor* SpawnMaterialActor(UWorld* World, const FVector& Location, FName MaterialName)
    {
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator);
        AnchorActorLocation(Actor, Location);
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile.MaterialName = MaterialName;
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        return Actor;
    }

    static AActor* KillCreature(UWorld* World, const FVector& Location, UCreatureDefinition* Definition)
    {
        AActor* Creature = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator);
        AnchorActorLocation(Creature, Location);

        UHealthComponent* Health = NewObject<UHealthComponent>(Creature);
        Creature->AddInstanceComponent(Health);
        Health->RegisterComponent();

        UEcologicalDeathComponent* Ecology = NewObject<UEcologicalDeathComponent>(Creature);
        Ecology->Definition = Definition;
        Creature->AddInstanceComponent(Ecology);
        Ecology->RegisterComponent();

        if (!Creature->HasActorBegunPlay())
        {
            Creature->DispatchBeginPlay();
        }

        Health->ApplyDamage(Health->MaxHealth);
        return Creature;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureEcologicalSaltTest,
    "Game.Creature.EcologicalSalt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureEcologicalSaltTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    UWorld* World = EcologicalSaltTests::CreateWorld();
    if (!TestNotNull(TEXT("Ecological world created"), World))
    {
        return false;
    }

    UEcologicalEffectSubsystem* Ecology = World->GetSubsystem<UEcologicalEffectSubsystem>();
    if (!TestNotNull(TEXT("Ecological subsystem exists in the world"), Ecology))
    {
        World->DestroyWorld(false);
        return false;
    }

    UCreatureDefinition* Devourer = EcologicalSaltTests::FindCanonicalDefinition(TEXT("BlightbloomDevourer"));
    UCreatureDefinition* GroveWarden = EcologicalSaltTests::FindCanonicalDefinition(TEXT("GroveWarden"));
    if (!TestNotNull(TEXT("Canonical BlightbloomDevourer definition exists"), Devourer) ||
        !TestNotNull(TEXT("Canonical GroveWarden definition exists"), GroveWarden))
    {
        World->DestroyWorld(false);
        return false;
    }

    TestTrue(TEXT("Devourer is an ecological keystone"), Devourer->bEcologicalKeystone);
    TestEqual(TEXT("Devourer leaves salt on death"), Devourer->EcologicalEffectOnDeath, FName(TEXT("SaltPanSoil")));
    TestFalse(TEXT("GroveWarden has no ecological death effect"), GroveWarden->bEcologicalKeystone);
    TestTrue(TEXT("GroveWarden has no on-death effect name"), GroveWarden->EcologicalEffectOnDeath.IsNone());

    // BlightbloomDevourer: soil within 20 m (2000 uu) of the corpse becomes SaltPanSoil;
    // soil outside the radius and non-soil materials inside it are untouched.
    const FVector CorpseLocation(0.0, 0.0, 0.0);
    AActor* InsideSoil = EcologicalSaltTests::SpawnMaterialActor(World, FVector(1000.0, 0.0, 0.0), TEXT("Soil"));
    AActor* OutsideSoil = EcologicalSaltTests::SpawnMaterialActor(World, FVector(3000.0, 0.0, 0.0), TEXT("Soil"));
    AActor* InsideStone = EcologicalSaltTests::SpawnMaterialActor(World, FVector(0.0, 1000.0, 0.0), TEXT("Stone"));

    AActor* DevourerCorpse = EcologicalSaltTests::KillCreature(World, CorpseLocation, Devourer);
    TestTrue(TEXT("Devourer died"), DevourerCorpse->FindComponentByClass<UHealthComponent>()->IsDead());

    UMaterialStateComponent* InsideSoilMaterial = InsideSoil->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* OutsideSoilMaterial = OutsideSoil->FindComponentByClass<UMaterialStateComponent>();
    UMaterialStateComponent* InsideStoneMaterial = InsideStone->FindComponentByClass<UMaterialStateComponent>();
    TestEqual(TEXT("Soil inside 20 m turns into SaltPanSoil"), InsideSoilMaterial->Profile.MaterialName, FName(TEXT("SaltPanSoil")));
    TestEqual(TEXT("Soil outside 20 m is untouched"), OutsideSoilMaterial->Profile.MaterialName, FName(TEXT("Soil")));
    TestEqual(TEXT("Non-soil material inside 20 m is untouched"), InsideStoneMaterial->Profile.MaterialName, FName(TEXT("Stone")));

    // GroveWarden: leaves instead of dying ecologically; nearby soil stays soil.
    AActor* WardenSoil = EcologicalSaltTests::SpawnMaterialActor(World, FVector(1000.0, 0.0, 0.0), TEXT("Soil"));
    AActor* WardenCorpse = EcologicalSaltTests::KillCreature(World, CorpseLocation, GroveWarden);
    TestTrue(TEXT("GroveWarden died"), WardenCorpse->FindComponentByClass<UHealthComponent>()->IsDead());
    TestEqual(
        TEXT("Soil near a dead GroveWarden stays soil"),
        WardenSoil->FindComponentByClass<UMaterialStateComponent>()->Profile.MaterialName,
        FName(TEXT("Soil")));

    DevourerCorpse->Destroy();
    WardenCorpse->Destroy();
    InsideSoil->Destroy();
    OutsideSoil->Destroy();
    InsideStone->Destroy();
    WardenSoil->Destroy();
    World->DestroyWorld(false);
    return true;
}

#endif
