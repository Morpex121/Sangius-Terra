#pragma once
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace RunePhysics {
// Explicit gameplay ownership, not actor names, mass, or attachment geometry.
// Fail closed on malformed/cyclic owner chains. NPC pawns are not players.
inline bool IsPlayerOwnedBody(const AActor* Actor) {
    const AActor* Seen[64]{};
    unsigned Count=0;
    while (Actor) {
        if (Count==64) return true;
        for (unsigned I=0; I<Count; ++I) if (Seen[I]==Actor) return true;
        Seen[Count++]=Actor;
        if (const auto* Pawn=Cast<APawn>(Actor))
            if (Pawn->IsPlayerControlled() || Cast<APlayerController>(Pawn->GetController())) return true;
        // Player controllers can own physical actors directly as well.
        if (Actor->IsA<APlayerController>()) return true;
        Actor=Actor->GetOwner();
    }
    return false;
}
}
