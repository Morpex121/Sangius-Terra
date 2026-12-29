// RESONANCE automation tests (non-depleting progression counter).
// Matrix: Saved/RuneTests/roadmap/RESONANCE_MVP_TESTPLAN.md section 3.
//
//   G1 Growth_Curve          - ComputeGrowth() == CurrentChannel (the linear
//                              counter); each N-rune cast grows channel and
//                              practice by exactly N; strictly increasing
//                              across casts, unbounded (no ceiling).
//   V1 Validate_Chain        - EMPTY_CHAIN / CHAIN_LENGTH / RUNE_MAGNITUDE
//                              are the ONLY rejections; 5 runes, Mag<=10 OK.
//   D1 Distribute_Cost       - weights M^1.2; sum == URuneMatrix::
//                              CalculateCost; fractions sum to 1.
//   S1 Spend_NoHardBlock     - valid chain ALWAYS grows channel/practice by
//                              Chain.Num() (no depletion, no overload);
//                              invalid chain -> no change.
//   R1 Recovery              - Recover NEVER changes the channel; it only
//                              decays Void: Void *= exp(-dt/10).
//   B1 DragonBlood           - available == channel with the DB flag on OR
//                              off (mechanic deferred); flag still toggles;
//                              casts grow the channel either way.
//   W1 World_Spend_Integration - component on a live actor in the automation
//                              game world: data + deterministic log markers.
//   P1b Cast_Miss_No_Spend     - R1 SEMANTIC FIX: a missed trace spends
//                              nothing (channel/practice/chain untouched);
//                              the retry then spends EXACTLY once.
//   P1c Cast_No_Controller     - R1 SEMANTIC FIX: no controller -> the cast
//                              is refused before any resonance bookkeeping.
//   P1d Cast_No_Effect         - R1 SEMANTIC FIX: trace hits, matrix runs,
//                              chain produces no effect -> no spend, chain
//                              kept; extended retry spends once.
//   P1e Starts_At_Base         - documented default: a fresh registered
//                              component stores CurrentChannel == 10
//                              (BaseCapacity); growth IS the counter.
//   P1f Cast_Invalid_Magnitude_Preflight - R1 follow-up: a chain with
//                              out-of-range magnitudes (matrix length-
//                              valid, resonance-invalid) is refused by
//                              the caster preflight BEFORE any effects;
//                              the valid retry then spends exactly once.
//
// Log markers (Warning level) are asserted with AddExpectedErrorPlain so the
// exact TESTPLAN section 4 formats are verified by the framework itself.
// The SPENT marker keeps the "RESONANCE: SPENT" substring; its payload is
// now runes/resonance/practice/void. OVERLOAD is never emitted anymore.
//
// Model updated to non-depleting resonance counter per owner decision
// 2026-11-23; tests changed to match (изменён под решение владельца),
// intent preserved.

#include "ResonanceComponent.h"
#include "RuneMatrix.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"
#include "DummyTarget.h"
#include "HealthComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "UObject/UObjectGlobals.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace ResonanceTest
{
	// ---- Fixed expected numbers (see TESTPLAN section 1) ----------------
	// 2^1.2 with float precision (D1 cost weights; model-independent).
	constexpr float EPow12_2 = 2.2973967f;
	// Void decay: exp(-1) for Recover(10) at tau=10; exp(-0.1) for Recover(1).
	constexpr float VoidDecay10s = 3.6787944f;
	constexpr float VoidDecay1s = 9.0483742f;

	static FRune MakeRune(ERuneId Id, float Magnitude)
	{
		FRune R;
		R.Id = Id;
		R.Magnitude = Magnitude;
		R.Direction = FVector::ZeroVector;
		return R;
	}

	/** Unregistered component: pure state machine, no world/timer needed. */
	static UResonanceComponent* NewIsolatedResonance()
	{
		return NewObject<UResonanceComponent>(GetTransientPackage());
	}

	static UWorld* GetAutomationGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && World->IsGameWorld())
			{
				return World;
			}
		}
		return nullptr;
	}

	/**
	 * R1 SEMANTIC FIX scaffolding: the Loadout -> Resonance -> Caster trio
	 * on a fresh host pawn in the verified free zone of L_TestRoom
	 * (x>15000, y 0..7000, z 300), facing +X. Returns the pawn;
	 * OutResonance is seeded with the given deterministic spend state.
	 * The pawn faces +X with NO dummy in front, so the default view ray
	 * (controller-less pawns are not traced at all; possessed pawns trace
	 * along +X) reaches only empty room up to TraceDistance.
	 */
	static APawn* NewCasterHostPawn(float SeededChannel,
		UResonanceComponent*& OutResonance, URuneLoadoutComponent*& OutLoadout,
		URuneCasterComponent*& OutCaster, float InY = 500.f)
	{
		OutResonance = nullptr;
		OutLoadout = nullptr;
		OutCaster = nullptr;

		UWorld* World = GetAutomationGameWorld();
		if (!World)
		{
			return nullptr;
		}

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APawn* HostPawn = World->SpawnActor<APawn>(ADefaultPawn::StaticClass(),
			FTransform(FRotator::ZeroRotator, FVector(22000.f, InY, 300.f)),
			SpawnParams);
		if (!HostPawn)
		{
			return nullptr;
		}

		// Registration order matters: the caster caches the loadout in
		// BeginPlay, so the loadout must be registered first.
		OutLoadout = NewObject<URuneLoadoutComponent>(HostPawn, TEXT("Loadout"));
		HostPawn->AddInstanceComponent(OutLoadout);
		OutLoadout->RegisterComponent();

		OutResonance = NewObject<UResonanceComponent>(HostPawn, TEXT("Resonance"));
		HostPawn->AddInstanceComponent(OutResonance);
		OutResonance->RegisterComponent();
		OutResonance->DebugSetStateForTesting(SeededChannel, 0.f);

		OutCaster = NewObject<URuneCasterComponent>(HostPawn, TEXT("Caster"));
		HostPawn->AddInstanceComponent(OutCaster);
		OutCaster->RegisterComponent();

		return HostPawn;
	}

	/** Directly spawned controller: no local player / camera cache, so the
	 *  engine view point falls back to the possessed pawn's transform. */
	static APlayerController* NewPlainPlayerController(UWorld* World)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<APlayerController>(
			APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	}
}

