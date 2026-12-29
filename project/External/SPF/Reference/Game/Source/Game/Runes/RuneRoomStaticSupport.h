#pragma once

#include "CoreMinimal.h"
#include "../Physics/PhysicalUnits.h"
#include "RuneRoomOccupiedContact.h"
#include "RuneRoomContact.h"
#include "RuneRoomRigidBody.h"

/** Bounded pure static-support candidate construction; not room publication authority. */
namespace RuneRoomStaticSupport
{
constexpr int32 MaxPatches = 2816;
constexpr uint64 MaxSolverUnits = 131072;
constexpr int32 SolverPasses = 256;
constexpr int32 MaxLoadPoints = int32(MaxSolverUnits / SolverPasses);

enum class EFailure : uint8
{
    None, InvalidInput, NonFinite, UnsupportedPose, UnsupportedMotion,
    Geometry, Overlap, Capacity, WorkOverflow, Loads, Energy
};
struct FSettings
{
    double Dt = 1.0 / 120.0;
    FVector3d GravityMs2 = FVector3d(0, 0, -PhysicalUnits::StandardGravity);
};
struct FWork
{
    uint64 GeometryUnits = 0, SolverUnits = 0;
    int32 Patches = 0, LoadIterations = 0;
};
struct FLoadSet
{
    FVector3d PointsM[MaxPatches];
    double LoadsN[MaxPatches] = {};
    int32 Count = 0;
    double ResidualForceN = 0, ResidualMomentNm = 0;
    uint64 WorkUnits = 0;
};
struct FResult
{
    RuneRoomRigidBody::FState State;
    FVector3d SupportForceN = FVector3d::ZeroVector;
    FVector3d SupportMomentNm = FVector3d::ZeroVector;
    double AdvancedSeconds = 0, KineticBeforeJ = 0, KineticAfterJ = 0;
    double PotentialBeforeJ = 0, PotentialAfterJ = 0, SupportWorkJ = 0;
    FWork Work;
    bool bFullStep = false, bAdmissionPassed = false, bGeometryPassed = false;
    bool bLoadsPassed = false, bEnergyPassed = false;
};

/**
 * Uses the retained source boundary to classify the supplied pose and extract exact
 * nonpenetrating shell patches. Admits only identity orientation, zero angular
 * momentum and zero linear velocity, with gravity opposing one horizontal floor.
 * A bounded nonnegative normal-load solver checks force and moment balance; no
 * impact solver, guessed contact, clipping, allocation, or caller mutation occurs.
 * Work and scratch are caller-owned. Out and input are unchanged on failure;
 * geometry budget debits are intentionally retained.
 */
GAME_API bool SupportsIdentityStaticState(const RuneRoomRigidBody::FState& State, EFailure& Failure);
GAME_API bool ValidateRoomPlanes(const RuneRoomContact::FPlane* SixPlanes, const FVector3d& GravityMs2,
    int32& OutFloor, EFailure& Failure);
GAME_API bool SolveNormalLoads(const FVector3d* ContactPointsM, int32 Count,
    const FVector3d& COMWorldM, double RequiredNormalN, FLoadSet& Out, EFailure& Failure);

GAME_API bool Stage(const RuneRoomOccupiedContact::FBoundary& Boundary,
    const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FState& Initial,
    const RuneRoomContact::FPlane* SixPlanes, const FSettings& Settings,
    RuneRoomOccupiedContact::FShellQueryScratch& Scratch,
    RuneRoomOccupiedContact::FShellPatchBlock* PatchStorage, int32 PatchCapacity,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork,
    FResult& Out, EFailure& Failure);
}
