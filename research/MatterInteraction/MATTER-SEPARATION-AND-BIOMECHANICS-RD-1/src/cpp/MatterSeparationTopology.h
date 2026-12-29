// MatterSeparationTopology.h — scoped convex polyhedron plane split + transaction.
// Scope: closed, outward-oriented, convex polyhedra with <= MrMaxVerts vertices.
// Fail-closed for non-convex/open/non-manifold input (unsupported geometry policy).
#pragma once
#include "MatterSeparationTypes.h"

namespace MatterSeparationRd
{
	constexpr int32_t MrMaxVerts = 64;
	constexpr int32_t MrMaxFaces = 32;
	constexpr int32_t MrMaxFaceVerts = 16;
	constexpr double MrSignEps = 1e-12;
	constexpr double MrMergeEps = 1e-10;

	struct FConvexPoly
	{
		FVec3 Verts[MrMaxVerts];
		int32_t VertCount = 0;
		int32_t Faces[MrMaxFaces][MrMaxFaceVerts];
		int32_t FaceSize[MrMaxFaces];
		int32_t FaceCount = 0;
	};

	struct FMassProps
	{
		double VolumeM3 = 0.0;
		double MassKg = 0.0;
		FVec3 CentroidM = FVec3{};
		double CovXX = 0, CovYY = 0, CovZZ = 0, CovXY = 0, CovXZ = 0, CovYZ = 0; // integral x x^T dV
		double InertiaXX = 0, InertiaYY = 0, InertiaZZ = 0, InertiaXY = 0, InertiaXZ = 0, InertiaYZ = 0;
		double EnthalpyJ = 0.0;
	};

	struct FChildState
	{
		FStableId Id;
		FBodyState State;
		FMassProps Props;
	};

	struct FTransferResult
	{
		FChildState Children[2];
		int32_t ChildCount = 0;
		double MassRelResidual = 0.0;
		double MomentumResidual = 0.0;
		double AngularResidual = 0.0;
		double EnthalpyRelResidual = 0.0;
		double InertiaRelResidual = 0.0;
		double EnergyResidualJ = 0.0;
		EFailure Failure = EFailure::None;
	};

	struct FTopologyTransaction
	{
		FBodyState ParentSnapshot;
		FConvexPoly ParentPoly;
		bool bValid = false;
		bool bCommitted = false;
		bool bRolledBack = false;
	};

	// Pure geometry. On failure OutA/OutB are untouched.
	bool MrClipByPlane(const FConvexPoly& Src, const FVec3& Point, const FVec3& Normal,
		FConvexPoly& OutNeg, FConvexPoly& OutPos, EFailure& OutFailure);
	bool MrIsClosedOriented(const FConvexPoly& Poly);
	bool MrComputeMassProps(const FConvexPoly& Poly, const FBodyState& State, FMassProps& Out, EFailure& OutFailure);
	bool MrSplitBody(const FConvexPoly& Poly, const FBodyState& Parent, const FVec3& Point,
		const FVec3& Normal, FTransferResult& Out);
	bool MrCommitSplit(const FConvexPoly& Poly, const FBodyState& Parent, const FVec3& Point,
		const FVec3& Normal, FTransferResult& OutChildren, FTopologyTransaction& Transaction);
}
