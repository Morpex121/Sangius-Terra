#pragma once
#include "CoreMinimal.h"
#include "RuneRoomRigidBody.h"

namespace RuneRoomContact
{
 constexpr int32 MaxBodies=128, MaxBoxes=8, MaxPairs=2048, MaxPoints=4, MaxPolygonPoints=8;
 constexpr int32 MaxManifolds=MaxPairs+6*MaxBodies, SolverIterations=8, MaxQueryUnits=4096;
 constexpr int32 MaxPairCandidates=256;
 constexpr double GeometryRoundoff=1.e-10;
 enum class EFailure : uint8 { None, NonFinite, InvalidInput, ShapeNotReady, SourceMismatch, Capacity, PairOverflow, QueryWorkOverflow, Accuracy, TemporalResolution, Conditioning, UnfundedCorrection, PassiveEnergyCreation, Conservation };
 struct FKey
 {
  uint64 Generation=0, Root=0, Fragment=0;
  bool operator==(const FKey& B) const { return Generation==B.Generation&&Root==B.Root&&Fragment==B.Fragment; }
  bool operator<(const FKey& B) const { return Generation!=B.Generation?Generation<B.Generation:Root!=B.Root?Root<B.Root:Fragment<B.Fragment; }
 };
 struct FBox { FVector3d Center=FVector3d::ZeroVector, Half=FVector3d::ZeroVector; FQuat4d Q=FQuat4d::Identity; };
 enum class EShapeMode : uint8 { ExactOccupiedBoxes, CoverRequiresSupport, DeclaredWaterCuboid };
 struct FShape
 {
  FKey Owner; uint64 Revision=0, MaterialToken=0, Certificate=0;
  FVector3d COMLocal=FVector3d::ZeroVector;
  double MinimumCellM=0; int32 BoxCount=0; EShapeMode Mode=EShapeMode::CoverRequiresSupport;
  FBox Boxes[MaxBoxes];
 };
 /** Callback must validate exact occupied/disjoint union, lineage/revision/material/COM.
  * No source scanning here. Charge every preparation/query unit to RemainingUnits.
  * CoverRequiresSupport is deliberately unsupported, never enclosing-solid acceptance. */
 using FVerifyShape=bool (*)(const FShape&,void* Context,int32& RemainingUnits);
 struct FBodyView
 {
  FKey Key; RuneRoomRigidBody::FBody Rigid; FShape Shape;
  double Friction=0, Restitution=0, SpecificHeat=0;
 };
 struct FPlane { FVector3d Inward=FVector3d::ZeroVector; double Offset=0; };
 struct FWorldBox { FVector3d Center, Half, Axis[3]; };
 struct FPoint { FVector3d Position=FVector3d::ZeroVector; double Depth=0; uint32 Feature=0; };
 struct FGeometry
 {
  FVector3d Normal=FVector3d::ZeroVector; int32 Count=0; bool Edge=false;
  FPoint Points[MaxPolygonPoints];
 };
 struct FPair { int32 A=0,B=0; };
 struct FConstraint
 {
  int32 A=0,B=-1,Plane=-1,Count=0; FVector3d Normal=FVector3d::ZeroVector;
  FPoint Points[MaxPoints]; double NormalImpulse[MaxPoints]={},TangentU[MaxPoints]={},TangentV[MaxPoints]={},Target[MaxPoints]={};
 };
 struct FWork
 {
  int32 Bodies=0,Proxies=0,SortComparisons=0,PairTests=0,Pairs=0,AxisTests=0,ClipVisits=0,Candidates=0,Manifolds=0,Contacts=0,QueryUnits=0,Iterations=0;
  int32 GeometryPasses=0,ImpulseApplications=0,CorrectionPasses=0,AuditPairTests=0,MembershipTests=0;
  double MaxFrictionDiskResidual=0;
  double ImpulseEnergyDeltaJ=0,DissipationJ=0,CorrectionWorkJ=0,CorrectionLossJ=0,MaxDisplacementM=0;
  double MomentumResidual=0,AngularResidual=0,EnergyResidualJ=0;
 };
 struct FSettings
 {
  double Dt=1.0/120.0, CorrectionReservationJ=0;
  FVector3d Gravity=FVector3d::ZeroVector;
  bool CorrectPositions=false;
 };
 struct FResult
 {
  int32 Count=0; RuneRoomRigidBody::FState States[MaxBodies]; double HeatJ[MaxBodies]={};
  FVector3d ShellImpulse=FVector3d::ZeroVector,ShellAngularImpulse=FVector3d::ZeroVector;
  FWork Work;
 };
 /** Caller owns/reserves this fixed scratch outside the stack before calling Stage.
  * Scratch is disposable on failure; input, Result and Work outputs are not modified. */
 struct FScratch
 {
  FBodyView Bodies[MaxBodies]; int32 Order[MaxBodies]; FVector3d Min[MaxBodies],Max[MaxBodies],Displacement[MaxBodies];
  double CorrectionTravel[MaxBodies]={}; bool Contacted[MaxBodies]={};
  RuneRoomRigidBody::FTensor WorldInertia[MaxBodies],Inverse[MaxBodies];
  FPair Pairs[MaxPairs]; FConstraint Constraints[MaxManifolds]; FResult Candidate;
 };
 GAME_API bool WorldBox(const FBox& Box,const RuneRoomRigidBody::FState& State,FWorldBox& Out,EFailure& Failure);
 /** Fifteen-axis static OBB SAT; clipping/edge closest points, <=4 contacts. No CCD claim. */
 GAME_API bool Intersect(const FWorldBox& A,const FWorldBox& B,FGeometry& Out,FWork& Work,EFailure& Failure);
 /** Static certified broadphase only; scratch pairs/order/bounds are disposable on failure.
  * Count and Work publish only on success. No temporal integration or swept/CCD claim. */
 GAME_API bool Prepare(const FBodyView* Bodies,int32 Count,FVerifyShape Verify,void* Context,FScratch& Scratch,int32& PairCount,FWork& Work,EFailure& Failure);
 /** Normal points from body toward shell (opposite inward plane normal). */
 GAME_API bool PlaneContact(const FWorldBox& Box,const FPlane& Plane,FGeometry& Out,FWork& Work,EFailure& Failure);
 GAME_API bool EffectiveMass(const RuneRoomRigidBody::FBody& A,const RuneRoomRigidBody::FBody* B,const FVector3d& Point,const FVector3d& Direction,double& Out,EFailure& Failure);
 /** Supplied-pose solve, not a time integrator or CCD. Pre/post surface travel gate is
  * <=0.25*cell side per Dt. Conservative compound manifold overflow rejects Accuracy.
  * Correction uses a separate nonthermal reservation; unresolved penetration rejects.
  * Out is assigned only after all audits and source recertification succeed. */
 GAME_API bool Stage(const FBodyView* Bodies,int32 Count,const FPlane* SixPlanes,const FSettings& Settings,FVerifyShape Verify,void* Context,FScratch& Scratch,FResult& Out,EFailure& Failure);
 constexpr SIZE_T ScratchBytes=sizeof(FScratch);
}
