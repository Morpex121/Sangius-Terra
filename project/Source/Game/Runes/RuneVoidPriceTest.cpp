// Mechanic 2 (void price) automation tests.
//
// Contract (RuneTuning constants, RuneEffects.h - all BALANCE unless noted):
//   Resonance_VoidMax             = 1000.0 (CANONICAL user-approved scale LOG-42,
//                                           mirrored by FFieldState::Clamp)
//   Resonance_VoidGainPerCast     = 0.2   (every valid spend, both branches)
//   Resonance_VoidOverloadSurcharge = 0.3 (extra on the overload branch)
//   Resonance_VoidDecayTau        = 10.0  (seconds; proportional decay
//                                           V <- V * exp(-dt/tau) in Recover)
//
// Equilibria implied by those values (sustained casting): 1 normal cast/s
// -> Void 2.0, 1 overload/s -> Void 5.0; hard clamp at 10.
//
// Tests:
//   T1 Tuning_Constants     - exact constant values + FFieldState::Clamp
//                             honors the same 0..10 scale (mirror proof).
//   T2 Spend_Flat_Void      - every valid cast +0.2 void (no overload), resonance
//                             grows +1/rune; invalid chain +0. (owner 2026-11-23)
//   T3 Clamped_At_Max       - void gains clamp at VoidMax (1000).
//   T4 Decay_Proportional   - exp decay, split-call composition, floor 0.
//   T5 Caster_Integration   - a real cast through URuneCasterComponent on a
//                             live pawn in the automation game world pays
//                             the void price exactly once per cast.

#include "ResonanceComponent.h"
#include "FieldState.h"
#include "RuneMatrix.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"
#include "DummyTarget.h"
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

#if WITH_DEV_AUTOMATION_TESTS

namespace VoidPriceTest
{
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

	// 10 * exp(-1).
	constexpr float DecayOneTau = 3.6787944f;
	// 10 * exp(-0.1).
	constexpr float DecayTenthTau = 9.0483742f;
}

// ---------------------------------------------------------------------------
// T1 Tuning_Constants
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoidPriceTuningConstantsTest,
	"Game.Runes.VoidPrice.Tuning_Constants",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FVoidPriceTuningConstantsTest::RunTest(const FString& Parameters)
{
	using namespace VoidPriceTest;

	// Exact documented values (RuneEffects.h): a change to any of these
	// must be a deliberate balance decision, not an accident.
	TestEqual(TEXT("T1: VoidMax = 1000 (user-approved scale LOG-42)"),
		RuneTuning::Resonance_VoidMax, 1000.0f);
	TestEqual(TEXT("T1: VoidGainPerCast = 0.2"),
		RuneTuning::Resonance_VoidGainPerCast, 0.2f);
	TestEqual(TEXT("T1: VoidOverloadSurcharge = 0.3"),
		RuneTuning::Resonance_VoidOverloadSurcharge, 0.3f);
	TestEqual(TEXT("T1: VoidDecayTau = 10 s"),
		RuneTuning::Resonance_VoidDecayTau, 10.0f);

	// FFieldState::Clamp mirrors the same 0..VoidMax scale (the literal in
	// FieldState.h cannot reference RuneTuning - RuneEffects.h includes it -
	// so this proves the mirror has not drifted).
	FFieldState S;
	S.Void = RuneTuning::Resonance_VoidMax + 5.f;
	S.Clamp();
	TestEqual(TEXT("T1: FFieldState::Clamp caps Void at VoidMax"),
		S.Void, RuneTuning::Resonance_VoidMax, 1e-6f);
	S.Void = -3.f;
	S.Clamp();
	TestEqual(TEXT("T1: FFieldState::Clamp floors Void at 0"),
		S.Void, 0.f, 1e-6f);
	S.Void = 4.5f;
	S.Clamp();
	TestEqual(TEXT("T1: FFieldState::Clamp keeps in-range Void"),
		S.Void, 4.5f, 1e-6f);

	return true;
}

