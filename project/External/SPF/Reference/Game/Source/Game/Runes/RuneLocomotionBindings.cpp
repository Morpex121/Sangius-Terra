#include "RuneLocomotionBindings.h"

#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Stats/Stats.h"

namespace
{
// Unity builds merge every file's anonymous namespace into one translation unit,
// so helpers here are named to avoid colliding with RuneInputRuntimeBindings.cpp.
namespace LocomotionBindingsDetail
{
	// The three parent-approved locomotion actions, by disk path (they
	// exist as assets; we only LOAD them, never modify — REMAINING.md
	// audit). ValueType scan of the uassets: IA_Move = Axis2D,
	// IA_Look = Axis2D, IA_Jump = digital (no enum string = default bool).
	const TCHAR* MoveActionPath = TEXT("/Game/Input/Actions/IA_Move");
	const TCHAR* JumpActionPath = TEXT("/Game/Input/Actions/IA_Jump");
	const TCHAR* LookActionPath = TEXT("/Game/Input/Actions/IA_Look");

	// The six (action, key) pairs this subsystem owns. Exactly the
	// parent-approved set — nothing else (IA_MouseLook deliberately
	// excluded, see header "Scope guard").
	struct FLocomotionPair
	{
		const TCHAR* ActionPath;
		FKey Key;
	};
	const FLocomotionPair LocomotionPairs[] =
	{
		{ MoveActionPath, EKeys::W },
		{ MoveActionPath, EKeys::S },
		{ MoveActionPath, EKeys::A },
		{ MoveActionPath, EKeys::D },
		{ JumpActionPath, EKeys::SpaceBar },
		{ LookActionPath, EKeys::Mouse2D },
	};
	constexpr int32 NumLocomotionPairs =
		sizeof(LocomotionPairs) / sizeof(LocomotionPairs[0]);

	UEnhancedInputLocalPlayerSubsystem* LocomotionGetEim(const APlayerController* PC)
	{
		if (!PC)
		{
			return nullptr;
		}
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		return LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	}

	// EnhancedPlayerInput keeps the source context stack protected. This
	// access shim is deliberately read-only and used only for reconciliation;
	// the subsystem itself owns all stack mutation through its public API.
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
	bool HasForeignLocomotionConflict(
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
} // namespace LocomotionBindingsDetail
using namespace LocomotionBindingsDetail;
}

bool URuneLocomotionBindingsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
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

void URuneLocomotionBindingsSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	BindAllPlayers();
}

void URuneLocomotionBindingsSubsystem::Tick(float DeltaTime)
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

TStatId URuneLocomotionBindingsSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(URuneLocomotionBindingsSubsystem,
		STATGROUP_Tickables);
}

