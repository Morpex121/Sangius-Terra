#include "MaterialLabGameMode.h"

#include "Misc/AutomationTest.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "MaterialLabFixture.h"
#include "TestRoomGameMode.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"

// LAB-1: LIVE-world verification. The world ticks itself (UWorld::Tick drives the
// MaterialContactReactions timer and component ticks); ProcessContacts() and
// RefreshState() are NEVER called manually here.

namespace MaterialLab
{
	constexpr float LiveTestTickSeconds = 1.f / 30.f;
	constexpr int32 LiveCutSettleTicks = 30;
	constexpr int32 LiveFireMaxTicks = 240;
	constexpr float LiveIgnitionDeltaK = 400.f;
	constexpr float LivePawnHeightCm = 250.f;
	constexpr float LiveFireRowYcm = 3000.f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabLiveCutDebrisTest,
	"Game.Levels.MaterialLabLiveCutDebris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabLiveCutDebrisTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabLiveCut"));
	AMaterialLabGameMode* GameMode = World.Get()->SpawnActor<AMaterialLabGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();

	// Copper body of the metal pair: deterministic anchor from the GameMode.
	const FVector CopperAnchor(-MaterialLab::LiveMetalOffsetXcm,
		MaterialLab::LiveMetalPairYcm, MaterialLab::LiveBodyZcm);
	AActor* Body = nullptr;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		// XY anchor only: the transient world has no floor, so the simulating
		// body has already fallen some Z by the time we search.
		if (Actor && Actor->FindComponentByClass<UMaterialStateComponent>()
			&& FVector::Dist2D(Actor->GetActorLocation(), CopperAnchor) < 10.f)
		{
			Body = Actor;
			break;
		}
	}
	if (!Body)
	{
		AddError(TEXT("copper fixture body not found at anchor"));
		return false;
	}

	ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
		CopperAnchor + FVector(0.f, 0.f, MaterialLab::LivePawnHeightCm), FRotator::ZeroRotator);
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

	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("Claw+Q cut cast accepted in live world"), Caster->CastAtCursor());

	for (int32 Tick = 0; Tick < MaterialLab::LiveCutSettleTicks; ++Tick)
	{
		// FTimerManager::Tick is guarded by HasBeenTickedThisFrame: without a
		// fresh GFrameCounter per tick, world timers never advance (proven
		// FLaboratoryPhysicsWorld::Tick idiom, LaboratoryRoomTests.cpp).
		++GFrameCounter;
		World.Get()->Tick(LEVELTICK_All, MaterialLab::LiveTestTickSeconds);
	}

	TestTrue(TEXT("cut body retired, not destroyed"), IsValid(Body) && Body->IsHidden());

	int32 DebrisCount = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || ExistingActors.Contains(Actor) || Actor == Pawn || Actor == PC)
		{
			continue;
		}
		UMaterialStatePresentationComponent* Presentation =
			Actor->FindComponentByClass<UMaterialStatePresentationComponent>();
		if (Presentation)
		{
			++DebrisCount;
			TestNotNull(TEXT("debris Presentation present"), Presentation);
		}
	}
	TestTrue(TEXT("cut produced debris in live world"), DebrisCount > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabLiveFireSpreadTest,
	"Game.Levels.MaterialLabLiveFireSpread",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabLiveFireSpreadTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabLiveFire"));
	// Live-room init idiom (FIX-F/FIX-G): without GameMode->StartPlay the world
	// never sets bBegunPlay and spawned components never receive BeginPlay.
	AMaterialLabGameMode* GameMode = World.Get()->SpawnActor<AMaterialLabGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();

	TArray<AActor*> Row = UMaterialLabFixture::SpawnWoodRow(World.Get(), 2, 1500.f);
	// Isolate the test row from the GameMode row (Y=0): 3092 cm > 3000 spread radius.
	// Absolute anchors: SpawnBody loses Desc.Location (root attached after spawn).
	for (int32 Index = 0; Index < Row.Num(); ++Index)
	{
		if (Row[Index])
		{
			Row[Index]->SetActorLocation(FVector(Index * 1500.f, MaterialLab::LiveFireRowYcm, MaterialLab::LiveBodyZcm));
		}
	}
	if (Row.Num() != 2)
	{
		AddError(TEXT("SpawnWoodRow did not return 2 bodies"));
		return false;
	}
	UMaterialStateComponent* First = Row[0]->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* Second = Row[1]->FindComponentByClass<UMaterialStateComponent>();
	if (!First || !Second)
	{
		AddError(TEXT("row bodies missing MaterialState"));
		return false;
	}
	TestTrue(TEXT("neighbor is flammable"), Second->Profile.bIsFlammable);

	// Ignite through the energy API: same enthalpy delta as the proven ApplyHeat(400K).
	const float Mass = First->GetMassKg();
	const float H0 = First->Profile.EnthalpyJPerKgAtTemperature(First->Profile.Temperature_K);
	const float H1 = First->Profile.EnthalpyJPerKgAtTemperature(
		First->Profile.Temperature_K + MaterialLab::LiveIgnitionDeltaK);
	First->ApplyHeatEnergy(Mass * (H1 - H0));

	// Live path only: the world tick drives the MaterialContactReactions timer.
	bool bNeighborIgnited = false;
	for (int32 Tick = 0; Tick < MaterialLab::LiveFireMaxTicks; ++Tick)
	{
		++GFrameCounter;
		World.Get()->Tick(LEVELTICK_All, MaterialLab::LiveTestTickSeconds);
		if (Second->bIsBurning)
		{
			bNeighborIgnited = true;
			break;
		}
	}
	TestTrue(TEXT("first body burning or burned out"),
		First->bIsBurning || First->RemainingFuelSeconds <= 0.f);
	TestTrue(TEXT("fire spread to neighbor via live world tick"), bNeighborIgnited);
	return true;
}