// ---------------------------------------------------------------------------
// T2 Spend_Flat_Void
// ---------------------------------------------------------------------------
// Non-depleting resonance (owner decision 2026-11-23): every valid cast pays the
// SAME flat void price (0.2) and grows the resonance counter +1 per rune. There
// is no overload branch anymore. Invalid chains still pay nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoidPriceSpendBothBranchesTest,
	"Game.Runes.VoidPrice.Spend_Flat_Void",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FVoidPriceSpendBothBranchesTest::RunTest(const FString& Parameters)
{
	using namespace VoidPriceTest;

	// Normal cast: [Fehu 1] grows resonance 30 -> 31, void +0.2, practice +1.
	TArray<FRune> CostOne;
	CostOne.Add(MakeRune(ERuneId::Fehu, 1.f));
	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("T2: component created"), Comp))
	{
		return false;
	}
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 0.f);
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("T2: normal cast succeeds"),
		Comp->TrySpend(CostOne));
	TestEqual(TEXT("T2: cast gains the flat void price"),
		Comp->GetVoidEnergy(), RuneTuning::Resonance_VoidGainPerCast, 1e-5f);
	TestEqual(TEXT("T2: resonance grows +1 per rune (30+1)"),
		Comp->GetCurrentChannel(), 31.f, 1e-3f);
	TestEqual(TEXT("T2: practice counted per rune"),
		Comp->GetPractice(), 1.f, 1e-4f);

	// A heavy rune casts for the SAME flat void price (no overload surcharge):
	// resonance 0 -> 1, void +0.2. The counter never depletes.
	TArray<FRune> CostTen;
	CostTen.Add(MakeRune(ERuneId::Fehu, 10.f));
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(0.f, 0.f, false, 0.f);
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("T2: heavy cast succeeds (no hard block, no overload)"),
		Comp->TrySpend(CostTen));
	TestEqual(TEXT("T2: heavy cast pays the same flat void price"),
		Comp->GetVoidEnergy(), RuneTuning::Resonance_VoidGainPerCast, 1e-5f);
	TestEqual(TEXT("T2: heavy cast still grows resonance +1"),
		Comp->GetCurrentChannel(), 1.f, 1e-3f);

	// Invalid chain: rejected before any bookkeeping - no void price.
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 3.3f);
	AddExpectedErrorPlain(TEXT("RESONANCE: REJECTED_INVALID"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("T2: invalid chain rejected"),
		Comp->TrySpend(TArray<FRune>()));
	TestEqual(TEXT("T2: rejected cast costs no void"),
		Comp->GetVoidEnergy(), 3.3f, 1e-5f);

	return true;
}

// ---------------------------------------------------------------------------
// T3 Clamped_At_Max
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoidPriceClampedAtMaxTest,
	"Game.Runes.VoidPrice.Clamped_At_Max",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FVoidPriceClampedAtMaxTest::RunTest(const FString& Parameters)
{
	using namespace VoidPriceTest;

	// Cast from void 999.9: 999.9 + 0.2 = 1000.1 -> clamped at VoidMax (1000).
	// Non-depleting resonance (owner decision 2026-11-23): no overload, flat price.
	TArray<FRune> CostTen;
	CostTen.Add(MakeRune(ERuneId::Fehu, 10.f));
	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("T3: component created"), Comp))
	{
		return false;
	}
	Comp->DebugSetStateForTesting(0.f, 0.f, false, 999.9f);
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("T3: cast succeeds"),
		Comp->TrySpend(CostTen));
	TestEqual(TEXT("T3: void clamped at VoidMax"),
		Comp->GetVoidEnergy(), RuneTuning::Resonance_VoidMax, 1e-5f);

	// Repeated normal casts from a high seed also clamp, never exceed.
	TArray<FRune> CostOne;
	CostOne.Add(MakeRune(ERuneId::Fehu, 1.f));
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 999.95f);
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("T3: normal spend succeeds"),
		Comp->TrySpend(CostOne));
	TestEqual(TEXT("T3: repeated casts clamp at VoidMax"),
		Comp->GetVoidEnergy(), RuneTuning::Resonance_VoidMax, 1e-5f);

	// The debug setter itself clamps (test hygiene contract).
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(0.f, 0.f, false, 9999.f);
	TestEqual(TEXT("T3: DebugSetStateForTesting clamps to VoidMax"),
		Comp->GetVoidEnergy(), RuneTuning::Resonance_VoidMax, 1e-5f);

	return true;
}