// ---------------------------------------------------------------------------
// G1 Growth_Curve
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceGrowthCurveTest,
	"Game.Runes.Resonance.Growth_Curve",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceGrowthCurveTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("G1: component created"), Comp))
	{
		return false;
	}

	// Log markers: each valid TrySpend below logs exactly one SPENT line.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 4);

	// ComputeGrowth() IS the counter now: seeded channel C -> growth C.
	// Practice no longer enters any formula (the old 50*(1+P)^0.7 is gone).
	const float Channels[] = { 0.f, 1.f, 10.f, 30.f, 1000.f };
	for (const float C : Channels)
	{
		Comp->DebugSetStateForTesting(C, 0.f);
		TestEqual(TEXT("G1: growth equals the seeded channel"),
			Comp->ComputeGrowth(), C, 1e-4f);
		TestEqual(TEXT("G1: growth equals GetCurrentChannel"),
			Comp->ComputeGrowth(), Comp->GetCurrentChannel(), 1e-6f);
	}
	Comp->DebugSetStateForTesting(30.f, 3.f);
	TestEqual(TEXT("G1: practice does not scale growth (counter, not formula)"),
		Comp->ComputeGrowth(), 30.f, 1e-4f);

	// Casting N runes grows the channel by exactly N and practice by N.
	TArray<FRune> Pair;
	Pair.Add(MakeRune(ERuneId::Fehu, 1.f));
	Pair.Add(MakeRune(ERuneId::Isa, 1.f));
	TArray<FRune> One;
	One.Add(MakeRune(ERuneId::Fehu, 1.f));
	TArray<FRune> Five;
	for (int32 i = 0; i < 5; ++i)
	{
		Five.Add(MakeRune(ERuneId::Raidho, 1.f));
	}

	Comp->DebugSetStateForTesting(10.f, 0.f);
	float Prev = Comp->ComputeGrowth();

	TestTrue(TEXT("G1: 2-rune cast succeeds"), Comp->TrySpend(Pair));
	TestEqual(TEXT("G1: 2-rune cast grows channel by exactly 2"),
		Comp->GetCurrentChannel(), 12.f, 1e-4f);
	TestEqual(TEXT("G1: 2-rune cast counts practice 2"),
		Comp->GetPractice(), 2.f, 1e-4f);
	TestTrue(TEXT("G1: growth strictly increases across casts"),
		Comp->ComputeGrowth() > Prev);
	Prev = Comp->ComputeGrowth();

	TestTrue(TEXT("G1: 1-rune cast succeeds"), Comp->TrySpend(One));
	TestEqual(TEXT("G1: 1-rune cast grows channel by exactly 1"),
		Comp->GetCurrentChannel(), 13.f, 1e-4f);
	TestEqual(TEXT("G1: practice accumulates to 3"),
		Comp->GetPractice(), 3.f, 1e-4f);
	TestTrue(TEXT("G1: growth strictly increases across casts (1-rune)"),
		Comp->ComputeGrowth() > Prev);
	Prev = Comp->ComputeGrowth();

	TestTrue(TEXT("G1: 5-rune cast succeeds"), Comp->TrySpend(Five));
	TestEqual(TEXT("G1: 5-rune cast grows channel by exactly 5"),
		Comp->GetCurrentChannel(), 18.f, 1e-4f);
	TestEqual(TEXT("G1: practice accumulates to 8"),
		Comp->GetPractice(), 8.f, 1e-4f);
	TestTrue(TEXT("G1: growth strictly increases across casts (5-rune)"),
		Comp->ComputeGrowth() > Prev);

	// No ceiling: a huge seeded counter keeps growing past any plausible cap.
	Comp->DebugSetStateForTesting(100000.f, 0.f);
	TestTrue(TEXT("G1: cast at a huge counter still succeeds"),
		Comp->TrySpend(Pair));
	TestEqual(TEXT("G1: unbounded growth (no ceiling at 100000)"),
		Comp->ComputeGrowth(), 100002.f, 1e-3f);

	return true;
}

// ---------------------------------------------------------------------------
// V1 Validate_Chain
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceValidateChainTest,
	"Game.Runes.Resonance.Validate_Chain",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceValidateChainTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("V1: component created"), Comp))
	{
		return false;
	}

	EResonanceRejection Reason = EResonanceRejection::EmptyChain;

	// Empty chain -> EMPTY_CHAIN.
	TArray<FRune> Empty;
	TestFalse(TEXT("V1: empty chain is invalid"), Comp->ValidateChain(Empty, Reason));
	TestTrue(TEXT("V1: empty chain reason is EMPTY_CHAIN"),
		Reason == EResonanceRejection::EmptyChain);

	// LOG-37: structural ceiling is 15 (RuneTuning::Resonance_MaxChainLength).
	// 6 runes are structurally valid; per-caster admission is FRuneCastLimits.
	TArray<FRune> Six;
	for (int32 i = 0; i < 6; ++i)
	{
		Six.Add(MakeRune(ERuneId::Fehu, 1.f));
	}
	TestTrue(TEXT("V1: 6-rune chain is structurally valid"), Comp->ValidateChain(Six, Reason));

	// 16 runes -> CHAIN_LENGTH (above the structural ceiling).
	TArray<FRune> TooLong;
	for (int32 i = 0; i < 16; ++i)
	{
		TooLong.Add(MakeRune(ERuneId::Fehu, 1.f));
	}
	TestFalse(TEXT("V1: 16-rune chain is invalid"), Comp->ValidateChain(TooLong, Reason));
	TestTrue(TEXT("V1: 16-rune chain reason is CHAIN_LENGTH"),
		Reason == EResonanceRejection::ChainLength);

	// Magnitude 10.5 -> RUNE_MAGNITUDE.
	TArray<FRune> TooBig;
	TooBig.Add(MakeRune(ERuneId::Isa, 10.5f));
	TestFalse(TEXT("V1: magnitude 10.5 is invalid"), Comp->ValidateChain(TooBig, Reason));
	TestTrue(TEXT("V1: magnitude 10.5 reason is RUNE_MAGNITUDE"),
		Reason == EResonanceRejection::RuneMagnitude);

	// NaN / +Inf / -Inf -> RUNE_MAGNITUDE (regression: NaN defeats both
	// < and > comparisons, a range-only check accepted it).
	TArray<FRune> NotANumber;
	NotANumber.Add(MakeRune(ERuneId::Isa, std::numeric_limits<float>::quiet_NaN()));
	TestFalse(TEXT("V1: NaN magnitude is invalid"), Comp->ValidateChain(NotANumber, Reason));
	TestTrue(TEXT("V1: NaN magnitude reason is RUNE_MAGNITUDE"),
		Reason == EResonanceRejection::RuneMagnitude);

	TArray<FRune> PosInf;
	PosInf.Add(MakeRune(ERuneId::Isa, std::numeric_limits<float>::infinity()));
	TestFalse(TEXT("V1: +Inf magnitude is invalid"), Comp->ValidateChain(PosInf, Reason));
	TestTrue(TEXT("V1: +Inf magnitude reason is RUNE_MAGNITUDE"),
		Reason == EResonanceRejection::RuneMagnitude);

	TArray<FRune> NegInf;
	NegInf.Add(MakeRune(ERuneId::Isa, -std::numeric_limits<float>::infinity()));
	TestFalse(TEXT("V1: -Inf magnitude is invalid"), Comp->ValidateChain(NegInf, Reason));
	TestTrue(TEXT("V1: -Inf magnitude reason is RUNE_MAGNITUDE"),
		Reason == EResonanceRejection::RuneMagnitude);

	// Magnitude 0.05 -> RUNE_MAGNITUDE (below ClampMin 0.1).
	TArray<FRune> TooSmall;
	TooSmall.Add(MakeRune(ERuneId::Isa, 0.05f));
	TestFalse(TEXT("V1: magnitude 0.05 is invalid"), Comp->ValidateChain(TooSmall, Reason));
	TestTrue(TEXT("V1: magnitude 0.05 reason is RUNE_MAGNITUDE"),
		Reason == EResonanceRejection::RuneMagnitude);

	// Boundary values ARE valid: 5 runes, magnitudes at 0.1 and 10.
	TArray<FRune> Five;
	Five.Add(MakeRune(ERuneId::Fehu, 0.1f));
	Five.Add(MakeRune(ERuneId::Isa, 10.f));
	Five.Add(MakeRune(ERuneId::Raidho, 1.f));
	Five.Add(MakeRune(ERuneId::Uruz, 2.5f));
	Five.Add(MakeRune(ERuneId::Ansuz, 5.f));
	TestTrue(TEXT("V1: 5 runes with magnitudes in [0.1,10] are valid"),
		Comp->ValidateChain(Five, Reason));

	// Single rune is a valid chain.
	TArray<FRune> One;
	One.Add(MakeRune(ERuneId::Fehu, 1.f));
	TestTrue(TEXT("V1: single rune is valid"), Comp->ValidateChain(One, Reason));

	return true;
}

