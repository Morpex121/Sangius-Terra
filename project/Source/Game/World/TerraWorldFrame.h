#pragma once
#include "CoreMinimal.h"
class USaveGame;
class UWorld;

// One pinned generation per UWorld. No live actor is referenced by the file.
struct FTerraWorldFrame
{
    enum EPart : int32 { Zone, Forest, Yard, Journal, Systems, Count };
    TSharedPtr<class FTerraSystemLinks> Links;
    bool bReadyForSave=false;
    bool bBasaltExact=false;
    static FTerraWorldFrame* Get(UWorld* World);
    bool Open(const FString& InBase);
    bool Begin();
    void Cancel();
    bool Put(EPart Part, USaveGame* Object);
    bool PutZone(const TArray<uint8>& Bytes);
    bool Commit();
    USaveGame* Read(EPart Part) const;
    const TArray<uint8>& ZoneBytes() const { return Live[Zone]; }
    bool Valid() const { return bValid; }
    bool Writing() const { return bWriting; }
    int64 Revision() const { return Serial; }
private:
    FString Base;
    int64 Serial=0;
    bool bValid=false, bWriting=false;
    TArray<uint8> Live[Count], Pending[Count];
    uint32 Fingerprint=0;
};
