// Experimental source-only automation tests for the CraftRD1 headers.
// STATUS: NATIVE_SOURCE_CANDIDATE_UNVERIFIED — NEVER COMPILED OR RUN.
// Not added to any .Build.cs; requires a future explicit owner-approved gate.
// Test names are proposed only; they are NOT registered in the project.

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "CraftProcessTypes.h"
#include "CraftMaterialStateView.h"
#include "CraftProcessHistory.h"
#include "CraftInterfaceProposal.h"
#include "CraftOperationTransaction.h"
#include "CraftProcessGraph.h"
#include "CraftPropertyQuery.h"
#include "CraftBudgetProposal.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftRD1EnthalpySegmentsTest,
	"Game.CraftRD1.EnthalpySegments", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCraftRD1EnthalpySegmentsTest::RunTest(const FString& Parameters)
{
	using namespace CraftRD1;
	FThermalSegmentModel M;
	M.CpSolid_JkgK = 500.0;
	M.CpLiquid_JkgK = 700.0;
	M.TmeltK = 1000.0;
	M.LatentFusion_Jkg = 200000.0;
	M.TrefK = 0.0;
	const double HSolid = 500000.0;
	const double HPlateau = HSolid + 0.5 * 200000.0;
	double T = 0.0;
	double Fs = 0.0;
	TestTrue(TEXT("plateau state valid"), M.StateFromEnthalpy(HPlateau, T, Fs));
	TestTrue(TEXT("plateau temperature"), FMath::IsNearlyEqual(T, 1000.0, 1.0e-9));
	TestTrue(TEXT("plateau fraction"), FMath::IsNearlyEqual(Fs, 0.5, 1.0e-9));
	TestFalse(TEXT("negative enthalpy rejected"), M.StateFromEnthalpy(-1.0, T, Fs));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftRD1InterfaceTest,
	"Game.CraftRD1.InterfaceSpringsCohesive", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCraftRD1InterfaceTest::RunTest(const FString& Parameters)
{
	using namespace CraftRD1;
	TestTrue(TEXT("series spring"), FMath::IsNearlyEqual(SpringsSeriesNm(2.0e6, 3.0e6), 1.2e6, 1.0));
	TestTrue(TEXT("parallel spring"), FMath::IsNearlyEqual(SpringsParallelNm(2.0e6, 3.0e6), 5.0e6, 1.0));
	const FCohesiveResult C = EvaluateCohesive(30.0e6, 2.0e-5, 1.0e-5, 0.0);
	TestTrue(TEXT("cohesive valid"), C.bValid);
	TestTrue(TEXT("Gc"), FMath::IsNearlyEqual(C.Gc_Jm2, 300.0, 1.0e-6));
	const FCohesiveResult Full = EvaluateCohesive(30.0e6, 2.0e-5, 5.0e-5, 0.0);
	TestTrue(TEXT("full separation work"), FMath::IsNearlyEqual(Full.WorkLoaded_Jm2, 300.0, 1.0e-6));
	TestTrue(TEXT("mesh objectivity blocked E3"), EvaluateInterfaceFractureEnergy_BlockedE3() == EStatus::BlockedPhysics);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftRD1RigidAssemblyTest,
	"Game.CraftRD1.RigidAssembly", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCraftRD1RigidAssemblyTest::RunTest(const FString& Parameters)
{
	using namespace CraftRD1;
	TArray<FRigidPart2D> Parts;
	Parts.Add({2.0, 0.0, 0.0, 0.02});
	Parts.Add({3.0, 0.4, 0.1, 0.05});
	double Mass = 0.0, Cx = 0.0, Cy = 0.0, Izz = 0.0;
	TestTrue(TEXT("assembly ok"), RigidAssembly2D(Parts, Mass, Cx, Cy, Izz) == EStatus::Ok);
	TestTrue(TEXT("mass"), FMath::IsNearlyEqual(Mass, 5.0, 1.0e-12));
	TestTrue(TEXT("cx"), FMath::IsNearlyEqual(Cx, 0.24, 1.0e-12));
	TestTrue(TEXT("cy"), FMath::IsNearlyEqual(Cy, 0.06, 1.0e-12));
	// Independent oracle: 0.02 + 2*((0-.24)^2+(0-.06)^2) + 0.05 + 3*((.4-.24)^2+(.1-.06)^2)
	const double Oracle = 0.02 + 2.0 * (0.0576 + 0.0036) + 0.05 + 3.0 * (0.0256 + 0.0016);
	TestTrue(TEXT("parallel axis inertia"), FMath::IsNearlyEqual(Izz, Oracle, 1.0e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftRD1TransactionTest,
	"Game.CraftRD1.OperationTransaction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCraftRD1TransactionTest::RunTest(const FString& Parameters)
{
	using namespace CraftRD1;
	FOperationTransactionStore Store;
	FStoredEntity E;
	E.State.Entity.Value = FName(TEXT("stock"));
	E.State.Generation = 0;
	E.State.MassKg = 2.0;
	E.State.Composition.Add({FName(TEXT("Fe")), 0.8, ECompositionBasis::MassFraction, EDataProvenance::Real});
	E.State.Composition.Add({FName(TEXT("C")), 0.2, ECompositionBasis::MassFraction, EDataProvenance::Real});
	E.Resources.Add(FName(TEXT("energy")), 100.0);
	Store.PutEntity(E);
	FProcessOperation Op;
	Op.OperationId = FName(TEXT("tx1"));
	Op.Kind = FName(TEXT("heat"));
	Op.HeatJ = 250.0;
	const FTransactionReceipt R1 = Store.Commit(FName(TEXT("stock")), Op, 0, FName(TEXT("energy")), 30.0);
	TestTrue(TEXT("commit ok"), R1.Status == EStatus::Ok);
	TestTrue(TEXT("generation bump"), Store.Entities.FindChecked(FName(TEXT("stock"))).State.Generation == 1);
	TestTrue(TEXT("single spend"), FMath::IsNearlyEqual(Store.Entities.FindChecked(FName(TEXT("stock"))).Resources.FindRef(FName(TEXT("energy"))), 70.0, 1.0e-12));
	const FTransactionReceipt R2 = Store.Commit(FName(TEXT("stock")), Op, 1, FName(TEXT("energy")), 30.0);
	TestTrue(TEXT("duplicate idempotent"), R2.Status == EStatus::Ok);
	TestTrue(TEXT("no second spend"), FMath::IsNearlyEqual(Store.Entities.FindChecked(FName(TEXT("stock"))).Resources.FindRef(FName(TEXT("energy"))), 70.0, 1.0e-12));
	FProcessOperation Stale;
	Stale.OperationId = FName(TEXT("tx_stale"));
	Stale.Kind = FName(TEXT("heat"));
	const FTransactionReceipt R3 = Store.Commit(FName(TEXT("stock")), Stale, 0, NAME_None, 0.0);
	TestTrue(TEXT("stale rejected"), R3.Status == EStatus::StaleGeneration);
	FProcessOperation Sph;
	Sph.OperationId = FName(TEXT("tx_sph"));
	Sph.Kind = FName(TEXT("sph_cast"));
	TestTrue(TEXT("SPH OFF fails closed"), Store.ValidateOperation(FName(TEXT("stock")), Sph, 1) == EStatus::Unsupported);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCraftRD1GraphTest,
	"Game.CraftRD1.ProcessGraph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCraftRD1GraphTest::RunTest(const FString& Parameters)
{
	using namespace CraftRD1;
	FProcessGraph G;
	FProcessNode A; A.OpId = FName(TEXT("a")); A.Operation.OperationId = FName(TEXT("a")); A.Operation.Kind = FName(TEXT("heat")); A.Operation.HeatJ = 100.0;
	FProcessNode B; B.OpId = FName(TEXT("b")); B.Operation.OperationId = FName(TEXT("b")); B.Operation.Kind = FName(TEXT("heat")); B.Operation.HeatJ = 50.0; B.InputOpIds.Add(FName(TEXT("a")));
	TestTrue(TEXT("add a"), G.AddNode(A));
	TestTrue(TEXT("add b"), G.AddNode(B));
	FStoredEntity Initial; Initial.State.Entity.Value = FName(TEXT("stock")); Initial.State.MassKg = 1.0;
	Initial.State.Composition.Add({FName(TEXT("Fe")), 1.0, ECompositionBasis::MassFraction, EDataProvenance::Real});
	FStoredEntity S1, S2;
	TArray<FName> T1, T2;
	TestTrue(TEXT("manual"), G.Execute(Initial, FName(TEXT("manual")), S1, T1) == EStatus::Ok);
	TestTrue(TEXT("rune"), G.Execute(Initial, FName(TEXT("rune")), S2, T2) == EStatus::Ok);
	TestTrue(TEXT("adapter parity enthalpy"), FMath::IsNearlyEqual(S1.State.EnthalpyJ, S2.State.EnthalpyJ, 1.0e-12));
	TestTrue(TEXT("order"), T1.Num() == 2 && T1[0] == FName(TEXT("a")));
	FProcessGraph Cycle;
	FProcessNode X; X.OpId = FName(TEXT("x")); X.InputOpIds.Add(FName(TEXT("y")));
	FProcessNode Y; Y.OpId = FName(TEXT("y")); Y.InputOpIds.Add(FName(TEXT("x")));
	Cycle.AddNode(X); Cycle.AddNode(Y);
	TArray<FName> Order;
	TestFalse(TEXT("cycle rejected"), Cycle.TopologicalOrder(Order));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
