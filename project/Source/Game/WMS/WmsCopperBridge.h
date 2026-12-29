#pragma once

#include "CoreMinimal.h"

class UWorld;

// WMS-01C mutation bridge for scoped copper runtime hooks (no gameplay physics changes).
GAME_API void WmsCopperNotifyMutation(UWorld* World, FName BodyId = NAME_None);
GAME_API void WmsCopperNotifyCutCompleted(UWorld* World);
GAME_API void WmsCopperNotifyActor(AActor* Actor);

// Scope for synchronous GT calls only. A scope may not survive a tick.
class GAME_API FWmsWriteScope
{
    class UWmsCopperRuntimeSubsystem* Sub = nullptr;
    uint64 Session = 0;
    bool bAllowed = true;
public:
    explicit FWmsWriteScope(AActor* Actor);
    ~FWmsWriteScope();
    FWmsWriteScope(const FWmsWriteScope&) = delete;
    FWmsWriteScope& operator=(const FWmsWriteScope&) = delete;
    bool Allowed() const { return bAllowed; }
};