// ---------------------------------------------------------------------------
// D1 Distribute_Cost
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceDistributeCostTest,
	"Game.Runes.Resonance.Distribute_Cost",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceDistributeCostTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("D1: component created"), Comp))
	{
		return false;
	}

	// [Fehu 2, Isa 1]: contributions are exactly (2^1.2, 1).
	TArray<FRune> Pair;
	Pair.Add(MakeRune(ERuneId::Fehu, 2.f));
	Pair.Add(MakeRune(ERuneId::Isa, 1.f));

	const TArray<float> Weights = Comp->DistributeCost(Pair);
	TestEqual(TEXT("D1: two weights returned"), Weights.Num(), 2);
	if (Weights.Num() == 2)
	{
		TestEqual(TEXT("D1: Fehu 2 weight is 2^1.2"),
			Weights[0], EPow12_2, 1e-4f);
		TestEqual(TEXT("D1: Isa 1 weight is 1"),
			Weights[1], 1.f, 1e-4f);
	}

	// Sum of contributions == URuneMatrix::CalculateCost (same exponent).
	FRuneChain AsChain;
	AsChain.Runes = Pair;
	const float MatrixCost = URuneMatrix::CalculateCost(AsChain);
	float Sum = 0.f;
	for (const float W : Weights)
	{
		Sum += W;
	}
	TestEqual(TEXT("D1: sum of weights == CalculateCost (2-rune)"),
		Sum, MatrixCost, 1e-4f);

	// Fractions sum to exactly 1.
	float FractionSum = 0.f;
	for (const float W : Weights)
	{
		FractionSum += W / Sum;
	}
	TestEqual(TEXT("D1: fractions sum to 1"), FractionSum, 1.f, 1e-5f);

	// A 3-rune chain with mixed magnitudes keeps the identity.
	TArray<FRune> Triple;
	Triple.Add(MakeRune(ERuneId::Fehu, 0.5f));
	Triple.Add(MakeRune(ERuneId::Raidho, 3.f));
	Triple.Add(MakeRune(ERuneId::Uruz, 7.f));
	AsChain.Runes = Triple;
	const float TripleMatrixCost = URuneMatrix::CalculateCost(AsChain);
	float TripleSum = 0.f;
	for (const float W : Comp->DistributeCost(Triple))
	{
		TripleSum += W;
	}
	TestEqual(TEXT("D1: sum of weights == CalculateCost (3-rune)"),
		TripleSum, TripleMatrixCost, 1e-4f);

	// Empty chain: no contributions.
	TestEqual(TEXT("D1: empty chain yields no weights"),
		Comp->DistributeCost(TArray<FRune>()).Num(), 0);

	return true;
}

// ---------------------------------------------------------------------------
// S1 Spend_NoHardBlock
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceSpendNoHardBlockTest,
	"Game.Runes.Resonance.Spend_NoHardBlock",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceSpendNoHardBlockTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("S1: component created"), Comp))
	{
		return false;
	}

	// Chain [Mag1, Mag1]: 2 runes -> grows channel and practice by exactly 2.
	TArray<FRune> CostTwo;
	CostTwo.Add(MakeRune(ERuneId::Fehu, 1.f));
	CostTwo.Add(MakeRune(ERuneId::Isa, 1.f));

	// Log markers this test must produce (exact occurrence counts).
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("RESONANCE: REJECTED_INVALID"),
		EAutomationExpectedErrorFlags::Contains, 1);

	// (A) Current=1: a low counter NEVER blocks the cast (no hard block,
	// no overload) - the counter grows by the rune count instead.
	Comp->DebugSetStateForTesting(1.f, 0.f);
	TestTrue(TEXT("S1: spend at a low counter still returns true (no hard block)"),
		Comp->TrySpend(CostTwo));
	TestEqual(TEXT("S1: spend grows the counter by Chain.Num() (1+2)"),
		Comp->GetCurrentChannel(), 3.f, 1e-5f);
	TestEqual(TEXT("S1: practice counted per rune on spend"),
		Comp->GetPractice(), 2.f, 1e-4f);
	TestEqual(TEXT("S1: flat void price per cast (0.2)"),
		Comp->GetVoidEnergy(), 0.2f, 1e-5f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("S1: no overload record (overload no longer exists)"),
		Comp->GetLastOverloadRecord(Record));

	// (B) Current=2: same additive growth, still no depletion.
	Comp->DebugSetStateForTesting(2.f, 0.f);
	TestTrue(TEXT("S1: second spend succeeds"),
		Comp->TrySpend(CostTwo));
	TestEqual(TEXT("S1: second spend grows the counter (2+2)"),
		Comp->GetCurrentChannel(), 4.f, 1e-5f);
	TestFalse(TEXT("S1: no overload record on the second spend"),
		Comp->GetLastOverloadRecord(Record));

	// (C) Invalid chain: refused, nothing spent, nothing counted.
	Comp->DebugSetStateForTesting(5.f, 0.f);
	TestFalse(TEXT("S1: invalid chain is refused"),
		Comp->TrySpend(TArray<FRune>()));
	TestEqual(TEXT("S1: invalid spend leaves channel untouched"),
		Comp->GetCurrentChannel(), 5.f, 1e-5f);
	TestEqual(TEXT("S1: invalid spend counts no practice"),
		Comp->GetPractice(), 0.f, 1e-5f);
	TestEqual(TEXT("S1: invalid spend adds no void"),
		Comp->GetVoidEnergy(), 0.f, 1e-5f);
	TestFalse(TEXT("S1: invalid spend leaves no overload record"),
		Comp->GetLastOverloadRecord(Record));

	return true;
}

