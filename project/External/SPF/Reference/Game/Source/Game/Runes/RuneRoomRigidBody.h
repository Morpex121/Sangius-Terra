#pragma once
#include "CoreMinimal.h"

/** Pure bounded SI kernel. No source scans, allocation, UObject state or live-room mutation. */
namespace RuneRoomRigidBody
{
 constexpr int32 MaxCells = 524288;
 constexpr int32 MaxBodies = 128; // children AND physical removed-material carriers
 constexpr int32 MidpointIterations = 16; // bounded Newton iterations
 constexpr int32 MidpointLineSearch = 8;
 constexpr double MaxCondition = 1.e10; // rejection guard, never a conservation tolerance
 constexpr double QuaternionTolerance = 1.e-8;
 enum class EFailure : uint8 { None, NonFinite, InvalidMass, InvalidQuaternion, NonPositiveInertia, Conditioning, Capacity, InvalidInput, Convergence, Conservation, UnfundedWork };
 struct GAME_API FTensor
 {
  double XX=0, YY=0, ZZ=0, XY=0, XZ=0, YZ=0;
  FVector3d Apply(const FVector3d& V) const;
 };
 struct GAME_API FSum
 {
  double Value=0, Correction=0;
  bool Add(double X);
  double Total() const { return Value+Correction; }
 };
 struct GAME_API FMoments
 {
  FVector3d AnchorM=FVector3d::ZeroVector;
  FSum Mass, Volume, First[3], Second[6], Intrinsic[3];
  int32 Cells=0;
 };
 struct GAME_API FMassProperties
 {
  double MassKg=0, VolumeM3=0;
  FVector3d COMLocalM=FVector3d::ZeroVector;
  FTensor BodyInertia;
 };
 struct GAME_API FState
 {
  FVector3d COMWorldM=FVector3d::ZeroVector;
  FQuat4d QBodyToWorld=FQuat4d::Identity;
  FVector3d VelocityMs=FVector3d::ZeroVector;
  FVector3d AngularMomentumWorld=FVector3d::ZeroVector;
 };
 struct GAME_API FEnergy { double TranslationJ=0, SpinJ=0, PotentialJ=0; double MechanicalJ() const { return TranslationJ+SpinJ+PotentialJ; } };
 struct GAME_API FBody { FMassProperties Mass; FState State; };
 /** Explicit affected-operation DELTAS, not ambient thermal totals. Signed work sources; passive sinks nonnegative. */
 struct GAME_API FChannels { double ThermalDeltaJ=0, FractureJ=0, LossJ=0, MagicJ=0, ExternalJ=0, ConstraintJ=0; };
 struct GAME_API FConservation
 {
  double MassKg=0;
  FVector3d COMWorldM=FVector3d::ZeroVector, Momentum=FVector3d::ZeroVector, AngularAboutReference=FVector3d::ZeroVector;
  FTensor InertiaAboutReference;
  FEnergy Energy;
 };
 struct GAME_API FTransferDiagnostics { double MassResidual=0, COMResidual=0, MomentumResidual=0, AngularResidual=0, EnergyResidualJ=0, InertiaResidual=0; };
 // Every output (including diagnostics/work) is unchanged on failure. Failure itself is always written.
 GAME_API bool AccumulateCell(const FVector3d& CenterM, const FVector3d& SizeM, double ExactDensityKgM3, FMoments& InOut, EFailure& Failure);
 GAME_API bool FinalizeMass(const FMoments& Moments, FMassProperties& Out, EFailure& Failure);
 GAME_API bool SolveSPD(const FTensor& Tensor, const FVector3d& RHS, FVector3d& Out, EFailure& Failure);
 GAME_API bool RotateTensor(const FTensor& Tensor, const FQuat4d& Q, FTensor& Out, EFailure& Failure);
 GAME_API bool ValidateMass(const FMassProperties& Mass, EFailure& Failure);
 GAME_API bool Omega(const FMassProperties& Mass, const FState& State, FVector3d& Out, EFailure& Failure);
 GAME_API bool Energy(const FMassProperties& Mass, const FState& State, const FVector3d& GravityMs2, FEnergy& Out, EFailure& Failure);
 GAME_API bool ApplyImpulse(const FMassProperties& Mass, const FState& Before, const FVector3d& PointWorldM, const FVector3d& ImpulseNs, FState& Out, double& OutWorkJ, EFailure& Failure);
 /** Body-L implicit midpoint/Cayley rotation, constant world L, ballistic COM; bounded Newton/backtracking, no energy/L projection. Dt <= SI Step. */
 GAME_API bool AdvanceFree(const FMassProperties& Mass, const FState& Before, const FVector3d& GravityMs2, double Dt, FState& Out, EFailure& Failure);
 GAME_API bool Aggregate(const FBody* Bodies, int32 Count, const FVector3d& ReferenceM, const FVector3d& GravityMs2, FConservation& Out, EFailure& Failure);
 /** Complete rigid partition, checked in parent COM/comoving frame; finite ReferenceM is not a tolerance scale. Physical residuals carry removed mass/P/L/inertia/energy, never scalar LossJ. */
 GAME_API bool ValidateTransfer(const FBody& Parent, const FBody* Children, int32 ChildCount, const FBody* RemovedResiduals, int32 ResidualCount, const FChannels& Channels, const FVector3d& ReferenceM, const FVector3d& GravityMs2, FTransferDiagnostics& Out, EFailure& Failure);
}
