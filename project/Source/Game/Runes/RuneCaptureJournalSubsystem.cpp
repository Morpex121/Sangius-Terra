#include "RuneCaptureJournalSubsystem.h"
#include "Misc/ScopeLock.h"

TSharedPtr<FRuneCaptureRecord, ESPMode::ThreadSafe> URuneCaptureJournalSubsystem::Reserve(
    const FGuid& Scene, uint64 Operation)
{
    check(IsInGameThread());
    if (!Accepting || !Scene.IsValid() || Operation == 0) { return nullptr; }
    auto& Operations = Entries.FindOrAdd(Scene);
    if (Operations.Contains(Operation)) { return nullptr; }
    auto Record = MakeShared<FRuneCaptureRecord, ESPMode::ThreadSafe>();
    Operations.Add(Operation, {Record, false});
    return Record;
}

bool URuneCaptureJournalSubsystem::Finalize(const FGuid& Scene, uint64 Operation,
    RuneAggregateSI::FAggregate& Out, FString& Error)
{
    check(IsInGameThread());
    auto* Operations = Entries.Find(Scene);
    auto* Entry = Operations ? Operations->Find(Operation) : nullptr;
    if (!Entry) { Error = TEXT("DoorOperationMissing"); return false; }
    FScopeLock Lock(&Entry->Record->Mutex);
    const auto& Record = *Entry->Record;
    if (Record.Cancelled && !Record.Committed) { Error = TEXT("DoorCancelled"); return false; }
    if (!Record.Complete.Load()) { Error = TEXT("DoorAwaitingSourceBoundary"); return false; }
    if (!Record.Valid || !Record.Committed) { Error = TEXT("DoorSourceBoundaryRefused"); return false; }
    if (!Entry->Published)
    {
        Entry->Published = true;
        ++PublicationCount;
        MaterialMassKg += Record.Aggregate.Body.MassKg;
    }
    Out = Record.Aggregate;
    Error.Reset();
    return true;
}

int32 URuneCaptureJournalSubsystem::Drain()
{
    check(IsInGameThread());
    const int32 Before = PublicationCount;
    for (auto& Scene : Entries)
    {
        for (auto& Operation : Scene.Value)
        {
            RuneAggregateSI::FAggregate Result;
            FString Error;
            Finalize(Scene.Key, Operation.Key, Result, Error);
        }
    }
    return PublicationCount - Before;
}

void URuneCaptureJournalSubsystem::Deinitialize()
{
    check(IsInGameThread());
    Accepting = false;
    for (auto& Scene : Entries)
    {
        for (auto& Operation : Scene.Value)
        {
            FScopeLock Lock(&Operation.Value.Record->Mutex);
            if (!Operation.Value.Record->Committed) { Operation.Value.Record->Cancelled = true; }
        }
    }
    Drain();
    Entries.Reset();
    Super::Deinitialize();
}