// ---------------------------------------------------------------------------
// R1 Recovery (no channel recovery; Recover only decays Void)
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceRecoveryTest,
	"Game.Runes.Resonance.Recovery",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceRecoveryTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("R1: component created"), Comp))
	{
		return false;
	}

	// Recover NEVER changes the counter: no channel recovery anymore.
	Comp->DebugSetStateForTesting(0.f, 0.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("R1: Recover(1) leaves a zero channel at zero"),
		Comp->GetCurrentChannel(), 0.f, 1e-6f);

	Comp->DebugSetStateForTesting(30.f, 0.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("R1: Recover(1) does not change the channel"),
		Comp->GetCurrentChannel(), 30.f, 1e-5f);
	Comp->Recover(1000.f);
	TestEqual(TEXT("R1: Recover(1000) does not change the channel"),
		Comp->GetCurrentChannel(), 30.f, 1e-5f);

	// A channel above the old base capacity is also untouched (no clamp).
	Comp->DebugSetStateForTesting(60.f, 0.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("R1: Recover never reduces an above-base channel"),
		Comp->GetCurrentChannel(), 60.f, 1e-5f);

	// Void decays exponentially: Void *= exp(-dt/10). Seed V=10.
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 10.f);
	Comp->Recover(10.f);
	TestEqual(TEXT("R1: Recover(10) decays void 10 -> 10*exp(-1)"),
		Comp->GetVoidEnergy(), VoidDecay10s, 1e-4f);
	TestEqual(TEXT("R1: void decay leaves the channel untouched"),
		Comp->GetCurrentChannel(), 30.f, 1e-5f);

	// One-second step: exp(-1/10) per second (the looping timer cadence).
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 10.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("R1: Recover(1) decays void 10 -> 10*exp(-0.1)"),
		Comp->GetVoidEnergy(), VoidDecay1s, 1e-4f);

	// Zero void stays zero (nothing to decay).
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 0.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("R1: zero void stays zero"),
		Comp->GetVoidEnergy(), 0.f, 1e-6f);

	return true;
}

// ---------------------------------------------------------------------------
// B1 DragonBlood
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceDragonBloodTest,
	"Game.Runes.Resonance.DragonBlood",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceDragonBloodTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("B1: component created"), Comp))
	{
		return false;
	}

	// Chain [Mag5, Mag5]: 2 runes -> grows the counter by 2. Kept heavy to
	// mirror the old overload case; cost weights no longer deplete anything.
	TArray<FRune> Heavy;
	Heavy.Add(MakeRune(ERuneId::Fehu, 5.f));
	Heavy.Add(MakeRune(ERuneId::Isa, 5.f));

	// Log markers this test must produce.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("RESONANCE: DRAGON_BLOOD"),
		EAutomationExpectedErrorFlags::Contains, 2);

	// Base available = the raw counter (10).
	Comp->DebugSetStateForTesting(10.f, 0.f, false);
	TestEqual(TEXT("B1: base available is the raw channel"),
		Comp->GetAvailableChannel(), 10.f, 1e-4f);

	// Without DB the heavy cast simply grows the counter (no overload).
	TestTrue(TEXT("B1: heavy cast succeeds without DB"),
		Comp->TrySpend(Heavy));
	TestEqual(TEXT("B1: cast grows channel by 2 without DB (10+2)"),
		Comp->GetCurrentChannel(), 12.f, 1e-4f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("B1: no overload record without DB"),
		Comp->GetLastOverloadRecord(Record));

	// With DB: the flag toggles but available is NOT scaled anymore.
	Comp->DebugSetStateForTesting(10.f, 0.f, true);
	Comp->SetDragonBloodActive(true);
	TestTrue(TEXT("B1: DB flag active"), Comp->IsDragonBloodActive());
	TestEqual(TEXT("B1: DB no longer multiplies available (deferred mechanic)"),
		Comp->GetAvailableChannel(), 10.f, 1e-4f);
	TestEqual(TEXT("B1: available equals the raw channel with DB on"),
		Comp->GetAvailableChannel(), Comp->GetCurrentChannel(), 1e-6f);
	TestTrue(TEXT("B1: heavy cast succeeds with DB"),
		Comp->TrySpend(Heavy));
	TestEqual(TEXT("B1: cast grows channel by 2 with DB (10+2)"),
		Comp->GetCurrentChannel(), 12.f, 1e-4f);
	TestFalse(TEXT("B1: no overload with DB"),
		Comp->GetLastOverloadRecord(Record));

	// Removing the flag: available still equals the counter either way.
	Comp->SetDragonBloodActive(false);
	TestFalse(TEXT("B1: DB flag cleared"), Comp->IsDragonBloodActive());
	TestEqual(TEXT("B1: available stays the raw channel after DB off"),
		Comp->GetAvailableChannel(), 12.f, 1e-4f);
	TestEqual(TEXT("B1: available equals the counter after DB off"),
		Comp->GetAvailableChannel(), Comp->GetCurrentChannel(), 1e-6f);

	return true;
}

// ---------------------------------------------------------------------------
// W1 World_Spend_Integration
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceWorldSpendIntegrationTest,
	"Game.Runes.Resonance.World_Spend_Integration",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceWorldSpendIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("W1: automation game world available"), World))
	{
		return false;
	}

	// Host actor + registered component (BeginPlay runs, timer armed).
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(50.f, 0.f, 100.f)), SpawnParams);
	if (!TestNotNull(TEXT("W1: host actor spawned"), Actor))
	{
		return false;
	}

	UResonanceComponent* Comp = NewObject<UResonanceComponent>(Actor, TEXT("W1Resonance"));
	Actor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();
	if (!TestNotNull(TEXT("W1: component registered on actor"), Comp))
	{
		Actor->Destroy();
		return false;
	}
	TestTrue(TEXT("W1: actor owns the component"),
		Actor->FindComponentByClass<UResonanceComponent>() == Comp);

	// Log markers this test must produce.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 2);

	TArray<FRune> Heavy;
	Heavy.Add(MakeRune(ERuneId::Fehu, 5.f));
	Heavy.Add(MakeRune(ERuneId::Isa, 5.f));

	// Spend in the world: the 2-rune chain grows the counter 30 -> 32.
	Comp->DebugSetStateForTesting(30.f, 0.f);
	TestTrue(TEXT("W1: world spend succeeds"), Comp->TrySpend(Heavy));
	TestEqual(TEXT("W1: world channel after spend is 30+2"),
		Comp->GetCurrentChannel(), 32.f, 1e-3f);
	TestEqual(TEXT("W1: world practice counted per rune"),
		Comp->GetPractice(), 2.f, 1e-4f);

	// Low counter in the world: still no hard block, no overload - the
	// counter grows by the rune count (2 -> 4) instead of zeroing.
	Comp->DebugSetStateForTesting(2.f, 0.f);
	TestTrue(TEXT("W1: world spend at a low counter still succeeds"),
		Comp->TrySpend(Heavy));
	TestEqual(TEXT("W1: world channel grows at a low counter (2+2)"),
		Comp->GetCurrentChannel(), 4.f, 1e-5f);
	TestEqual(TEXT("W1: world practice counted on the second spend"),
		Comp->GetPractice(), 2.f, 1e-4f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("W1: no overload record in the world"),
		Comp->GetLastOverloadRecord(Record));

	Actor->Destroy();
	return true;
}