// ---------------------------------------------------------------------------
// T4 Decay_Proportional
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoidPriceDecayProportionalTest,
	"Game.Runes.VoidPrice.Decay_Proportional",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FVoidPriceDecayProportionalTest::RunTest(const FString& Parameters)
{
	using namespace VoidPriceTest;

	// One full tau: 10 * exp(-1).
	UResonanceComponent* Comp = NewIsolatedResonance();
	if (!TestNotNull(TEXT("T4: component created"), Comp))
	{
		return false;
	}
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 10.f);
	Comp->Recover(RuneTuning::Resonance_VoidDecayTau);
	TestEqual(TEXT("T4: one tau decays Void to 10*exp(-1)"),
		Comp->GetVoidEnergy(), DecayOneTau, 1e-4f);

	// Split calls compose exactly: 0.5 s + 0.5 s == 1 s of decay
	// (10 * exp(-0.1), the same value as the 1 s step below).
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 10.f);
	Comp->Recover(0.5f);
	Comp->Recover(0.5f);
	TestEqual(TEXT("T4: split recovery decays identically"),
		Comp->GetVoidEnergy(), DecayTenthTau, 1e-4f);

	// One second step (the recovery-timer cadence): 10 * exp(-0.1).
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 10.f);
	Comp->Recover(1.f);
	TestEqual(TEXT("T4: 1 s step decays Void to 10*exp(-0.1)"),
		Comp->GetVoidEnergy(), DecayTenthTau, 1e-4f);

	// Decay never floors below 0 and never resurrects from 0.
	Comp = NewIsolatedResonance();
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 0.f);
	Comp->Recover(1000.f);
	TestEqual(TEXT("T4: zero void stays zero"),
		Comp->GetVoidEnergy(), 0.f, 1e-6f);
	Comp->DebugSetStateForTesting(30.f, 0.f, false, 0.001f);
	Comp->Recover(100000.f);
	TestEqual(TEXT("T4: decay asymptotes to zero, never negative"),
		Comp->GetVoidEnergy(), 0.f, 1e-3f);
	TestTrue(TEXT("T4: decayed void stays finite and >= 0"),
		Comp->GetVoidEnergy() >= 0.f && FMath::IsFinite(Comp->GetVoidEnergy()));

	return true;
}

