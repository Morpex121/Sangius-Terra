#include "RuneRoomSourceMoments.h"

namespace RuneRoomSourceMoments
{
bool FJob::Begin(const RuneRoomSparseVoxel::FSource& Source,
 const RuneRoomSourceMaterial::FRegistry& Materials, const FVector3d& OriginM, const FVector3d& SizeM)
{
 *this = FJob();
 if (!Source || !RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Source->Dimensions(), Count) ||
     OriginM.ContainsNaN() || SizeM.ContainsNaN() || SizeM.X <= 0 || SizeM.Y <= 0 || SizeM.Z <= 0)
 {
  bFailed = true;
  return false;
 }
 Snapshot = Source; Mapping = Materials; Origin = OriginM; Size = SizeM; Revision = Source->Revision();
 return true;
}
bool FJob::Pump(int32 Limit, int32& Used)
{
 Used = 0;
 if (bFailed || !Snapshot || Snapshot->Revision() != Revision || Limit < CellWork || Limit > 8192)
 {
  bFailed = true;
  return false;
 }
 while (!bReady && Cursor < Count && Limit - Used >= CellWork)
 {
  Used += CellWork;
  FIntVector Cell; RuneRoomSparseVoxel::FCell Value;
  if (!Snapshot->Coordinates(Cursor++, Cell) || !Snapshot->Read(Cell, Value))
  {
   bFailed = true;
   return false;
  }
  if (Value.bOccupied)
  {
   uint64 Root = 0; uint8 Section = 0; RuneRoomSourceMaterial::FDeclaration Declaration;
   RuneRoomRigidBody::EFailure Failure;
   if (!Snapshot->MaterialIdentity(Cell, Root, Section) || !Root || Section != Value.Material ||
       !Mapping.Resolve(Section, Declaration) || !Declaration.Profile.Valid() ||
       !RuneRoomRigidBody::AccumulateCell(Origin + FVector3d(Cell) * Size, Size,
           Declaration.Profile.Density, Moments, Failure))
   {
    bFailed = true;
    return false;
   }
  }
 }
 if (!bReady && Cursor == Count && Limit - Used >= CellWork)
 {
  Used += CellWork;
  RuneRoomRigidBody::EFailure Failure;
  if (!RuneRoomRigidBody::FinalizeMass(Moments, Result, Failure))
  {
   bFailed = true;
   return false;
  }
  bReady = true;
 }
 return true;
}
}
