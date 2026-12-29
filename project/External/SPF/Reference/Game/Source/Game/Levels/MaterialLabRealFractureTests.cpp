// TREE-REBUILD: cutting the procedural compound tree must produce TWO bounded
// compound side actors through the SLICE path - no runtime GC, no voxel-cube debris.
#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"

#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Data/MaterialData.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "PlayRoomGameMode.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/SliceRouter.h"
#include "TestRoomGameMode.h"

namespace TreeRealFracture
{
	constexpr float TickSeconds = 1.f / 30.f;
	constexpr int32 SettleTicks = 60;
	constexpr float PawnHeightAboveTopCm = 150.f;

	FName TreeRealFindWoodId()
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

	// World tick + explicit Chaos frame pump: the deferred crumble timer and the
	// cluster-union flush both need solver frames (RuneGcTest::StepPhysics idiom).
	void TreeRealSettleWorld(UWorld* World)
	{
		FPhysScene_Chaos* Scene = World->GetPhysicsScene();
		const FVector Gravity(0.f, 0.f, -981.f);
		for (int32 Tick = 0; Tick < SettleTicks; ++Tick)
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

	int32 TreeRealCountDynamicLeaves(UGeometryCollectionComponent* Comp)
	{
		FGeometryCollectionPhysicsProxy* Proxy = Comp ? Comp->GetPhysicsProxy() : nullptr;
		const UGeometryCollection* Rest = Comp ? Comp->GetRestCollection() : nullptr;
		if (!Proxy || !Rest)
		{
			return 0;
		}
		const TSharedPtr<FGeometryCollection, ESPMode::ThreadSafe> Coll = Rest->GetGeometryCollection();
		if (!Coll.IsValid())
		{
			return 0;
		}
		const FGeometryCollection* C = Coll.Get();
		int32 Count = 0;
		const int32 NumTransforms = C->Parent.Num();
		for (int32 Index = 0; Index < NumTransforms; Index++)
		{
			if (C->Children[Index].Num() == 0 && C->TransformToGeometryIndex[Index] != INDEX_NONE)
			{
				FGeometryCollectionPhysicsProxy::FClusterHandle* Handle = Proxy->GetParticle_Internal(Index);
				if (Handle && Handle->IsDynamic())
				{
					++Count;
				}
			}
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabTreeCutRealChunksTest,
	"Game.Levels.MaterialLabTreeCutRealChunks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabTreeCutRealChunksTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabTreeReal"));
	const FName WoodId = TreeRealFracture::TreeRealFindWoodId();
	if (WoodId.IsNone())
	{
		AddError(TEXT("Wood material data not found"));
		return false;
	}
	AActor* Body = MaterialLabSliceBody::SpawnProceduralTree(World.Get(),
		FVector(2000.f, 0.f, 0.f), 600.f, WoodId, FName(TEXT("Tree_1")));
	if (!Body)
	{
		AddError(TEXT("procedural tree spawn failed"));
		return false;
	}
	UProceduralMeshComponent* Root = Body->FindComponentByClass<UProceduralMeshComponent>();
	if (!Root)
	{
		AddError(TEXT("tree root is not a procedural mesh component"));
		return false;
	}
	TestTrue(TEXT("tree is one procedural compound: no static-mesh carrier/visual/proxy"),
		Body->FindComponentByClass<UStaticMeshComponent>() == nullptr);
	TestTrue(TEXT("per-part collision hulls == per-part render sections"),
		Root->GetBodySetup()
		&& Root->GetBodySetup()->AggGeom.ConvexElems.Num() == Root->GetNumSections());
	TestNotNull(TEXT("trunk section wears a material"), Root->GetMaterial(0));

	APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
	if (!GameMode)
	{
		AddError(TEXT("GameMode spawn failed"));
		return false;
	}
	GameMode->StartPlay();
	if (!World.Get()->HasBegunPlay())
	{
		AddError(TEXT("world never began play"));
		return false;
	}

	FVector TreeOrigin = FVector::ZeroVector, TreeExtent = FVector::ZeroVector;
	Body->GetActorBounds(false, TreeOrigin, TreeExtent);
	const FVector TreeTop(TreeOrigin.X, TreeOrigin.Y, TreeOrigin.Z + TreeExtent.Z);
	ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
		TreeTop + FVector(0.f, 0.f, TreeRealFracture::PawnHeightAboveTopCm), FRotator::ZeroRotator);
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
	TestTrue(TEXT("Claw+Q cut cast accepted on tree"), Caster->CastAtCursor());
	TreeRealFracture::TreeRealSettleWorld(World.Get());

	TestTrue(TEXT("cut hides the tree source"), IsValid(Body) && Body->IsHidden());

	int32 VoxelDebris = 0;
	int32 TreeGcDebris = 0;
	int32 CompoundPieces = 0;
	int32 SimulatingPieces = 0;
	int32 WoodPieces = 0;
	double PieceMassKg = 0.0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || ExistingActors.Contains(Actor))
		{
			continue;
		}
		if (Cast<ARuneVoxelBlock>(Actor))
		{
			++VoxelDebris;
		}
		// PlayRoom stations fracture their own metals/props during settle; only
		// wood debris at the cut point belongs to this tree.
		const bool bNearTree = FVector::Dist2D(Actor->GetActorLocation(), Body->GetActorLocation()) < 100.f;
		const UMaterialStateComponent* State = Actor->FindComponentByClass<UMaterialStateComponent>();
		if (bNearTree && Actor->FindComponentByClass<UGeometryCollectionComponent>()
			&& State && State->Profile.MaterialName == WoodId)
		{
			++TreeGcDebris;
		}
		if (bNearTree && Actor->Tags.Contains(FName(TEXT("MaterialLabCompoundPiece"))))
		{
			++CompoundPieces;
			if (UPrimitiveComponent* PieceRoot = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
			{
				if (PieceRoot->IsSimulatingPhysics())
				{
					++SimulatingPieces;
				}
			}
			if (State)
			{
				PieceMassKg += State->MassKg;
				if (State->Profile.MaterialName == WoodId)
				{
					++WoodPieces;
				}
			}
		}
	}
	TestEqual(TEXT("no voxel-cube fallback debris"), VoxelDebris, 0);
	TestEqual(TEXT("cut path is SLICE: no runtime GC on the tree"), TreeGcDebris, 0);
	TestEqual(TEXT("two compound side actors"), CompoundPieces, 2);
	TestEqual(TEXT("both sides simulate at birth"), SimulatingPieces, 2);

	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("cut ledger recorded"), SliceRouter::GetLastCutLedger(Ledger)))
	{
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("TREEREAL pieces=%d sim=%d m_src=%.3f m_sum=%.3f chips=%d gc=0"),
		CompoundPieces, SimulatingPieces, Ledger.MSrcKg, Ledger.MSumKg, Ledger.ChipCount);
	TestTrue(TEXT("ledger closes +/-0.01%"),
		FMath::Abs(Ledger.MSumKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("piece mass matches the ledger +/-0.01%"),
		FMath::Abs(PieceMassKg - Ledger.MPiecesKg) <= 1.e-4 * Ledger.MPiecesKg);
	TestEqual(TEXT("both sides inherit the source wood id"), WoodPieces, 2);
	return true;
}