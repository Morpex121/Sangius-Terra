// P5a RUNTIME INPUT BINDINGS (variant B) — runtime proof that the transient
// mapping context IA_RuneSlot1..5 <- One..Five is live in the -game
// automation world's Enhanced Input stack, not just code inspection.
//
// Dedicated PhysicsTestRoom uses its native controller (no template disk
// contexts). Observe local possession and normal runtime binding/rebuild
// through a bounded latent command before checking the live stack:
//   V1 the subsystem exists in the game world (creation gate: game worlds);
//   V2 it built a transient context with EXACTLY the five slot mappings
//      (action paths IA_RuneSlot1..5, keys One..Five, no modifiers);
//   V3 the context is ACTIVE on the local player's EnhancedInput stack
//      (HasMappingContext) AND the five pairs are in the APPLIED flattened
//      player mappings (GetEnhancedActionMappings) — i.e. they would fire;
//   V4 duplicate prevention: AlreadyHasSlotBindings detects our own live
//      mappings (the guard that keeps a future disk-side fix from
//      double-firing through us);
//   V5 no disk asset was touched: the context is transient (runtime
//      package, never saved).
// No engine/plugin changes; test lives in the game module and runs under the
// default Game automation tests in a -game commandlet session.

#include "RuneInputRuntimeBindings.h"

#include "Misc/AutomationTest.h"
#include "RuneInputTestLifecycle.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneP5a
{
	struct FSlotPair
	{
		FString ActionPath;
		FKey Key;
	};

	static const FSlotPair ExpectedPairs[5] =
	{
		{ TEXT("/Game/SangiusTerra/Input/IA_RuneSlot1"), EKeys::One },
		{ TEXT("/Game/SangiusTerra/Input/IA_RuneSlot2"), EKeys::Two },
		{ TEXT("/Game/SangiusTerra/Input/IA_RuneSlot3"), EKeys::Three },
		{ TEXT("/Game/SangiusTerra/Input/IA_RuneSlot4"), EKeys::Four },
		{ TEXT("/Game/SangiusTerra/Input/IA_RuneSlot5"), EKeys::Five },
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneInputRuntimeBindingsP5aTest,
	"Game.Runes.P5a_InputBindings.RuntimeContext",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRuneInputRuntimeBindingsP5aTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FRuneInputReadyCommand(this, [this]() -> bool
    {
	using namespace RuneP5a;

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
	if (!TestNotNull(TEXT("P5a: automation game world available"), World))
	{
		return false;
	}

	URuneInputRuntimeBindingsSubsystem* Subsystem =
		World->GetSubsystem<URuneInputRuntimeBindingsSubsystem>();
	if (!TestNotNull(TEXT("V1: runtime bindings subsystem exists"), Subsystem))
	{
		return false;
	}

	UInputMappingContext* Context = Subsystem->GetRuntimeContext();
	if (!TestNotNull(TEXT("V1: transient context built"), Context))
	{
		return false;
	}

	// --- V2: exactly the five expected (action, key) pairs ----------------
	const TArray<FEnhancedActionKeyMapping>& Mappings = Context->GetMappings();
	TestEqual(TEXT("V2: exactly five mappings"), Mappings.Num(), 5);
	for (const FSlotPair& Expected : ExpectedPairs)
	{
		const UInputAction* Action = LoadObject<UInputAction>(nullptr,
			*Expected.ActionPath);
		bool bFound = false;
		for (const FEnhancedActionKeyMapping& Mapping : Mappings)
		{
			if (Mapping.Action == Action && Mapping.Key == Expected.Key)
			{
				bFound = true;
				TestTrue(TEXT("V2: mapping has no modifiers"),
					Mapping.Modifiers.Num() == 0);
				TestTrue(TEXT("V2: mapping has no triggers"),
					Mapping.Triggers.Num() == 0);
			}
		}
		TestTrue(FString::Printf(
			TEXT("V2: mapping %s <- %s present"),
			*Expected.ActionPath, *Expected.Key.GetDisplayName().ToString()),
			bFound);
	}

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

	// The five pairs must be in the APPLIED flattened mappings: that is the
	// array the input pump actually dispatches from — the "would fire" proof.
	const UEnhancedPlayerInput* PlayerInput = Eim->GetPlayerInput();
	if (!TestNotNull(TEXT("V3: player input available"), PlayerInput))
	{
		return false;
	}
	// TConstArrayView of the applied flattened mappings (UE 5.8 public API).
	const TConstArrayView<const FEnhancedActionKeyMapping> Applied =
		PlayerInput->GetEnhancedActionMappingsView();
	for (const FSlotPair& Expected : ExpectedPairs)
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
	TestTrue(TEXT("V4: AlreadyHasSlotBindings detects live mappings"),
		URuneInputRuntimeBindingsSubsystem::AlreadyHasSlotBindings(Eim));

	// --- V5: nothing on disk — the context lives in a runtime package ------
	TestTrue(TEXT("V5: context is transient (runtime package, never saved)"),
		Context->GetPackage()->GetName().Contains(TEXT("/Game/")) == false);
	UE_LOG(LogTemp, Warning,
		TEXT("[P5a] context package = %s, mappings = %d, bound PCs = %d"),
		*Context->GetPackage()->GetName(), Mappings.Num(),
		Subsystem->GetBoundControllerCount());

	// Teardown: the subsystem and its context die with the world; nothing
	// to clean in this test (no actors spawned).
	UE_LOG(LogTemp, Warning, TEXT("[P5a] SUMMARY: runtime input bindings live"));
	return true;
    }));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
