#pragma once

// Shared CR4 fight-test fixture. Proven idioms only, no inventions:
// - transient world with a UNIQUE name (NAME_None collides on WorldSettings,
//   LevelActor.cpp:586), rooted by TStrongObjectPtr plus a registered
//   FWorldContext (MaterialContactGraphTests.cpp FCGTestWorld; UWorld::Tick
//   asserts without a context);
// - scene-root anchoring so spawn locations are real (EcologicalSaltTests.cpp:
//   AActor::PostSpawnInitialize discards the transform without a scene root);
// - RAII cleanup: DestroyWorld first, then DestroyWorldContext.
// #pragma once keeps these inline helpers single-defined inside a unity blob.

#include "CoreMinimal.h"
#include "CreatureData.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "RHI.h"
#include "Runes/HealthComponent.h"
#include "Templates/Function.h"
#include "UObject/StrongObjectPtr.h"

namespace CreatureFightFixture
{
    struct FWorld
    {
        TStrongObjectPtr<UWorld> World;

        explicit FWorld(const TCHAR* WorldName)
        {
            const UWorld::InitializationValues Settings = UWorld::InitializationValues()
                .AllowAudioPlayback(false)
                .CreatePhysicsScene(true)
                .CreateNavigation(false)
                .CreateAISystem(false)
                .ShouldSimulatePhysics(false);
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
                GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
            if (GEngine && World.IsValid())
            {
                FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
                Context.SetCurrentWorld(World.Get());
                World->InitializeActorsForPlay(FURL());
                World->BeginPlay();
            }
        }

        ~FWorld()
        {
            if (World.IsValid())
            {
                World->DestroyWorld(false);
                if (GEngine)
                {
                    GEngine->DestroyWorldContext(World.Get());
                }
            }
        }

        UWorld* Get() const { return World.Get(); }
    };

    inline UCreatureDefinition* FindDefinition(FName CreatureId)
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

    inline void AnchorLocation(AActor* Actor, const FVector& Location)
    {
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
    }

    inline AActor* SpawnWithHealth(UWorld* World, const FVector& Location, float MaxHealth, UHealthComponent*& OutHealth)
    {
        OutHealth = nullptr;
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World ? World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params) : nullptr;
        if (!Actor)
        {
            return nullptr;
        }
        AnchorLocation(Actor, Location);
        OutHealth = NewObject<UHealthComponent>(Actor);
        OutHealth->MaxHealth = MaxHealth;
        Actor->AddInstanceComponent(OutHealth);
        OutHealth->RegisterComponent();
        if (!Actor->HasActorBegunPlay())
        {
            Actor->DispatchBeginPlay();
        }
        return Actor;
    }

    // Setup runs BEFORE RegisterComponent so BeginPlay sees the configured
    // properties (e.g. bAutoStart=false keeps the behavior tick disabled).
    template<typename TComponent>
    inline TComponent* AddComponent(AActor* Actor, const TFunctionRef<void(TComponent*)>& Setup)
    {
        TComponent* Component = NewObject<TComponent>(Actor);
        Setup(Component);
        Actor->AddInstanceComponent(Component);
        Component->RegisterComponent();
        if (!Actor->HasActorBegunPlay())
        {
            Actor->DispatchBeginPlay();
        }
        return Component;
    }
}
