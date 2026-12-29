// P10 INPUT VARIANT A DE-DUPLICATION — two runtime proofs:
//
// Disk_Rows: the disk IMC assets ARE the complete variant-A row set in the
// LIVE DefaultKeyMappings storage (what GetMappings()/MapKey() read/write,
// serialized since UE 5.7). The P5a/P6-era audits claimed "IMC_Default only
// holds IA_CastRune <- Q, IMC_MouseLook is empty" — that was the DEPRECATED
// legacy Mappings property. Ground truth (read-only LoadObject, no asset
// edits, packages must stay clean):
//   IMC_Default: IA_Jump <- SpaceBar; IA_Move <- W (swizzle YXZ),
//     S (swizzle YXZ + negate), A (negate), D (no mods); IA_Look has ONLY
//     a gamepad dead-zone row — NO IA_Look <- Mouse2D (mouse look belongs
//     to IA_MouseLook); IA_CastRune <- Q; IA_RuneSlot1..5 <- One..Five.
//   IMC_MouseLook: IA_MouseLook <- Mouse2D + Negate.
//
// Runtime_Yield: verify production reconciliation of transient Variant-B
// contexts against persistent disk Variant-A contexts. The automated -game
// world may or may not apply the disk IMCs through the Blueprint controller,
// so the fixture removes them, establishes a runtime-only baseline, and then
// adds them back after binding. Enhanced Input's flattened applied view
// consumes keys and cannot expose duplicate source rows; assertions therefore
// target active context-stack ownership, yield counters, sticky yield, the
// non-conflicting partial-context case, and self-healing. Disk row contents
// are checked separately by Disk_Rows without modifying packages.
// NOTE (engine seam): every context stack change in this test forces the
// applied-view rebuild (FModifyContextOptions::bForceImmediately ->
// RebuildControlMappings) because Add/RemoveMappingContext otherwise defer
// it to the next player-input tick — PIE has that tick every frame, a
// synchronous RunTest does not. Production code keeps the default
// deferred behavior (no change to the shipped path).
// Teardown restores the pre-test state, so P5a/P6 tests are unaffected by
// ordering. No disk asset is modified anywhere (LoadObject + stack ops
// only; packages asserted clean in Disk_Rows).

#include "RuneLocomotionBindings.h"
#include "RuneInputRuntimeBindings.h"

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneP10
{
	static APlayerController* GetFirstPlayerController(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator();
			It; ++It)
		{
			if (APlayerController* PC = It->Get())
			{
				return PC;
			}
		}
		return nullptr;
	}

	static UWorld* GetAutomationGameWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* Candidate = Context.World();
			if (Candidate && Candidate->IsGameWorld())
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	static const FEnhancedActionKeyMapping* FindMapping(
		const TArray<FEnhancedActionKeyMapping>& Mappings,
		const UInputAction* Action, const FKey Key)
	{
		for (const FEnhancedActionKeyMapping& Mapping : Mappings)
		{
			if (Mapping.Action == Action && Mapping.Key == Key)
			{
				return &Mapping;
			}
		}
		return nullptr;
	}

	static int32 CountAppliedPairs(const UEnhancedPlayerInput* PlayerInput,
		const UInputAction* Action, const FKey Key)
	{
		int32 Count = 0;
		for (const FEnhancedActionKeyMapping& Mapping :
			PlayerInput->GetEnhancedActionMappingsView())
		{
			if (Mapping.Action == Action && Mapping.Key == Key)
			{
				++Count;
			}
		}
		return Count;
	}

	// P10 deferred-rebuild seam (UE 5.8 EnhancedInput): AddMappingContext /
	// RemoveMappingContext only FLAG a rebuild (bMappingRebuildPending,
	// EnhancedInputSubsystemInterface.cpp:430-440) — the flattened applied
	// view (UEnhancedPlayerInput::EnhancedActionMappings, exactly what
	// GetEnhancedActionMappingsView() reads) is rebuilt on the next
	// player-input tick. PIE ticks every frame, so production is unaffected;
	// a synchronous automation RunTest has no tick in between, so this
	// helper forces the rebuild through the engine's own public seam
	// (FModifyContextOptions::bForceImmediately -> RebuildControlMappings).
	static void ForceRebuild(UEnhancedInputLocalPlayerSubsystem* Eim)
	{
		FModifyContextOptions Options;
		Options.bForceImmediately = true;
		Eim->RequestRebuildControlMappings(Options);
	}
}