void URuneLocomotionBindingsSubsystem::ReconcileBoundPlayers()
{
	if (!RuntimeContext)
	{
		return;
	}
	bool bChanged = false;
	for (int32 Index = BoundControllers.Num() - 1; Index >= 0; --Index)
	{
		APlayerController* PC = BoundControllers[Index].Get();
		UEnhancedInputLocalPlayerSubsystem* Eim = LocomotionGetEim(PC);
		if (!Eim || !Eim->HasMappingContext(RuntimeContext))
		{
			// Controller gone (or the context was already removed from its
			// stack by an earlier yield) — forget it so a later sweep may
			// re-bind once nothing foreign maps our pairs anymore.
			BoundControllers.RemoveAt(Index);
			bChanged = true;
			continue;
		}
		if (HasForeignLocomotionConflict(Eim, RuntimeContext))
		{
			// A foreign context — the disk variant-A rows the BP player
			// controller applies in its own BeginPlay, AFTER our world-
			// begin-play bind — maps a pair we also map. The engine's key
			// consumption keeps the flattened view duplicate-free (only
			// one row per key is ever applied), so nothing fires twice;
			// the cost of coexistence is a silently dropped row and
			// order-dependent routing. Our whole context yields,
			// including our IA_Look row: mouse look reverts to the disk
			// IA_MouseLook flow the character BP also handles. Forgetting
			// the controller makes the yield self-healing (re-bind when
			// the foreign rows disappear).
			Eim->RemoveMappingContext(RuntimeContext);
			BoundControllers.RemoveAt(Index);
			bChanged = true;
			UE_LOG(LogTemp, Warning,
				TEXT("RuneLocomotionBindings: yielded to a foreign context "
					"mapping our locomotion pairs on PC=%s (duplicate input "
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

bool URuneLocomotionBindingsSubsystem::AlreadyHasLocomotionBindings(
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
	for (int32 Index = 0; Index < NumLocomotionPairs; ++Index)
	{
		const UInputAction* Action = LoadObject<UInputAction>(
			nullptr, LocomotionPairs[Index].ActionPath);
		if (!Action)
		{
			continue;
		}
		for (const FEnhancedActionKeyMapping& Mapping :
			PlayerInput->GetEnhancedActionMappingsView())
		{
			if (Mapping.Action == Action && Mapping.Key == LocomotionPairs[Index].Key)
			{
				return true;
			}
		}
	}
	return false;
}

void URuneLocomotionBindingsSubsystem::BindAllPlayers()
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
			if (AlreadyHasLocomotionBindings(LocomotionGetEim(It->Get())))
			{
				bDuplicate = true;
				break;
			}
		}
		if (bDuplicate)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("RuneLocomotionBindings: locomotion pairs already mapped "
					"by another active context; skipping runtime bind"));
			return;
		}

		// Outer = engine transient package (/Engine/Transient): runtime-only,
		// never serialized to disk (the map package would be dirtyable);
		// GC keeps the context alive via the subsystem's UPROPERTY below.
		RuntimeContext = NewObject<UInputMappingContext>(GetTransientPackage());

		UInputAction* MoveAction =
			LoadObject<UInputAction>(nullptr, MoveActionPath);
		UInputAction* JumpAction =
			LoadObject<UInputAction>(nullptr, JumpActionPath);
		UInputAction* LookAction =
			LoadObject<UInputAction>(nullptr, LookActionPath);
		if (!MoveAction || !JumpAction || !LookAction)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("RuneLocomotionBindings: missing action asset(s): "
					"Move=%d Jump=%d Look=%d"),
				MoveAction != nullptr, JumpAction != nullptr,
				LookAction != nullptr);
			return;
		}

		// --- IA_Move <- W/S/A/D (IA_Move is Axis2D; keyboard keys are
		// digital (1.0/0.0) on X by default). Standard UE5 first-person
		// template modifiers (see the template's IMC_Default):
		//   W: swizzle YXZ — the key feeds X; movement wants the value on Y.
		//   S: swizzle YXZ + negate — forward vector, backwards key.
		//   A: negate — strafe is -X of the 2D vector.
		//   D: no modifiers — strafe right is +X.
		{
			// Swizzle YXZ shared by W and S: a digital key feeds X=1.0; the
			// movement action wants that value on Y (forward/back axis).
			UInputModifierSwizzleAxis* WSwizzle =
				NewObject<UInputModifierSwizzleAxis>(RuntimeContext);
			WSwizzle->Order = EInputAxisSwizzle::YXZ;
			FEnhancedActionKeyMapping& WMapping =
				RuntimeContext->MapKey(MoveAction, EKeys::W);
			WMapping.Modifiers.Add(WSwizzle);

			UInputModifierSwizzleAxis* SSwizzle =
				NewObject<UInputModifierSwizzleAxis>(RuntimeContext);
			SSwizzle->Order = EInputAxisSwizzle::YXZ;
			FEnhancedActionKeyMapping& SMapping =
				RuntimeContext->MapKey(MoveAction, EKeys::S);
			SMapping.Modifiers.Add(SSwizzle);
			// Negate defaults negate every component; the swizzled value
			// lives on Y, so S ends up Y=-1.0 (backwards).
			SMapping.Modifiers.Add(NewObject<UInputModifierNegate>(
				RuntimeContext, TEXT("Negate")));

			// A: value on X; negate (defaults) gives X=-1.0 (strafe left).
			FEnhancedActionKeyMapping& AMapping =
				RuntimeContext->MapKey(MoveAction, EKeys::A);
			AMapping.Modifiers.Add(NewObject<UInputModifierNegate>(
				RuntimeContext, TEXT("Negate")));

			// D: value on X, no modifiers (strafe right).
			RuntimeContext->MapKey(MoveAction, EKeys::D);
		}

		// --- IA_Jump <- Space (digital action; no modifiers) --------------
		RuntimeContext->MapKey(JumpAction, EKeys::SpaceBar);

		// --- IA_Look <- Mouse2D (Axis2D action; mouse deltas are 2D;
		// no modifiers needed) ---------------------------------------------
		RuntimeContext->MapKey(LookAction, EKeys::Mouse2D);

		UE_LOG(LogTemp, Warning,
			TEXT("RuneLocomotionBindings: runtime context built with %d "
				"mappings (Move=%d Jump=%d Look=%d)"),
			RuntimeContext->GetMappings().Num(),
			MoveAction != nullptr, JumpAction != nullptr,
			LookAction != nullptr);
	}

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator();
		It; ++It)
	{
		BindPlayer(It->Get());
	}
}

bool URuneLocomotionBindingsSubsystem::BindPlayer(APlayerController* PC)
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

	UEnhancedInputLocalPlayerSubsystem* Eim = LocomotionGetEim(PC);
	if (!Eim)
	{
		return false;
	}
	// Per-controller duplicate guard (another context might have been added
	// after our world-level check, or this PC joined late with its own).
	if (AlreadyHasLocomotionBindings(Eim))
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
		TEXT("RuneLocomotionBindings: bound PC=%s (total %d)"),
		*PC->GetName(), BoundControllerCount);
	return true;
}
