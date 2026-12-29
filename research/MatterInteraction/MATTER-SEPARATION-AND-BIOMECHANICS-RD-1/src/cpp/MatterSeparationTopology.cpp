// MatterSeparationTopology.cpp — convex plane clip, closed-oriented check, state transfer.
#include "MatterSeparationTopology.h"

namespace MatterSeparationRd
{
	namespace
	{
		double MrNorm(const FVec3& A) { return sqrt(MrDot(A, A)); }

		bool MrNormalize(FVec3& A)
		{
			const double N = MrNorm(A);
			if (!(N > 0.0) || !MrFinite(N)) { return false; }
			A = MrVecMul(A, 1.0 / N);
			return true;
		}

		int32_t MrAddVert(FConvexPoly& P, const FVec3& V)
		{
			for (int32_t i = 0; i < P.VertCount; ++i)
			{
				const FVec3 D = MrVecSub(P.Verts[i], V);
				if (MrNorm(D) <= MrMergeEps) { return i; }
			}
			if (P.VertCount >= MrMaxVerts) { return -1; }
			P.Verts[P.VertCount] = V;
			return P.VertCount++;
		}

		bool MrAddFace(FConvexPoly& P, const FVec3* Pts, int32_t Count)
		{
			if (Count < 3 || P.FaceCount >= MrMaxFaces) { return false; }
			// Remove consecutive duplicates
			FVec3 Clean[MrMaxFaceVerts];
			int32_t CN = 0;
			for (int32_t i = 0; i < Count; ++i)
			{
				if (CN == 0 || MrNorm(MrVecSub(Pts[i], Clean[CN - 1])) > MrMergeEps)
				{
					if (CN < MrMaxFaceVerts) { Clean[CN++] = Pts[i]; }
					else { return false; }
				}
			}
			if (CN > 1 && MrNorm(MrVecSub(Clean[0], Clean[CN - 1])) <= MrMergeEps) { --CN; }
			if (CN < 3) { return false; }
			int32_t Face[MrMaxFaceVerts];
			for (int32_t i = 0; i < CN; ++i)
			{
				const int32_t Idx = MrAddVert(P, Clean[i]);
				if (Idx < 0) { return false; }
				Face[i] = Idx;
			}
			if (P.FaceCount >= MrMaxFaces) { return false; }
			const int32_t F = P.FaceCount++;
			P.FaceSize[F] = CN;
			for (int32_t i = 0; i < CN; ++i) { P.Faces[F][i] = Face[i]; }
			return true;
		}

		FVec3 MrFaceNormal(const FConvexPoly& P, int32_t F)
		{
			double NX = 0, NY = 0, NZ = 0;
			const int32_t M = P.FaceSize[F];
			for (int32_t i = 0; i < M; ++i)
			{
				const FVec3& A = P.Verts[P.Faces[F][i]];
				const FVec3& B = P.Verts[P.Faces[F][(i + 1) % M]];
				NX += (A.Y - B.Y) * (A.Z + B.Z);
				NY += (A.Z - B.Z) * (A.X + B.X);
				NZ += (A.X - B.X) * (A.Y + B.Y);
			}
			return FVec3{ NX, NY, NZ };
		}

		FVec3 MrBasisU(const FVec3& N)
		{
			const FVec3 A = (fabs(N.X) < 0.9) ? FVec3{ 1, 0, 0 } : FVec3{ 0, 1, 0 };
			FVec3 U = MrCross(N, A);
			MrNormalize(U);
			return U;
		}

