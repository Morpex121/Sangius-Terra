// Mechanic 3 (Perthro randomness) automation tests.
//
// Contract (matrix.txt L270-284, user-approved):
//   Solo Perthro casts are scaled by a random multiplicative factor
//   drawn PER CAST in [1 - Perthro_RandomShift, 1 + Perthro_RandomShift]
//   from ABSOLUTE runtime randomness (FMath::FRand - never seeded in
//   gameplay; gameplay must NOT be deterministic).
//   Perthro PAIR interactions stay deterministic temporary approximations
//   (RuneMatrix.cpp pair constants) - randomness touches only the solo
//   rune effect in URuneEffects::ApplyPerthro.
//
// Tuning (RuneEffects.h):
//   Perthro_MemoryDelta = 0.08 (nominal solo Memory delta at M=1)
//   Perthro_RandomShift = 0.25 -> per-cast factor in [0.75, 1.25)
//   -> solo Memory delta at M=1 lies in [0.06, 0.10)
//
// CI seam: URuneEffects::SetPerthroTestSeed / ClearPerthroTestSeed exist
// ONLY under WITH_DEV_AUTOMATION_TESTS (compiled out of gameplay builds).
//
// Tests:
//   T1 Tuning_Constants      - exact shift/delta values.
//   T2 Bounds_Sequence       - seeded draws stay within the [0.75,1.25)
//                              factor window across many casts.
//   T3 Seeded_Replay_Deterministic - same seed -> identical delta sequence
//                              (the CI seam pins the stream).
//   T4 Unseeded_Runtime_Varies  - with the seam cleared, repeated casts
//                              produce >1 distinct value (real entropy).
//   T5 Pairs_Stay_Deterministic - pair interaction (Fehu+Perthro) and the
//                              full chain [Perthro,Perthro] apply exact
//                              pair constants; the random part stays in
//                              bounds and off the nominal deterministic
//                              value.

#include "RuneEffects.h"
#include "RuneMatrix.h"
#include "RuneTypes.h"
#include "FieldState.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PerthroRandomTest
{
	/** RAII: pin the stream for the scope, always restore runtime entropy. */
	struct FSeedGuard
	{
		explicit FSeedGuard(int32 Seed)
		{
			URuneEffects::SetPerthroTestSeed(Seed);
		}
		~FSeedGuard()
		{
			URuneEffects::ClearPerthroTestSeed();
		}
	};

	/** Solo Perthro Memory delta for one cast of the given magnitude. */
	static float SoloDelta(float Magnitude)
	{
		FFieldState S;
		S.Memory = 0.f;
		URuneEffects::ApplyPerthro(S, Magnitude);
		return S.Memory;
	}
}

// ---------------------------------------------------------------------------
// T1 Tuning constants
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerthroRandomTuningTest,
	"Game.Runes.PerthroRandomness.Tuning_Constants",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPerthroRandomTuningTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("T1: Perthro_MemoryDelta is 0.08"),
		RuneTuning::Perthro_MemoryDelta, 0.08f, 1e-6f);
	TestEqual(TEXT("T1: Perthro_RandomShift is 0.25"),
		RuneTuning::Perthro_RandomShift, 0.25f, 1e-6f);
	return true;
}

