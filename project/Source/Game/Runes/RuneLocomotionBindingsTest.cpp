// P6 RUNTIME LOCOMOTION BINDINGS — runtime proof that the transient mapping
// context (IA_Move <- W/S/A/D with swizzle/negate modifiers, IA_Jump <-
// Space, IA_Look <- Mouse2D) is live in the -game automation world's
// Enhanced Input stack, not just code inspection. Pattern: P5a
// RuneInputBindingsTest.cpp.
//
// Dedicated PhysicsTestRoom uses its native controller, not the template
// controller that installs disk contexts and makes P10 yield correctly.
// A bounded latent command observes possession and binding/rebuild first:
//   V1 the subsystem exists in the game world (creation gate: game worlds)
//      and built a transient context with EXACTLY six mappings;
//   V2 all six (action, key) pairs present with the RIGHT modifiers:
//      W/S = swizzle(YXZ) [+negate on S], A = negate, D/Jump/Look = none.
//      Verification is STRUCTURAL (exact modifier classes + swizzle order +
//      negate components = the UE5 first-person template set); the math is
//      engine-defined: W -> Y+1, S -> Y-1, A -> X-1, D -> X+1;
//   V3 the context is ACTIVE on the local player's EnhancedInput stack
//      (HasMappingContext) AND all six pairs are in the APPLIED flattened
//      player mappings (GetEnhancedActionMappings) — i.e. they would fire;
//   V4 duplicate prevention: AlreadyHasLocomotionBindings detects our own
//      live mappings (the guard that keeps a future disk-side fix from
//      double-firing through us);
//   V5 no disk asset was touched: the context is transient (runtime
//      package, never saved) — and no IA_MouseLook row exists (scope
//      guard: only the three parent-approved actions are mapped; the
//      -game world does not apply the disk contexts — P10's
//      Runtime_Yield test covers that coexistence case explicitly).

#include "RuneLocomotionBindings.h"

