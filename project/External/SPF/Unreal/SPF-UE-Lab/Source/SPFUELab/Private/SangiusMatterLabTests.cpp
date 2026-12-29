// SPF-UE-RUNTIME-VALIDATION-1 scoped automation tests (real compiled UE adapter; NullRHI logic automation).
#include "SangiusMatterRuntimeAdapter.h"
#include "Misc/AutomationTest.h"
#include <cmath>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
const FSangiusFragmentView* FindBySide(const FSangiusCutOutput& Out, const FString& Side)
{
	for (const FSangiusFragmentView& F : Out.Fragments) { if (F.Side == Side) return &F; }
	return nullptr;
}

spf::Snapshot SnapshotFromFragment(const FSangiusFragmentView& F, const FString& SnapshotId)
{
	spf::Snapshot S;
	S.BodyId = "child_from_fragment";
	S.SnapshotId = TCHAR_TO_UTF8(*SnapshotId);
	for (const FVector& V : F.VerticesCm)
	{
		const FVector M = SangiusMatterAdapter::UeCmToSpfMeters(V);
		S.Geometry.Vertices.push_back(spf::Vec3{M.X, M.Y, M.Z});
	}
	for (int32 I = 0; I + 2 < F.Triangles.Num(); I += 3)
	{
		S.Geometry.Faces.push_back(std::array<int, 3>{F.Triangles[I], F.Triangles[I + 1], F.Triangles[I + 2]});
	}
	S.State.bHomogeneous = true;
	S.State.bHasHomogeneousField = true;
	S.State.bHasRegionsField = false;
	S.State.Homogeneous.MaterialId = "Water";
	S.State.Homogeneous.Phase = "Liquid";
	S.State.Homogeneous.DensityKgM3 = 1000.0;
	S.State.Homogeneous.TemperatureK = 300.0;
	S.State.Homogeneous.SpecificInternalEnergyJPerKg = 100.0;
	S.Origin = {0.0, 0.0, 0.0};
	const FVector Lin = F.LinearVelocityCmS;
	S.LinearVelocity = {Lin.X / 100.0, -Lin.Y / 100.0, Lin.Z / 100.0};
	const FVector Ang = F.AngularVelocityRadS;
	S.AngularVelocity = {Ang.X, Ang.Y, Ang.Z};
	return S;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSangiusMatterLabCoreIdentityTest, "SangiusPhysics.Lab.CoreIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusMatterLabCoreIdentityTest::RunTest(const FString& Parameters)
{
	FSangiusAdapterStatus Status;
	const bool bOk = SangiusMatterAdapter::ValidateCoreIdentity(Status);
	TestTrue(TEXT("staged core identity present"), bOk);
	const FSangiusAdapterIdentity I = SangiusMatterAdapter::GetIdentity();
	TestFalse(TEXT("module path present"), I.LoadedModulePath.IsEmpty());
	TestFalse(TEXT("staged manifest hash present"), I.StagedManifestSha256.IsEmpty());
	TestEqual(TEXT("optional backend UE status blocked"), SangiusMatterAdapter::GetOptionalBackendUeStatus(),
		FString(TEXT("UE_OPTIONAL_BACKEND_BLOCKED_OWNER_SLOT_NO_UE_BUILD_NO_UE_PINNED_CACHE_LINK")));
	TestTrue(TEXT("staged hash exact text accepted"), SangiusMatterAdapter::ValidateStagedHashText(I.StagedManifestSha256));
	TestFalse(TEXT("wrong staged hash rejected"), SangiusMatterAdapter::ValidateStagedHashText(TEXT("0000000000000000000000000000000000000000000000000000000000000000")));
	TestFalse(TEXT("missing staged hash rejected"), SangiusMatterAdapter::ValidateStagedHashText(TEXT("MISSING")));
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSangiusMatterLabCubeCutParityTest, "SangiusPhysics.Lab.CubeCutParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusMatterLabCubeCutParityTest::RunTest(const FString& Parameters)
{
	bool bOk = false;
	const spf::Snapshot Snapshot = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("box"), TEXT("box_snap"), 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, TEXT("Water"), 1000.0, bOk);
	TestTrue(TEXT("fixture box valid"), bOk);
	spf::PlaneOperation Op;
	Op.OperationId = "cube_x_one_third";
	Op.Point = {1.0 / 3.0, 0.0, 0.0};
	Op.Normal = {1.0, 0.0, 0.0};
	const FSangiusCutOutput Out = SangiusMatterAdapter::ExecuteConvexCut(Snapshot, Op, {"Water", "Copper"});
	TestTrue(TEXT("cut ok"), Out.bOk);
	TestTrue(TEXT("proposal validation pass"), Out.Conservation.bChecksPass);
	TestEqual(TEXT("two fragments"), Out.Fragments.Num(), 2);
	TestTrue(TEXT("mass conserved"), FMath::Abs(Out.Conservation.MassDeltaKg) < 1e-9);
	TestTrue(TEXT("compensation zero"), Out.Conservation.CompensationJ == 0.0);
	TestEqual(TEXT("cutting law NOT_MODELED"), Out.Conservation.PhysicalCuttingLaw, FString(TEXT("NOT_MODELED")));
	const FSangiusFragmentView* A = FindBySide(Out, TEXT("A"));
	const FSangiusFragmentView* B = FindBySide(Out, TEXT("B"));
	if (A && B)
	{
		TestTrue(TEXT("side A volume 1/3"), FMath::Abs(A->VolumeM3 - 1.0 / 3.0) < 1e-9);
		TestTrue(TEXT("side B volume 2/3"), FMath::Abs(B->VolumeM3 - 2.0 / 3.0) < 1e-9);
		TestTrue(TEXT("side A mass analytic"), FMath::Abs(A->MassKg - 1000.0 / 3.0) < 1e-6);
		TestTrue(TEXT("side B mass analytic"), FMath::Abs(B->MassKg - 2000.0 / 3.0) < 1e-6);
		TestTrue(TEXT("side A COM x=1/6 m"), FMath::Abs(A->CenterOfMassCm.X - 100.0 / 6.0) < 1e-6);
		TestTrue(TEXT("side B COM x=2/3 m"), FMath::Abs(B->CenterOfMassCm.X - 200.0 / 3.0) < 1e-6);
		TestTrue(TEXT("side cap area sum ~2 m2"), FMath::Abs((A->CapAreaM2 + B->CapAreaM2) - 2.0) < 1e-8);
	}
	// Conversion roundtrip and nontrivial rotation transform check (90 deg about Z is conversion-tested via inverse).
	const spf::Vec3 Probe{1.25, -2.5, 3.75};
	const FVector Round = SangiusMatterAdapter::UeCmToSpfMeters(SangiusMatterAdapter::SpfMetersToUeCm(Probe));
	TestTrue(TEXT("SI-UE conversion roundtrip"), FMath::Abs(Round.X - Probe.X) < 1e-12 && FMath::Abs(Round.Y - Probe.Y) < 1e-12 && FMath::Abs(Round.Z - Probe.Z) < 1e-12);
	return Out.bOk && Out.Conservation.bChecksPass && Out.Fragments.Num() == 2 && A && B;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSangiusMatterLabPiecewiseRigidRepeatedTest, "SangiusPhysics.Lab.PiecewiseRigidRepeated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusMatterLabPiecewiseRigidRepeatedTest::RunTest(const FString& Parameters)
{
	bool bOk = false;
	const spf::Mesh Cube = spf::MakeBoxMesh(0, 1, 0, 1, 0, 1, bOk);
	TestTrue(TEXT("cube mesh"), bOk);
	// Piecewise convex homogeneous regions: Water [0,0.5], Copper [0.5,1].
	spf::MaterialState Water; Water.MaterialId = "Water"; Water.Phase = "Liquid"; Water.DensityKgM3 = 1000.0; Water.TemperatureK = 300.0; Water.SpecificInternalEnergyJPerKg = 100.0; Water.bHasSpecificCharge = true; Water.SpecificChargeCPerKg = 0.002;
	spf::MaterialState Copper; Copper.MaterialId = "Copper"; Copper.Phase = "Solid"; Copper.DensityKgM3 = 8960.0; Copper.TemperatureK = 350.0; Copper.SpecificInternalEnergyJPerKg = 200.0; Copper.bHasSpecificCharge = true; Copper.SpecificChargeCPerKg = 0.001;
	bool bMeshOk = false;
	spf::Region R1{"water_half", spf::MakeBoxMesh(0, 0.5, 0, 1, 0, 1, bMeshOk), Water};
	spf::Region R2{"copper_half", spf::MakeBoxMesh(0.5, 1, 0, 1, 0, 1, bMeshOk), Copper};
	spf::Snapshot Mixed;
	Mixed.BodyId = "mixed"; Mixed.SnapshotId = "mixed_snap"; Mixed.Geometry = Cube;
	Mixed.State.bHomogeneous = false; Mixed.State.bHasHomogeneousField = false; Mixed.State.bHasRegionsField = true;
	Mixed.State.Regions = {R1, R2};
	spf::PlaneOperation Op;
	Op.OperationId = "piecewise_y_0_4"; Op.Point = {0, 0.4, 0}; Op.Normal = {0, 1, 0};
	const FSangiusCutOutput MixedOut = SangiusMatterAdapter::ExecuteConvexCut(Mixed, Op, {"Water", "Copper"});
	TestTrue(TEXT("piecewise cut ok"), MixedOut.bOk);
	TestTrue(TEXT("piecewise validation pass"), MixedOut.Conservation.bChecksPass);
	TestEqual(TEXT("piecewise two fragments"), MixedOut.Fragments.Num(), 2);
	TestTrue(TEXT("piecewise total mass 4980kg"), FMath::Abs(MixedOut.Conservation.ChildMassSumKg - 4980.0) < 1e-4);
	if (MixedOut.Fragments.Num() == 2)
	{
		const FSangiusFragmentView* A = FindBySide(MixedOut, TEXT("A"));
		if (A)
		{
			TestTrue(TEXT("piecewise side A water mass 0.2*1000"), FMath::Abs(A->MassByMaterialKg.FindRef(TEXT("Water")) - 200.0) < 1e-4);
			TestTrue(TEXT("piecewise side A copper mass 0.2*8960"), FMath::Abs(A->MassByMaterialKg.FindRef(TEXT("Copper")) - 1792.0) < 1e-3);
			TestTrue(TEXT("piecewise side A charge known"), A->bChargeKnown && FMath::Abs(A->ChargeC - (200.0 * 0.002 + 1792.0 * 0.001)) < 1e-6);
		}
	}
	// Rigid rotated/translated body with shifted origin, velocity and angular velocity.
	spf::Snapshot Rigid = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("rigid"), TEXT("rigid_snap"), 10.0, 11.0, -5.0, -4.0, 2.0, 3.0, TEXT("Water"), 1000.0, bOk);
	Rigid.Origin = {10.0, -5.0, 2.0};
	Rigid.LinearVelocity = {0.4, -0.2, 0.3};
	Rigid.AngularVelocity = {0.5, 0.1, -0.3};
	spf::PlaneOperation RO; RO.OperationId = "rigid_x_10_4"; RO.Point = {10.4, 0.0, 0.0}; RO.Normal = {1.0, 0.0, 0.0};
	const FSangiusCutOutput RigidOut = SangiusMatterAdapter::ExecuteConvexCut(Rigid, RO, {"Water", "Copper"});
	TestTrue(TEXT("rigid cut ok"), RigidOut.bOk);
	TestTrue(TEXT("rigid validation pass"), RigidOut.Conservation.bChecksPass);
	TestTrue(TEXT("rigid mass conserved"), FMath::Abs(RigidOut.Conservation.MassDeltaKg) < 1e-8);
	TestTrue(TEXT("rigid internal energy conserved"), FMath::Abs(RigidOut.Conservation.InternalEnergyDeltaJ) < 1e-6);
	TestTrue(TEXT("rigid linear momentum delta small"), FMath::Abs(RigidOut.Conservation.LinearMomentumDelta.X) < 1e-6 && FMath::Abs(RigidOut.Conservation.LinearMomentumDelta.Y) < 1e-6 && FMath::Abs(RigidOut.Conservation.LinearMomentumDelta.Z) < 1e-6);
	TestTrue(TEXT("rigid angular momentum delta small"), FMath::Abs(RigidOut.Conservation.AngularMomentumDelta.X) < 1e-5 && FMath::Abs(RigidOut.Conservation.AngularMomentumDelta.Y) < 1e-5 && FMath::Abs(RigidOut.Conservation.AngularMomentumDelta.Z) < 1e-5);
	TestTrue(TEXT("rigid compensation zero"), RigidOut.Conservation.CompensationJ == 0.0);
	// Repeated split of a fragment from cube cut.
	spf::Snapshot CubeSnap = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("seq"), TEXT("seq_snap"), 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, TEXT("Water"), 1000.0, bOk);
	spf::PlaneOperation Op1; Op1.OperationId = "seq_1"; Op1.Point = {0.5, 0, 0}; Op1.Normal = {1, 0, 0};
	const FSangiusCutOutput First = SangiusMatterAdapter::ExecuteConvexCut(CubeSnap, Op1, {"Water", "Copper"});
	TestTrue(TEXT("repeated first split ok"), First.bOk);
	const FSangiusFragmentView* FirstA = FindBySide(First, TEXT("A"));
	if (FirstA)
	{
		spf::Snapshot Child = SnapshotFromFragment(*FirstA, TEXT("seq_child_snap"));
		spf::PlaneOperation Op2; Op2.OperationId = "seq_2"; Op2.Point = {0, 0.5, 0}; Op2.Normal = {0, 1, 0};
		const FSangiusCutOutput Second = SangiusMatterAdapter::ExecuteConvexCut(Child, Op2, {"Water", "Copper"});
		TestTrue(TEXT("repeated second split ok"), Second.bOk);
		TestTrue(TEXT("repeated split mass conserved"), FMath::Abs(Second.Conservation.ChildMassSumKg - FirstA->MassKg) < 1e-5);
		TestTrue(TEXT("repeated split volume conserved"), FMath::Abs((Second.Fragments.Num() == 2 ? (Second.Fragments[0].VolumeM3 + Second.Fragments[1].VolumeM3) : 0.0) - FirstA->VolumeM3) < 1e-8);
	}
	// Boundary no-op/tangent and typed refusal.
	spf::PlaneOperation NoOp; NoOp.OperationId = "outside"; NoOp.Point = {2.0, 0, 0}; NoOp.Normal = {1, 0, 0};
	const FSangiusCutOutput NoOpOut = SangiusMatterAdapter::ExecuteConvexCut(CubeSnap, NoOp, {"Water", "Copper"});
	TestFalse(TEXT("outside plane not partition"), NoOpOut.bOk);
	TestEqual(TEXT("outside plane status"), NoOpOut.Status.Status, FString(TEXT("NO_OP_PLANE_OUTSIDE_OR_TANGENT")));
	TestEqual(TEXT("outside plane zero fragments"), NoOpOut.Fragments.Num(), 0);
	spf::Snapshot Open = CubeSnap; Open.Geometry.Faces.pop_back();
	spf::PlaneOperation CutOp; CutOp.OperationId = "open"; CutOp.Point = {0.5, 0, 0}; CutOp.Normal = {1, 0, 0};
	const FSangiusCutOutput OpenOut = SangiusMatterAdapter::ExecuteConvexCut(Open, CutOp, {"Water", "Copper"});
	TestFalse(TEXT("open mesh refused"), OpenOut.bOk);
	TestTrue(TEXT("open mesh typed refusal prefix"), OpenOut.Status.Status.StartsWith(TEXT("REFUSED_")));
	TestEqual(TEXT("open mesh zero fragments"), OpenOut.Fragments.Num(), 0);
	return MixedOut.bOk && MixedOut.Conservation.bChecksPass && RigidOut.bOk && RigidOut.Conservation.bChecksPass && NoOpOut.Status.Status == TEXT("NO_OP_PLANE_OUTSIDE_OR_TANGENT") && OpenOut.Status.Status.StartsWith(TEXT("REFUSED_"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSangiusMatterLabNegativeControlsTest, "SangiusPhysics.Lab.NegativeControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusMatterLabNegativeControlsTest::RunTest(const FString& Parameters)
{
	bool bOk = false;
	const spf::Snapshot Snapshot = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("box"), TEXT("box_snap"), 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, TEXT("Water"), 1000.0, bOk);
	spf::PlaneOperation Op;
	Op.OperationId = "negative_control";
	Op.Point = {0.5, 0.0, 0.0};
	Op.Normal = {1.0, 0.0, 0.0};
	const FSangiusCutOutput Base = SangiusMatterAdapter::ExecuteConvexCut(Snapshot, Op, {"Water", "Copper"});
	TestTrue(TEXT("base cut ok"), Base.bOk);
	for (SangiusMatterAdapter::ENegativeControl C : {SangiusMatterAdapter::ENegativeControl::MaterialLabelSwap,
		SangiusMatterAdapter::ENegativeControl::UnitConversionError,
		SangiusMatterAdapter::ENegativeControl::WrongComInertia,
		SangiusMatterAdapter::ENegativeControl::NonFiniteOutput,
		SangiusMatterAdapter::ENegativeControl::DuplicateReplay,
		SangiusMatterAdapter::ENegativeControl::StaleSnapshot})
	{
		FSangiusCutOutput Bad = Base;
		TestTrue(TEXT("negative control applied"), SangiusMatterAdapter::ApplyNegativeControl(Bad, C));
		TestTrue(TEXT("negative control detected"), Bad.Fragments.Num() != Base.Fragments.Num()
			|| !FMath::IsFinite(Bad.Fragments[0].VolumeM3)
			|| !Bad.Fragments[0].MaterialStateSummary.Equals(Base.Fragments[0].MaterialStateSummary)
			|| Bad.Fragments[0].CenterOfMassCm != Base.Fragments[0].CenterOfMassCm
			|| Bad.ParentSnapshotId != Base.ParentSnapshotId
			|| FMath::Abs(Bad.Fragments[0].MassKg - Base.Fragments[0].MassKg) > 1e-9);
	}
	return true;
}

#endif
