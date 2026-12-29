#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;
class UZoneStateSubsystem;
struct FZoneBodyRecord;
namespace MaterialLabSliceBody { struct FSliceCutLedger; }
namespace ZoneBodyPersistence
{
    bool SnapshotBody(AActor* Actor, FName BodyId, FZoneBodyRecord& Out, bool bStation=false);
    FName FindBodyId(const AActor* Actor);
    void TagBodyId(AActor* Actor,FName BodyId);
    FName ExchangeId(const AActor* Actor);
    bool ZoneMineralId(FName Id,const UZoneStateSubsystem* Zones,FName Zone);
    bool Collect(UWorld* World, TArray<FZoneBodyRecord>& Out, AActor* Exclude = nullptr);
    bool CommitCut(AActor* Parent, const TArray<AActor*>& Pieces, const MaterialLabSliceBody::FSliceCutLedger& Ledger);
}