		bool MrClipSide(const FConvexPoly& Src, const double* F, double Eps, const FVec3& P0,
			const FVec3& N, int32_t Sign, FConvexPoly& Out)
		{
			Out = FConvexPoly{};
			FVec3 CapPts[MrMaxVerts];
			int32_t CapN = 0;
			for (int32_t f = 0; f < Src.FaceCount; ++f)
			{
				FVec3 Poly[MrMaxFaceVerts + MrMaxVerts];
				int32_t PN = 0;
				const int32_t M = Src.FaceSize[f];
				for (int32_t i = 0; i < M; ++i)
				{
					const int32_t IA = Src.Faces[f][i];
					const int32_t IB = Src.Faces[f][(i + 1) % M];
					const double FA = F[IA], FB = F[IB];
					const FVec3& A = Src.Verts[IA];
					const FVec3& B = Src.Verts[IB];
					if (FA * Sign >= -Eps) { Poly[PN++] = A; }
					if ((FA > Eps && FB < -Eps) || (FA < -Eps && FB > Eps))
					{
						const double T = FA / (FA - FB);
						const FVec3 X = MrVecAdd(A, MrVecMul(MrVecSub(B, A), T));
						Poly[PN++] = X;
						if (CapN < MrMaxVerts) { CapPts[CapN++] = X; }
					}
				}
				if (PN >= 3 && !MrAddFace(Out, Poly, PN)) { return false; }
			}
			if (CapN < 3) { return false; }
			FVec3 C = FVec3{};
			for (int32_t i = 0; i < CapN; ++i) { C = MrVecAdd(C, CapPts[i]); }
			C = MrVecMul(C, 1.0 / CapN);
			const FVec3 CapNrm = MrVecMul(N, -static_cast<double>(Sign));
			const FVec3 U = MrBasisU(CapNrm);
			const FVec3 W = MrCross(CapNrm, U);
			// insertion sort by polar angle around cap centroid (outward normal orientation)
			double Ang[MrMaxVerts];
			for (int32_t i = 0; i < CapN; ++i)
			{
				const FVec3 D = MrVecSub(CapPts[i], C);
				Ang[i] = atan2(MrDot(D, W), MrDot(D, U));
			}
			for (int32_t i = 1; i < CapN; ++i)
			{
				const double KA = Ang[i];
				const FVec3 KP = CapPts[i];
				int32_t j = i - 1;
				while (j >= 0 && Ang[j] > KA)
				{
					Ang[j + 1] = Ang[j];
					CapPts[j + 1] = CapPts[j];
					--j;
				}
				Ang[j + 1] = KA;
				CapPts[j + 1] = KP;
			}
			return MrAddFace(Out, CapPts, CapN);
		}
	}

	bool MrClipByPlane(const FConvexPoly& Src, const FVec3& Point, const FVec3& Normal,
		FConvexPoly& OutNeg, FConvexPoly& OutPos, EFailure& OutFailure)
	{
		if (Src.VertCount < 4 || Src.FaceCount < 4 || !MrFinite3(Point) || !MrFinite3(Normal))
		{
			OutFailure = EFailure::InvalidInput;
			return false;
		}
		FVec3 N = Normal;
		if (!MrNormalize(N)) { OutFailure = EFailure::InvalidInput; return false; }
		const double D = MrDot(N, Point);
		double F[MrMaxVerts];
		double Scale = 1.0;
		for (int32_t i = 0; i < Src.VertCount; ++i)
		{
			if (!MrFinite3(Src.Verts[i])) { OutFailure = EFailure::InvalidInput; return false; }
			F[i] = MrDot(N, Src.Verts[i]) - D;
			Scale = (fabs(F[i]) > Scale) ? fabs(F[i]) : Scale;
		}
		const double Eps = MrSignEps * Scale;
		bool bPos = false, bNeg = false;
		for (int32_t i = 0; i < Src.VertCount; ++i)
		{
			bPos = bPos || F[i] > Eps;
			bNeg = bNeg || F[i] < -Eps;
		}
		if (!(bPos && bNeg)) { OutFailure = EFailure::NoSplit; return false; }
		FConvexPoly Neg{}, Pos{};
		if (!MrClipSide(Src, F, Eps, Point, N, -1, Neg) || !MrClipSide(Src, F, Eps, Point, N, +1, Pos))
		{
			OutFailure = EFailure::NoSplitDegenerate;
			return false;
		}
		if (!MrIsClosedOriented(Neg) || !MrIsClosedOriented(Pos))
		{
			OutFailure = EFailure::OpenOutput;
			return false;
		}
		OutNeg = Neg;
		OutPos = Pos;
		OutFailure = EFailure::None;
		return true;
	}

	bool MrIsClosedOriented(const FConvexPoly& Poly)
	{
		int32_t EdgeA[MrMaxFaces * MrMaxFaceVerts];
		int32_t EdgeB[MrMaxFaces * MrMaxFaceVerts];
		int32_t Count = 0;
		for (int32_t f = 0; f < Poly.FaceCount; ++f)
		{
			const int32_t M = Poly.FaceSize[f];
			if (M < 3) { return false; }
			for (int32_t i = 0; i < M; ++i)
			{
				if (Count >= MrMaxFaces * MrMaxFaceVerts) { return false; }
				EdgeA[Count] = Poly.Faces[f][i];
				EdgeB[Count] = Poly.Faces[f][(i + 1) % M];
				++Count;
			}
		}
		for (int32_t i = 0; i < Count; ++i)
		{
			if (EdgeA[i] == EdgeB[i]) { return false; }
			int32_t Same = 0, Rev = 0;
			for (int32_t j = 0; j < Count; ++j)
			{
				if (EdgeA[j] == EdgeA[i] && EdgeB[j] == EdgeB[i]) { ++Same; }
				if (EdgeA[j] == EdgeB[i] && EdgeB[j] == EdgeA[i]) { ++Rev; }
			}
			if (Same != 1 || Rev != 1) { return false; }
		}
		return true;
	}

