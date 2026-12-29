#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RuneLocomotionBindings.generated.h"

class UInputMappingContext;
class UEnhancedInputLocalPlayerSubsystem;

/**
 * P6 runtime locomotion bindings (parent-sanctioned 2026-09-25: WASD ->
 * IA_Move, Space -> IA_Jump, Mouse2D -> IA_Look; variant-B pattern proven
 * by P5a RuneInputRuntimeBindings).
 *
 * Problem being solved (pie_closeout/REMAINING.md audit + USER_TEST_GUIDE
 * limitation #1): BP_FirstPersonCharacter already references IA_Move /
 * IA_Jump / IA_Look (ASCII scan: 4 occurrences each — bindings + handlers),
 * and at P6 time (2026-09-25) no mapping rows were known to exist for
 * them — movement / jump / look were dead in PIE production, which made
 * user testing of everything else awkward.
 *
 * P10 CORRECTION (2026-09-29): the P6-era claim "IMC_Default holds only
 * IA_CastRune <- Q, IMC_MouseLook is EMPTY" was an artifact of reading
 * the DEPRECATED legacy Mappings property. The LIVE storage UE 5.7+
 * serializes — DefaultKeyMappings, the array GetMappings()/MapKey()
 * actually use — has carried the full variant-A row set since 2026-09-23:
 * IMC_Default maps IA_Move <- W/S/A/D/Up/Down/Left/Right (+ gamepad),
 * IA_Jump <- SpaceBar (+ gamepad), IA_Look <- gamepad stick,
 * IA_CastRune <- Q, IA_RuneSlot1..5 <- One..Five; IMC_MouseLook maps
 * IA_MouseLook <- Mouse2D + Negate. Ground truth:
 * Saved/RuneTests/evidence/p10_imc_groundtruth_20260929_1339/imc_dump_v3.json.
 * The runtime bind below therefore COEXISTS with equivalent disk rows
 * (see the P10 yield in ReconcileBoundPlayers).
 *
 * This subsystem closes that gap at runtime exactly the P5a way: on world
 * begin play it builds a TRANSIENT UInputMappingContext (NewObject in
 * /Engine/Transient, never serialized) and adds it to every player
 * controller's EnhancedInputLocalPlayerSubsystem. Mapping rows:
 *   IA_Move <- W  (swizzle YXZ: W is +X axis value, movement wants +Y)
 *   IA_Move <- S  (swizzle YXZ + negate: forward vector, backwards key)
 *   IA_Move <- A  (negate: strafe left on -X of a 2D vector)
 *   IA_Move <- D  (no modifiers)
 *   IA_Jump <- Space (no modifiers)
 *   IA_Look  <- Mouse2D (no modifiers)
 *
 * Scope guard: ONLY the three parent-approved actions are mapped. In
 * particular IA_MouseLook (also referenced by the character BP) is
 * deliberately NOT mapped — binding both look actions would rotate the
 * camera twice per mouse delta if the BP handles both events. If PIE shows
 * the BP listens on IA_MouseLook rather than IA_Look, the fix is a
 * one-line scope change sanctioned by the parent, not a code hack here.
 * A gamepad branch (IA_Look <- Gamepad_Right2D etc.) is out of mandate.
 *
 * Reversibility: deleting these two files removes the feature entirely;
 * nothing on disk is ever written. Idempotency: late-join sweep (once per
 * second) binds controllers that appear after begin play; a controller
 * already holding our context is never double-added. Duplicate-input risk
 * (REMAINING.md risks 1/2): the duplicate guard inspects the APPLIED
 * player mappings (all active contexts flattened), so our own rows, a
 * future variant-A disk fix, or any other context mapping the same
 * (action, key) pairs suppresses our bind — no double input per keypress
 * is possible through this path (and the engine's RebuildControlMappings
 * key consumption independently caps the flattened view at one row per
 * key, UInputAction::bConsumeInput). P10 (2026-09-29) closes the one
 * hole the bind-time guard cannot see: disk contexts applied AFTER our
 * world-begin-play bind (the BP player controller adds IMC_Default/
 * IMC_MouseLook in its own BeginPlay). The reconcile
 * (ReconcileBoundPlayers) scans the applied CONTEXT STACK
 * (GetAppliedInputContextData, synchronous) for any foreign context
 * mapping one of our pairs and yields our whole context there.
 * Self-healing: the controller is forgotten, so a later sweep re-binds
 * us once the foreign rows disappear.
 */
UCLASS()
class GAME_API URuneLocomotionBindingsSubsystem : public UTickableWorldSubsystem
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
	 * contain ANY of our (action, key) pairs (IA_Move <- W/S/A/D, IA_Jump
	 * <- Space, IA_Look <- Mouse2D; flattened across ALL active contexts).
	 * Used for duplicate prevention. */
	static bool AlreadyHasLocomotionBindings(
		const UEnhancedInputLocalPlayerSubsystem* Eim);

private:
	/** Builds the transient context and binds every existing PC. */
	void BindAllPlayers();

	/** Binds one controller; returns true when the context was added. */
	bool BindPlayer(APlayerController* PC);

	/** P10 reconcile (every frame): on any bound controller where a
	 * FOREIGN context on the applied context stack — e.g. the disk
	 * variant-A rows the BP player controller adds in its own BeginPlay
	 * — maps one of our (action, key) pairs, our whole context yields
	 * (RemoveMappingContext) and the controller is forgotten, so a later
	 * sweep re-binds it if the foreign context goes away. Stack scan
	 * (synchronous, no rebuild staleness), not flattened-view pair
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