// ---------------------------------------------------------------------------
// T2 Bounds of the per-cast factor window (seeded stream)
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerthroRandomBoundsTest,
	"Game.Runes.PerthroRandomness.Bounds_Sequence",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPerthroRandomBoundsTest::RunTest(const FString& Parameters)
{
	PerthroRandomTest::FSeedGuard Guard(7);

	// 200 draws, every delta inside [0.06, 0.10) at M=1.
	bool AllInBounds = true;
	float MinDelta = FLT_MAX;
	float MaxDelta = -FLT_MAX;
	for (int32 Index = 0; Index < 200; ++Index)
	{
		const float Delta = PerthroRandomTest::SoloDelta(1.f);
		MinDelta = FMath::Min(MinDelta, Delta);
		MaxDelta = FMath::Max(MaxDelta, Delta);
		if (Delta < 0.06f - 1e-6f || Delta >= 0.10f + 1e-6f)
		{
			AllInBounds = false;
		}
	}
	TestTrue(TEXT("T2: all 200 seeded draws in [0.06, 0.10)"), AllInBounds);
	TestTrue(TEXT("T2: observed min >= window floor"), MinDelta >= 0.06f - 1e-6f);
	TestTrue(TEXT("T2: observed max <= window ceiling"), MaxDelta <= 0.10f + 1e-6f);

	// Magnitude scales linearly: M=4 -> [0.24, 0.40).
	for (int32 Index = 0; Index < 50; ++Index)
	{
		const float Delta = PerthroRandomTest::SoloDelta(4.f);
		if (Delta < 0.24f - 1e-5f || Delta >= 0.40f + 1e-5f)
		{
			AddError(FString::Printf(
				TEXT("T2: M=4 draw %.6f outside [0.24, 0.40)"), Delta));
			break;
		}
	}
	return true;
}

// ---------------------------------------------------------------------------
// T3 Same seed replays the identical delta sequence (CI seam)
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerthroRandomSeededReplayTest,
	"Game.Runes.PerthroRandomness.Seeded_Replay_Deterministic",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPerthroRandomSeededReplayTest::RunTest(const FString& Parameters)
{
	const int32 DrawCount = 16;

	TArray<float> First;
	TArray<float> Second;
	{
		PerthroRandomTest::FSeedGuard Guard(42);
		for (int32 Index = 0; Index < DrawCount; ++Index)
		{
			First.Add(PerthroRandomTest::SoloDelta(1.f));
		}
	}
	{
		PerthroRandomTest::FSeedGuard Guard(42);
		for (int32 Index = 0; Index < DrawCount; ++Index)
		{
			Second.Add(PerthroRandomTest::SoloDelta(1.f));
		}
	}

	TestEqual(TEXT("T3: replay length"), Second.Num(), First.Num());
	bool Identical = First.Num() == Second.Num();
	for (int32 Index = 0; Index < First.Num() && Identical; ++Index)
	{
		Identical = FMath::IsNearlyEqual(First[Index], Second[Index], 1e-9f);
	}
	TestTrue(TEXT("T3: seed 42 replays the exact delta sequence"), Identical);

	// A different seed must NOT reproduce the same sequence (sanity:
	// the seam really drives the values).
	TArray<float> Third;
	{
		PerthroRandomTest::FSeedGuard Guard(1337);
		for (int32 Index = 0; Index < DrawCount; ++Index)
		{
			Third.Add(PerthroRandomTest::SoloDelta(1.f));
		}
	}
	bool Different = false;
	for (int32 Index = 0; Index < First.Num(); ++Index)
	{
		if (!FMath::IsNearlyEqual(First[Index], Third[Index], 1e-9f))
		{
			Different = true;
			break;
		}
	}
	TestTrue(TEXT("T3: a different seed yields a different sequence"), Different);
	return true;
}

// ---------------------------------------------------------------------------
// T4 Unseeded: real runtime entropy varies across casts
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerthroRandomUnseededVariesTest,
	"Game.Runes.PerthroRandomness.Unseeded_Runtime_Varies",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPerthroRandomUnseededVariesTest::RunTest(const FString& Parameters)
{
	// Make sure no other test left the seam enabled.
	URuneEffects::ClearPerthroTestSeed();

	// 64 unseeded casts: with real entropy, more than one distinct value
	// must appear (a constant result would mean a fixed seed, i.e. the
	// anti-contract).
	TSet<float> Distinct;
	bool AllInBounds = true;
	for (int32 Index = 0; Index < 64; ++Index)
	{
		const float Delta = PerthroRandomTest::SoloDelta(1.f);
		Distinct.Add(Delta);
		if (Delta < 0.06f - 1e-6f || Delta >= 0.10f + 1e-6f)
		{
			AllInBounds = false;
		}
	}
	TestTrue(TEXT("T4: unseeded casts stay in bounds"), AllInBounds);
	TestTrue(TEXT("T4: 64 unseeded casts produce >1 distinct value"),
		Distinct.Num() > 1);
	return true;
}