// ---------------------------------------------------------------------------
// T5 Caster_Integration
// ---------------------------------------------------------------------------
// A possessed pawn in the automation game world casts [Fehu 1, Isa 1] twice
// at a real dummy: each successful cast pays the flat void price exactly
// once (0.2 -> 0.4); a deliberate miss between them pays nothing. The pair
// chain (slots 0+1, the P1b/P1d proven corridor) is required because
// CastAtCursor only spends after AnyEffect(): a single Fehu raises only
// Temperature on ADummyTarget - no effect, no spend (documented by
// Game.Runes.Resonance.P1d_Cast_No_Effect).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoidPriceCasterIntegrationTest,
	"Game.Runes.VoidPrice.Caster_Integration",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FVoidPriceCasterIntegrationTest::RunTest(const FString& Parameters)
{
	using namespace VoidPriceTest;

	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("T5: automation game world available"), World))
	{
		return false;
	}

	// Host pawn trio in the free corridor east of the PlayRoom shell
	// (pawn at x 22000, y 1500, z 300 facing +X; dummy at +500 on the
	// view ray), same scaffolding contract as ResonanceTest::NewCasterHostPawn.
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APawn* HostPawn = World->SpawnActor<APawn>(ADefaultPawn::StaticClass(),
		FTransform(FRotator::ZeroRotator, FVector(22000.f, 1500.f, 300.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("T5: host pawn spawned"), HostPawn))
	{
		return false;
	}

	// Registration order matters: the caster caches the loadout in
	// BeginPlay, so the loadout must be registered first.
	URuneLoadoutComponent* Loadout =
		NewObject<URuneLoadoutComponent>(HostPawn, TEXT("Loadout"));
	HostPawn->AddInstanceComponent(Loadout);
	Loadout->RegisterComponent();

	UResonanceComponent* Resonance =
		NewObject<UResonanceComponent>(HostPawn, TEXT("Resonance"));
	HostPawn->AddInstanceComponent(Resonance);
	Resonance->RegisterComponent();
	Resonance->DebugSetStateForTesting(30.f, 0.f);

	URuneCasterComponent* Caster =
		NewObject<URuneCasterComponent>(HostPawn, TEXT("Caster"));
	HostPawn->AddInstanceComponent(Caster);
	Caster->RegisterComponent();

	APlayerController* PC = World->SpawnActor<APlayerController>(
		APlayerController::StaticClass(), FTransform::Identity, SpawnParams);
	if (!TestNotNull(TEXT("T5: player controller spawned"), PC))
	{
		HostPawn->Destroy();
		return false;
	}
	PC->Possess(HostPawn);

	// Real target on the view ray at +500.
	ADummyTarget* Dummy = World->SpawnActor<ADummyTarget>(
		ADummyTarget::StaticClass(),
		FTransform(FRotator::ZeroRotator,
			HostPawn->GetActorLocation() + FVector(500.f, 0.f, 0.f)),
		SpawnParams);
	if (!TestNotNull(TEXT("T5: dummy target spawned"), Dummy))
	{
		PC->Destroy();
		HostPawn->Destroy();
		return false;
	}
	Dummy->SetActorScale3D(FVector(4.f, 4.f, 4.f));
	if (UStaticMeshComponent* DummyMesh =
		Dummy->FindComponentByClass<UStaticMeshComponent>())
	{
		DummyMesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

	// Exactly two successful spends; the forced miss in between is free.
	AddExpectedErrorPlain(TEXT("RESONANCE: SPENT"),
		EAutomationExpectedErrorFlags::Contains, 2);
	AddExpectedErrorPlain(TEXT("HIT:"),
		EAutomationExpectedErrorFlags::Contains, 2);

	// First cast: [Fehu 1, Isa 1], cost 2 -> Void 0.2.
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);
	TestTrue(TEXT("T5: first cast hits the dummy"),
		Caster->CastAtCursor());
	TestEqual(TEXT("T5: first cast pays the void price"),
		Resonance->GetVoidEnergy(), RuneTuning::Resonance_VoidGainPerCast,
		1e-4f);

	// Forced miss (trace shortened below the dummy distance): free. The
	// pair chain is kept for the retry (miss path never clears it).
	Loadout->AddSlotToChain(0);
	Loadout->AddSlotToChain(1);
	Caster->TraceDistance = 200.f;
	TestFalse(TEXT("T5: short-trace cast misses"),
		Caster->CastAtCursor());
	TestEqual(TEXT("T5: miss pays no void"),
		Resonance->GetVoidEnergy(), RuneTuning::Resonance_VoidGainPerCast,
		1e-4f);

	// Retry on the real target: Void 0.2 -> 0.4.
	Caster->TraceDistance = 5000.f;
	TestTrue(TEXT("T5: retry cast hits the dummy"),
		Caster->CastAtCursor());
	TestEqual(TEXT("T5: second cast pays the void price again"),
		Resonance->GetVoidEnergy(),
		2.f * RuneTuning::Resonance_VoidGainPerCast, 1e-4f);

	PC->Destroy();
	HostPawn->Destroy();
	Dummy->Destroy();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
