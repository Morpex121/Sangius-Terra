#pragma once
#include "CoreMinimal.h"
#include "RuneRoomRigidBody.h"
#include "RuneRoomSparseVoxel.h"
#include "RuneRoomSourceMaterial.h"

namespace RuneRoomSourceMoments
{
// Canonical SI lattice geometry; Begin OriginM is the cell-zero center (corner O + .5*S).
constexpr uint32 Version = 2;
constexpr int32 CellWork = 128;
class GAME_API FJob
{
public:
 bool Begin(const RuneRoomSparseVoxel::FSource& Source, const RuneRoomSourceMaterial::FRegistry& Materials,
     const FVector3d& OriginM, const FVector3d& SizeM);
 bool Pump(int32 Limit, int32& Used);
 bool Ready() const { return bReady; }
 bool Failed() const { return bFailed; }
 int32 ProcessedCells() const { return Cursor; }
 int32 TotalCells() const { return Count; }
 const RuneRoomRigidBody::FMassProperties& Mass() const { return Result; }
private:
 RuneRoomSparseVoxel::FSource Snapshot;
 RuneRoomSourceMaterial::FRegistry Mapping;
 FVector3d Origin = FVector3d::ZeroVector, Size = FVector3d::ZeroVector;
 RuneRoomRigidBody::FMoments Moments;
 RuneRoomRigidBody::FMassProperties Result;
 uint64 Revision = 0;
 int32 Cursor = 0, Count = 0;
 bool bReady = false, bFailed = false;
};
}
