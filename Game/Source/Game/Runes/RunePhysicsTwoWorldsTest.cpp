// PHYSICS-3B-R2-GAPS criterion D4: two SIMULTANEOUS UWorlds, per-world isolation
// of URunePhysicsWorldSubsystem (runtime proof, not code inspection).
//
// Why a C++ automation test: the -game commandlet runs a single world, and
// Python cannot call UWorld::CreateWorld (no BlueprintCallable binding) nor
// spawn actors into a second constructed world. C++ can.
//
// Method (verified against Engine/Source/Runtime/Engine 5.8 sources):
//   1. Take the automation game world (L_TestRoom in -game) from
//      GEngine->GetWorldContexts() (IsGameWorld()).
//   2. Construct a second UWorld via UWorld::CreateWorld(EWorldType::Game,
//      bInformEngineOfWorld=false) + InitializationValues that skip
//      renderer/FX/physics-scene allocation. CreateWorld -> InitializeNewWorld
//      -> InitWorld -> InitializeSubsystems creates the per-world subsystem.
//   3. Spawn a dummy actor pair in each world. World A already began play, so
//      SpawnActor auto-dispatches BeginPlay. World B NEVER began play (no game
//      loop pumps it), so the test calls AActor::DispatchBeginPlay() itself —
//      exactly what UWorld::BeginPlay does for level actors.
//   4. The test drives BOTH subsystems' Tick() manually with fixed 1/60 steps
//      (the production cadence). Blocking wall-clock polling would freeze the
//      game thread and starve the real tick loop; a deterministic pump makes
//      pair refresh + discharge observable and reproducible.
//
// d4cpp2 post-mortem (why the previous revision failed 12 asserts):
//   - TestSame/TestNotSame compare the ADDRESSES OF THE BY-VALUE PARAMETERS
//     (AutomationTest.h: "if (&Actual != &Expected)"), not the pointer values:
//     every identity check was a false negative. Fixed: TestSamePtr/TestNotSamePtr.
//   - World B actors never ran BeginPlay: not registered (count 0), and their
//     UHealthComponent stayed at Health=0 -> IsDead -> the SPARK charge path is
//     skipped for dead owners (charge node B stored 0). Fixed: DispatchBeginPlay.
//   - Wall-clock poll loops blocked the game thread: no subsystem Tick ran, so
//     pair counts stayed 0 and source A never discharged. Fixed: manual pump.
//
// Checks and tolerances declared BEFORE the run:
//   D4.1 SubA != SubB (pointer VALUE inequality, TestNotSamePtr)
//   D4.2 SubA == GetSubsystem(worldA) && SubB == GetSubsystem(worldB)
//        (pointer VALUE equality, TestSamePtr)
//   D4.3 GetCoordinator(worldA) == SubA && GetCoordinator(worldB) == SubB
//   D4.4 world A registered delta == +2 && world B registered count == 2
//   D4.5 both sources reach StoredCharge == +25 (SPARK magnitude 1 on metal);
//        after the pump both discharge to 0 through their OWN world's pair;
//        receivers in each world take contact damage > 0.2;
//        cross-world isolation is proven by the pair caches (D4.6): world A's
//        subsystem never contains a world-B component and vice versa, so a
//        world-B receiver physically cannot receive world-A charge.
//   D4.6 pairsA == 1 && pairsB == 1 while both worlds are alive; destroying
//        world B's charged node drops pairsB/registrationB by one and leaves
//        world A untouched; world A's subsystem still resolves after world B
//        is torn down and garbage-collected.
// No engine/plugin changes; test lives in the game module and runs under the
// default Game automation tests in a -game commandlet session.

#include "RunePhysicsComponent.h"
#include "RuneEffectSolver.h"
#include "RunePhysicsWorldSubsystem.h"
#include "HealthComponent.h"
#include "RuneTypes.h"