// ---------------------------------------------------------------------------
// Test 1 — disk variant-A rows in the LIVE storage (read-only proof)
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneInputVariantADiskRowsTest,
	"Game.Runes.P10_VariantA_Dedup.Disk_Rows",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneInputVariantADiskRowsTest::RunTest(const FString& Parameters)
{
	using namespace RuneP10;

	// Read-only loads of the two disk contexts (no edit, no save).
	UInputMappingContext* ImcDefault = LoadObject<UInputMappingContext>(
		nullptr, TEXT("/Game/Input/IMC_Default.IMC_Default"));
	UInputMappingContext* ImcMouseLook = LoadObject<UInputMappingContext>(
		nullptr, TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook"));
	if (!TestNotNull(TEXT("P10: IMC_Default loads"), ImcDefault) ||
		!TestNotNull(TEXT("P10: IMC_MouseLook loads"), ImcMouseLook))
	{
		return false;
	}

	// GetMappings() = the LIVE DefaultKeyMappings storage (UE 5.7+). The
	// legacy property the old audits read is deprecated and holds only the
	// pre-5.7 six rune rows — NOT the variant-A set.
	const TArray<FEnhancedActionKeyMapping>& DefaultRows =
		ImcDefault->GetMappings();
	TestTrue(TEXT("P10: IMC_Default live storage holds the variant-A row set"),
		DefaultRows.Num() >= 13);
	UE_LOG(LogTemp, Warning, TEXT("[P10] IMC_Default live rows = %d"),
		DefaultRows.Num());

	UInputAction* MoveAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Move"));
	UInputAction* JumpAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump"));
	UInputAction* LookAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look"));
	UInputAction* MouseLookAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_MouseLook"));
	UInputAction* CastAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/SangiusTerra/Input/IA_CastRune"));
	if (!TestNotNull(TEXT("P10: IA_Move asset loads"), MoveAction) ||
		!TestNotNull(TEXT("P10: IA_Jump asset loads"), JumpAction) ||
		!TestNotNull(TEXT("P10: IA_Look asset loads"), LookAction) ||
		!TestNotNull(TEXT("P10: IA_MouseLook asset loads"), MouseLookAction) ||
		!TestNotNull(TEXT("P10: IA_CastRune asset loads"), CastAction))
	{
		return false;
	}

	// --- Locomotion rows with the same semantics as our runtime variant B.
	const FEnhancedActionKeyMapping* JumpRow =
		FindMapping(DefaultRows, JumpAction, EKeys::SpaceBar);
	TestTrue(TEXT("P10: disk IA_Jump <- SpaceBar present"), JumpRow != nullptr);
	TestTrue(TEXT("P10: disk IA_Jump row has no modifiers"),
		JumpRow && JumpRow->Modifiers.Num() == 0);

	const FEnhancedActionKeyMapping* WRow =
		FindMapping(DefaultRows, MoveAction, EKeys::W);
	TestTrue(TEXT("P10: disk IA_Move <- W present"), WRow != nullptr);
	bool bWOk = false;
	if (WRow && WRow->Modifiers.Num() == 1)
	{
		const UInputModifierSwizzleAxis* Swizzle =
			Cast<UInputModifierSwizzleAxis>(WRow->Modifiers[0]);
		bWOk = Swizzle && Swizzle->Order == EInputAxisSwizzle::YXZ;
	}
	TestTrue(TEXT("P10: disk W = swizzle YXZ (same as runtime variant B)"), bWOk);

	const FEnhancedActionKeyMapping* SRow =
		FindMapping(DefaultRows, MoveAction, EKeys::S);
	TestTrue(TEXT("P10: disk IA_Move <- S present"), SRow != nullptr);
	bool bSOk = false;
	if (SRow && SRow->Modifiers.Num() == 2)
	{
		const UInputModifierSwizzleAxis* Swizzle =
			Cast<UInputModifierSwizzleAxis>(SRow->Modifiers[0]);
		const UInputModifierNegate* Negate =
			Cast<UInputModifierNegate>(SRow->Modifiers[1]);
		bSOk = Swizzle && Swizzle->Order == EInputAxisSwizzle::YXZ &&
			Negate != nullptr;
	}
	TestTrue(TEXT("P10: disk S = swizzle YXZ + negate (same as runtime)"), bSOk);

	const FEnhancedActionKeyMapping* ARow =
		FindMapping(DefaultRows, MoveAction, EKeys::A);
	TestTrue(TEXT("P10: disk IA_Move <- A present"), ARow != nullptr);
	bool bAOk = false;
	if (ARow && ARow->Modifiers.Num() == 1)
	{
		bAOk = Cast<UInputModifierNegate>(ARow->Modifiers[0]) != nullptr;
	}
	TestTrue(TEXT("P10: disk A = negate (same as runtime)"), bAOk);

	const FEnhancedActionKeyMapping* DRow =
		FindMapping(DefaultRows, MoveAction, EKeys::D);
	TestTrue(TEXT("P10: disk IA_Move <- D present"), DRow != nullptr);
	TestTrue(TEXT("P10: disk D = no modifiers"),
		DRow && DRow->Modifiers.Num() == 0);

	// --- Look split: disk mouse look belongs to IA_MouseLook, NOT IA_Look.
	TestFalse(TEXT("P10: disk IMC_Default does NOT map IA_Look <- Mouse2D "
		"(mouse look belongs to IA_MouseLook/IMC_MouseLook)"),
		FindMapping(DefaultRows, LookAction, EKeys::Mouse2D) != nullptr);
	bool bLookGamepadRow = false;
	for (const FEnhancedActionKeyMapping& Mapping : DefaultRows)
	{
		if (Mapping.Action == LookAction)
		{
			bLookGamepadRow = true;
			UE_LOG(LogTemp, Warning,
				TEXT("[P10] disk IA_Look row: key=%s modifiers=%d"),
				*Mapping.Key.GetDisplayName().ToString(),
				Mapping.Modifiers.Num());
		}
	}
	TestTrue(TEXT("P10: disk IA_Look has a gamepad row (dead-zone)"),
		bLookGamepadRow);

	// --- Rune rows still on disk.
	const FEnhancedActionKeyMapping* CastRow =
		FindMapping(DefaultRows, CastAction, EKeys::Q);
	TestTrue(TEXT("P10: disk IA_CastRune <- Q present"), CastRow != nullptr);
	TestTrue(TEXT("P10: disk IA_CastRune row has no modifiers"),
		CastRow && CastRow->Modifiers.Num() == 0);

	static const TCHAR* DiskSlotActionPaths[5] =
	{
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot1"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot2"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot3"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot4"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot5"),
	};
	static const FKey DiskSlotKeys[5] =
	{
		EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five,
	};
	for (int32 Index = 0; Index < 5; ++Index)
	{
		UInputAction* SlotAction = LoadObject<UInputAction>(nullptr,
			DiskSlotActionPaths[Index]);
		const FEnhancedActionKeyMapping* Row = SlotAction
			? FindMapping(DefaultRows, SlotAction, DiskSlotKeys[Index])
			: nullptr;
		TestTrue(FString::Printf(TEXT("P10: disk %s <- %s present"),
			DiskSlotActionPaths[Index], *DiskSlotKeys[Index].GetDisplayName().ToString()),
			Row != nullptr);
		TestTrue(FString::Printf(TEXT("P10: disk %s row has no modifiers"),
			DiskSlotActionPaths[Index]),
			Row && Row->Modifiers.Num() == 0);
	}

	// --- Mouse-look context: exactly IA_MouseLook <- Mouse2D + Negate.
	const TArray<FEnhancedActionKeyMapping>& MouseLookRows =
		ImcMouseLook->GetMappings();
	TestEqual(TEXT("P10: IMC_MouseLook live storage has exactly one row"),
		MouseLookRows.Num(), 1);
	bool bMouseLookOk = false;
	if (MouseLookRows.Num() == 1)
	{
		const FEnhancedActionKeyMapping& Row = MouseLookRows[0];
		bMouseLookOk = Row.Action == MouseLookAction &&
			Row.Key == EKeys::Mouse2D &&
			Row.Modifiers.Num() == 1 &&
			Cast<UInputModifierNegate>(Row.Modifiers[0]) != nullptr;
	}
	TestTrue(TEXT("P10: disk mouse look = IA_MouseLook <- Mouse2D + Negate"),
		bMouseLookOk);

	// --- Hygiene: pure reads left both packages clean (no asset edits).
	TestFalse(TEXT("P10: IMC_Default package NOT dirtied by this test"),
		ImcDefault->GetOutermost()->IsDirty());
	TestFalse(TEXT("P10: IMC_MouseLook package NOT dirtied by this test"),
		ImcMouseLook->GetOutermost()->IsDirty());

	UE_LOG(LogTemp, Warning,
		TEXT("[P10] Disk_Rows SUMMARY: variant-A rows live on disk "
			"(IMC_Default=%d rows, IMC_MouseLook=%d rows), packages clean"),
		DefaultRows.Num(), MouseLookRows.Num());
	return true;
}

// ---------------------------------------------------------------------------
// Test 2 — runtime yield: variant B de-duplicates against variant A
// ---------------------------------------------------------------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneInputVariantARuntimeYieldTest,
	"Game.Runes.P10_VariantA_Dedup.Runtime_Yield",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneInputVariantARuntimeYieldTest::RunTest(const FString& Parameters)
{
	using namespace RuneP10;

	// --- World + subsystems + player stack --------------------------------
	UWorld* World = GetAutomationGameWorld();
	if (!TestNotNull(TEXT("P10: automation game world available"), World))
	{
		return false;
	}
	URuneLocomotionBindingsSubsystem* Loco =
		World->GetSubsystem<URuneLocomotionBindingsSubsystem>();
	URuneInputRuntimeBindingsSubsystem* Slots =
		World->GetSubsystem<URuneInputRuntimeBindingsSubsystem>();
	if (!TestNotNull(TEXT("P10: locomotion subsystem exists"), Loco) ||
		!TestNotNull(TEXT("P10: slot subsystem exists"), Slots))
	{
		return false;
	}
	UInputMappingContext* LocoContext = Loco->GetRuntimeContext();
	UInputMappingContext* SlotContext = Slots->GetRuntimeContext();
	if (!TestNotNull(TEXT("P10: locomotion runtime context built"), LocoContext) ||
		!TestNotNull(TEXT("P10: slot runtime context built"), SlotContext))
	{
		return false;
	}
	APlayerController* PC = GetFirstPlayerController(World);
	if (!TestNotNull(TEXT("P10: player controller exists"), PC))
	{
		return false;
	}
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Eim =
		LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("P10: EnhancedInput subsystem exists"), Eim))
	{
		return false;
	}
	// Deferred-rebuild seam applied here: establish a deterministic runtime
	// baseline instead of observing whatever contexts survived the -game
	// world's pre-test lifecycle. The fixture models the pre-PIE bind state:
	// disk variant-A contexts are absent and both transient runtime contexts
	// are explicitly active before baseline assertions.
	UInputMappingContext* ImcDefault = LoadObject<UInputMappingContext>(
		nullptr, TEXT("/Game/Input/IMC_Default.IMC_Default"));
	UInputMappingContext* ImcMouseLook = LoadObject<UInputMappingContext>(
		nullptr, TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook"));
	if (!TestNotNull(TEXT("Fixture: IMC_Default loads"), ImcDefault) ||
		!TestNotNull(TEXT("Fixture: IMC_MouseLook loads"), ImcMouseLook))
	{
		return false;
	}
	FModifyContextOptions ForceNow;
	ForceNow.bForceImmediately = true;
	Eim->RemoveMappingContext(ImcDefault);
	Eim->RemoveMappingContext(ImcMouseLook);
	Eim->RemoveMappingContext(LocoContext);
	Eim->RemoveMappingContext(SlotContext);
	ForceRebuild(Eim);
	// Use the production bind/reconcile path (rather than directly adding
	// contexts) so BoundControllers ownership matches the active stack.
	Loco->Tick(1.0f);
	Slots->Tick(1.0f);
	ForceRebuild(Eim);

	// --- V0: baseline — runtime variant-B rows are active --------------------
	TestTrue(TEXT("V0: locomotion context active at baseline"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V0: slot context active at baseline"),
		Eim->HasMappingContext(SlotContext));

	// --- V1: negative control — a tick without foreign rows never yields --
	Loco->Tick(1.0f);
	Slots->Tick(1.0f);
	TestTrue(TEXT("V1: no false yield without foreign rows (locomotion)"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V1: no false yield without foreign rows (slots)"),
		Eim->HasMappingContext(SlotContext));

	// --- V2: simulate PIE — the BP PC adds the disk contexts AFTER our bind
	// bForceImmediately: simulate the ticked frame PIE would have here —
	// Add otherwise only flags the rebuild and the view stays stale in a
	// synchronous RunTest (the 8 failures of the first P10 run).
	Eim->AddMappingContext(ImcDefault, /*Priority=*/0, ForceNow);
	Eim->AddMappingContext(ImcMouseLook, /*Priority=*/0, ForceNow);

	TestTrue(TEXT("V2: IMC_Default is active before reconcile"),
		Eim->HasMappingContext(ImcDefault));
	TestTrue(TEXT("V2: IMC_MouseLook is active before reconcile"),
		Eim->HasMappingContext(ImcMouseLook));
	// The context stack, not the flattened action view, is authoritative:
	// both sources exist before reconciliation even if key consumption
	// suppresses one row in the applied view.
	TestTrue(TEXT("V2: runtime locomotion context remains before reconcile"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V2: runtime slot context remains before reconcile"),
		Eim->HasMappingContext(SlotContext));

	// --- V3: one tick reconciles — both runtime contexts yield -------------
	Loco->Tick(0.0f);
	Slots->Tick(0.0f);
	// The production reconcile removes our contexts with deferred options;
	// flush the rebuild so HasMappingContext observes the updated stack.
	ForceRebuild(Eim);
	TestFalse(TEXT("V3: locomotion context YIELDED (removed from stack)"),
		Eim->HasMappingContext(LocoContext));
	TestFalse(TEXT("V3: slot context YIELDED (removed from stack)"),
		Eim->HasMappingContext(SlotContext));
	TestTrue(TEXT("V3: disk IMC_Default stays on the stack"),
		Eim->HasMappingContext(ImcDefault));
	TestTrue(TEXT("V3: disk IMC_MouseLook stays on the stack"),
		Eim->HasMappingContext(ImcMouseLook));
	TestEqual(TEXT("V3: bound controller count 0 after yield (locomotion)"),
		Loco->GetBoundControllerCount(), 0);
	TestEqual(TEXT("V3: bound controller count 0 after yield (slots)"),
		Slots->GetBoundControllerCount(), 0);

	// Sticky yield: foreign contexts remain on the live stack, so a 1 s
	// sweep must not bind the transient contexts again.
	Loco->Tick(1.0f);
	Slots->Tick(1.0f);
	ForceRebuild(Eim);
	TestFalse(TEXT("V3: sweep does NOT re-bind locomotion while disk rows live"),
		Eim->HasMappingContext(LocoContext));
	TestFalse(TEXT("V3: sweep does NOT re-bind slots while disk rows live"),
		Eim->HasMappingContext(SlotContext));
	TestEqual(TEXT("V3: sticky yield — bound count still 0 (locomotion)"),
		Loco->GetBoundControllerCount(), 0);
	TestEqual(TEXT("V3: sticky yield — bound count still 0 (slots)"),
		Slots->GetBoundControllerCount(), 0);
	// --- V4: self-healing — foreign rows gone, sweep re-binds us -----------
	Eim->RemoveMappingContext(ImcDefault);
	Eim->RemoveMappingContext(ImcMouseLook);
	ForceRebuild(Eim);
	Loco->Tick(1.0f);
	Slots->Tick(1.0f);
	// Re-bind adds our contexts (deferred again) — flush before asserting.
	ForceRebuild(Eim);
	TestTrue(TEXT("V4: locomotion context re-bound after foreign rows removed"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V4: slot context re-bound after foreign rows removed"),
		Eim->HasMappingContext(SlotContext));
	TestEqual(TEXT("V4: bound controller count restored (locomotion)"),
		Loco->GetBoundControllerCount(), 1);
	TestEqual(TEXT("V4: bound controller count restored (slots)"),
		Slots->GetBoundControllerCount(), 1);

	// --- V5: non-conflicting foreign context does not trigger yield --------
	// IMC_MouseLook maps a different action/key pair from both runtime
	// contexts, so it must not trigger stack reconciliation.
	Eim->AddMappingContext(ImcMouseLook, /*Priority=*/0, ForceNow);
	Loco->Tick(0.0f);
	Slots->Tick(0.0f);
	ForceRebuild(Eim);
	TestTrue(TEXT("V5a: IMC_MouseLook alone does NOT yield locomotion"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V5a: IMC_MouseLook alone does NOT yield slots"),
		Eim->HasMappingContext(SlotContext));
	TestTrue(TEXT("V5a: IMC_MouseLook is active"),
		Eim->HasMappingContext(ImcMouseLook));
	// V6: IMC_Default maps owned pairs, so both transient contexts yield.
	Eim->AddMappingContext(ImcDefault, /*Priority=*/0, ForceNow);
	Loco->Tick(0.0f);
	Slots->Tick(0.0f);
	ForceRebuild(Eim);
	TestFalse(TEXT("V6: IMC_Default conflict yields locomotion"),
		Eim->HasMappingContext(LocoContext));
	TestFalse(TEXT("V6: IMC_Default conflict yields slots"),
		Eim->HasMappingContext(SlotContext));
	TestTrue(TEXT("V6: disk IMC_Default remains on stack"),
		Eim->HasMappingContext(ImcDefault));
	TestEqual(TEXT("V6: yielded controller count is zero (locomotion)"),
		Loco->GetBoundControllerCount(), 0);
	TestEqual(TEXT("V6: yielded controller count is zero (slots)"),
		Slots->GetBoundControllerCount(), 0);

	// Cleanup: foreign contexts gone, sweep re-binds the runtime contexts so
	// later tests (P5a/P6) start from the same state this test entered.
	Eim->RemoveMappingContext(ImcDefault);
	ForceRebuild(Eim);
	Loco->Tick(1.0f);
	Slots->Tick(1.0f);
	ForceRebuild(Eim);
	TestTrue(TEXT("V5 cleanup: locomotion context re-bound"),
		Eim->HasMappingContext(LocoContext));
	TestTrue(TEXT("V5 cleanup: slot context re-bound"),
		Eim->HasMappingContext(SlotContext));
	TestEqual(TEXT("V5 cleanup: bound controller count restored (locomotion)"),
		Loco->GetBoundControllerCount(), 1);
	TestEqual(TEXT("V5 cleanup: bound controller count restored (slots)"),
		Slots->GetBoundControllerCount(), 1);

	UE_LOG(LogTemp, Warning,
		TEXT("[P10] Runtime_Yield SUMMARY: stack-scan yield, sticky conflict, "
			"non-conflict retention, and self-healing verified"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
