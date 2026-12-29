#include "CreatureGameplayTags.h"

#include "GameplayTagsManager.h"

namespace CreatureGameplayTags
{
    FGameplayTag WhisperingBones()
    {
        static const FGameplayTag Tag = UGameplayTagsManager::Get().AddNativeGameplayTag(
            TEXT("Curse.WhisperingBones"),
            TEXT("Ossuary Scorpion tail strike: intrusive whispers and memories of the dead (BESTIARY-CANON 3.1)"));
        return Tag;
    }

    FGameplayTag WillLoss()
    {
        static const FGameplayTag Tag = UGameplayTagsManager::Get().AddNativeGameplayTag(
            TEXT("Status.WillLoss"),
            TEXT("Yearner presence: loss of will to live; timed marker for the temporary resonance penalty (BESTIARY-CANON 3.2)"));
        return Tag;
    }
}