// ---------------------------------------------------------------------------
// T5 Pair path stays deterministic; chain mixes deterministic pairs with
//    bounded-random solo effects
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPerthroRandomPairsDeterministicTest,
	"Game.Runes.PerthroRandomness.Pairs_Stay_Deterministic",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPerthroRandomPairsDeterministicTest::RunTest(const FString& Parameters)
{
	// 5a: direct pair interaction is bit-exact across repeated calls.
	FEnvironmentState Env;
	FFieldState A;
	A.Memory = 0.f;
	A.Temperature = 0.f;
	A.Entropy = 0.5f;
	URuneMatrix::ApplyPairInteraction(ERuneId::Fehu, ERuneId::Perthro, A, Env);

	FFieldState B;
	B.Memory = 0.f;
	B.Temperature = 0.f;
	B.Entropy = 0.5f;
	URuneMatrix::ApplyPairInteraction(ERuneId::Perthro, ERuneId::Fehu, B, Env);

	TestEqual(TEXT("T5: Fehu-Perthro Memory delta is exact"),
		B.Memory - A.Memory, 0.f, 1e-9f);
	TestEqual(TEXT("T5: Fehu-Perthro Memory equals the pair constant"),
		A.Memory, RuneTuning::PairFehuPerthro_Memory, 1e-6f);
	TestEqual(TEXT("T5: Fehu-Perthro Temperature equals the pair constant"),
		A.Temperature, RuneTuning::PairFehuPerthro_Temperature, 1e-6f);
	TestEqual(TEXT("T5: Fehu-Perthro Entropy delta equals the pair constant"),
		A.Entropy - 0.5f, RuneTuning::PairFehuPerthro_Entropy, 1e-6f);

	// 5b: full chain [Perthro 1, Perthro 1] - solo parts random, pair part
	// exact. Memory = r1*0.08 + r2*0.08 + PairPerthroPerthro_Memory with
	// r in [0.75, 1.25) -> [0.27, 0.35); Entropy delta = exactly the pair
	// constant.
	URuneEffects::ClearPerthroTestSeed();

	FRune Perthro;
	Perthro.Id = ERuneId::Perthro;
	Perthro.Magnitude = 1.f;
	Perthro.Direction = FVector::ZeroVector;

	FRuneChain Chain;
	Chain.Runes.Add(Perthro);
	Chain.Runes.Add(Perthro);

	FFieldState Out = URuneMatrix::ApplyChain(Chain, FFieldState(), Env);
	const float PairMemorySum = RuneTuning::PairPerthroPerthro_Memory;
	const float SoloFloor = 2.f * RuneTuning::Perthro_MemoryDelta * (1.f - RuneTuning::Perthro_RandomShift);
	const float SoloCeil = 2.f * RuneTuning::Perthro_MemoryDelta * (1.f + RuneTuning::Perthro_RandomShift);

	TestTrue(TEXT("T5: chain Memory >= pair + solo floor"),
		Out.Memory >= PairMemorySum + SoloFloor - 1e-6f);
	TestTrue(TEXT("T5: chain Memory <= pair + solo ceiling"),
		Out.Memory <= PairMemorySum + SoloCeil + 1e-6f);
	TestNotEqual(TEXT("T5: chain Memory is not the deterministic nominal"),
		Out.Memory, PairMemorySum + 2.f * RuneTuning::Perthro_MemoryDelta);
	TestEqual(TEXT("T5: chain Entropy delta is the exact pair constant"),
		Out.Entropy - 0.5f, RuneTuning::PairPerthroPerthro_Entropy, 1e-6f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