// ---------------------------------------------------------------------------
// P1 Cast_At_Cursor (runtime: full component trio + possessed pawn)
// ---------------------------------------------------------------------------
// C++-hosted variant of the TESTPLAN P1 PIE case. A pawn carries Loadout ->
// Resonance -> Caster (the caster caches the loadout in BeginPlay, so the
// registration order matters), a directly spawned APlayerController
// possesses it, and an ADummyTarget sits on the view ray. With no camera
// cache the controller view point falls back to the pawn transform
// (engine-verified), so the cast traces along the pawn's +X axis and the
// legacy Stone path applies 80 thermal damage to the dummy.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceCastAtCursorTest,
	"Game.Runes.Resonance.P1_Cast_At_Cursor",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceCastAtCursorTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1: automation game world available"), World))
	{
		return false;
	}

	// Host pawn in the verified free zone of L_TestRoom (x>15000,
	// y 0..7000, z 300): PlayRoom shell RoomScale 15 ends at x=15000,
	// y=500 inside the band, facing +X like every other test actor.
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector PawnBase(22000.f, 500.f, 300.f);
	APawn* HostPawn = World->SpawnActor<APawn>(ADefaultPawn::StaticClass(),
		FTransform(FRotator::ZeroRotator, PawnBase), SpawnParams);
	if (!TestNotNull(TEXT("P1: host pawn spawned"), HostPawn))
	{
		return false;
	}

	// Component trio. The caster caches the loadout in BeginPlay, so the
	// loadout must be registered first; the resonance component seeds the
	// deterministic spend state right after registration.
	URuneLoadoutComponent* Loadout =
		NewObject<URuneLoadoutComponent>(HostPawn, TEXT("P1Loadout"));
	HostPawn->AddInstanceComponent(Loadout);
	Loadout->RegisterComponent();

	UResonanceComponent* Resonance =
		NewObject<UResonanceComponent>(HostPawn, TEXT("P1Resonance"));
	HostPawn->AddInstanceComponent(Resonance);
	Resonance->RegisterComponent();
	Resonance->DebugSetStateForTesting(30.f, 0.f);

	URuneCasterComponent* Caster =
		NewObject<URuneCasterComponent>(HostPawn, TEXT("P1Caster"));
	HostPawn->AddInstanceComponent(Caster);
	Caster->RegisterComponent();
	TestTrue(TEXT("P1: caster registered on the pawn"),
		HostPawn->FindComponentByClass<URuneCasterComponent>() == Caster);

	// Directly spawned controller: no local player, no camera cache, so the
	// engine view point falls back to the possessed pawn's transform.
	APlayerController* PC = World->SpawnActor<APlayerController>(
		APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("P1: player controller spawned"), PC))
	{
		HostPawn->Destroy();
		return false;
	}
	PC->Possess(HostPawn);
	TestTrue(TEXT("P1: controller owns the pawn after Possess"),
		HostPawn->GetController() == PC);

	// Target on the pawn's view ray (+X), scaled up so the visibility trace
	// cannot miss. No RunePhysicsComponent -> legacy damage path.
	ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
		ADummyTarget::StaticClass(),
		FTransform(FRotator::ZeroRotator, PawnBase + FVector(500.f, 0.f, 0.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("P1: dummy target spawned"), Dummy))
	{
		PC->Destroy();
		HostPawn->Destroy();
		return false;
	}
	Dummy->SetActorScale3D(FVector(4.f, 4.f, 4.f));
	if (UStaticMeshComponent* DummyMesh = Dummy->FindComponentByClass<UStaticMeshComponent>())
	{
		DummyMesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// Diagnostic probe: the exact ray the caster will use. If the cast were
	// to miss, this pins the failure to the trace setup, not the caster.
	{
		FCollisionQueryParams Params;
		Params.AddIgnoredActor(HostPawn);
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, PawnBase,
			PawnBase + FVector(5000.f, 0.f, 0.f), ECC_Visibility, Params);
		TestTrue(TEXT("P1: probe trace reaches the dummy"),
			bHit && Hit.GetActor() == Dummy);
		if (!bHit || Hit.GetActor() != Dummy)
		{
			AddError(FString::Printf(
				TEXT("P1: probe bHit=%d actor=%s impact=%s"),
				bHit ? 1 : 0,
				bHit && Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("none"),
				bHit ? *Hit.ImpactPoint.ToString() : TEXT("n/a")));
		}
	}

	// Chain [Fehu 1, Isa 1] (slots 0 and 1): 2 runes -> counter +2; the
	// legacy path swings 100 K -> thermal shock 80 -> 80 damage on Stone.
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);
	TestEqual(TEXT("P1: pending chain holds two runes"),
		Loadout->GetPendingChain().Num(), 2);

	// Deterministic log markers (Warning level) the cast must produce.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("HIT:"),
		EAutomationExpectedErrorFlags::Contains, 1);

	TestTrue(TEXT("P1: CastAtCursor succeeds through the full stack"),
		Caster->CastAtCursor());

	// Resonance accounting: 30 + 2 = 32, practice counted per rune.
	TestEqual(TEXT("P1: channel after cast is 30+2"),
		Resonance->GetCurrentChannel(), 32.f, 1e-3f);
	TestEqual(TEXT("P1: practice counted for the two runes"),
		Resonance->GetPractice(), 2.f, 1e-4f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("P1: no overload record (overload removed from the model)"),
		Resonance->GetLastOverloadRecord(Record));

	// The successful cast cleared the pending chain.
	TestEqual(TEXT("P1: pending chain cleared after cast"),
		Loadout->GetPendingChain().Num(), 0);

	// Damage landed on the dummy: 100 - 80 = 20.
	UHealthComponent* Health = Dummy->FindComponentByClass<UHealthComponent>();
	if (TestNotNull(TEXT("P1: dummy carries a health component"), Health))
	{
		TestEqual(TEXT("P1: dummy health after 80 thermal damage"),
			Health->GetHealth(), 20.f, 1e-4f);
	}

	Dummy->Destroy();
	PC->Destroy();
	HostPawn->Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// P1b Cast_Miss_No_Spend (R1 SEMANTIC FIX)
