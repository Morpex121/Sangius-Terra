// LAB-LIVE: lab bodies must be active from spawn (PIE == fixture). Without a
// prior fire cast, a claw cut on a GameMode-spawned tree must produce VISIBLE
// GC debris immediately. Live world only: ++GFrameCounter + World->Tick, no
// manual ProcessContacts; the Chaos frame pump is the proven RealFracture
// settle idiom (deferred crumble + cluster-union flush need solver frames).
#include "MaterialLabGameMode.h"

#include "Misc/AutomationTest.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/ResonanceComponent.h"
#include "TestRoomGameMode.h"

namespace LiveSpawnClaw
{
	constexpr float TickSeconds = 1.f / 30.f;
	// > SimLodImportanceWindowSeconds (10s): without the GameMode re-wake sweep
	// the spawn window decays to zero and the idle body drops out of FULL sim.
	constexpr int32 SpawnSettleTicks = 330;
	constexpr int32 CutSettleTicks = 60;
	constexpr float PawnHeightAboveCenterCm = 750.f;

	void LiveSpawnSettleWorld(UWorld* World, int32 Ticks)
	{
		FPhysScene_Chaos* Scene = World->GetPhysicsScene();
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 Tick = 0; Tick < Ticks; ++Tick)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, TickSeconds);
			if (Scene)
			{
				Scene->SetUpForFrame(&Gravity, TickSeconds, 0.f, 1.f, TickSeconds, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
			}
		}
		if (Scene)
		{
			Scene->WaitSolverTasks();
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabClawAtSpawnDebrisTest,
	"Game.Levels.MaterialLabClawAtSpawnDebris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabClawAtSpawnDebrisTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabLiveSpawn"));
	AMaterialLabGameMode* GameMode = World.Get()->SpawnActor<AMaterialLabGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();

	// Tree index 2 of the GameMode wood row: X = -3750 + 2*1500 = -750, Y = 0.
	const FVector TreeAnchor(-750.f, 0.f, MaterialLab::LiveBodyZcm);
	AActor* Body = nullptr;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		// XY anchor only: the transient world has no floor, the body falls in Z.
		if (Actor && Actor->Tags.Contains(FName(TEXT("MaterialLabFixture")))
			&& Actor->FindComponentByClass<UMaterialStateComponent>()
			&& FVector::Dist2D(Actor->GetActorLocation(), TreeAnchor) < 10.f)
		{
			Body = Actor;
			break;
		}
	}
	if (!Body)
	{
		AddError(TEXT("GameMode tree body not found at anchor"));
		return false;
	}
	UMaterialStateComponent* BodyState = Body->FindComponentByClass<UMaterialStateComponent>();
	const FName WoodId = BodyState->Profile.MaterialName;

	URunePhysicsComponent* BodyPhysics = Body->FindComponentByClass<URunePhysicsComponent>();
	if (!BodyPhysics)
	{
		AddError(TEXT("tree body missing RunePhysicsComponent"));
		return false;
	}
	// Spawn-time wake, before any world step or cast.
	TestTrue(TEXT("lab body awake at spawn, before any cast"), !BodyPhysics->IsAsleep());

	// LAB-FIX: every simulating lab body must keep QueryAndPhysics collision;
	// anything less makes Chaos reject the simulate options at spawn.
	int32 SimBodiesChecked = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || !Actor->Tags.Contains(FName(TEXT("MaterialLabFixture"))))
		{
			continue;
		}
		UStaticMeshComponent* SimRoot = Actor->FindComponentByClass<UStaticMeshComponent>();
		if (SimRoot && SimRoot->IsSimulatingPhysics())
		{
			++SimBodiesChecked;
			TestEqual(TEXT("lab body collision is QueryAndPhysics with SimulatePhysics"),
				static_cast<int32>(SimRoot->GetCollisionEnabled()),
				static_cast<int32>(ECollisionEnabled::QueryAndPhysics));
		}
	}
	TestTrue(TEXT("lab sim bodies found for collision check"), SimBodiesChecked > 0);

	// Idle ticks past the 10s importance window: the GameMode sweep must keep
	// the body in the active window (fresh importance every frame). bAsleep is
	// NOT asserted here: an idle body re-sleeps at the END of every fixed step
	// (TickFixedStep tail) and the sweep re-wakes it before the next step.
	LiveSpawnClaw::LiveSpawnSettleWorld(World.Get(), LiveSpawnClaw::SpawnSettleTicks);
	TestTrue(TEXT("lab body kept in active importance window past 10s idle"),
		BodyPhysics->IsSimLodImportant() && BodyPhysics->GetSimLodImportanceRemaining() > 9.f);
	TestTrue(TEXT("lab body NEAR tier after idle, before any cast"),
		BodyPhysics->GetSimLodTier() == URunePhysicsComponent::ESimLodTier::Near);

	ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
		Body->GetActorLocation() + FVector(0.f, 0.f, LiveSpawnClaw::PawnHeightAboveCenterCm),
		FRotator::ZeroRotator);
	APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
	if (!Pawn || !PC)
	{
		AddError(TEXT("pawn/controller spawn failed"));
		return false;
	}
	PC->Possess(Pawn);
	if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>())
	{
		Boom->TargetArmLength = 0.f;
	}
	PC->SetControlRotation(FRotator(-90.f, 0.f, 0.f));
	Pawn->SetActorRotation(FRotator(-90.f, 0.f, 0.f));
	if (PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->UpdateCamera(0.f);
	}
	URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
	URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
	UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
	if (!Loadout || !Caster || !Resonance)
	{
		AddError(TEXT("pawn missing loadout/caster/resonance"));
		return false;
	}
	Caster->TraceDistance = 1000.f;
	Caster->bPenetratingCast = false;
	Resonance->DebugSetStateForTesting(10.f, 0.f);

	TSet<AActor*> ExistingActors;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		ExistingActors.Add(*It);
	}

	// Claw cut ONLY: no fire cast, no heating anywhere in this test.
	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("claw cut cast accepted without prior fire"), Caster->CastAtCursor());
	LiveSpawnClaw::LiveSpawnSettleWorld(World.Get(), LiveSpawnClaw::CutSettleTicks);

	TestTrue(TEXT("cut hides the tree source"), IsValid(Body) && Body->IsHidden());

	int32 VisibleDebris = 0;
	UGeometryCollectionComponent* ShardGc = nullptr;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || ExistingActors.Contains(Actor) || Actor->IsHidden())
		{
			continue;
		}
		UGeometryCollectionComponent* Gc = Actor->FindComponentByClass<UGeometryCollectionComponent>();
		const UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>();
		if (Gc && State && State->Profile.MaterialName == WoodId)
		{
			++VisibleDebris;
			ShardGc = Gc;
		}
	}
	TestTrue(TEXT("claw at spawn produced visible debris without fire"), VisibleDebris > 0);
	if (ShardGc)
	{
		TestTrue(TEXT("debris root broke into its pieces"), ShardGc->IsRootBroken());
	}
	return true;
}