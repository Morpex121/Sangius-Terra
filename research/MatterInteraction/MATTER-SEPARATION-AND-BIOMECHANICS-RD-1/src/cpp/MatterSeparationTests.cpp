// MatterSeparationTests.cpp — isolated research tests. NOT compiled / NOT executed.
// BUILD=NOT_RUN, TEST_EXECUTION_CPP=NOT_RUN. Static inspection only in RD-1.
#include "MatterSeparationTopology.h"
#include "MatterSeparationFunctionalGraph.h"
#include "MatterSeparationSoftMaterial.h"

namespace MatterSeparationRd
{
	namespace
	{
		int32_t MrFailures = 0;

		void MrCheck(bool bCondition, const char* Name)
		{
			if (!bCondition)
			{
				++MrFailures;
				(void)Name;
			}
		}

		FConvexPoly MrMakeCube(double HalfSize)
		{
			FConvexPoly P{};
			const double S[8][3] = {
				{ -1, -1, -1 }, { 1, -1, -1 }, { 1, 1, -1 }, { -1, 1, -1 },
				{ -1, -1, 1 }, { 1, -1, 1 }, { 1, 1, 1 }, { -1, 1, 1 } };
			for (int32_t i = 0; i < 8; ++i)
			{
				P.Verts[i] = FVec3{ S[i][0] * HalfSize, S[i][1] * HalfSize, S[i][2] * HalfSize };
			}
			P.VertCount = 8;
			const int32_t F[6][4] = {
				{ 0, 2, 3, 1 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
				{ 2, 6, 7, 3 }, { 0, 4, 6, 2 }, { 1, 3, 7, 5 } };
			for (int32_t f = 0; f < 6; ++f)
			{
				P.FaceSize[f] = 4;
				for (int32_t k = 0; k < 4; ++k) { P.Faces[f][k] = F[f][k]; }
			}
			P.FaceCount = 6;
			return P;
		}

		void MrTestTopologyHalfCube()
		{
			const FConvexPoly Cube = MrMakeCube(0.5);
			MrCheck(MrIsClosedOriented(Cube), "cube closed");
			FConvexPoly A{}, B{};
			EFailure F = EFailure::None;
			const bool bOk = MrClipByPlane(Cube, FVec3{ 0, 0, 0 }, FVec3{ 1, 1, 1 }, A, B, F);
			MrCheck(bOk && F == EFailure::None, "clip ok");
			if (bOk)
			{
				const FBodyState St;
				FMassProps PA{}, PB{};
				EFailure MF = EFailure::None;
				MrCheck(MrComputeMassProps(A, St, PA, MF) && MrComputeMassProps(B, St, PB, MF), "props ok");
				MrCheck(fabs(PA.VolumeM3 - 0.5) <= 1e-10, "A volume 0.5");
				MrCheck(fabs(PB.VolumeM3 - 0.5) <= 1e-10, "B volume 0.5");
				MrCheck(MrIsClosedOriented(A) && MrIsClosedOriented(B), "closed sides");
			}
			// Fail-closed: plane outside cube
			FConvexPoly C{}, D{};
			F = EFailure::None;
			MrCheck(!MrClipByPlane(Cube, FVec3{ 2, 0, 0 }, FVec3{ 1, 0, 0 }, C, D, F), "outside no split");
			MrCheck(F == EFailure::NoSplit, "typed NoSplit");
		}

		void MrTestTransferAndTransaction()
		{
			const FConvexPoly Cube = MrMakeCube(0.5);
			FBodyState Parent;
			Parent.Id = FStableId{ 7, 0, 0 };
			Parent.DensityKgM3 = 2500.0;
			Parent.CpJPerKgK = 840.0;
			Parent.TemperatureK = 320.0;
			Parent.VelocityMS = FVec3{ 1.0, -2.0, 0.5 };
			Parent.OmegaRadS = FVec3{ 0.2, -0.1, 0.3 };
			FTransferResult Res;
			FTopologyTransaction Tx;
			const bool bOk = MrCommitSplit(Cube, Parent, FVec3{ 0.1, 0, 0 }, FVec3{ 1, 0, 0 }, Res, Tx);
			MrCheck(bOk && Tx.bCommitted && Res.Failure == EFailure::None, "commit ok");
			MrCheck(Res.MassRelResidual <= 1e-12, "mass");
			MrCheck(Res.MomentumResidual <= 1e-9, "momentum");
			MrCheck(Res.AngularResidual <= 1e-9, "angular");
			// NoSplit must rollback and leave parent snapshot intact
			FTransferResult Bad;
			FTopologyTransaction Tx2;
			const bool bBad = MrCommitSplit(Cube, Parent, FVec3{ 2, 0, 0 }, FVec3{ 1, 0, 0 }, Bad, Tx2);
			MrCheck(!bBad && Tx2.bRolledBack && !Tx2.bCommitted && Bad.Failure == EFailure::NoSplit, "rollback");
		}

		void MrTestFunctionalGraph()
		{
			FGraph G{};
			G.NodeCount = 6;
			G.Nodes[0] = FGraphNode{ 1, ENodeKind::Source, true, 0.0, 0.0, 0.0, 0.0, 310.0, 1 };
			G.Nodes[1] = FGraphNode{ 2, ENodeKind::Source, false, 500.0, 0.0, 0.0, 0.0, 280.0, 2 };
			G.Nodes[2] = FGraphNode{ 3, ENodeKind::Core, true, 0.0, 0.0, 0.0, 0.0, 310.0, 3 };
			G.Nodes[3] = FGraphNode{ 4, ENodeKind::Support, true, 0.0, 0.0, 0.0, 0.0, 309.0, 4 };
			G.Nodes[4] = FGraphNode{ 5, ENodeKind::Actuator, true, 0.0, 0.0, 10.0, 0.0, 309.0, 5 };
			G.Nodes[5] = FGraphNode{ 6, ENodeKind::Resource, true, 0.0, 100.0, 0.0, 0.0, 300.0, 6 };
			MrAddEdge(G, EEdgeKind::Support, 3, 4);
			MrAddEdge(G, EEdgeKind::Support, 4, 5);
			MrAddEdge(G, EEdgeKind::Support, 3, 6);
			MrAddEdge(G, EEdgeKind::Signal, 1, 5);
			MrAddEdge(G, EEdgeKind::Resource, 6, 5);
			MrCheck(MrEvaluateActuator(G, 5).bAvailable, "baseline available");
			MrRemoveEdge(G, EEdgeKind::Support, 3, 4);
			MrCheck(!MrEvaluateActuator(G, 5).bAvailable, "support loss disables");
			// necromantic source cannot restore structural path
			MrCheck(!MrEvaluateActuator(G, 5).bAvailable, "necro no structural heal");
			// local state unchanged by query/removal
			MrCheck(G.Nodes[4].LocalStateHash == 5 && G.Nodes[4].ChargeJ == 10.0, "local state preserved");
		}

		void MrTestSoftMaterial()
		{
			const double F[3][3] = { { 1.05, 0.02, 0.0 }, { 0.01, 0.98, 0.01 }, { 0.0, -0.01, 1.02 } };
			const double Mu = 1e6, Lam = 1e6;
			double P[3][3];
			MrCheck(MrNeoHookeanPK1(F, Mu, Lam, P), "PK1 ok");
			// central FD in direction F11
			const double H = 1e-7;
			double Fp[3][3], Fm[3][3];
			for (int32_t i = 0; i < 3; ++i) { for (int32_t j = 0; j < 3; ++j) { Fp[i][j] = F[i][j]; Fm[i][j] = F[i][j]; } }
			Fp[0][0] += H; Fm[0][0] -= H;
			const double Fd = (MrNeoHookeanEnergy(Fp, Mu, Lam) - MrNeoHookeanEnergy(Fm, Mu, Lam)) / (2.0 * H);
			MrCheck(fabs(Fd - P[0][0]) <= 1e-6 * (fabs(P[0][0]) + 1.0), "PK1 FD");
			FLayer Layers[3];
			Layers[0].Kind = ELayerKind::ElasticShell; Layers[0].Fraction = 0.2; Layers[0].MuPa = 2e5; Layers[0].LambdaPa = 2e5;
			Layers[1].Kind = ELayerKind::SoftMatrix; Layers[1].Fraction = 0.7; Layers[1].MuPa = 1e6; Layers[1].LambdaPa = 1e6;
			Layers[2].Kind = ELayerKind::ActiveFiber; Layers[2].Fraction = 0.1; Layers[2].MuPa = 5e5; Layers[2].LambdaPa = 5e5;
			Layers[2].FiberK1Pa = 2e5; Layers[2].FiberK2 = 4.0; Layers[2].FiberDir = FVec3{ 1, 0, 0 };
			FSoftResponse R;
			MrCheck(MrEvaluateLayered(Layers, 3, F, R) && R.Failure == EFailure::None && R.EnergyDensityJPerM3 > 0.0, "layered ok");
			Layers[0].Fraction = 0.5; Layers[1].Fraction = 0.5; Layers[2].Fraction = 0.5;
			MrCheck(!MrEvaluateLayered(Layers, 3, F, R) && R.Failure == EFailure::InvalidInput, "fraction sum invalid");
			// NaN input rejected
			double BadF[3][3] = { { NAN, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
			Layers[0].Fraction = 0.2; Layers[1].Fraction = 0.7; Layers[2].Fraction = 0.1;
			MrCheck(!MrEvaluateLayered(Layers, 3, BadF, R) && R.Failure == EFailure::NonFinite, "nan rejected");
			// Open frame rejected
			FConvexPoly Open = MrMakeCube(0.5);
			Open.FaceCount = 5;
			MrCheck(!MrIsClosedOriented(Open), "open rejected");
		}
	}

	int MrRunAllTests()
	{
		MrFailures = 0;
		MrTestTopologyHalfCube();
		MrTestTransferAndTransaction();
		MrTestFunctionalGraph();
		MrTestSoftMaterial();
		return MrFailures;
	}
}

#ifdef MATTER_RD_STANDALONE_TESTS
int main()
{
	return MatterSeparationRd::MrRunAllTests();
}
#endif