// ---------------------------------------------------------------------------
// A possessed pawn casts [Fehu 1, Isa 1] into empty room: the visibility
// trace finds no actor, so the cast fails. Under the OLD pre-spend order
// this miss still cost resonance (and an overloaded low channel could even
// broadcast OnOverload on a cast that never happened). Post-fix the miss
// must leave channel / practice / overload bookkeeping / pending chain
// completely untouched, and the immediate retry on a real target must
// spend EXACTLY once (no double-spend on retry).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceCastMissNoSpendTest,
	"Game.Runes.Resonance.P1b_Cast_Miss_No_Spend",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceCastMissNoSpendTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1b: automation game world available"), World))
	{
		return false;
	}

	UResonanceComponent* Resonance = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	APawn* HostPawn = NewCasterHostPawn(30.f, Resonance, Loadout, Caster, 1500.f);
	if (!TestNotNull(TEXT("P1b: host pawn with component trio spawned"), HostPawn))
	{
		return false;
	}

	APlayerController* PC = NewPlainPlayerController(World);
	if (!TestNotNull(TEXT("P1b: player controller spawned"), PC))
	{
		HostPawn->Destroy();
		return false;
	}
	PC->Possess(HostPawn);

	// Chain [Fehu 1, Isa 1]: 2 runes -> counter +2, would deal 80 thermal
	// on a Stone dummy. Nothing is in front of this pawn, and the miss below is
	// forced deterministically by shortening TraceDistance below the
	// target distance - the outcome does not depend on room layout.
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);
	TestEqual(TEXT("P1b: pending chain holds two runes"),
		Loadout->GetPendingChain().Num(), 2);

	// Registered BEFORE the miss: the whole test may produce exactly ONE
	// RESONANCE: SPENT and one HIT marker (the retry). A regression that
	// spends on the miss makes it two and fails the count.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("HIT:"),
		EAutomationExpectedErrorFlags::Contains, 1);

	// Diagnostic probe: the spawn clearance the miss relies on (200 units
	// ahead of the pawn, same verified free zone P1 spawns into).
	{
		FCollisionQueryParams Params;
		Params.AddIgnoredActor(HostPawn);
		FHitResult ProbeHit;
		const bool bProbeHit = World->LineTraceSingleByChannel(ProbeHit,
			HostPawn->GetActorLocation(),
			HostPawn->GetActorLocation() + FVector(200.f, 0.f, 0.f),
			ECC_Visibility, Params);
		TestFalse(TEXT("P1b: probe finds nothing within 200 units"), bProbeHit);
	}

	// THE miss: TraceDistance 200 < 500 (the later dummy distance) -> the
	// visibility trace finds no actor -> the cast fails.
	Caster->TraceDistance = 200.f;
	TestFalse(TEXT("P1b: cast with a short trace misses and fails"),
		Caster->CastAtCursor());

	// Nothing was spent and nothing was counted.
	TestEqual(TEXT("P1b: miss leaves channel untouched at 30"),
		Resonance->GetCurrentChannel(), 30.f, 1e-4f);
	TestEqual(TEXT("P1b: miss does not count practice"),
		Resonance->GetPractice(), 0.f, 1e-5f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("P1b: miss records no overload"),
		Resonance->GetLastOverloadRecord(Record));
	TestEqual(TEXT("P1b: miss keeps the pending chain for a retry"),
		Loadout->GetPendingChain().Num(), 2);

	// Retry on a real target: a scaled-up Stone dummy on the view ray.
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
		ADummyTarget::StaticClass(),
		FTransform(FRotator::ZeroRotator,
			HostPawn->GetActorLocation() + FVector(500.f, 0.f, 0.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("P1b: dummy target spawned"), Dummy))
	{
		PC->Destroy();
		HostPawn->Destroy();
		return false;
	}
	Dummy->SetActorScale3D(FVector(4.f, 4.f, 4.f));
	if (UStaticMeshComponent* DummyMesh = Dummy->FindComponentByClass<UStaticMeshComponent>())
	{
		DummyMesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// Full trace reach again: the dummy at +500 is well inside it.
	Caster->TraceDistance = 5000.f;

	TestTrue(TEXT("P1b: retry on a real target succeeds"),
		Caster->CastAtCursor());

	// Exactly one spend happened: 30 + 2 = 32 (NOT 34 - a double-spend
	// would read 34; the old pre-spend order plus retry would too).
	TestEqual(TEXT("P1b: retry spends exactly once (30+2)"),
		Resonance->GetCurrentChannel(), 32.f, 1e-3f);
	TestEqual(TEXT("P1b: practice counted exactly once (2 runes)"),
		Resonance->GetPractice(), 2.f, 1e-4f);
	TestEqual(TEXT("P1b: chain cleared after the successful retry"),
		Loadout->GetPendingChain().Num(), 0);

	// The retry's 80 thermal damage landed: 100 -> 20.
	UHealthComponent* Health = Dummy->FindComponentByClass<UHealthComponent>();
	if (TestNotNull(TEXT("P1b: dummy carries a health component"), Health))
	{
		TestEqual(TEXT("P1b: dummy health after the single retry hit"),
			Health->GetHealth(), 20.f, 1e-4f);
	}

	Dummy->Destroy();
	PC->Destroy();
	HostPawn->Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// P1c Cast_No_Controller (R1 SEMANTIC FIX)
// ---------------------------------------------------------------------------
// A pawn with the full component trio but NO controller: the cast is
// refused before any resonance bookkeeping. The seeded chain is valid
// (two magnitude-1 runes), so a state change could only have come from a
// spend - this pins the failure to the controller check, not a validator
// rejection.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceCastNoControllerTest,
	"Game.Runes.Resonance.P1c_Cast_No_Controller",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceCastNoControllerTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1c: automation game world available"), World))
	{
		return false;
	}

	UResonanceComponent* Resonance = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	APawn* HostPawn = NewCasterHostPawn(30.f, Resonance, Loadout, Caster, 2500.f);
	if (!TestNotNull(TEXT("P1c: host pawn with component trio spawned"), HostPawn))
	{
		return false;
	}

	// Valid chain, never cast: no controller -> refused before bookkeeping.
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);

	TestFalse(TEXT("P1c: cast without a controller fails"),
		Caster->CastAtCursor());

	TestEqual(TEXT("P1c: no-controller cast leaves channel at 30"),
		Resonance->GetCurrentChannel(), 30.f, 1e-4f);
	TestEqual(TEXT("P1c: no-controller cast counts no practice"),
		Resonance->GetPractice(), 0.f, 1e-5f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("P1c: no-controller cast records no overload"),
		Resonance->GetLastOverloadRecord(Record));
	TestEqual(TEXT("P1c: pending chain kept"),
		Loadout->GetPendingChain().Num(), 2);

	HostPawn->Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// P1d Cast_No_Effect (R1 SEMANTIC FIX)