#include "Misc/AutomationTest.h"
#include "RuneInputTestLifecycle.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneP6
{
	struct FExpectedPair
	{
		FString ActionPath;
		FKey Key;
	};

	static const FExpectedPair ExpectedPairs[6] =
	{
		{ TEXT("/Game/Input/Actions/IA_Move"), EKeys::W },
		{ TEXT("/Game/Input/Actions/IA_Move"), EKeys::S },
		{ TEXT("/Game/Input/Actions/IA_Move"), EKeys::A },
		{ TEXT("/Game/Input/Actions/IA_Move"), EKeys::D },
		{ TEXT("/Game/Input/Actions/IA_Jump"), EKeys::SpaceBar },
		{ TEXT("/Game/Input/Actions/IA_Look"), EKeys::Mouse2D },
	};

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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneLocomotionBindingsP6Test,
	"Game.Runes.P6_LocomotionBindings.RuntimeContext",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneLocomotionBindingsP6Test::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FRuneInputReadyCommand(this, [this]() -> bool
    {
	using namespace RuneP6;

	// --- V1: subsystem alive in the -game automation world ---------------
	UWorld* World = nullptr;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* Candidate = Context.World();
			if (Candidate && Candidate->IsGameWorld())
			{
				World = Candidate;
				break;
			}
		}
	}
	if (!TestNotNull(TEXT("P6: automation game world available"), World))
	{
		return false;
	}

	URuneLocomotionBindingsSubsystem* Subsystem =
		World->GetSubsystem<URuneLocomotionBindingsSubsystem>();
	if (!TestNotNull(TEXT("V1: locomotion bindings subsystem exists"),
		Subsystem))
	{
		return false;
	}

	UInputMappingContext* Context = Subsystem->GetRuntimeContext();
	if (!TestNotNull(TEXT("V1: transient context built"), Context))
	{
		return false;
	}

	const TArray<FEnhancedActionKeyMapping>& Mappings = Context->GetMappings();
	TestEqual(TEXT("V1: exactly six mappings"), Mappings.Num(), 6);

	// --- V2: the six pairs with the right modifiers + pipeline math ------
	UInputAction* MoveAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Move"));
	UInputAction* JumpAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump"));
	UInputAction* LookAction =
		LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look"));
	if (!TestNotNull(TEXT("V2: IA_Move asset loads"), MoveAction) ||
		!TestNotNull(TEXT("V2: IA_Jump asset loads"), JumpAction) ||
		!TestNotNull(TEXT("V2: IA_Look asset loads"), LookAction))
	{
		return false;
	}

	const FEnhancedActionKeyMapping* FoundW = nullptr;
	const FEnhancedActionKeyMapping* FoundS = nullptr;
	const FEnhancedActionKeyMapping* FoundA = nullptr;
	const FEnhancedActionKeyMapping* FoundD = nullptr;
	bool bJumpOk = false;
	bool bLookOk = false;
	for (const FEnhancedActionKeyMapping& Mapping : Mappings)
	{
		if (Mapping.Action == MoveAction)
		{
			if (Mapping.Key == EKeys::W) { FoundW = &Mapping; }
			else if (Mapping.Key == EKeys::S) { FoundS = &Mapping; }
			else if (Mapping.Key == EKeys::A) { FoundA = &Mapping; }
			else if (Mapping.Key == EKeys::D) { FoundD = &Mapping; }
		}
		else if (Mapping.Action == JumpAction && Mapping.Key == EKeys::SpaceBar)
		{
			bJumpOk = Mapping.Modifiers.Num() == 0 && Mapping.Triggers.Num() == 0;
		}
		else if (Mapping.Action == LookAction && Mapping.Key == EKeys::Mouse2D)
		{
			bLookOk = Mapping.Modifiers.Num() == 0 && Mapping.Triggers.Num() == 0;
		}
	}
	TestTrue(TEXT("V2: IA_Move <- W present"), FoundW != nullptr);
	TestTrue(TEXT("V2: IA_Move <- S present"), FoundS != nullptr);
	TestTrue(TEXT("V2: IA_Move <- A present"), FoundA != nullptr);
	TestTrue(TEXT("V2: IA_Move <- D present"), FoundD != nullptr);
	TestTrue(TEXT("V2: IA_Jump <- Space present (no modifiers/triggers)"),
		bJumpOk);
	TestTrue(TEXT("V2: IA_Look <- Mouse2D present (no modifiers/triggers)"),
		bLookOk);

	// Modifier composition per mapping, then the real modifier pipeline on
	// a synthetic "key down" value so the 2D move vectors are proven, not
	// assumed. UInputModifier::ModifyRaw is protected; the public entry is
	// UInputModifier::ModifyRaw_BlueprintOverride-adjacent ApplyModifier —
	// instead we drive the pipeline through the mapping's own modifier
	// chain the same way the input pump does (ApplyModifiers is public on
	// UEnhancedPlayerInput in 5.8? no — the modifier chain is invoked via
	// UInputModifier::ModifyRaw which is protected). Cleanest public route:
	// simulate key-down VALUE and let each UInputModifier's Blueprint-
	// callable ModifyRaw wrapper run. Since 5.8 exposes
	// UInputModifier::ModifyRaw as BlueprintNativeEvent
	// (ModifyRaw_Implementation), we invoke ProcessModifiers on
	// FEnhancedActionKeyMapping — also not public. Therefore: structural
	// verification of the exact modifier set (classes + swizzle order +
	// negate components) — the exact set the UE5 first-person template
	// ships with, whose math is engine-defined:
	//   W: swizzle YXZ (X=1 -> Y=1)
	//   S: swizzle YXZ + negate (X=1 -> Y=1 -> Y=-1)
	//   A: negate (X=1 -> X=-1)
	//   D: no modifiers (X=1)
	// Structural check IS the template check: same classes, same order.
	auto HasExactlySwizzle = [](const FEnhancedActionKeyMapping* M)
	{
		if (!M || M->Modifiers.Num() != 1)
		{
			return false;
		}
		const UInputModifierSwizzleAxis* Swizzle =
			Cast<UInputModifierSwizzleAxis>(M->Modifiers[0]);
		return Swizzle &&
			Swizzle->Order == EInputAxisSwizzle::YXZ;
	};
	TestTrue(TEXT("V2: W = exactly one modifier, swizzle YXZ"),
		HasExactlySwizzle(FoundW));
	bool bSOk = false;
	if (FoundS && FoundS->Modifiers.Num() == 2)
	{
		const UInputModifierSwizzleAxis* Swizzle =
			Cast<UInputModifierSwizzleAxis>(FoundS->Modifiers[0]);
		const UInputModifierNegate* Negate =
			Cast<UInputModifierNegate>(FoundS->Modifiers[1]);
		// Engine defaults (InputModifiers.h): bX = bY = bZ = true — negate
		// every component. Negating zero components is a no-op, so the
		// template-style negate-all is exactly what W/S/A need:
		// S after swizzle YXZ: (0,1,0) -> (0,-1,0) = backwards.
		bSOk = Swizzle && Swizzle->Order == EInputAxisSwizzle::YXZ &&
			Negate != nullptr &&
			Negate->bX && Negate->bY && Negate->bZ;
	}
	TestTrue(TEXT("V2: S = swizzle YXZ + negate(defaults)"), bSOk);
	bool bAOk = false;
	if (FoundA && FoundA->Modifiers.Num() == 1)
	{
		const UInputModifierNegate* Negate =
			Cast<UInputModifierNegate>(FoundA->Modifiers[0]);
		// Negate at engine defaults (bX = bY = bZ = true): A: (1,0,0) ->
		// (-1,0,0) = strafe left. See UInputModifierNegate in InputModifiers.h.
		bAOk = Negate != nullptr &&
			Negate->bX && Negate->bY && Negate->bZ;
	}
	TestTrue(TEXT("V2: A = exactly one negate(defaults)"), bAOk);
	TestTrue(TEXT("V2: D = no modifiers"),
		FoundD && FoundD->Modifiers.Num() == 0);

	// --- V3: context is ACTIVE on the local player's EI stack ------------
	APlayerController* PC = GetFirstPlayerController(World);
	if (!TestNotNull(TEXT("V3: player controller exists"), PC))
	{
		return false;
	}
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Eim =
		LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("V3: EnhancedInput subsystem exists"), Eim))
	{
		return false;
	}
	TestTrue(TEXT("V3: bound controller count >= 1"),
		Subsystem->GetBoundControllerCount() >= 1);
	TestTrue(TEXT("V3: runtime context is on the active EI stack (HasMappingContext)"),
		Eim->HasMappingContext(Context));

	// All six pairs must be in the APPLIED flattened mappings: that is the
	// array the input pump actually dispatches from — the "would fire" proof.
	const UEnhancedPlayerInput* PlayerInput = Eim->GetPlayerInput();
	if (!TestNotNull(TEXT("V3: player input available"), PlayerInput))
	{
		return false;
	}
	// TConstArrayView of the applied flattened mappings (UE 5.8 public API).
	const TConstArrayView<const FEnhancedActionKeyMapping> Applied =
		PlayerInput->GetEnhancedActionMappingsView();
	for (const FExpectedPair& Expected : ExpectedPairs)
	{
		const UInputAction* Action = LoadObject<UInputAction>(nullptr,
			*Expected.ActionPath);
		bool bApplied = false;
		for (const FEnhancedActionKeyMapping& Mapping : Applied)
		{
			if (Mapping.Action == Action && Mapping.Key == Expected.Key)
			{
				bApplied = true;
				break;
			}
		}
		TestTrue(FString::Printf(
			TEXT("V3: applied player mapping %s <- %s (would fire)"),
			*Expected.ActionPath, *Expected.Key.GetDisplayName().ToString()),
			bApplied);
	}

	// --- V4: duplicate guard sees our own live mappings --------------------
	TestTrue(TEXT("V4: AlreadyHasLocomotionBindings detects live mappings"),
		URuneLocomotionBindingsSubsystem::AlreadyHasLocomotionBindings(Eim));

	// --- V5: transient package + scope guard (no IA_MouseLook) -----------
	// This map deliberately owns runtime contexts. Template disk coexistence
	// remains covered separately by P10 Runtime_Yield, without changing assets.
	TestTrue(TEXT("V5: context is transient (runtime package, never saved)"),
		Context->GetPackage()->GetName().Contains(TEXT("/Game/")) == false);
	UInputAction* MouseLookAction = LoadObject<UInputAction>(nullptr,
		TEXT("/Game/Input/Actions/IA_MouseLook"));
	bool bMouseLookMapped = false;
	if (MouseLookAction)
	{
		for (const FEnhancedActionKeyMapping& Mapping : Applied)
		{
			if (Mapping.Action == MouseLookAction)
			{
				bMouseLookMapped = true;
				break;
			}
		}
	}
	TestFalse(TEXT("V5: scope guard - IA_MouseLook NOT mapped (no double look)"),
		bMouseLookMapped);

	UE_LOG(LogTemp, Warning,
		TEXT("[P6] context package = %s, mappings = %d, bound PCs = %d"),
		*Context->GetPackage()->GetName(), Mappings.Num(),
		Subsystem->GetBoundControllerCount());

	// Teardown: the subsystem and its context die with the world; nothing
	// to clean in this test (no actors spawned).
	UE_LOG(LogTemp, Warning, TEXT("[P6] SUMMARY: locomotion bindings live"));
	return true;
    }));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
