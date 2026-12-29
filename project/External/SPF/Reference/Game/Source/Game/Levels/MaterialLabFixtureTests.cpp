#include "MaterialLabFixture.h"

#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Data/MaterialData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "PlayRoomGameMode.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"

namespace
{
	FName MaterialLabTestFirstWoodId()
	{
		FAssetRegistryModule& Module =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& Registry = Module.Get();
		if (!Registry.IsSearchAllAssets())
		{
			Registry.SearchAllAssets(true);
		}
		Registry.WaitForCompletion();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPath(FName(TEXT("/Game/SangiusTerra/Data/Materials")), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.GetClass() != UMaterialData::StaticClass())
			{
				continue;
			}
			UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
			if (Data && Data->MaterialType == EMaterialType::Wood)
			{
				return Data->MaterialId;
			}
		}
		return NAME_None;
	}
}

// LAB-F gate 1: a catalog fixture body fractures through the voxel fallback
// (no bAllowCPUAccess dependency), debris inherits Wood state + presentation,
// and the target actor is NOT destroyed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabCutProducesDebrisTest,
	"Game.Levels.MaterialLabCutProducesDebris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabCutProducesDebrisTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabCutDebris"));
	APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();
	if (!World.Get()->HasBegunPlay())
	{
		AddError(TEXT("world has not begun play"));
		return false;
	}

	const FName WoodId = MaterialLabTestFirstWoodId();
	if (WoodId.IsNone())
	{
		AddError(TEXT("no Wood asset in catalog"));
		return false;
	}

	MaterialLab::FMaterialLabFixtureDesc Desc;
	Desc.MaterialId = WoodId;
	Desc.Shape = MaterialLab::EFixtureShape::Cube;
	Desc.SizeCm = 100.f;
	Desc.Location = FVector(0.f, 0.f, 100.f);
	Desc.Seed = 7;
	AActor* Body = UMaterialLabFixture::SpawnBody(World.Get(), Desc);
	if (!Body)
	{
		AddError(TEXT("SpawnBody returned null"));
		return false;
	}

	TestTrue(TEXT("body spawned at Desc.Location"),
		Body->GetActorLocation().Equals(Desc.Location, 1.f));

	ARuneVoxelBlock* Debris = ARuneVoxelBlock::SpawnFractureDebris(Body, World.Get());
	if (!Debris)
	{
		AddError(TEXT("SpawnFractureDebris returned null"));
		return false;
	}
	TestTrue(TEXT("debris has cells"), Debris->GetCellCount() > 0);
	TestTrue(TEXT("target not destroyed"), IsValid(Body) && !Body->IsActorBeingDestroyed());

	UMaterialStateComponent* DebrisState = Debris->FindComponentByClass<UMaterialStateComponent>();
	TestNotNull(TEXT("debris MaterialState present"), DebrisState);
	URunePhysicsComponent* DebrisPhys = Debris->FindComponentByClass<URunePhysicsComponent>();
	TestNotNull(TEXT("debris RunePhysics present"), DebrisPhys);
	if (DebrisPhys)
	{
		TestEqual(TEXT("debris material is Wood"), DebrisPhys->GetProfile().Material, EMaterialType::Wood);
	}
	TestNotNull(TEXT("debris Presentation present"),
		Debris->FindComponentByClass<UMaterialStatePresentationComponent>());

	// Voxel cells are components of the debris block actor, so the block's
	// MaterialState/Presentation above is the state every cell carries.
	for (int32 Cell = 0; Cell < Debris->GetCellCount(); ++Cell)
	{
		TestNotNull(TEXT("cell mesh present"), Debris->GetDebrisCellMesh(Cell));
	}
	return true;
}