// ---------------------------------------------------------------------------
// The trace HITS and the matrix runs, but the chain produces no effect on
// the target: a single Fehu raises Temperature only - no ThermalShock is
// requested (bThermalShockRequested stays false, ThermalShock stays 0), no
// fracture, no heal. AnyEffect() is false, so the cast fails and NOTHING
// may be spent - even though the whole runtime path executed. The extended
// retry with [Fehu, Isa] then lands the thermal pair effect and spends
// exactly once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceCastNoEffectTest,
	"Game.Runes.Resonance.P1d_Cast_No_Effect",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceCastNoEffectTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1d: automation game world available"), World))
	{
		return false;
	}

	UResonanceComponent* Resonance = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	APawn* HostPawn = NewCasterHostPawn(30.f, Resonance, Loadout, Caster, 3500.f);
	if (!TestNotNull(TEXT("P1d: host pawn with component trio spawned"), HostPawn))
	{
		return false;
	}

	APlayerController* PC = NewPlainPlayerController(World);
	if (!TestNotNull(TEXT("P1d: player controller spawned"), PC))
	{
		HostPawn->Destroy();
		return false;
	}
	PC->Possess(HostPawn);

	// Real target on the view ray (health component present so the only
	// difference to P1 is the chain content).
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
		ADummyTarget::StaticClass(),
		FTransform(FRotator::ZeroRotator,
			HostPawn->GetActorLocation() + FVector(500.f, 0.f, 0.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("P1d: dummy target spawned"), Dummy))
	{
		PC->Destroy();
		HostPawn->Destroy();
		return false;
	}
	Dummy->SetActorScale3D(FVector(4.f, 4.f, 4.f));
	if (UStaticMeshComponent* DummyMesh = Dummy->FindComponentByClass<UStaticMeshComponent>())
	{
		DummyMesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// Registered BEFORE the no-effect cast: the whole test may produce
	// exactly ONE RESONANCE: SPENT and one HIT marker (the retry in (B)).
	// A regression that spends on the no-effect hit makes it two and
	// fails the count.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("HIT:"),
		EAutomationExpectedErrorFlags::Contains, 1);

	// (A) No-effect chain: single Fehu (slot 0), temperature only.
	Loadout->AddSlotToChain(0);
	TestEqual(TEXT("P1d: pending chain holds one rune"),
		Loadout->GetPendingChain().Num(), 1);

	TestFalse(TEXT("P1d: hit with no-effect chain fails the cast"),
		Caster->CastAtCursor());

	TestEqual(TEXT("P1d: no-effect cast leaves channel at 30"),
		Resonance->GetCurrentChannel(), 30.f, 1e-4f);
	TestEqual(TEXT("P1d: no-effect cast counts no practice"),
		Resonance->GetPractice(), 0.f, 1e-5f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("P1d: no-effect cast records no overload"),
		Resonance->GetLastOverloadRecord(Record));
	TestEqual(TEXT("P1d: no-effect cast keeps the pending chain"),
		Loadout->GetPendingChain().Num(), 1);

	// Sanity: the no-effect cast did not touch the dummy's health.
	UHealthComponent* Health = Dummy->FindComponentByClass<UHealthComponent>();
	if (TestNotNull(TEXT("P1d: dummy carries a health component"), Health))
	{
		TestEqual(TEXT("P1d: dummy health untouched by the no-effect cast"),
			Health->GetHealth(), 100.f, 1e-4f);
	}

	// (B) Retry with the effectful pair: [Fehu, Isa] on Stone -> 80 damage.
	Loadout->ClearChain();
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);

	TestTrue(TEXT("P1d: effectful retry succeeds"), Caster->CastAtCursor());
	TestEqual(TEXT("P1d: retry spends exactly once (30+2)"),
		Resonance->GetCurrentChannel(), 32.f, 1e-3f);
	TestEqual(TEXT("P1d: practice counted exactly once (2 runes)"),
		Resonance->GetPractice(), 2.f, 1e-4f);
	TestEqual(TEXT("P1d: chain cleared after the effectful retry"),
		Loadout->GetPendingChain().Num(), 0);
	if (Health)
	{
		TestEqual(TEXT("P1d: dummy health after the effectful retry"),
			Health->GetHealth(), 20.f, 1e-4f);
	}

	Dummy->Destroy();
	PC->Destroy();
	HostPawn->Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// P1e Starts_At_Base (documented default, owner decision 2026-11-23)
// ---------------------------------------------------------------------------
// A freshly registered component in the game world stores CurrentChannel
// == BaseCapacity (10): BeginPlay grants the base counter up front, and
// growth IS the counter (ComputeGrowth() == CurrentChannel). This pins the
// documented start state so a future "helpful" change to the start value
// cannot slip in silently.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceStartsAtBaseTest,
	"Game.Runes.Resonance.P1e_Starts_At_Base",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceStartsAtBaseTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1e: automation game world available"), World))
	{
		return false;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(15800.f, 4500.f, 300.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("P1e: host actor spawned"), Actor))
	{
		return false;
	}

	UResonanceComponent* Comp = NewObject<UResonanceComponent>(Actor, TEXT("P1eResonance"));
	Actor->AddInstanceComponent(Comp);
	Comp->RegisterComponent();
	if (!TestNotNull(TEXT("P1e: component registered"), Comp))
	{
		Actor->Destroy();
		return false;
	}

	TestEqual(TEXT("P1e: fresh component stores the base counter (10)"),
		Comp->GetCurrentChannel(), 10.f, 1e-6f);
	TestEqual(TEXT("P1e: fresh component available equals the base counter"),
		Comp->GetAvailableChannel(), 10.f, 1e-6f);
	TestEqual(TEXT("P1e: fresh component counts no practice"),
		Comp->GetPractice(), 0.f, 1e-6f);
	// Growth IS the counter now: no separate capacity formula.
	TestEqual(TEXT("P1e: growth equals the stored base counter"),
		Comp->ComputeGrowth(), 10.f, 1e-6f);

	Actor->Destroy();
	return true;
}