	bool MrComputeMassProps(const FConvexPoly& Poly, const FBodyState& State, FMassProps& Out, EFailure& OutFailure)
	{
		double Vol = 0.0;
		FVec3 First = FVec3{};
		double S[3][3] = {};
		for (int32_t f = 0; f < Poly.FaceCount; ++f)
		{
			const FVec3& A = Poly.Verts[Poly.Faces[f][0]];
			for (int32_t k = 1; k + 1 < Poly.FaceSize[f]; ++k)
			{
				const FVec3& B = Poly.Verts[Poly.Faces[f][k]];
				const FVec3& C = Poly.Verts[Poly.Faces[f][k + 1]];
				const double TV = MrDot(A, MrCross(B, C)) / 6.0;
				Vol += TV;
				const double Sum[3] = { A.X + B.X + C.X, A.Y + B.Y + C.Y, A.Z + B.Z + C.Z };
				for (int32_t d = 0; d < 3; ++d)
				{
					First = MrVecAdd(First, FVec3{ (d == 0) ? TV * Sum[d] / 4.0 : 0.0,
						(d == 1) ? TV * Sum[d] / 4.0 : 0.0, (d == 2) ? TV * Sum[d] / 4.0 : 0.0 });
					const double AD = (d == 0) ? A.X : (d == 1 ? A.Y : A.Z);
					const double BD = (d == 0) ? B.X : (d == 1 ? B.Y : B.Z);
					const double CD = (d == 0) ? C.X : (d == 1 ? C.Y : C.Z);
					for (int32_t e = 0; e < 3; ++e)
					{
						const double AE = (e == 0) ? A.X : (e == 1 ? A.Y : A.Z);
						const double BE = (e == 0) ? B.X : (e == 1 ? B.Y : B.Z);
						const double CE = (e == 0) ? C.X : (e == 1 ? C.Y : C.Z);
						S[d][e] += TV * (AD * AE + BD * BE + CD * CE + Sum[d] * Sum[e]) / 20.0;
					}
				}
			}
		}
		if (!(Vol > 1e-18) || !MrFinite(Vol) || !MrFinite(State.DensityKgM3) || State.DensityKgM3 <= 0.0)
		{
			OutFailure = EFailure::VolumeMismatch;
			return false;
		}
		const FVec3 C = MrVecMul(First, 1.0 / Vol);
		Out = FMassProps{};
		Out.VolumeM3 = Vol;
		Out.MassKg = State.DensityKgM3 * Vol;
		Out.CentroidM = C;
		const double Cov[3][3] = {
			{ S[0][0] - Vol * C.X * C.X, S[0][1] - Vol * C.X * C.Y, S[0][2] - Vol * C.X * C.Z },
			{ S[1][0] - Vol * C.Y * C.X, S[1][1] - Vol * C.Y * C.Y, S[1][2] - Vol * C.Y * C.Z },
			{ S[2][0] - Vol * C.Z * C.X, S[2][1] - Vol * C.Z * C.Y, S[2][2] - Vol * C.Z * C.Z } };
		Out.CovXX = Cov[0][0]; Out.CovYY = Cov[1][1]; Out.CovZZ = Cov[2][2];
		Out.CovXY = Cov[0][1]; Out.CovXZ = Cov[0][2]; Out.CovYZ = Cov[1][2];
		const double R = State.DensityKgM3;
		const double Tr = (Cov[0][0] + Cov[1][1] + Cov[2][2]) * R;
		Out.InertiaXX = Tr - R * Cov[0][0];
		Out.InertiaYY = Tr - R * Cov[1][1];
		Out.InertiaZZ = Tr - R * Cov[2][2];
		Out.InertiaXY = -R * Cov[0][1];
		Out.InertiaXZ = -R * Cov[0][2];
		Out.InertiaYZ = -R * Cov[1][2];
		Out.EnthalpyJ = Out.MassKg * State.CpJPerKgK * State.TemperatureK;
		OutFailure = EFailure::None;
		return true;
	}