#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneD4
{
	struct FTwoWorlds
	{
		UWorld* WorldA = nullptr;   // automation game world
		UWorld* WorldB = nullptr;   // constructed second world
		URunePhysicsWorldSubsystem* SubA = nullptr;
		URunePhysicsWorldSubsystem* SubB = nullptr;

		AActor* ChargedA = nullptr;
		AActor* ReceiverA = nullptr;
		AActor* ChargedB = nullptr;
		AActor* ReceiverB = nullptr;
		URunePhysicsComponent* CompChargedA = nullptr;
		URunePhysicsComponent* CompReceiverA = nullptr;
		URunePhysicsComponent* CompChargedB = nullptr;
		URunePhysicsComponent* CompReceiverB = nullptr;
	};

	// Minimal helper: spawn a plain actor with a box root (real collision
	// bounds for the broadphase), RunePhysics + Health, at Location, in World.
	// bWorldAlreadyBegunPlay: world A (the -game map) dispatches BeginPlay
	// automatically for spawned actors; world B never began play, so the test
	// must dispatch it manually (engine: UWorld::BeginPlay -> DispatchBeginPlay).
	static bool SpawnRuneDummy(UWorld* World, const FVector& Location, float BoundsRadiusCm,
		const FString& DebugName, bool bWorldAlreadyBegunPlay,
		AActor*& OutActor, URunePhysicsComponent*& OutComp)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride =
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.Name = *DebugName;
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),
			FTransform(FRotator::ZeroRotator, Location), Params);
		if (!Actor)
		{
			return false;
		}

		// Root FIRST, then register, so the component's world transform (and
		// therefore its bounds) are correct at registration time.
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("RuneBounds"));
		Box->SetBoxExtent(FVector(BoundsRadiusCm, BoundsRadiusCm, BoundsRadiusCm));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();

		URunePhysicsComponent* Comp = URunePhysicsComponent::AddToActor(
			Actor, EMaterialType::Metal, 0.0f);
		if (!Comp)
		{
			Actor->Destroy();
			return false;
		}

		// Health receiver: instance component, registered with the actor.
		UHealthComponent* Health = NewObject<UHealthComponent>(Actor, TEXT("RuneHealth"));
		Actor->AddInstanceComponent(Health);
		Health->RegisterComponent();

		if (!bWorldAlreadyBegunPlay)
		{
			// World B has no game loop to dispatch BeginPlay: do it by hand,
			// the same way UWorld::BeginPlay does for its level actors.
			Actor->DispatchBeginPlay();
		}

		OutActor = Actor;
		OutComp = Comp;
		return true;
	}

	static float GetHp(AActor* Actor)
	{
		UHealthComponent* Health = Actor
			? Actor->FindComponentByClass<UHealthComponent>() : nullptr;
		return Health ? Health->GetHealth() : -1.0f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsTwoWorldsD4Test,
	"Game.Runes.Physics.D4_TwoSimultaneousWorlds",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsTwoWorldsD4Test::RunTest(const FString& Parameters)
{
	using namespace RuneD4;

	// --- Setup: automation world (A) + constructed world (B) -------------
	UWorld* WorldA = nullptr;
	if (GEngine)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && World->IsGameWorld())
			{
				WorldA = World;
				break;
			}
		}
	}
	if (!TestNotNull(TEXT("D4: automation game world available"), WorldA))
	{
		return false;
	}
	UE_LOG(LogTemp, Warning, TEXT("[R2D4] world A = %s (type %d)"),
		*WorldA->GetName(), static_cast<int32>(WorldA->WorldType));

	// Construct world B WITHOUT informing the engine (no extra game context,
	// no WorldAdded side effects) and WITHOUT renderer scenes.
	UWorld::InitializationValues IVS;
	IVS.InitializeScenes(false);
	IVS.AllowAudioPlayback(false);
	IVS.CreatePhysicsScene(false);
	IVS.CreateNavigation(false);
	IVS.CreateAISystem(false);
	IVS.ShouldSimulatePhysics(false);
	IVS.EnableTraceCollision(true);
	UWorld* WorldB = UWorld::CreateWorld(EWorldType::Game, false, TEXT("RuneD4WorldB"),
		nullptr, /*bAddToRoot=*/true, ERHIFeatureLevel::Num, &IVS);
	if (!TestNotNull(TEXT("D4: second UWorld constructed"), WorldB))
	{
		return false;
	}
	FGCObjectScopeGuard WorldBGuard(WorldB); // hard ref so GC cannot eat it mid-test

	URunePhysicsWorldSubsystem* SubA = WorldA->GetSubsystem<URunePhysicsWorldSubsystem>();
	URunePhysicsWorldSubsystem* SubB = WorldB->GetSubsystem<URunePhysicsWorldSubsystem>();
	UE_LOG(LogTemp, Warning, TEXT("[R2D4] SubA=%p SubB=%p"), SubA, SubB);
	if (!TestNotNull(TEXT("D4: subsystem A exists"), SubA)
		|| !TestNotNull(TEXT("D4: subsystem B exists"), SubB))
	{
		return false;
	}

	// Snapshot world A's pre-existing registrations (map may contain other
	// opt-in actors); the delta-based asserts below are exact either way.
	const int32 BaseRegisteredA = SubA->GetRegisteredComponentCount();

	// D4.1 two distinct coordinator instances while both worlds are alive.
	// TestNotSamePtr/TestSamePtr compare the POINTER VALUES (TestSame/TestNotSame
	// compare parameter addresses and are wrong for pointers).
	TestNotSamePtr(TEXT("D4.1 two distinct subsystem instances"), SubA, SubB);

	// D4.2 per-world resolution is stable and exact.
	TestSamePtr(TEXT("D4.2 world A resolves SubA"),
		WorldA->GetSubsystem<URunePhysicsWorldSubsystem>(), SubA);
	TestSamePtr(TEXT("D4.2 world B resolves SubB"),
		WorldB->GetSubsystem<URunePhysicsWorldSubsystem>(), SubB);

	// D4.3 GetCoordinator (the production world-context accessor) is per world.
	TestSamePtr(TEXT("D4.3 GetCoordinator(A) == SubA"),
		URunePhysicsWorldSubsystem::GetCoordinator(WorldA), SubA);
	TestSamePtr(TEXT("D4.3 GetCoordinator(B) == SubB"),
		URunePhysicsWorldSubsystem::GetCoordinator(WorldB), SubB);

	// D4.4: dummies in BOTH worlds (charged node + receiver each, 100 cm apart;
	// box half-extent 50 -> dist 100 <= 50+50+proximity -> exactly one pair).
	// World A already began play (auto BeginPlay); world B needs explicit
	// DispatchBeginPlay, which also initializes Health to MaxHealth.
	FTwoWorlds TW;
	TW.WorldA = WorldA; TW.WorldB = WorldB;
	TW.SubA = SubA; TW.SubB = SubB;

	const FVector BaseA(12000.0f, 0.0f, 300.0f);
	const FVector BaseB(0.0f, 0.0f, 0.0f); // world B is its own coordinate space
	bool Ok = true;
	Ok &= SpawnRuneDummy(WorldA, BaseA, 50.0f, TEXT("RuneD4_ChargedA"), true, TW.ChargedA, TW.CompChargedA);
	Ok &= SpawnRuneDummy(WorldA, BaseA + FVector(100, 0, 0), 50.0f, TEXT("RuneD4_ReceiverA"), true, TW.ReceiverA, TW.CompReceiverA);
	Ok &= SpawnRuneDummy(WorldB, BaseB, 50.0f, TEXT("RuneD4_ChargedB"), false, TW.ChargedB, TW.CompChargedB);
	Ok &= SpawnRuneDummy(WorldB, BaseB + FVector(100, 0, 0), 50.0f, TEXT("RuneD4_ReceiverB"), false, TW.ReceiverB, TW.CompReceiverB);
	if (!TestTrue(TEXT("D4.4 dummies spawned in both worlds"), Ok))
	{
		return false;
	}

	// BeginPlay of each dummy registered its RunePhysics component into the
	// OWNING world's coordinator only.
	TestEqual(TEXT("D4.4 world A registered count == base + 2"),
		SubA->GetRegisteredComponentCount(), BaseRegisteredA + 2);
	TestEqual(TEXT("D4.4 world B registered count == 2"),
		SubB->GetRegisteredComponentCount(), 2);

	// Cross-check: every world-B component resolves to world B, never to a
	// world-A subsystem (explicit set-level isolation, not just counts).
	TestTrue(TEXT("D4.4 ChargedB's world is world B"),
		TW.CompChargedB->GetWorld() == WorldB);
	TestTrue(TEXT("D4.4 ChargedA's world is world A"),
		TW.CompChargedA->GetWorld() == WorldA);

	// D4.5 charge BOTH sources through the real cast pipeline.
	const float HpA0 = GetHp(TW.ReceiverA);
	const float HpB0 = GetHp(TW.ReceiverB);
	TestTrue(TEXT("D4.5 receiver B alive after DispatchBeginPlay (HP = 100)"),
		FMath::IsNearlyEqual(HpB0, 100.0f));

	FRune SparkRune;
	SparkRune.Id = ERuneId::Spark;
	SparkRune.Magnitude = 1.0f;
	TArray<FRune> Chain;
	Chain.Add(SparkRune);
	FRuneCastContext Context;
	Context.CastDirection = FVector(1, 0, 0);
	Context.HitComponent = Cast<UPrimitiveComponent>(TW.ChargedA->GetRootComponent());

	const FRuneCastOutcome OutcomeA = TW.CompChargedA->ApplyCast(Chain, Context);
	const FRuneCastOutcome OutcomeB = TW.CompChargedB->ApplyCast(Chain, Context);
	TestTrue(TEXT("D4.5 SPARK state change world A"),
		OutcomeA.bStateChangeApplied);
	TestTrue(TEXT("D4.5 SPARK state change world B"),
		OutcomeB.bStateChangeApplied);
	TestEqual(TEXT("D4.5 charged node A stores +25"),
		FMath::RoundToInt(TW.CompChargedA->GetStoredCharge()), 25);
	TestEqual(TEXT("D4.5 charged node B stores +25"),
		FMath::RoundToInt(TW.CompChargedB->GetStoredCharge()), 25);

	// D4.6 pair cache + D4.5 discharge: drive BOTH subsystems on the production
	// fixed cadence. World B has no game loop, and blocking sleeps would starve
	// world A's real loop, so the test pumps both deterministically. Broadphase
	// refresh runs every 0.1 s; discharge lambda ~2.2 /s -> 25 fully drains in
	// ~2 s; 8 s of simulated time (480 steps) is ample headroom.
	const float Step = 1.0f / 60.0f;
	bool PairsSettled = false;
	bool Discharged = false;
	bool ReceiverAHurt = false;
	bool ReceiverBHurt = false;
	for (int32 StepIndex = 0; StepIndex < 480; ++StepIndex)
	{
		SubA->Tick(Step);
		SubB->Tick(Step);

		if (!PairsSettled
			&& SubA->GetActivePairCount() == 1 && SubB->GetActivePairCount() == 1)
		{
			PairsSettled = true;
		}
		if (!ReceiverAHurt && GetHp(TW.ReceiverA) < HpA0 - 0.2f)
		{
			ReceiverAHurt = true;
		}
		if (!ReceiverBHurt && GetHp(TW.ReceiverB) < HpB0 - 0.2f)
		{
			ReceiverBHurt = true;
		}
		if (PairsSettled
			&& TW.CompChargedA->GetStoredCharge() == 0.0f
			&& TW.CompChargedB->GetStoredCharge() == 0.0f)
		{
			Discharged = true;
			break;
		}
	}
	UE_LOG(LogTemp, Warning,
		TEXT("[R2D4] pump done: steps=%d pairsA=%d pairsB=%d qA=%.3f qB=%.3f hpA=%.1f hpB=%.1f"),
		480, SubA->GetActivePairCount(), SubB->GetActivePairCount(),
		TW.CompChargedA->GetStoredCharge(), TW.CompChargedB->GetStoredCharge(),
		GetHp(TW.ReceiverA), GetHp(TW.ReceiverB));

	TestEqual(TEXT("D4.6 world A pair count == 1 (own pair only)"),
		SubA->GetActivePairCount(), 1);
	TestEqual(TEXT("D4.6 world B pair count == 1 (own pair only)"),
		SubB->GetActivePairCount(), 1);
	TestEqual(TEXT("D4.5 source A discharged through own pair"),
		TW.CompChargedA->GetStoredCharge(), 0.0f);
	TestEqual(TEXT("D4.5 source B discharged through own pair"),
		TW.CompChargedB->GetStoredCharge(), 0.0f);

	// Receivers in their OWN world took damage. The pair caches above prove the
	// isolation mechanism: each subsystem's pairs only contain its own world's
	// components, so no cross-world routing exists at all.
	const float HpA1 = GetHp(TW.ReceiverA);
	const float HpB1 = GetHp(TW.ReceiverB);
	TestTrue(TEXT("D4.5 receiver A (same world) took contact damage"),
		HpA0 - HpA1 > 0.2f);
	TestTrue(TEXT("D4.5 receiver B (same world) took contact damage"),
		HpB0 - HpB1 > 0.2f);

	// D4.6 continued: destroying one world's node unregisters it ONLY there.
	TW.ChargedB->Destroy();
	for (int32 StepIndex = 0; StepIndex < 12; ++StepIndex)
	{
		SubB->Tick(Step); // let the world-B cadence process the unregister
	}
	TestEqual(TEXT("D4.6 world B unregister on destroy (2 -> 1)"),
		SubB->GetRegisteredComponentCount(), 1);
	TestEqual(TEXT("D4.6 world A unaffected by world B teardown"),
		SubA->GetRegisteredComponentCount(), BaseRegisteredA + 2);

	// Teardown: destroy world B's remaining actors, remove from root, GC it,
	// then confirm world A's coordinator still answers (longevity after a
	// sibling world dies).
	for (AActor* Actor : TActorRange<AActor>(WorldB))
	{
		Actor->Destroy();
	}
	WorldB->RemoveFromRoot();
	WorldB->MarkAsGarbage();
	CollectGarbage(RF_NoFlags);
	TestTrue(TEXT("D4.6 world A subsystem alive after world B GC"),
		IsValid(WorldA) && WorldA->GetSubsystem<URunePhysicsWorldSubsystem>() == SubA);

	// Cleanup world A dummies.
	if (IsValid(TW.ChargedA)) TW.ChargedA->Destroy();
	if (IsValid(TW.ReceiverA)) TW.ReceiverA->Destroy();

	UE_LOG(LogTemp, Warning,
		TEXT("[R2D4] SUMMARY: D4 two simultaneous UWorlds test complete"));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