// ---------------------------------------------------------------------------
// P1f Cast_Invalid_Magnitude_Preflight (R1 SEMANTIC FIX, parent follow-up)
// ---------------------------------------------------------------------------
// The matrix gates only chain LENGTH (FRuneChain::IsValid, 1..5) while the
// resonance validator bounds per-rune magnitudes ([0.1, 10]). A chain with
// out-of-range magnitudes is matrix-VALID but resonance-INVALID: without
// the caster's preflight it would run the full cast (real damage), then be
// rejected by TrySpend - a free, unpayable effect. Here the seeded chain
// [Fehu 12, Isa 12] is refused BEFORE any matrix call: no effects, no
// spend, no practice, no overload, chain kept verbatim. The retry with a
// valid [Fehu 1, Isa 1] then lands exactly one paid effect.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResonanceCastInvalidMagnitudePreflightTest,
	"Game.Runes.Resonance.P1f_Cast_Invalid_Magnitude_Preflight",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FResonanceCastInvalidMagnitudePreflightTest::RunTest(const FString& Parameters)
{
	using namespace ResonanceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P1f: automation game world available"), World))
	{
		return false;
	}

	UResonanceComponent* Resonance = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	APawn* HostPawn = NewCasterHostPawn(30.f, Resonance, Loadout, Caster, 5500.f);
	if (!TestNotNull(TEXT("P1f: host pawn with component trio spawned"), HostPawn))
	{
		return false;
	}

	APlayerController* PC = NewPlainPlayerController(World);
	if (!TestNotNull(TEXT("P1f: player controller spawned"), PC))
	{
		HostPawn->Destroy();
		return false;
	}
	PC->Possess(HostPawn);

	// Real target on the view ray: if the preflight is missing, the
	// invalid chain WOULD hit it (free effect - the bug under test).
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
		ADummyTarget::StaticClass(),
		FTransform(FRotator::ZeroRotator,
			HostPawn->GetActorLocation() + FVector(500.f, 0.f, 0.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("P1f: dummy target spawned"), Dummy))
	{
		PC->Destroy();
		HostPawn->Destroy();
		return false;
	}
	Dummy->SetActorScale3D(FVector(4.f, 4.f, 4.f));
	if (UStaticMeshComponent* DummyMesh = Dummy->FindComponentByClass<UStaticMeshComponent>())
	{
		DummyMesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// (A0) NaN regression (second parent review): [Fehu NaN, Isa 1] -
	// matrix-VALID length, resonance-INVALID through NaN alone (the
	// second rune is deliberately IN range so only NaN can reject). A
	// plain range check accepts NaN (both < and > compare false), so
	// before the explicit finiteness guard this chain reached the matrix.
	TArray<FRune> NanChain;
	NanChain.Add(MakeRune(ERuneId::Fehu, std::numeric_limits<float>::quiet_NaN()));
	NanChain.Add(MakeRune(ERuneId::Isa, 1.f));

	// (A1) The 12/12 chain: matrix-VALID length (2), resonance-INVALID
	// magnitudes (12 > 10). Test-only seeding - AddSlotToChain can only
	// produce magnitude 1.0, this path cannot occur through input.
	TArray<FRune> InvalidChain;
	InvalidChain.Add(MakeRune(ERuneId::Fehu, 12.f));
	InvalidChain.Add(MakeRune(ERuneId::Isa, 12.f));

	// Premises pinned: the matrix's own length gate accepts BOTH chains
	// (the hole is real), the resonance validator rejects both for the
	// per-rune magnitude bound only.
	FRuneChain AsChain;
	AsChain.Runes = NanChain;
	TestTrue(TEXT("P1f: NaN chain passes the matrix length gate"),
		AsChain.IsValid());
	AsChain.Runes = InvalidChain;
	TestTrue(TEXT("P1f: seeded chain passes the matrix length gate"),
		AsChain.IsValid());
	EResonanceRejection Reason = EResonanceRejection::EmptyChain;
	TestFalse(TEXT("P1f: NaN chain fails the resonance validator"),
		Resonance->ValidateChain(NanChain, Reason));
	TestTrue(TEXT("P1f: NaN rejection reason is the per-rune magnitude bound"),
		Reason == EResonanceRejection::RuneMagnitude);
	TestFalse(TEXT("P1f: seeded chain fails the resonance validator"),
		Resonance->ValidateChain(InvalidChain, Reason));
	TestTrue(TEXT("P1f: rejection reason is the per-rune magnitude bound"),
		Reason == EResonanceRejection::RuneMagnitude);

	// Registered BEFORE any cast: the WHOLE test may produce exactly TWO
	// REJECTED_INVALID (the NaN refusal in (A0) and the 12/12 refusal in
	// (A1)), ONE RESONANCE: SPENT and ONE HIT marker (the valid retry in
	// (B)). A regression that lets an invalid cast through adds a second
	// HIT (free effect) - and one that also spends on it adds a second
	// SPENT; a missing preflight log makes the REJECTED_INVALID count
	// wrong. Each breaks the count and fails.
	AddExpectedErrorPlain(TEXT("RESONANCE: REJECTED_INVALID reason=RUNE_MAGNITUDE"),
		EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("HIT:"),
		EAutomationExpectedErrorFlags::Contains, 1);

	// Health is shared by (A0)/(A1)/(B): fetch once, assert it untouched
	// after each refusal and drained by the single paid retry.
	UHealthComponent* Health = Dummy->FindComponentByClass<UHealthComponent>();
	TestNotNull(TEXT("P1f: dummy carries a health component"), Health);

	// (A0) The NaN refusal: cast returns false, nothing lands, nothing
	// is paid, the malformed chain is kept verbatim (NaN NOT clamped).
	Loadout->DebugSetPendingChainForTesting(NanChain);
	TestEqual(TEXT("P1f: pending chain holds the two NaN-seeded runes"),
		Loadout->GetPendingChain().Num(), 2);

	TestFalse(TEXT("P1f: NaN-magnitude cast is refused"),
		Caster->CastAtCursor());
	TestEqual(TEXT("P1f: NaN refusal leaves channel at 30"),
		Resonance->GetCurrentChannel(), 30.f, 1e-4f);
	TestEqual(TEXT("P1f: NaN refusal counts no practice"),
		Resonance->GetPractice(), 0.f, 1e-5f);
	FResonanceOverloadRecord Record;
	TestFalse(TEXT("P1f: NaN refusal records no overload"),
		Resonance->GetLastOverloadRecord(Record));
	TestEqual(TEXT("P1f: NaN chain kept for a retry"),
		Loadout->GetPendingChain().Num(), 2);
	TestTrue(TEXT("P1f: kept chain still holds NaN verbatim (not clamped)"),
		FMath::IsNaN(Loadout->GetPendingChain()[0].Magnitude));
	if (Health)
	{
		TestEqual(TEXT("P1f: dummy health untouched by the NaN refusal"),
			Health->GetHealth(), 100.f, 1e-4f);
	}

	// (A1) The 12/12 refusal: cast returns false, nothing lands, nothing
	// is paid.
	Loadout->DebugSetPendingChainForTesting(InvalidChain);
	TestEqual(TEXT("P1f: pending chain holds the two seeded runes"),
		Loadout->GetPendingChain().Num(), 2);

	TestFalse(TEXT("P1f: invalid-magnitude cast is refused"),
		Caster->CastAtCursor());

	TestEqual(TEXT("P1f: refused cast leaves channel at 30"),
		Resonance->GetCurrentChannel(), 30.f, 1e-4f);
	TestEqual(TEXT("P1f: refused cast counts no practice"),
		Resonance->GetPractice(), 0.f, 1e-5f);
	TestFalse(TEXT("P1f: refused cast records no overload"),
		Resonance->GetLastOverloadRecord(Record));
	TestEqual(TEXT("P1f: pending chain kept for a retry"),
		Loadout->GetPendingChain().Num(), 2);
	TestEqual(TEXT("P1f: kept chain still holds magnitude 12 verbatim"),
		Loadout->GetPendingChain()[0].Magnitude, 12.f, 1e-4f);

	// The target was NOT touched by either refusal: 80+ thermal would
	// have landed without the preflight (magnitude-12 Fehu/Isa pair on
	// Stone).
	if (Health)
	{
		TestEqual(TEXT("P1f: dummy health untouched by the refused cast"),
			Health->GetHealth(), 100.f, 1e-4f);
	}

	// (B) Retry with a valid chain through the public API: one paid cast.
	Loadout->ClearChain();
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);

	TestTrue(TEXT("P1f: valid retry after the refusal succeeds"),
		Caster->CastAtCursor());
	TestEqual(TEXT("P1f: retry spends exactly once (30+2)"),
		Resonance->GetCurrentChannel(), 32.f, 1e-3f);
	TestEqual(TEXT("P1f: practice counted exactly once (2 runes)"),
		Resonance->GetPractice(), 2.f, 1e-4f);
	TestEqual(TEXT("P1f: chain cleared after the successful retry"),
		Loadout->GetPendingChain().Num(), 0);
	if (Health)
	{
		TestEqual(TEXT("P1f: dummy health after the paid retry"),
			Health->GetHealth(), 20.f, 1e-4f);
	}

	Dummy->Destroy();
	PC->Destroy();
	HostPawn->Destroy();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