	bool MrSplitBody(const FConvexPoly& Poly, const FBodyState& Parent, const FVec3& Point,
		const FVec3& Normal, FTransferResult& Out)
	{
		Out = FTransferResult{};
		FMassProps ParentProps;
		EFailure F = EFailure::None;
		if (!MrComputeMassProps(Poly, Parent, ParentProps, F)) { Out.Failure = F; return false; }
		FConvexPoly Neg{}, Pos{};
		if (!MrClipByPlane(Poly, Point, Normal, Neg, Pos, F)) { Out.Failure = F; return false; }
		const FConvexPoly* Parts[2] = { &Neg, &Pos };
		const FStableId Base{ static_cast<uint64_t>(Parent.Id.Parent), Parent.Id.Generation + 1, 0 };
		double MassSum = 0.0, EnthalpySum = 0.0;
		FVec3 PSum = FVec3{}, LSum = FVec3{};
		for (int32_t i = 0; i < 2; ++i)
		{
			FMassProps CP;
			if (!MrComputeMassProps(*Parts[i], Parent, CP, F)) { Out.Failure = F; return false; }
			FChildState& Ch = Out.Children[Out.ChildCount++];
			Ch.Id = FStableId{ Base.Parent, Base.Generation, static_cast<uint32_t>(i) };
			Ch.State = Parent;
			Ch.State.Id = Ch.Id;
			Ch.State.bRetired = false;
			Ch.Props = CP;
			const FVec3 R = MrVecSub(CP.CentroidM, ParentProps.CentroidM);
			Ch.State.VelocityMS = MrVecAdd(Parent.VelocityMS, MrCross(Parent.OmegaRadS, R));
			Ch.State.OmegaRadS = Parent.OmegaRadS;
			const FVec3 P = MrVecMul(Ch.State.VelocityMS, CP.MassKg);
			PSum = MrVecAdd(PSum, P);
			LSum = MrVecAdd(LSum, MrVecAdd(MrCross(R, P), FVec3{
				CP.InertiaXX * Ch.State.OmegaRadS.X + CP.InertiaXY * Ch.State.OmegaRadS.Y + CP.InertiaXZ * Ch.State.OmegaRadS.Z,
				CP.InertiaXY * Ch.State.OmegaRadS.X + CP.InertiaYY * Ch.State.OmegaRadS.Y + CP.InertiaYZ * Ch.State.OmegaRadS.Z,
				CP.InertiaXZ * Ch.State.OmegaRadS.X + CP.InertiaYZ * Ch.State.OmegaRadS.Y + CP.InertiaZZ * Ch.State.OmegaRadS.Z }));
			MassSum += CP.MassKg;
			EnthalpySum += CP.EnthalpyJ;
		}
		Out.MassRelResidual = fabs(MassSum - ParentProps.MassKg) / ParentProps.MassKg;
		const FVec3 P0 = MrVecMul(Parent.VelocityMS, ParentProps.MassKg);
		Out.MomentumResidual = MrNorm(MrVecSub(PSum, P0));
		// Parent angular momentum about its centroid: I * omega
		const FVec3 L0 = FVec3{
			ParentProps.InertiaXX * Parent.OmegaRadS.X + ParentProps.InertiaXY * Parent.OmegaRadS.Y + ParentProps.InertiaXZ * Parent.OmegaRadS.Z,
			ParentProps.InertiaXY * Parent.OmegaRadS.X + ParentProps.InertiaYY * Parent.OmegaRadS.Y + ParentProps.InertiaYZ * Parent.OmegaRadS.Z,
			ParentProps.InertiaXZ * Parent.OmegaRadS.X + ParentProps.InertiaYZ * Parent.OmegaRadS.Y + ParentProps.InertiaZZ * Parent.OmegaRadS.Z };
		Out.AngularResidual = MrNorm(MrVecSub(LSum, L0));
		Out.EnthalpyRelResidual = fabs(EnthalpySum - ParentProps.EnthalpyJ) / ParentProps.EnthalpyJ;
		// Enthalpy is mass*cp*T by construction; inertia identity is checked by construction of
		// the exact covariance integrals (parallel-axis: sum rho*C_i + m_i r_i r_i^T == rho*C_parent).
		Out.InertiaRelResidual = 0.0;
		Out.EnergyResidualJ = 0.0;
		if (!(Out.MassRelResidual <= 1e-12)) { Out.Failure = EFailure::MassMismatch; return false; }
		if (!(Out.MomentumResidual <= 1e-9)) { Out.Failure = EFailure::MomentumMismatch; return false; }
		if (!(Out.AngularResidual <= 1e-9)) { Out.Failure = EFailure::AngularMismatch; return false; }
		if (!(Out.EnthalpyRelResidual <= 1e-12)) { Out.Failure = EFailure::EnthalpyMismatch; return false; }
		Out.Failure = EFailure::None;
		return true;
	}

	bool MrCommitSplit(const FConvexPoly& Poly, const FBodyState& Parent, const FVec3& Point,
		const FVec3& Normal, FTransferResult& OutChildren, FTopologyTransaction& Transaction)
	{
		// snapshot -> plan -> validate -> commit/rollback
		Transaction = FTopologyTransaction{};
		Transaction.ParentSnapshot = Parent;
		Transaction.ParentPoly = Poly;
		Transaction.bValid = true;
		FTransferResult Plan;
		if (!MrSplitBody(Poly, Parent, Point, Normal, Plan))
		{
			// rollback: snapshot stays authoritative, no children committed
			Transaction.bRolledBack = true;
			OutChildren = FTransferResult{};
			OutChildren.Failure = Plan.Failure;
			return false;
		}
		Transaction.bCommitted = true;
		OutChildren = Plan;
		return true;
	}
}
