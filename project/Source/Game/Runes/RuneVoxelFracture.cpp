#include "RuneVoxelFracture.h"

namespace RuneVoxelFracture
{
static uint8 InteriorFaceBit(int32 Axis, int32 Sign)
{
 return uint8(1 << (2 * Axis + (Sign > 0 ? 1 : 0)));
}

static bool IsInteriorFace(const FGrid& Grid, const FIntVector& Cell, int32 Axis, int32 Sign)
{
 const int32 I = Grid.Index(Cell.X, Cell.Y, Cell.Z);
 if (Grid.InteriorFaces.Num() == Grid.Occupancy.Num())
 {
  return Grid.InteriorFaces.IsValidIndex(I) && (Grid.InteriorFaces[I] & InteriorFaceBit(Axis, Sign)) != 0;
 }
 return Grid.InteriorAxis == Axis && Grid.InteriorBoundary != INDEX_NONE &&
  Cell[Axis] + (Sign > 0 ? 1 : 0) == Grid.InteriorBoundary;
}

static uint8 InteriorFaceMask(const FGrid& Grid, const FIntVector& Cell)
{
 uint8 Mask = 0;
 for (int32 Axis = 0; Axis < 3; ++Axis)
 {
  for (int32 Sign : {-1, 1})
  {
   if (IsInteriorFace(Grid, Cell, Axis, Sign))
   {
    Mask |= InteriorFaceBit(Axis, Sign);
   }
  }
 }
 return Mask;
}

bool FGrid::Initialize(const FIntVector& Dimensions)
{
 const int64 Count = int64(Dimensions.X) * Dimensions.Y * Dimensions.Z;
 if (Dimensions.X <= 0 || Dimensions.Y <= 0 || Dimensions.Z <= 0 ||
     Dimensions.X > MaxAxis || Dimensions.Y > MaxAxis || Dimensions.Z > MaxAxis ||
     Count > MaxCells)
 {
  Size = FIntVector::ZeroValue;
  Occupancy.Reset();
  InteriorFaces.Reset();
  InteriorAxis = InteriorBoundary = INDEX_NONE;
  return false;
 }
 Size = Dimensions;
 Occupancy.Init(1, int32(Count));
 InteriorFaces.Reset();
 InteriorAxis = InteriorBoundary = INDEX_NONE;
 return true;
}

int32 FGrid::Index(int32 X, int32 Y, int32 Z) const
{
 if (X < 0 || Y < 0 || Z < 0 || X >= Size.X || Y >= Size.Y || Z >= Size.Z) return INDEX_NONE;
 return X + Size.X * (Y + Size.Y * Z);
}

bool FGrid::IsOccupied(int32 X, int32 Y, int32 Z) const
{
 const int32 I = Index(X, Y, Z);
 return I != INDEX_NONE && Occupancy.IsValidIndex(I) && Occupancy[I] != 0;
}

int32 FGrid::OccupiedCount() const
{
 int32 Count = 0;
 for (uint8 Cell : Occupancy) Count += Cell != 0;
 return Count;
}

bool BuildExposedGreedyQuads(const FGrid& Grid, TArray<FQuad>& OutQuads)
{
 OutQuads.Reset();
 if (Grid.Size.X<=0 || Grid.Size.Y<=0 || Grid.Size.Z<=0 || Grid.Size.X>MaxAxis || Grid.Size.Y>MaxAxis || Grid.Size.Z>MaxAxis ||
     Grid.Occupancy.Num() != int64(Grid.Size.X) * Grid.Size.Y * Grid.Size.Z || Grid.Occupancy.Num() > MaxCells) return false;
 // Merge only axis-aligned, coplanar exposed faces. Material is part of the merge key.
 for (int32 Axis = 0; Axis < 3; ++Axis)
 {
  const int32 UAxis = (Axis + 1) % 3;
  const int32 VAxis = (Axis + 2) % 3;
  const int32 AxisSize = Grid.Size[Axis];
  const int32 USize = Grid.Size[UAxis];
  const int32 VSize = Grid.Size[VAxis];
  TArray<int16> Mask; Mask.SetNumZeroed(USize * VSize);
  for (int32 Sign : {-1, 1})
  {
   for (int32 Slice = 0; Slice < AxisSize; ++Slice)
   {
    Mask.SetNumZeroed(USize * VSize);
    for (int32 V = 0; V < VSize; ++V) for (int32 U = 0; U < USize; ++U)
    {
     FIntVector P = FIntVector::ZeroValue; P[Axis] = Slice; P[UAxis] = U; P[VAxis] = V;
     FIntVector N = P; N[Axis] += Sign;
     if (Grid.IsOccupied(P.X,P.Y,P.Z) && !Grid.IsOccupied(N.X,N.Y,N.Z)) Mask[U + USize * V] = IsInteriorFace(Grid, P, Axis, Sign) ? 2 : 1;
    }
    for (int32 V = 0; V < VSize; ++V) for (int32 U = 0; U < USize;)
    {
     const int32 MI = U + USize * V;
     if (!Mask[MI]) { ++U; continue; }
     int32 Width = 1; while (U + Width < USize && Mask[MI + Width] == Mask[MI]) ++Width;
     int32 Height = 1; bool Extend = true;
     while (V + Height < VSize && Extend)
     { for (int32 X = 0; X < Width; ++X) if (Mask[U + X + USize * (V + Height)] != Mask[MI]) { Extend = false; break; } if (Extend) ++Height; }
     FQuad Q; Q.Origin[Axis] = Slice + (Sign > 0 ? 1 : 0); Q.Origin[UAxis] = U; Q.Origin[VAxis] = V;
     Q.U[UAxis] = Width; Q.V[VAxis] = Height; Q.Normal[Axis] = Sign;
     if (Sign < 0) Swap(Q.U, Q.V);
     Q.Material = uint8(Mask[MI] - 1);
     OutQuads.Add(Q);
     for (int32 Y = 0; Y < Height; ++Y) for (int32 X = 0; X < Width; ++X) Mask[U + X + USize * (V + Y)] = 0;
     U += Width;
    }
   }
  }
 }
 return true;
}

bool RemovePlane(FGrid& Grid, const FIntVector& NormalAxis, int32 Plane)
{
 if (Grid.Size.X <= 0 || Grid.Size.Y <= 0 || Grid.Size.Z <= 0 ||
     Grid.Size.X > MaxAxis || Grid.Size.Y > MaxAxis || Grid.Size.Z > MaxAxis ||
     Grid.Occupancy.Num() != int64(Grid.Size.X) * Grid.Size.Y * Grid.Size.Z ||
     Grid.Occupancy.Num() > MaxCells)
 {
  return false;
 }
 int32 Axis = INDEX_NONE;
 for (int32 A = 0; A < 3; ++A)
 {
  if (NormalAxis[A] == 0)
  {
   continue;
  }
  if (Axis != INDEX_NONE || (NormalAxis[A] != -1 && NormalAxis[A] != 1))
  {
   return false;
  }
  Axis = A;
 }
 if (Axis == INDEX_NONE || Plane < 0 || Plane >= Grid.Size[Axis])
 {
  return false;
 }
 const int32 UAxis = (Axis + 1) % 3, VAxis = (Axis + 2) % 3;
 for (int32 V = 0; V < Grid.Size[VAxis]; ++V) for (int32 U = 0; U < Grid.Size[UAxis]; ++U)
 { FIntVector P = FIntVector::ZeroValue; P[Axis] = Plane; P[UAxis] = U; P[VAxis] = V; Grid.Occupancy[Grid.Index(P.X,P.Y,P.Z)] = 0; }
 return true;
}

bool SplitByPlane(const FGrid& Source, int32 Axis, int32 Plane, FGrid& Negative, FGrid& Positive)
{
 if (Axis < 0 || Axis > 2 || Source.Size.X<=0 || Source.Size.Y<=0 || Source.Size.Z<=0 ||
     Source.Size.X>MaxAxis || Source.Size.Y>MaxAxis || Source.Size.Z>MaxAxis ||
     Plane <= 0 || Plane >= Source.Size[Axis]-1 ||
     Source.Occupancy.Num() != int64(Source.Size.X)*Source.Size.Y*Source.Size.Z || Source.Occupancy.Num() > MaxCells) return false;
 if (!Negative.Initialize(Source.Size) || !Positive.Initialize(Source.Size)) return false;
 Negative.Occupancy.Init(0, Source.Occupancy.Num()); Positive.Occupancy.Init(0, Source.Occupancy.Num());
 Negative.InteriorAxis = Positive.InteriorAxis = Axis;
 Negative.InteriorBoundary = Positive.InteriorBoundary = Plane;
 Negative.InteriorFaces.Init(0, Source.Occupancy.Num());
 Positive.InteriorFaces.Init(0, Source.Occupancy.Num());
 for (int32 I=0; I<Source.Occupancy.Num(); ++I)
 {
  if (!Source.Occupancy[I]) continue;
  const int32 C[3] = {I%Source.Size.X, (I/Source.Size.X)%Source.Size.Y, I/(Source.Size.X*Source.Size.Y)};
  const FIntVector Cell(C[0], C[1], C[2]);
  FGrid& Child = C[Axis] < Plane ? Negative : Positive;
  Child.Occupancy[I] = 1;
  Child.InteriorFaces[I] = InteriorFaceMask(Source, Cell);
  const int32 Sign = C[Axis] < Plane ? 1 : -1;
  FIntVector Neighbor = Cell;
  Neighbor[Axis] += Sign;
  if (C[Axis] + (Sign > 0 ? 1 : 0) == Plane && Source.IsOccupied(Neighbor.X, Neighbor.Y, Neighbor.Z))
  {
   Child.InteriorFaces[I] |= InteriorFaceBit(Axis, Sign);
  }
 }
 return Negative.OccupiedCount()>0 && Positive.OccupiedCount()>0;
}

bool BuildComponentGrid(const FGrid& Source, const TArray<int32>& Cells, FGrid& OutGrid, FIntVector& OutMinCell)
{
 if (Cells.IsEmpty() || Cells.Num()>MaxCells) return false;
 FIntVector Min(Source.Size.X,Source.Size.Y,Source.Size.Z), Max(0,0,0);
 for (int32 I:Cells)
 {
  if (!Source.Occupancy.IsValidIndex(I) || !Source.Occupancy[I]) return false;
  const FIntVector C(I%Source.Size.X,(I/Source.Size.X)%Source.Size.Y,I/(Source.Size.X*Source.Size.Y));
  for(int32 A=0;A<3;++A) { Min[A]=FMath::Min(Min[A],C[A]); Max[A]=FMath::Max(Max[A],C[A]); }
 }
 const FIntVector Size=Max-Min+FIntVector(1,1,1);
 if (!OutGrid.Initialize(Size)) return false;
 OutGrid.Occupancy.Init(0,Size.X*Size.Y*Size.Z);
 OutGrid.InteriorFaces.Init(0, OutGrid.Occupancy.Num());
 OutGrid.InteriorAxis = Source.InteriorAxis;
 OutGrid.InteriorBoundary = Source.InteriorAxis >= 0 && Source.InteriorAxis < 3 && Source.InteriorBoundary != INDEX_NONE
  ? Source.InteriorBoundary - Min[Source.InteriorAxis] : INDEX_NONE;
 for(int32 I:Cells)
 {
  const int32 X=I%Source.Size.X, Y=(I/Source.Size.X)%Source.Size.Y, Z=I/(Source.Size.X*Source.Size.Y);
  const int32 ChildIndex = OutGrid.Index(X-Min.X,Y-Min.Y,Z-Min.Z);
  OutGrid.Occupancy[ChildIndex] = 1;
  OutGrid.InteriorFaces[ChildIndex] = InteriorFaceMask(Source, FIntVector(X,Y,Z));
 }
 OutMinCell=Min;
 return true;
}

FVector ComponentCenterOfMassCm(const FGrid& Source, const TArray<int32>& Cells, const FVector& OriginCm, const FVector& CellSizeCm)
{
 FVector Sum=FVector::ZeroVector;
 for(int32 I:Cells)
 {
  const int32 X=I%Source.Size.X, Y=(I/Source.Size.X)%Source.Size.Y, Z=I/(Source.Size.X*Source.Size.Y);
  Sum += OriginCm + FVector(X+.5,Y+.5,Z+.5)*CellSizeCm;
 }
 return Cells.IsEmpty()?FVector::ZeroVector:Sum/double(Cells.Num());
}

void FindConnectedComponents(const FGrid& Grid, TArray<TArray<int32>>& OutComponents)
{
 OutComponents.Reset();
 if (Grid.Occupancy.Num() != int64(Grid.Size.X) * Grid.Size.Y * Grid.Size.Z || Grid.Occupancy.Num() > MaxCells) return;
 TBitArray<> Seen(false, Grid.Occupancy.Num());
 TArray<int32> Queue;
 const FIntVector Neighbors[] = {FIntVector(1,0,0),FIntVector(-1,0,0),FIntVector(0,1,0),FIntVector(0,-1,0),FIntVector(0,0,1),FIntVector(0,0,-1)};
 for (int32 Start = 0; Start < Grid.Occupancy.Num(); ++Start)
 {
  if (!Grid.Occupancy[Start] || Seen[Start]) continue;
  OutComponents.Emplace(); Queue.Reset(); Queue.Add(Start); Seen[Start] = true;
  for (int32 Head = 0; Head < Queue.Num(); ++Head)
  {
   const int32 I = Queue[Head]; OutComponents.Last().Add(I);
   const int32 X = I % Grid.Size.X, Y = (I / Grid.Size.X) % Grid.Size.Y, Z = I / (Grid.Size.X * Grid.Size.Y);
   for (const FIntVector& D : Neighbors)
   {
    const int32 NI = Grid.Index(X + D.X,Y + D.Y,Z + D.Z);
    if (NI != INDEX_NONE && Grid.Occupancy[NI] && !Seen[NI]) { Seen[NI] = true; Queue.Add(NI); }
   }
  }
 }
}
}
