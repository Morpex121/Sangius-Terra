#pragma once
#include "CoreMinimal.h"
struct FZoneBodyRecord;
namespace ZoneBodyRestore
{
    bool ApplyStation(AActor* A,const FZoneBodyRecord& R);
    bool ValidateForest(const FZoneBodyRecord& R);
    AActor* SpawnLogPiece(UWorld* World,const FZoneBodyRecord& R);
    AActor* SpawnYard(UWorld* World, const FZoneBodyRecord& R);
    AActor* SpawnForest(UWorld* World, const FZoneBodyRecord& R);
    bool Validate(const FZoneBodyRecord& R);
    bool MaterialVolumeM3(const FZoneBodyRecord& R,double& VolumeM3);
    bool ApplySavedBodies(UWorld* World, FName ZoneId);
}
