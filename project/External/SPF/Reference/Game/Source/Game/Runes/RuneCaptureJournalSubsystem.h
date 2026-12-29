#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RuneAggregateSI.h"
#include "RuneCaptureJournalSubsystem.generated.h"

struct FRuneCaptureRecord
{
    FCriticalSection Mutex;
    bool Cancelled = false;
    bool Committed = false;
    TAtomic<bool> Complete{false};
    bool Valid = false;
    RuneAggregateSI::FAggregate Aggregate;
};

UCLASS()
class GAME_API URuneCaptureJournalSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Deinitialize() override;
    TSharedPtr<FRuneCaptureRecord, ESPMode::ThreadSafe> Reserve(const FGuid& Scene, uint64 Operation);
    bool Finalize(const FGuid& Scene, uint64 Operation, RuneAggregateSI::FAggregate& Out, FString& Error);
    int32 Drain();
    int32 PublishedCount() const { return PublicationCount; }
    double PublishedMassKg() const { return MaterialMassKg; }
private:
    struct FEntry
    {
        TSharedPtr<FRuneCaptureRecord, ESPMode::ThreadSafe> Record;
        bool Published = false;
    };
    TMap<FGuid, TMap<uint64, FEntry>> Entries;
    bool Accepting = true;
    int32 PublicationCount = 0;
    double MaterialMassKg = 0;
};
