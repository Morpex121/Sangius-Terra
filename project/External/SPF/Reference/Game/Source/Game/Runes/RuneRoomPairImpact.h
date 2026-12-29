#pragma once

#include "RuneRoomRigidBody.h"

namespace RuneRoomPairImpact
{
constexpr double UnitNormalTolerance = 1.e-8;
constexpr double AuditTolerance = 1.e-10;

struct GAME_API FResult
{
	RuneRoomRigidBody::FState StateA;
	RuneRoomRigidBody::FState StateB;
	double NormalImpulseNs = 0;
	FVector3d TangentImpulseNs = FVector3d::ZeroVector;
	double DissipationJ = 0;
};

/** Pure SI instantaneous two-dynamic-body impact at an already authenticated shared point.
 * Normal is unit length (within UnitNormalTolerance), directed A to B; accepted normals are normalized.
 * Impulse on B is NormalImpulseNs * normalized Normal + TangentImpulseNs; A receives its negative.
 * Restitution is [0,1], friction is finite and nonnegative. Separating/resting contact gets no impulse.
 * One normal restitution solve followed by one post-normal-slip-direction Coulomb solve, clamped
 * to friction * normal impulse and the directional stopping impulse. Full rotated inertia is used.
 * Anisotropic coupling can leave transverse slip and change the normal restitution after friction;
 * this is not a coupled maximum-dissipation/static-friction or manifold complementarity solver.
 * No geometry/source authentication, CCD, penetration correction, pose/time integration, immovable
 * bodies, heat allocation, persistent contact, actors, allocations, or production integration.
 * Fixed upper operation count; no convergence loops. Ill-conditioned/overflowing data reject.
 * Energy noncreation and momentum are checked with finite activity-scaled AuditTolerance roundoff
 * gates, not interval certificates. Tiny admitted positive roundoff reports zero dissipation.
 * Out (all states and diagnostics) publishes only on success. Inputs never mutate; Failure always writes.
 */
GAME_API bool Solve(const RuneRoomRigidBody::FBody& A, const RuneRoomRigidBody::FBody& B,
	const FVector3d& PointWorldM, const FVector3d& NormalAToB, double Restitution, double Friction,
	FResult& Out, RuneRoomRigidBody::EFailure& Failure);
}
