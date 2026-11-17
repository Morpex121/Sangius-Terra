#pragma once

#include "CoreMinimal.h"
#include "RuneRoomVoxelSource.h"

class FArchive;
namespace RuneRoomSourceCache
{
constexpr uint32 FormatVersion = 1;
constexpr uint64 MaxFileBytes = 8ull * 1024 * 1024;
struct FKey
{
    uint64 AssetRevision = 0;
    uint64 Geometry = 0;
    uint64 Settings = 0;
    uint64 Mapping = 0;
    bool operator==(const FKey& Other) const;
    FString Filename() const;
};
enum class EState : uint8 { Empty, Reading, Writing, Ready, Failed, Cancelled };
class FTransfer
{
public:
    ~FTransfer();
    bool BeginRead(const FKey& Expected, const RuneRoomVoxelSource::FMeshInput& Descriptor,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error);
    bool BeginWrite(const FKey& Key, const RuneRoomVoxelSource::FMeshInput& Geometry,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error);
    bool Pump(int32 Limit, int32& Used, FString& Error);
    void Cancel();
    EState State() const { return Status; }
    const RuneRoomVoxelSource::FMeshInput& DecodedGeometry() const { return Decoded; }
    static FString Directory();
private:
    bool Open(const FKey& Key, bool bWrite, FString& Error);
    bool Fail(const TCHAR* Reason, FString& Error);
    void Word(uint32& Value);
    TUniquePtr<FArchive> File;
    RuneRoomSparseVoxel::FReservation Charge;
    RuneRoomVoxelSource::FMeshInput Decoded;
    const RuneRoomVoxelSource::FMeshInput* Borrowed = nullptr;
    FString Target, Temporary;
    FKey Identity;
    uint64 Digest = 1469598103934665603ull;
    uint32 Vertices = 0, Triangles = 0, Cursor = 0;
    bool bWriter = false;
    EState Status = EState::Empty;
};
}
