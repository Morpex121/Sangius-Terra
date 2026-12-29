#include "RuneVoxelFracture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneVoxelGridTest,"Game.Runes.Physics.VoxelGrid.BoundsConnectivityMeshing",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneVoxelGridTest::RunTest(const FString&)
{
 using namespace RuneVoxelFracture;
 FGrid Grid;
 TestTrue(TEXT("bounded grid initializes"),Grid.Initialize(FIntVector(4,3,2)));
 TestEqual(TEXT("all initial cells occupied"),Grid.OccupiedCount(),24);
 TestFalse(TEXT("axis limit rejected"),Grid.Initialize(FIntVector(MaxAxis+1,1,1)));
 TestTrue(TEXT("valid grid restored"),Grid.Initialize(FIntVector(4,3,2)));
 Grid.Occupancy[Grid.Index(1,1,1)]=0;
 TArray<FQuad> Quads;
 TestTrue(TEXT("surface extraction succeeds"),BuildExposedGreedyQuads(Grid,Quads));
 TestTrue(TEXT("internal faces culled/greedy merged"),Quads.Num()<Grid.OccupiedCount()*6);
 TArray<TArray<int32>> Components;
 FindConnectedComponents(Grid,Components);
 TestEqual(TEXT("single connected solid"),Components.Num(),1);
 TestTrue(TEXT("plane removal succeeds"),RemovePlane(Grid,FIntVector(1,0,0),2));
 FindConnectedComponents(Grid,Components);
 TestEqual(TEXT("plane removal separates components"),Components.Num(),2);
 const int32 Remaining=Grid.OccupiedCount();
 TestFalse(TEXT("invalid axis rejected"),RemovePlane(Grid,FIntVector(1,1,0),1));
 TestEqual(TEXT("invalid cut leaves occupancy unchanged"),Grid.OccupiedCount(),Remaining);
 Grid.InteriorAxis = 0;
 Grid.InteriorBoundary = 1;
 const auto CheckRejectedCut = [this](FGrid& Candidate, const FIntVector& Normal, int32 Plane)
 {
  const FGrid Before = Candidate;
  TArray<FQuad> BeforeQuads, AfterQuads;
  const bool bBeforeMeshed = BuildExposedGreedyQuads(Before, BeforeQuads);
  TestFalse(TEXT("invalid parameters rejected before mutation"), RemovePlane(Candidate, Normal, Plane));
  TestTrue(TEXT("rejected cut preserves exact occupancy bytes"), Candidate.Occupancy == Before.Occupancy);
  TestTrue(TEXT("rejected cut preserves grid dimensions"), Candidate.Size == Before.Size);
  TestEqual(TEXT("rejected cut preserves interior axis"), Candidate.InteriorAxis, Before.InteriorAxis);
  TestEqual(TEXT("rejected cut preserves interior boundary"), Candidate.InteriorBoundary, Before.InteriorBoundary);
  TestEqual(TEXT("rejected cut preserves meshing validity"), BuildExposedGreedyQuads(Candidate, AfterQuads), bBeforeMeshed);
  TestEqual(TEXT("rejected cut preserves quad count"), AfterQuads.Num(), BeforeQuads.Num());
  for (int32 I = 0; I < FMath::Min(BeforeQuads.Num(), AfterQuads.Num()); ++I)
  {
   const FQuad& A = BeforeQuads[I];
   const FQuad& B = AfterQuads[I];
   TestTrue(TEXT("rejected cut preserves geometry and material"),
    A.Origin == B.Origin && A.U == B.U && A.V == B.V && A.Normal == B.Normal && A.Material == B.Material);
  }
 };
 const FIntVector InvalidNormals[] = {
  FIntVector(0,0,0), FIntVector(1,1,0), FIntVector(0,-1,1), FIntVector(1,0,-1),
  FIntVector(1,1,1), FIntVector(2,0,0), FIntVector(0,-2,0), FIntVector(0,0,MIN_int32)
 };
 for (const FIntVector& Normal : InvalidNormals)
 {
  CheckRejectedCut(Grid, Normal, 1);
 }
 for (int32 Axis = 0; Axis < 3; ++Axis)
 {
  FIntVector Normal = FIntVector::ZeroValue;
  Normal[Axis] = 1;
  CheckRejectedCut(Grid, Normal, -1);
  CheckRejectedCut(Grid, Normal, Grid.Size[Axis]);
  for (int32 Sign : {-1, 1})
  {
   FGrid Valid;
   TestTrue(TEXT("valid signed axis fixture initializes"), Valid.Initialize(FIntVector(4,3,2)));
   Normal[Axis] = Sign;
   TestTrue(TEXT("signed unit axis still removes boundary plane"), RemovePlane(Valid, Normal, 0));
   TestEqual(TEXT("valid cut removes exactly one plane"), Valid.OccupiedCount(),
    24 - Valid.Size[(Axis + 1) % 3] * Valid.Size[(Axis + 2) % 3]);
  }
 }
 FGrid Malformed = Grid;
 Malformed.Occupancy.Pop();
 CheckRejectedCut(Malformed, FIntVector(1,0,0), 1);
 Malformed = Grid;
 Malformed.Size.X = MaxAxis + 1;
 CheckRejectedCut(Malformed, FIntVector(1,0,0), 1);
 Malformed = Grid;
 Malformed.Size.Y = 0;
 CheckRejectedCut(Malformed, FIntVector(1,0,0), 1);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneVoxelSplitTest,"Game.Runes.Physics.VoxelGrid.SplitAndInterior",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneVoxelSplitTest::RunTest(const FString&)
{
 using namespace RuneVoxelFracture;
 FGrid Source,Negative,Positive;
 TestTrue(TEXT("fixture grid initializes"),Source.Initialize(FIntVector(8,6,4)));
 for(int32 Z=0;Z<Source.Size.Z;++Z) for(int32 Y=0;Y<Source.Size.Y;++Y) for(int32 X=0;X<Source.Size.X;++X)
  if((X-3.5)*(X-3.5)+(Y-2.5)*(Y-2.5)>8.0) Source.Occupancy[Source.Index(X,Y,Z)]=0;
 const int32 SourceCells=Source.OccupiedCount();
 TestTrue(TEXT("plane split succeeds"),SplitByPlane(Source,0,4,Negative,Positive));
 TestEqual(TEXT("cut conserves occupied cell count"),Negative.OccupiedCount()+Positive.OccupiedCount(),SourceCells);
 TArray<TArray<int32>> NegativeComponents,PositiveComponents;
 FindConnectedComponents(Negative,NegativeComponents); TestEqual(TEXT("negative side connected"),NegativeComponents.Num(),1);
 FindConnectedComponents(Positive,PositiveComponents); TestEqual(TEXT("positive side connected"),PositiveComponents.Num(),1);
 TArray<FQuad> NegativeFaces,PositiveFaces;
 TestTrue(TEXT("negative surface meshes"),BuildExposedGreedyQuads(Negative,NegativeFaces));
 TestTrue(TEXT("positive surface meshes"),BuildExposedGreedyQuads(Positive,PositiveFaces));
 TestTrue(TEXT("negative fracture cap is interior"),NegativeFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==1 && Q.Normal.X>0;}));
 TestTrue(TEXT("positive fracture cap is interior"),PositiveFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==1 && Q.Normal.X<0;}));
 TestTrue(TEXT("negative exterior remains surface material"),NegativeFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==0 && Q.Normal.X<0;}));
 TestTrue(TEXT("positive exterior remains surface material"),PositiveFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==0 && Q.Normal.X>0;}));
 FGrid NegativeChild,PositiveChild; FIntVector NegativeMin,PositiveMin;
 TestTrue(TEXT("negative connected region becomes compact grid"),BuildComponentGrid(Negative,NegativeComponents.Num()?NegativeComponents[0]:TArray<int32>(),NegativeChild,NegativeMin));
 TestTrue(TEXT("positive connected region becomes compact grid"),BuildComponentGrid(Positive,PositiveComponents.Num()?PositiveComponents[0]:TArray<int32>(),PositiveChild,PositiveMin));
 TestTrue(TEXT("negative compact child retains interior cap"),BuildExposedGreedyQuads(NegativeChild,NegativeFaces) && NegativeFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==1;}));
 TestTrue(TEXT("positive compact child retains interior cap"),BuildExposedGreedyQuads(PositiveChild,PositiveFaces) && PositiveFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material==1;}));
 const auto FaceKey = [](const FIntVector& Cell, int32 Axis, int32 Sign)
 {
  return FString::Printf(TEXT("%d,%d,%d:%d:%d"), Cell.X, Cell.Y, Cell.Z, Axis, Sign);
 };
 const auto CheckSurface = [this, &FaceKey](const FGrid& Grid, const FIntVector& Offset, const TMap<FString,uint8>& Expected)
 {
  TArray<FQuad> Faces;
  TestTrue(TEXT("child surface extraction succeeds"), BuildExposedGreedyQuads(Grid, Faces));
  TMap<FString,uint8> Actual;
  for (const FQuad& Q : Faces)
  {
   int32 Axis = 0;
   while (Axis < 2 && Q.Normal[Axis] == 0) ++Axis;
   const int32 Sign = Q.Normal[Axis] > 0 ? 1 : -1;
   const int32 UAxis = (Axis + 1) % 3, VAxis = (Axis + 2) % 3;
   const int32 Width = FMath::RoundToInt(FMath::Abs(Q.U[UAxis]) + FMath::Abs(Q.V[UAxis]));
   const int32 Height = FMath::RoundToInt(FMath::Abs(Q.U[VAxis]) + FMath::Abs(Q.V[VAxis]));
   TestTrue(TEXT("quad winding follows outward normal"), FVector::DotProduct(FVector::CrossProduct(Q.U,Q.V), Q.Normal) > 0);
   for (int32 V = 0; V < Height; ++V) for (int32 U = 0; U < Width; ++U)
   {
    FIntVector Cell(FMath::RoundToInt(Q.Origin.X),FMath::RoundToInt(Q.Origin.Y),FMath::RoundToInt(Q.Origin.Z));
    Cell[Axis] -= Sign > 0 ? 1 : 0;
    Cell[UAxis] += U; Cell[VAxis] += V;
    FIntVector Neighbor = Cell; Neighbor[Axis] += Sign;
    TestTrue(TEXT("surface belongs to occupied cell and never internal neighbor"), Grid.IsOccupied(Cell.X,Cell.Y,Cell.Z) && !Grid.IsOccupied(Neighbor.X,Neighbor.Y,Neighbor.Z));
    const FString Key = FaceKey(Cell + Offset, Axis, Sign);
    TestFalse(TEXT("no duplicate surface unit faces"), Actual.Contains(Key));
    Actual.Add(Key, Q.Material);
    const uint8* Material = Expected.Find(Key);
    TestTrue(TEXT("exact exterior/interior face attribution"), Material && *Material == Q.Material);
   }
  }
  TestEqual(TEXT("closed occupancy boundary has every expected unit face"), Actual.Num(), Expected.Num());
 };
 for (int32 FirstAxis = 0; FirstAxis < 3; ++FirstAxis)
 {
  FGrid Fixture;
  TestTrue(TEXT("multi-axis fixture initializes"), Fixture.Initialize(FIntVector(8,8,8)));
  Fixture.Occupancy[Fixture.Index(4,2,2)] = 0;
  Fixture.Occupancy[Fixture.Index(2,4,2)] = 0;
  Fixture.Occupancy[Fixture.Index(2,2,4)] = 0;
  const auto CheckSplit = [this, &FaceKey, &CheckSurface](const FGrid& Parent, int32 Axis, int32 Plane, FGrid& A, FGrid& B)
  {
   TestTrue(TEXT("axis split succeeds"), SplitByPlane(Parent, Axis, Plane, A, B));
   TestEqual(TEXT("axis split preserves volume in cells"), A.OccupiedCount()+B.OccupiedCount(), Parent.OccupiedCount());
   FGrid* Sides[] = {&A,&B};
   for (FGrid* Side : Sides)
   {
    TMap<FString,uint8> Expected;
    for (int32 Z=0;Z<Side->Size.Z;++Z) for (int32 Y=0;Y<Side->Size.Y;++Y) for (int32 X=0;X<Side->Size.X;++X)
    {
     const FIntVector Cell(X,Y,Z);
     if (!Side->IsOccupied(X,Y,Z)) continue;
     for (int32 FaceAxis=0;FaceAxis<3;++FaceAxis) for (int32 Sign : {-1,1})
     {
      FIntVector Neighbor = Cell; Neighbor[FaceAxis] += Sign;
      if (Side->IsOccupied(Neighbor.X,Neighbor.Y,Neighbor.Z)) continue;
      const int32 I = Parent.Index(X,Y,Z);
      const bool bInherited = Parent.InteriorFaces.IsValidIndex(I) && (Parent.InteriorFaces[I] & (1 << (2*FaceAxis+(Sign>0?1:0)))) != 0;
      Expected.Add(FaceKey(Cell,FaceAxis,Sign), bInherited || Parent.IsOccupied(Neighbor.X,Neighbor.Y,Neighbor.Z) ? 1 : 0);
     }
    }
    CheckSurface(*Side, FIntVector::ZeroValue, Expected);
    TArray<TArray<int32>> Regions; FindConnectedComponents(*Side,Regions);
    TestEqual(TEXT("split side remains connected"), Regions.Num(), 1);
    if (Regions.Num()!=1) continue;
    FGrid Compact; FIntVector Min;
    TestTrue(TEXT("compact side builds"), BuildComponentGrid(*Side,Regions[0],Compact,Min));
    TestEqual(TEXT("compaction preserves cell volume"), Compact.OccupiedCount(), Side->OccupiedCount());
    CheckSurface(Compact,Min,Expected);
    *Side = MoveTemp(Compact);
   }
  };
  FGrid A,B;
  CheckSplit(Fixture,FirstAxis,4,A,B);
  for (int32 NextAxis=0;NextAxis<3;++NextAxis)
  {
   FGrid AA,AB,BA,BB;
   CheckSplit(A,NextAxis,2,AA,AB);
   CheckSplit(B,NextAxis,2,BA,BB);
  }
 }
 FGrid Reused = NegativeChild;
 TestTrue(TEXT("reinitialize previously fractured grid"), Reused.Initialize(FIntVector(2,2,2)));
 TestTrue(TEXT("reinitialization clears face provenance"), Reused.InteriorFaces.IsEmpty() && Reused.InteriorAxis == INDEX_NONE && Reused.InteriorBoundary == INDEX_NONE);
 TArray<FQuad> FreshFaces; BuildExposedGreedyQuads(Reused,FreshFaces);
 TestFalse(TEXT("fresh exterior is never interior"), FreshFaces.ContainsByPredicate([](const FQuad& Q){return Q.Material!=0;}));
 return true;
}
#endif
