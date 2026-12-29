#include "MaterialLabFixture.h"

#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/PlayerCameraManager.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Data/MaterialData.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "MaterialLabGameMode.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "PlayRoomGameMode.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "TestRoomGameMode.h"
#include "UObject/ConstructorHelpers.h"

namespace MaterialLabCutGuard
{
	constexpr float TickSeconds = 1.f / 30.f;
	constexpr int32 SettleTicks = 30;
	constexpr float PawnHeightCm = 250.f;
	constexpr float DebrisRadiusCm = 300.f;

	FName FindWoodId()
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

	bool PrepareCast(UWorld* World, const FVector& Source, URuneCasterComponent*& OutCaster,
		TSet<AActor*>& OutExistingActors)
	{
		APlayRoomGameMode* GameMode = World->SpawnActor<APlayRoomGameMode>();
		if (!GameMode)
		{
			return false;
		}
		GameMode->StartPlay();
		if (!World->HasBegunPlay())
		{
			return false;
		}

		ATestRoomPlayerCharacter* Pawn = World->SpawnActor<ATestRoomPlayerCharacter>(
			Source + FVector(0.f, 0.f, PawnHeightCm), FRotator::ZeroRotator);
		APlayerController* PC = World->SpawnActor<APlayerController>();
		if (!Pawn || !PC)
		{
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
			return false;
		}
		Caster->TraceDistance = 1000.f;
		Caster->bPenetratingCast = false;
		Resonance->DebugSetStateForTesting(10.f, 0.f);
		Loadout->AddSlotToChain(3);

		OutExistingActors.Reset();
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			OutExistingActors.Add(*It);
		}
		OutCaster = Caster;
		return true;
	}

	void SettleWorld(UWorld* World)
	{
		for (int32 Tick = 0; Tick < SettleTicks; ++Tick)
		{
			++GFrameCounter;
			World->Tick(LEVELTICK_All, TickSeconds);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabCutIgnoresNonBodyTest,
	"Game.Levels.MaterialLabCutIgnoresNonBody",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabCutIgnoresNonBodyTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabCutGuardNonBody"));
	const FVector Source(2000.f, 0.f, 100.f);
	AStaticMeshActor* Body = World.Get()->SpawnActor<AStaticMeshActor>();
	if (!Body)
	{
		AddError(TEXT("static-mesh actor spawn failed"));
		return false;
	}
	Body->SetActorLocation(Source);
	UStaticMeshComponent* Mesh = Body->GetStaticMeshComponent();
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		AddError(TEXT("engine cube mesh missing"));
		return false;
	}
	Mesh->SetStaticMesh(CubeMesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetSimulatePhysics(false);
	Body->SetActorEnableCollision(true);
	TestNull(TEXT("target has no material state"),
		Body->FindComponentByClass<UMaterialStateComponent>());

	URuneCasterComponent* Caster = nullptr;
	TSet<AActor*> ExistingActors;
	if (!MaterialLabCutGuard::PrepareCast(World.Get(), Source, Caster, ExistingActors))
	{
		AddError(TEXT("live cut fixture setup failed"));
		return false;
	}
	Caster->CastAtCursor();
	MaterialLabCutGuard::SettleWorld(World.Get());

	TestTrue(TEXT("non-body target remains visible"), IsValid(Body) && !Body->IsHidden());
	int32 DebrisCount = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (Actor && !ExistingActors.Contains(Actor)
			&& Actor->FindComponentByClass<UMaterialStatePresentationComponent>())
		{
			++DebrisCount;
		}
	}
	TestEqual(TEXT("non-body target spawned no debris"), DebrisCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabDebrisNearSourceTest,
	"Game.Levels.MaterialLabDebrisNearSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabDebrisNearSourceTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabCutGuardNearSource"));
	const FVector Source(2000.f, 0.f, 100.f);
	const FName WoodId = MaterialLabCutGuard::FindWoodId();
	if (WoodId.IsNone())
	{
		AddError(TEXT("Wood material data not found"));
		return false;
	}

	MaterialLab::FMaterialLabFixtureDesc Desc;
	Desc.MaterialId = WoodId;
	Desc.Shape = MaterialLab::EFixtureShape::Cube;
	Desc.SizeCm = 100.f;
	Desc.Location = Source;
	Desc.Seed = 7;
	AActor* Body = UMaterialLabFixture::SpawnBody(World.Get(), Desc);
	if (!Body)
	{
		AddError(TEXT("Wood fixture spawn failed"));
		return false;
	}
	// SpawnBody attaches its root after spawning, so restore the requested world location.
	Body->SetActorLocation(Source);
	TestTrue(TEXT("Wood fixture anchored at source"), Body->GetActorLocation().Equals(Source, 1.f));
	TestNotNull(TEXT("Wood fixture has material state"),
		Body->FindComponentByClass<UMaterialStateComponent>());

	URuneCasterComponent* Caster = nullptr;
	TSet<AActor*> ExistingActors;
	if (!MaterialLabCutGuard::PrepareCast(World.Get(), Source, Caster, ExistingActors))
	{
		AddError(TEXT("live cut fixture setup failed"));
		return false;
	}
	TestTrue(TEXT("Claw+Q cut cast accepted"), Caster->CastAtCursor());
	MaterialLabCutGuard::SettleWorld(World.Get());

	TestTrue(TEXT("cut retires Wood source"), IsValid(Body) && Body->IsHidden());
	int32 DebrisCount = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || ExistingActors.Contains(Actor)
			|| !Actor->FindComponentByClass<UMaterialStatePresentationComponent>())
		{
			continue;
		}
		++DebrisCount;
		TestTrue(TEXT("debris remains within 300 cm of source"),
			FVector::Dist(Actor->GetActorLocation(), Source) <= MaterialLabCutGuard::DebrisRadiusCm);
	}
	TestTrue(TEXT("cut produced debris"), DebrisCount > 0);
	return true;
}
