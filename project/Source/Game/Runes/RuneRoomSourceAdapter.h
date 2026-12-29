#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"
#include "RuneRoomVoxelSource.h"
#include "RuneRoomSourceMaterial.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomSourcePreparation { struct FPreparationB2Access; }
#endif
class UStaticMesh;
struct FMeshDescription;
namespace RuneRoomSourceAdapter
{
enum class EState : uint8 { Empty, Vertices, Sections, Triangles, Ready, Failed, Cancelled };
struct FGeneratedDescriptor
{
    FVector3f HalfExtentCm = FVector3f::ZeroVector;
    uint64 Revision = 0;
    bool Valid() const;
    bool operator==(const FGeneratedDescriptor& Other) const
    { return HalfExtentCm==Other.HalfExtentCm && Revision==Other.Revision; }
};
class FResidentDescriptionCopier;
class FCopier
{
public:
    FCopier();
    ~FCopier();
    bool Begin(UStaticMesh* Mesh, const FTransform3f& MeshToRigidCm,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error);
    bool BeginGenerated(const FGeneratedDescriptor& Descriptor, const FTransform3f& SourceToRigidCm,
        const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error);
    bool Pump(int32 Limit, int32& Used, FString& Error);
    void Cancel();
    EState State() const { return Status; }
    const RuneRoomVoxelSource::FMeshInput& Input() const;
    const RuneRoomVoxelSource::FVoxelSettings& Settings() const { return Voxel; }
    uint64 GeometryDigest() const { return Digest; }
    const RuneRoomSourceMaterial::FRegistry& Materials() const { return Mapping; }
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend struct RuneRoomSourcePreparation::FPreparationB2Access;
#endif
    bool Fail(const TCHAR* Reason, FString& Error);
    bool bGenerated = false;
    FGeneratedDescriptor Generated;
    TStrongObjectPtr<UStaticMesh> MeshOwner;
    TUniquePtr<FResidentDescriptionCopier> DescriptionCopier;
    const FMeshDescription* BorrowedDescription = nullptr;
    UStaticMesh* BorrowedMesh = nullptr;
    const void* BorrowedRender = nullptr;
    RuneRoomVoxelSource::FMeshInput Copied;
    RuneRoomVoxelSource::FVoxelSettings Voxel;
    RuneRoomSourceMaterial::FRegistry Mapping;
    RuneRoomSparseVoxel::FReservation CopyCharge;
    FVector3f Min = FVector3f::ZeroVector, Max = FVector3f::ZeroVector;
    int32 Vertex = 0, Section = 0, Triangle = 0, TotalTriangles = 0;
    uint64 Digest = 1469598103934665603ull;
    EState Status = EState::Empty;
};
}
