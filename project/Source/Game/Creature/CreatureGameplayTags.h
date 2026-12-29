#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

// Native gameplay tags owned by the Creature folder (CR4). Registered lazily
// through UGameplayTagsManager::AddNativeGameplayTag so no Config edit is
// needed (Config/ is outside the Creature write zone). The FName overload of
// AddNativeGameplayTag inserts into the tag tree and notifies non-destructively,
// so late registration at runtime is supported (GameplayTagsManager.cpp:2606).
namespace CreatureGameplayTags
{
    /** Curse.WhisperingBones - Ossuary Scorpion tail strike (BESTIARY-CANON.md 3.1). */
    GAME_API FGameplayTag WhisperingBones();

    /** Status.WillLoss - Yearner aura and anchor-destruction side effect (BESTIARY-CANON.md 3.2). */
    GAME_API FGameplayTag WillLoss();
}
