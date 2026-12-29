#include "RuneInputRuntimeBindings.h"

#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Stats/Stats.h"

namespace
{
	// The five slot actions, by disk path (they exist as assets; we only
	// LOAD them, never modify — REMAINING.md audit).
	const TCHAR* SlotActionPaths[] =
	{
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot1"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot2"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot3"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot4"),
		TEXT("/Game/SangiusTerra/Input/IA_RuneSlot5"),
	};

	// Top-row digit keys, same choice as the audited in-memory rows
	// (One..Five, no modifiers; NumPad digits do not collide; Q stays free).
	const FKey SlotKeys[] =
	{
		EKeys::One,
		EKeys::Two,
		EKeys::Three,
		EKeys::Four,
		EKeys::Five,
	};

	UEnhancedInputLocalPlayerSubsystem* GetEim(const APlayerController* PC)
	{
		if (!PC)
		{
			return nullptr;
		}
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		return LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	}

	// EnhancedPlayerInput keeps the source context stack protected. Keep this
	// read-only access shim local to reconciliation; stack mutation remains
	// exclusively through the subsystem's public API.
	struct FEnhancedPlayerInputStackAccess : UEnhancedPlayerInput
	{
		static const TMap<TObjectPtr<const UInputMappingContext>, FAppliedInputContextData>&
		GetAppliedContexts(const UEnhancedPlayerInput* Input)
		{
			return static_cast<const FEnhancedPlayerInputStackAccess*>(Input)->GetAppliedInputContextData();
		}
	};

	/** P10: does any FOREIGN context on the applied context stack map a
	 * (action, key) pair our own context also maps?
	 *
	 * Engine contract (UE 5.8 EnhancedInput, RebuildControlMappings): a
	 * mapping row is applied only when its key has not already been
	 * consumed by an earlier-processed context's consuming action
	 * (UInputAction::bConsumeInput, default true) — the flattened applied
	 * view can therefore NEVER contain two rows for the same key, and a
	 * double-fire bug is impossible at the view level. The coexistence
	 * problem is real but stack-level: two live contexts mapping the same
	 * pair means one row is silently dropped and input routing follows
	 * context processing order (priority, then stack order) instead of
	 * our intent.
	 *
	 * This predicate reads the CONTEXT STACK —
	 * UEnhancedPlayerInput::GetAppliedInputContextData(), updated
	 * SYNCHRONOUSLY by Add/RemoveMappingContext (no rebuild-pending
	 * staleness window) — and compares every foreign context's live rows
	 * (GetMappings()) against our own context's rows. Our own pairs come
	 * from our context itself, so no asset paths are loaded here.
	 *
	 * Simplification: player-key-profile remaps (GetMappingsForProfile)
	 * are not consulted; the conflict this exists to solve (disk
	 * variant-A rows vs our runtime rows) lives in the default rows. */
	bool HasForeignSlotConflict(
		const UEnhancedInputLocalPlayerSubsystem* Eim,
		const UInputMappingContext* OwnContext)
	{
		if (!Eim || !OwnContext)
		{
			return false;
		}
		const UEnhancedPlayerInput* PlayerInput = Eim->GetPlayerInput();
		if (!PlayerInput)
		{
			return false;
		}
		const TArray<FEnhancedActionKeyMapping>& OwnRows =
			OwnContext->GetMappings();
		if (OwnRows.Num() == 0)
		{
			return false;
		}
		for (auto It = FEnhancedPlayerInputStackAccess::GetAppliedContexts(PlayerInput)
			.CreateConstIterator(); It; ++It)
		{
			const UInputMappingContext* Foreign = It->Key;
			if (!Foreign || Foreign == OwnContext)
			{
				continue;
			}
			for (const FEnhancedActionKeyMapping& Row : Foreign->GetMappings())
			{
				if (!Row.Action)
				{
					continue;
				}
				for (const FEnhancedActionKeyMapping& Own : OwnRows)
				{
					if (Row.Action == Own.Action && Row.Key == Own.Key)
					{
						return true;
					}
				}
			}
		}
		return false;
	}
}

bool URuneInputRuntimeBindingsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Game worlds only (PIE game worlds and -game automation worlds
	// included; editor preview worlds excluded). Super checks the base
	// rules; we only add the game-world gate.
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || World->IsEditorWorld() || !World->IsGameWorld())
	{
		return false;
	}
	return Super::ShouldCreateSubsystem(Outer);
}

void URuneInputRuntimeBindingsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BindAllPlayers();
}

void URuneInputRuntimeBindingsSubsystem::Tick(float DeltaTime)
{
	// P10 reconcile runs EVERY frame (cheap: bounded scan of the applied
	// context stack — synchronous, never stale) so the PIE window in
	// which the BP player controller's disk contexts and our runtime
	// context both claim the same keys — one row silently dropped by the
	// engine's key consumption, routing order-dependent — lasts at most a
	// couple of frames, not up to a second. The bind sweep below keeps
	// its 1 s cadence.
	ReconcileBoundPlayers();

	// Late-join / respawn sweep: controllers that appear after begin play
	// (PIE splits, automation respawns) get bound within a second.
	SweepAgeSeconds += DeltaTime;
	if (SweepAgeSeconds >= 1.0f)
	{
		SweepAgeSeconds = 0.0f;
		BindAllPlayers();
	}
}

TStatId URuneInputRuntimeBindingsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URuneInputRuntimeBindingsSubsystem,
		STATGROUP_Tickables);
}

void URuneInputRuntimeBindingsSubsystem::ReconcileBoundPlayers()
{
	if (!RuntimeContext)
	{
		return;
	}
	bool bChanged = false;
	for (int32 Index = BoundControllers.Num() - 1; Index >= 0; --Index)
	{
		APlayerController* PC = BoundControllers[Index].Get();
		UEnhancedInputLocalPlayerSubsystem* Eim = GetEim(PC);
		if (!Eim || !Eim->HasMappingContext(RuntimeContext))
		{
			// Controller gone (or the context was already removed from its
			// stack by an earlier yield) — forget it so a later sweep may
			// re-bind once nothing foreign maps our pairs anymore.
			BoundControllers.RemoveAt(Index);
			bChanged = true;
			continue;
		}
		if (HasForeignSlotConflict(Eim, RuntimeContext))
		{
			// A foreign context — the disk variant-A rows the BP player
			// controller applies in its own BeginPlay, AFTER our world-
			// begin-play bind — maps a pair we also map. The engine's key
			// consumption keeps the flattened view duplicate-free (only
			// one row per key is ever applied), so no keypress can fire
			// twice through the applied view; the cost of coexistence is
			// a silently dropped row and order-dependent routing. Our
			// whole context yields. Forgetting the controller makes the
			// yield self-healing (re-bind when the foreign rows
			// disappear).
			Eim->RemoveMappingContext(RuntimeContext);
			BoundControllers.RemoveAt(Index);
			bChanged = true;
			UE_LOG(LogTemp, Warning,
				TEXT("RuneInputRuntimeBindings: yielded to a foreign context "
					"mapping our slot pairs on PC=%s (duplicate input "
					"prevented)"), PC ? *PC->GetName() : TEXT("null"));
		}
	}
	if (bChanged)
	{
		BoundControllerCount = 0;
		for (const TWeakObjectPtr<APlayerController>& Bound : BoundControllers)
		{
			if (Bound.IsValid())
			{
				++BoundControllerCount;
			}
		}
	}
}

