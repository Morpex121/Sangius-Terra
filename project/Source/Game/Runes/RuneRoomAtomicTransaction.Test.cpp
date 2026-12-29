#include "Misc/AutomationTest.h"
#include "RuneRoomAtomicTransaction.h"

using namespace RuneRoomAtomicTransaction;

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using namespace RuneRoomAtomicTransaction;

FState MakeState()
{
	FState State;
	State.Rigid.Mass.MassKg = 2.0;
	State.Rigid.State.COMWorldM = FVector3d(1.0, 2.0, 3.0);
	State.Rigid.State.VelocityMs = FVector3d(4.0, 5.0, 6.0);
	State.Thermal = {300.0, 10.0, 0.5};
	State.Charge = {8.0, 1.0, 0.25};
	State.Ledger = {12.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0, true};
	State.Source = {3, 2, 1, true};
	State.Visual = {4, 99, 1, true};
	return State;
}

bool SameState(const FState& A, const FState& B)
{
	return A.Rigid.Mass.MassKg == B.Rigid.Mass.MassKg &&
		A.Rigid.State.COMWorldM == B.Rigid.State.COMWorldM &&
		A.Rigid.State.VelocityMs == B.Rigid.State.VelocityMs &&
		A.Thermal.TemperatureK == B.Thermal.TemperatureK &&
		A.Thermal.HeatCapacityJPerK == B.Thermal.HeatCapacityJPerK &&
		A.Thermal.PendingHeatJ == B.Thermal.PendingHeatJ &&
		A.Charge.GameplayCharge == B.Charge.GameplayCharge &&
		A.Charge.ReservedCharge == B.Charge.ReservedCharge &&
		A.Charge.PendingDelta == B.Charge.PendingDelta &&
		A.Ledger.InitialJ == B.Ledger.InitialJ && A.Ledger.ThermalJ == B.Ledger.ThermalJ &&
		A.Ledger.KineticJ == B.Ledger.KineticJ && A.Ledger.PotentialJ == B.Ledger.PotentialJ &&
		A.Ledger.FractureJ == B.Ledger.FractureJ && A.Ledger.MagicJ == B.Ledger.MagicJ &&
		A.Ledger.ExternalJ == B.Ledger.ExternalJ && A.Ledger.LossJ == B.Ledger.LossJ &&
		A.Ledger.ResidualJ == B.Ledger.ResidualJ && A.Ledger.bValid == B.Ledger.bValid &&
		A.Source.Generation == B.Source.Generation && A.Source.State == B.Source.State &&
		A.Source.Failure == B.Source.Failure && A.Source.bValid == B.Source.bValid &&
		A.Visual.Revision == B.Visual.Revision &&
		A.Visual.TransactionId == B.Visual.TransactionId &&
		A.Visual.State == B.Visual.State && A.Visual.bVisible == B.Visual.bVisible;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomAtomicTransactionCommitTest,
	"Game.Runes.Room.AtomicTransaction.Commit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomAtomicTransactionCommitTest::RunTest(const FString&)
{
	using namespace RuneRoomAtomicTransaction;
	FState Live = MakeState();
	FTransaction Transaction;

	TestTrue(TEXT("begin captures complete participant snapshot"), Transaction.Begin(Live));
	TestTrue(TEXT("rigid channel stages"), Transaction.Stage([](FState& S) { S.Rigid.State.VelocityMs.X = 50.0; }));
	TestTrue(TEXT("thermal channel stages"), Transaction.Stage([](FState& S) { S.Thermal.TemperatureK = 310.0; }));
	TestTrue(TEXT("charge channel stages"), Transaction.Stage([](FState& S) { S.Charge.GameplayCharge = 6.0; }));
	TestTrue(TEXT("ledger channel stages"), Transaction.Stage([](FState& S) { S.Ledger.ExternalJ = 22.0; }));
	TestTrue(TEXT("source channel stages"), Transaction.Stage([](FState& S) { S.Source.Generation = 4; }));
	TestTrue(TEXT("visual channel stages"), Transaction.Stage([](FState& S) { S.Visual.Revision = 5; }));
	TestEqual(TEXT("live rigid remains unchanged before commit"), Live.Rigid.State.VelocityMs.X, 4.0);
	TestTrue(TEXT("validated commit publishes all channels"), Transaction.Commit([](const FState& S)
	{
		return S.Rigid.State.VelocityMs.X == 50.0 && S.Thermal.TemperatureK == 310.0 &&
			S.Charge.GameplayCharge == 6.0 && S.Ledger.ExternalJ == 22.0 &&
			S.Source.Generation == 4 && S.Visual.Revision == 5;
	}));
	TestEqual(TEXT("rigid published"), Live.Rigid.State.VelocityMs.X, 50.0);
	TestEqual(TEXT("thermal published"), Live.Thermal.TemperatureK, 310.0);
	TestEqual(TEXT("charge published"), Live.Charge.GameplayCharge, 6.0);
	TestEqual(TEXT("ledger published"), Live.Ledger.ExternalJ, 22.0);
	TestEqual(TEXT("source published"), Live.Source.Generation, uint64(4));
	TestEqual(TEXT("visual published"), Live.Visual.Revision, uint64(5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomAtomicTransactionFailureRollbackTest,
	"Game.Runes.Room.AtomicTransaction.InjectedFailureAfterEachChannel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomAtomicTransactionFailureRollbackTest::RunTest(const FString&)
{
	using namespace RuneRoomAtomicTransaction;
	const TArray<TFunction<void(FState&)>> Mutations = {
		[](FState& S) { S.Rigid.State.VelocityMs.X = 90.0; },
		[](FState& S) { S.Thermal.TemperatureK = 490.0; },
		[](FState& S) { S.Charge.GameplayCharge = 0.0; },
		[](FState& S) { S.Ledger.LossJ = 123.0; },
		[](FState& S) { S.Source.Generation = 10; },
		[](FState& S) { S.Visual.Revision = 13; }
	};

	for (int32 Index = 0; Index < Mutations.Num(); ++Index)
	{
		FState Live = MakeState();
		const FState Original = Live;
		FTransaction Transaction;
		TestTrue(FString::Printf(TEXT("begin channel %d"), Index), Transaction.Begin(Live));
		TestFalse(FString::Printf(TEXT("injected failure channel %d"), Index),
			Transaction.Stage(Mutations[Index], [] { return true; }));
		TestEqual(FString::Printf(TEXT("injected result channel %d"), Index),
			uint8(Transaction.GetResult()), uint8(EResult::InjectedFailure));
		TestTrue(FString::Printf(TEXT("complete snapshot restored channel %d"), Index),
			SameState(Live, Original));
		TestFalse(FString::Printf(TEXT("failed transaction cannot publish channel %d"), Index),
			Transaction.Commit());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomAtomicTransactionValidationRollbackTest,
	"Game.Runes.Room.AtomicTransaction.ValidationRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneRoomAtomicTransactionValidationRollbackTest::RunTest(const FString&)
{
	using namespace RuneRoomAtomicTransaction;
	FState Live = MakeState();
	const FState Original = Live;
	FTransaction Transaction;
	TestTrue(TEXT("begin succeeds"), Transaction.Begin(Live));
	TestTrue(TEXT("candidate mutation succeeds"), Transaction.Stage([](FState& S) { S.Source.Generation = 100; }));
	TestFalse(TEXT("invalid candidate is rejected"), Transaction.Commit([](const FState&) { return false; }));
	TestEqual(TEXT("validation result"), uint8(Transaction.GetResult()), uint8(EResult::ValidationFailed));
	TestTrue(TEXT("validation failure restores every channel"), SameState(Live, Original));
	return true;
}
#endif
