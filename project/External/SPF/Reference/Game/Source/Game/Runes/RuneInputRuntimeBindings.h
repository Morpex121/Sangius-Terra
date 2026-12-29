#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RuneInputRuntimeBindings.generated.h"

class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;

/**
 * P5a runtime input bindings (variant B, sanctioned by the parent's P5
 * directive: safe reversible C++ only, no asset edits).
 *
 * Problem being solved (pie_closeout/REMAINING.md, 2026-09-22 audit):
 * the disk IMC_Default.uasset maps ONLY IA_CastRune <- Q. The five slot
 * actions /Game/SangiusTerra/Input/IA_RuneSlot1..5 exist as assets and
 * BP_FirstPersonCharacter already binds their handlers (AddSlotToChain),
 * but no mapping rows exist anywhere, so pressing 1..5 does nothing in
 * production. Variant A (editing IMC_Default.uasset) is forbidden.
 *
 * P10 CORRECTION (2026-09-29): the 2026-09-22 audit read the DEPRECATED
 * legacy Mappings property. The LIVE storage (DefaultKeyMappings — what
 * GetMappings()/MapKey() use, serialized since UE 5.7) has carried
 * IA_RuneSlot1..5 <- One..Five (plus the full variant-A row set) since
 * 2026-09-23: see
 * Saved/RuneTests/evidence/p10_imc_groundtruth_20260929_1339/imc_dump_v3.json.
 * The runtime bind below therefore COEXISTS with equivalent disk rows —
 * P10's reconcile (ReconcileBoundPlayers) de-duplicates them at runtime.
 *
 * This subsystem closes that gap at runtime: on world begin play it builds
 * a TRANSIENT UInputMappingContext (NewObject, never saved to disk) with
 * five MapKey rows (IA_RuneSlot1..5 <- One..Five) and adds it to every
 * player controller's EnhancedInputLocalPlayerSubsystem.
 *
 * Reversibility: deleting these two files removes the feature entirely;
 * nothing on disk is ever written. Idempotency: controllers added while
 * the world runs are picked up by the late-join sweep (once per second);
 * a controller already holding our context is never double-added.
 * Duplicate-input risk (REMAINING.md risks 1/2): the duplicate guard
 * inspects the APPLIED player mappings (all active contexts flattened),
 * so our own rows, a future variant-A disk fix, or any other context
 * mapping the same (action, key) pair suppresses our bind — no double
 * AddSlotToChain per keypress is possible through this path. Note the
 * engine itself already guarantees the flattened view holds at most one
 * row per key (RebuildControlMappings key consumption,
 * UInputAction::bConsumeInput), so no mapping path can ever fire the
 * same action twice off one keypress; the residual coexistence cost is
 * a silently dropped row and order-dependent routing. P10 (2026-09-29)
 * closes the one hole the bind-time guard cannot see: the disk contexts
 * (IMC_Default/IMC_MouseLook) are applied by the BP player controller
 * in its own BeginPlay — AFTER our world-begin-play bind. The reconcile
 * (ReconcileBoundPlayers) scans the applied CONTEXT STACK
 * (GetAppliedInputContextData, synchronous) for any foreign context
 * mapping one of our pairs and yields our whole context there; the
 * controller is forgotten, so a later sweep re-binds us once the
 * foreign rows disappear.
 *
 * Scope decision: mouse look (IA_MouseLook <- Mouse2D) is deliberately NOT
 * bound here — camera look is outside the rune-slot mandate and stays with
 * the existing IMC_MouseLook asset flow.
 */
UCLASS()
class GAME_API URuneInputRuntimeBindingsSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// ~UTickableWorldSubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** --- Read-only diagnostics for tests --- */

	/** The transient context this subsystem created (null before bind). */
	UFUNCTION(BlueprintPure, Category = "Runes|Input|Diagnostics")
	UInputMappingContext* GetRuntimeContext() const { return RuntimeContext; }

	/** Number of controllers currently holding the runtime context. */
	UFUNCTION(BlueprintPure, Category = "Runes|Input|Diagnostics")
	int32 GetBoundControllerCount() const { return BoundControllerCount; }

	/** True when the given subsystem's APPLIED player mappings already
	 * contain ANY of our five (IA_RuneSlot1..5, One..Five) pairs (flattened
	 * across ALL active contexts). Used for duplicate prevention. */
	static bool AlreadyHasSlotBindings(const UEnhancedInputLocalPlayerSubsystem* Eim);

private:
	/** Builds the transient context and binds every existing PC. */
	void BindAllPlayers();

	/** Binds one controller; returns true when the context was added. */
	bool BindPlayer(APlayerController* PC);

	/** P10 reconcile (every frame): on any bound controller where a
	 * FOREIGN context on the applied context stack — e.g. the disk
	 * variant-A rows the BP player controller adds in its own BeginPlay
	 * — maps one of our five (action, key) pairs, our whole context
	 * yields (RemoveMappingContext) and the controller is forgotten, so
	 * a later sweep re-binds it if the foreign context goes away. Stack
	 * scan (synchronous, no rebuild staleness), not flattened-view pair
	 * counting: the engine's key consumption already keeps the applied
	 * view at one row per key, so view-level duplicates cannot occur. */
	void ReconcileBoundPlayers();

	/** Transient mapping context: outer = engine transient package (never
	 * saved); kept alive by this UPROPERTY (GC reference from the subsystem). */
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> RuntimeContext = nullptr;

	/** Controllers we already bound (weak; respawned PCs re-bind on tick). */
	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<APlayerController>> BoundControllers;

	/** Diagnostics: controllers holding the context right now. */
	int32 BoundControllerCount = 0;

	/** Seconds since the last late-join sweep. */
	float SweepAgeSeconds = 0.0f;
};