bool URuneInputRuntimeBindingsSubsystem::AlreadyHasSlotBindings(
	const UEnhancedInputLocalPlayerSubsystem* Eim)
{
	if (!Eim)
	{
		return false;
	}
	// The APPLIED player mappings are the flattened rows of ALL active
	// contexts (UEnhancedPlayerInput::EnhancedActionMappings), so one scan
	// covers our own context, disk contexts and any third-party context.
	const UEnhancedPlayerInput* PlayerInput = Eim->GetPlayerInput();
	if (!PlayerInput)
	{
		return false;
	}
	for (int32 Index = 0; Index < 5; ++Index)
	{
		const UInputAction* Action = LoadObject<UInputAction>(
			nullptr, SlotActionPaths[Index]);
		if (!Action)
		{
			continue;
		}
		for (const FEnhancedActionKeyMapping& Mapping :
			PlayerInput->GetEnhancedActionMappingsView())
		{
			if (Mapping.Action == Action && Mapping.Key == SlotKeys[Index])
			{
				return true;
			}
		}
	}
	return false;
}

void URuneInputRuntimeBindingsSubsystem::BindAllPlayers()
{
	UWorld* World = GetWorld();
	if (!World || World->IsNetMode(NM_DedicatedServer))
	{
		return;
	}

	// Build the transient context once (owned by the subsystem, garbage-
	// collected with it; nothing is ever written to disk).
	if (!RuntimeContext)
	{
		// Duplicate guard BEFORE building: if any controller's applied
		// mappings already carry our pairs (e.g. a future variant-A disk
		// fix), do nothing at all.
		bool bDuplicate = false;
		for (FConstPlayerControllerIterator It =
			World->GetPlayerControllerIterator(); It; ++It)
		{
			if (AlreadyHasSlotBindings(GetEim(It->Get())))
			{
				bDuplicate = true;
				break;
			}
		}
		if (bDuplicate)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("RuneInputRuntimeBindings: slot pairs already mapped by "
					"another active context; skipping runtime bind"));
			return;
		}

		// Outer = engine transient package (/Engine/Transient): runtime-only,
		// never serialized to disk (the map package would be dirtyable);
		// GC keeps the context alive via the subsystem's UPROPERTY below.
		RuntimeContext = NewObject<UInputMappingContext>(GetTransientPackage());
		for (int32 Index = 0; Index < 5; ++Index)
		{
			UInputAction* Action = LoadObject<UInputAction>(nullptr,
				SlotActionPaths[Index]);
			if (Action)
			{
				RuntimeContext->MapKey(Action, SlotKeys[Index]);
			}
			else
			{
				UE_LOG(LogTemp, Warning,
					TEXT("RuneInputRuntimeBindings: missing action %s"),
					SlotActionPaths[Index]);
			}
		}
		UE_LOG(LogTemp, Warning,
			TEXT("RuneInputRuntimeBindings: runtime context built with %d "
				"mappings"), RuntimeContext->GetMappings().Num());
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator();
		It; ++It)
	{
		BindPlayer(It->Get());
	}
}

bool URuneInputRuntimeBindingsSubsystem::BindPlayer(APlayerController* PC)
{
	if (!PC || !RuntimeContext)
	{
		return false;
	}
	// Already bound (weak list pruned by IsValid checks below)?
	for (const TWeakObjectPtr<APlayerController>& Bound : BoundControllers)
	{
		if (Bound.IsValid() && Bound.Get() == PC)
		{
			return false;
		}
	}

	UEnhancedInputLocalPlayerSubsystem* Eim = GetEim(PC);
	if (!Eim)
	{
		return false;
	}
	// Per-controller duplicate guard (another context might have been added
	// after our world-level check, or this PC joined late with its own).
	if (AlreadyHasSlotBindings(Eim))
	{
		return false;
	}

	Eim->AddMappingContext(RuntimeContext, /*Priority=*/0);
	BoundControllers.Add(PC);
	BoundControllerCount = 0;
	for (const TWeakObjectPtr<APlayerController>& Bound : BoundControllers)
	{
		if (Bound.IsValid())
		{
			++BoundControllerCount;
		}
	}
	UE_LOG(LogTemp, Warning,
		TEXT("RuneInputRuntimeBindings: bound PC=%s (total %d)"),
		*PC->GetName(), BoundControllerCount);
	return true;
}
