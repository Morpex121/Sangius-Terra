// MaterialRegistrySubsystem: O(1) lookup of physical material at a world location.
// Registers all ARuneVoxelBlock and other actors with UMaterialStateComponent.
// Used by EnvironmentModifier to query material properties without FindComponentByClass.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MaterialRegistrySubsystem.generated.h"

class URunePhysicalMaterial;
class UMaterialStateComponent;
class AActor;

UCLASS()
class GAME_API URuneMaterialRegistrySubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    /** Get the physical material at a world location. Returns nullptr if none registered. */
    URunePhysicalMaterial* GetMaterialAt(FVector WorldLocation) const;

    /** Register an actor with a physical material and its bounds. */
    void RegisterActor(AActor* Actor, URunePhysicalMaterial* Material, const FBoxSphereBounds& Bounds);

    /** Unregister an actor. */
    void UnregisterActor(AActor* Actor);

    // --- UWorldSubsystem ---
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

private:
    struct FRegisteredMaterial
    {
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<URunePhysicalMaterial> Material;
        FBoxSphereBounds Bounds;
    };

    /** All registered materials in this world. Linear scan is fine for Phase 1
     *  (room-scale, <100 actors). Spatial hashing can be added later. */
    TArray<FRegisteredMaterial> Registered;
};
