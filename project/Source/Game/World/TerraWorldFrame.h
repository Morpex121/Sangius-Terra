#pragma once
#include "CoreMinimal.h"
class USaveGame;
class UWorld;

// One pinned generation per UWorld. No live actor is referenced by the file.
struct FTerraWorldFrame
{
    enum EPart : int32 { Zone, Forest, Yard, Journal, Systems, Count };
    TSharedPtr<class FTerraSystemLinks> Links;
    // Weak actor bindings, rebuilt on load. One spatial query per batch, even
    // when several fixed steps are consumed during the same game frame.
    DECLARE_DELEGATE_OneParam(FCompletedBatch,float);
    // Authored trees use the forest's removal journal, without entering the
    // procedural instance index. An origin survives loss of its last fragment.
    TSet<FString> LabTreeOrigins;
    static FString LabTreeOrigin(const FString& StableId) { return TEXT("tree1/lab/")+StableId; }
    FCompletedBatch LakeBatch;
    FCompletedBatch SceneBatch;
    bool bAdvancing=false;
    bool bReadyForSave=false;
    // 60 Hz owner. Every 6th step runs EM, every 15th heat and chemistry.
    int32 PhysicsPhase=0;
    float PhysicsRemainderS=0.f;
    float ContactAgeS=0.f;
    bool bBasaltExact=false;
    static FTerraWorldFrame* Get(UWorld* World);
    bool Open(const FString& InBase);
    bool Begin();
    void Cancel();
    bool Put(EPart Part, USaveGame* Object);
    bool PutZone(const TArray<uint8>& Bytes);
    bool Commit();
    // Exactly one immutable v2 generation may be in flight per world.
    // Admission does not acknowledge durability. Only PollCommit publishes Live.
    enum class ECommit : uint8 { Idle, Pending, Published, Failed };
    bool QueueLedger(class UTerraSystemsSave& Save,TUniqueFunction<bool(FString&)>&& Build);
    bool QueueCommit();
    ECommit PollCommit(bool bWait=false);
    bool Saving() const { return SaveJob.IsValid(); }
    int64 RefusedSaves() const { return Backpressure; }
    USaveGame* Read(EPart Part) const;
    USaveGame* ReadPending(EPart Part) const;
    const TArray<uint8>& ZoneBytes() const { return Live[Zone]; }
    bool Valid() const { return bValid; }
    // A generation is mutable only after all owners have been restored and
    // outside a save transaction. Standalone worlds do not use this barrier.
    bool CanSimulate() const { return bValid && bReadyForSave && Links.IsValid() && !bWriting; }
    bool Writing() const { return bWriting; }
    int64 Revision() const { return Serial; }
private:
    FString Base;
    int64 Serial=0;
    bool bValid=false, bWriting=false;
    TArray<uint8> Live[Count], Pending[Count];
    uint32 Fingerprint=0;
    int64 Backpressure=0;
    TSharedPtr<struct FTerraCommitJob> SaveJob;
};