// LAB-F gate 2: Fehu-style heat ignites the fixture, fuel drains through the
// burning state machine, and burnout collapses the body (presentation hides it).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabDebrisBurnsOutTest,
	"Game.Levels.MaterialLabDebrisBurnsOut",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabDebrisBurnsOutTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabBurnsOut"));
	APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();

	const FName WoodId = MaterialLabTestFirstWoodId();
	if (WoodId.IsNone())
	{
		AddError(TEXT("no Wood asset in catalog"));
		return false;
	}
	MaterialLab::FMaterialLabFixtureDesc Desc;
	Desc.MaterialId = WoodId;
	Desc.Location = FVector(0.f, 0.f, 100.f);
	Desc.Seed = 11;
	AActor* Body = UMaterialLabFixture::SpawnBody(World.Get(), Desc);
	if (!Body)
	{
		AddError(TEXT("SpawnBody returned null"));
		return false;
	}
	UMaterialStateComponent* State = Body->FindComponentByClass<UMaterialStateComponent>();
	if (!State)
	{
		AddError(TEXT("fixture has no MaterialState"));
		return false;
	}

	State->ApplyHeat(400.f);
	// Fixture world skips component BeginPlay: drive the burning state machine
	// (ProcessContacts) and the burn-out collapse (RefreshState) directly, the
	// proven DebrisWoodFlammable / VfxCleanupSpread idiom, not the world timer.
	UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
	UMaterialStatePresentationComponent* Presentation =
		Body->FindComponentByClass<UMaterialStatePresentationComponent>();
	if (!Reactions || !Presentation)
	{
		AddError(TEXT("missing Reactions subsystem or Presentation"));
		return false;
	}
	bool bIgnited = false;
	bool bFuelDropped = false;
	float FuelAtIgnition = 0.f;
	bool bBurnedOut = false;
	for (int32 Tick = 0; Tick < 400; ++Tick)
	{
		Reactions->ProcessContacts();
		Presentation->RefreshState();
		if (!bIgnited && State->bIsBurning)
		{
			bIgnited = true;
			FuelAtIgnition = State->RemainingFuelSeconds;
		}
		if (bIgnited && State->RemainingFuelSeconds < FuelAtIgnition)
		{
			bFuelDropped = true;
		}
		if (bIgnited && State->RemainingFuelSeconds <= 0.f)
		{
			bBurnedOut = true;
			break;
		}
	}
	Presentation->RefreshState();
	TestTrue(TEXT("body ignited"), bIgnited);
	TestTrue(TEXT("fuel drained"), bFuelDropped);
	TestTrue(TEXT("fuel reached zero"), bBurnedOut);
	if (bBurnedOut)
	{
		TestTrue(TEXT("burning stopped at burnout"), !State->bIsBurning);
		TestTrue(TEXT("body collapsed (hidden)"), Body->IsHidden());
	}
	return true;
}

// LAB-F gate 3: two wood fixtures 1500 cm apart (inside the 3000 cm spread
// radius) chain fire from the ignited first body to the second.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabFireSpreadsToNeighborTest,
	"Game.Levels.MaterialLabFireSpreadsToNeighbor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabFireSpreadsToNeighborTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabFireSpread"));
	APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();

	TArray<AActor*> Row = UMaterialLabFixture::SpawnWoodRow(World.Get(), 2, 1500.f);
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
	const float Distance = FVector::Dist(Row[0]->GetActorLocation(), Row[1]->GetActorLocation());
	TestTrue(TEXT("spacing within spread radius"), Distance <= 3000.f);

	First->ApplyHeat(400.f);
	UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
	if (!Reactions)
	{
		AddError(TEXT("missing Reactions subsystem"));
		return false;
	}
	bool bNeighborIgnited = false;
	for (int32 Tick = 0; Tick < 200; ++Tick)
	{
		Reactions->ProcessContacts();
		if (Second->bIsBurning)
		{
			bNeighborIgnited = true;
			break;
		}
	}
	TestTrue(TEXT("first body burning"), First->bIsBurning || First->RemainingFuelSeconds <= 0.f);
	TestTrue(TEXT("fire spread to neighbor"), bNeighborIgnited);
	return true;
}