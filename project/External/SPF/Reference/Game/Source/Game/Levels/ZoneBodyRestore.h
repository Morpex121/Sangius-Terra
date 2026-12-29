#pragma once
#include "CoreMinimal.h"
struct FZoneBodyRecord;
namespace ZoneBodyRestore
{
    bool Validate(const FZoneBodyRecord& R);
    bool ApplySavedBodies(UWorld* World, FName ZoneId);
}
