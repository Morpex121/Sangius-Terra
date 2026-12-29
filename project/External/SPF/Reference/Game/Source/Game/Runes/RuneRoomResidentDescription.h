#pragma once
#include "CoreMinimal.h"
#include "MeshDescription.h"
#include "RuneRoomSourceAdapter.h"

struct FStaticMaterial;

namespace RuneRoomSourceAdapter
{
class FResidentDescriptionCopier
{
public:
    bool Begin(const FMeshDescription& Resident, const TArray<FStaticMaterial>& Slots,
        const FTransform3f& Transform, const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error);
    bool Pump(int32 Limit, int32& Used, FString& Error);
    void Cancel();
    bool Ready() const { return Status == EState::Ready; }
    const RuneRoomVoxelSource::FMeshInput& Input() const { return Output; }
private:
    bool Fail(const TCHAR* Why, FString& Error);
    const FMeshDescription* Borrowed = nullptr;
    const TArray<FStaticMaterial>* MaterialSlots = nullptr;
    // Game-thread-only borrow until the counted validation sweep completes. Output is
    // thereafter owned/read-only; concurrent or interleaved mutation is unsupported.
    TArray<int32> VertexRemap, GroupRemap;
    TArray<FName> CapturedGroupNames;
    bool bValidating=false;
    int32 RecordCursor=0, MatchedSlot=INDEX_NONE, SlotMatches=0, InitialSlots=0;
    RuneRoomSparseVoxel::FReservation Charge;
    RuneRoomSourceMaterial::FRegistry Mapping;
    RuneRoomVoxelSource::FMeshInput Output;
    int32 VertexEnd=0, GroupEnd=0, TriangleEnd=0, Cursor=0, GroupCount=0, SlotCursor=0;
    int32 InitialVertices=0, InitialTriangles=0, InitialGroups=0;
    EState Status=EState::Empty;
    uint8 Stage=0;
};
}
