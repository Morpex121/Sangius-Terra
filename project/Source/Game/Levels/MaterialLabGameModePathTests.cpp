// LAB-UNIFY gate: PIE == test path. The production GameMode respawns every tagged
// placed actor as a fresh runtime body (baked editor BodySetup is not overridable),
// and frozen basin water becomes a solid BlockAll collider. These tests run the
// REAL AMaterialLabGameMode in a live ticking world, same as CopyRoom + StartPlay.
// Unity-blob: MaterialLabGameModePath namespace, qualified enums, no using-directives.

#include "Misc/AutomationTest.h"

#include "MaterialLabFixture.h"
#include "MaterialLabGameMode.h"
#include "TestRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/SliceRouter.h"
#include "MaterialLabSliceBody.h"
#include "ProceduralMeshComponent.h"

namespace MaterialLabGameModePath
{
	constexpr float TickSeconds = 1.f / 30.f;

	void Step(UWorld* World)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, TickSeconds);
	}

	void StepPhysics(UWorld* World)
	{
		Step(World);
		if (FPhysScene_Chaos* Scene = World->GetPhysicsScene())
		{
			const FVector Gravity(0.f, 0.f, -981.f);
			Scene->SetUpForFrame(&Gravity, TickSeconds, 0.f, 1.f, TickSeconds, 1, false);
			Scene->StartFrame();
			Scene->WaitPhysScenes();
			Scene->EndFrame();
		}
	}

	UWorld* LoadLabMap()
	{
		UPackage* Package = LoadPackage(nullptr, TEXT("/Game/SangiusTerra/L_MaterialLab"), LOAD_None);
		return Package ? FindObject<UWorld>(Package, TEXT("L_MaterialLab")) : nullptr;
	}

	int32 CopyRoom(UWorld* Dest, UWorld* Map)
	{
		int32 Count = 0;
		if (!Dest || !Map || !Map->PersistentLevel)
		{
			return 0;
		}
		for (AActor* Src : Map->PersistentLevel->Actors)
		{
			if (!Src || !Src->IsA<AStaticMeshActor>())
			{
				continue;
			}
			FActorSpawnParameters Params;
			Params.Template = Src;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (Dest->SpawnActor<AActor>(Src->GetClass(), Params))
			{
				++Count;
			}
		}
		return Count;
	}

	AActor* FindTagged(UWorld* World, const TCHAR* Tag)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (*It && (*It)->ActorHasTag(FName(Tag)))
			{
				return *It;
			}
		}
		return nullptr;
	}

	AMaterialLabGameMode* StartLab(UWorld* World)
	{
		AMaterialLabGameMode* GameMode = World->SpawnActor<AMaterialLabGameMode>();
		if (GameMode)
		{
			GameMode->StartPlay();
		}
		return GameMode;
	}

	int32 CountDynamicLeaves(UGeometryCollectionComponent* Comp)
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

	// LiveCut idiom: pawn above the target, camera straight down, claw+Q cut.
	// Mirrors the caster's own aim (sphere sweep 60cm, ECC_Visibility, pawn ignored).
	bool AimDownAt(UWorld* World, AActor* Target, float HeightCm,
		ATestRoomPlayerCharacter*& OutPawn, APlayerController*& OutPC,
		URuneLoadoutComponent*& OutLoadout, URuneCasterComponent*& OutCaster)
	{
		const FVector TargetLoc = Target->GetActorLocation();
		OutPawn = World->SpawnActor<ATestRoomPlayerCharacter>(
			TargetLoc + FVector(0.f, 0.f, HeightCm), FRotator::ZeroRotator);
		OutPC = World->SpawnActor<APlayerController>();
		if (!OutPawn || !OutPC)
		{
			return false;
		}
		OutPC->Possess(OutPawn);
		if (USpringArmComponent* Boom = OutPawn->FindComponentByClass<USpringArmComponent>())
		{
			Boom->TargetArmLength = 0.f;
		}
		OutPC->SetControlRotation(FRotator(-90.f, 0.f, 0.f));
		OutPawn->SetActorRotation(FRotator(-90.f, 0.f, 0.f));
		if (OutPC->PlayerCameraManager)
		{
			OutPC->PlayerCameraManager->UpdateCamera(0.f);
		}
		OutLoadout = OutPawn->FindComponentByClass<URuneLoadoutComponent>();
		OutCaster = OutPawn->FindComponentByClass<URuneCasterComponent>();
		UResonanceComponent* Resonance = OutPawn->FindComponentByClass<UResonanceComponent>();
		if (!OutLoadout || !OutCaster || !Resonance)
		{
			return false;
		}
		OutCaster->TraceDistance = 4000.f;
		OutCaster->bPenetratingCast = false;
		Resonance->DebugSetStateForTesting(10.f, 0.f);
		return true;
	}

	// SLICE-4 idiom: pawn on the +X+Z diagonal, camera pitch -45 at the target
	// center. A top-down aim contacts the TOP face, so the cut plane misses the
	// hull; the diagonal contacts the side/upper edge and the plane splits it.
	bool AimDiagAt(UWorld* World, AActor* Target, float OffsetCm,
		ATestRoomPlayerCharacter*& OutPawn, APlayerController*& OutPC,
		URuneLoadoutComponent*& OutLoadout, URuneCasterComponent*& OutCaster,
		float HeightCm = -1.f)
	{
		const FVector TargetLoc = Target->GetActorLocation();
		const float PawnHeight = HeightCm >= 0.f ? HeightCm : FMath::Abs(OffsetCm);
		const float Yaw = OffsetCm < 0.f ? 0.f : 180.f;
		OutPawn = World->SpawnActor<ATestRoomPlayerCharacter>(
			TargetLoc + FVector(OffsetCm, 0.f, PawnHeight), FRotator(-45.f, Yaw, 0.f));
		OutPC = World->SpawnActor<APlayerController>();
		if (!OutPawn || !OutPC)
		{
			return false;
		}
		OutPC->Possess(OutPawn);
		if (USpringArmComponent* Boom = OutPawn->FindComponentByClass<USpringArmComponent>())
		{
			Boom->TargetArmLength = 0.f;
		}
		OutPC->SetControlRotation(FRotator(-45.f, Yaw, 0.f));
		OutPawn->SetActorRotation(FRotator(-45.f, Yaw, 0.f));
		if (OutPC->PlayerCameraManager)
		{
			OutPC->PlayerCameraManager->UpdateCamera(0.f);
		}
		OutLoadout = OutPawn->FindComponentByClass<URuneLoadoutComponent>();
		OutCaster = OutPawn->FindComponentByClass<URuneCasterComponent>();
		UResonanceComponent* Resonance = OutPawn->FindComponentByClass<UResonanceComponent>();
		if (!OutLoadout || !OutCaster || !Resonance)
		{
			return false;
		}
		OutCaster->TraceDistance = 4000.f;
		OutCaster->bPenetratingCast = false;
		Resonance->DebugSetStateForTesting(10.f, 0.f);
		return true;
	}

	float BodySpeed(AActor* A)
	{
		UPrimitiveComponent* R = A ? Cast<UPrimitiveComponent>(A->GetRootComponent()) : nullptr;
		return R ? static_cast<float>(R->GetPhysicsLinearVelocity().Size()) : 0.f;
	}

	float PieceBaseZ(AActor* A)
	{
		UPrimitiveComponent* R = A ? Cast<UPrimitiveComponent>(A->GetRootComponent()) : nullptr;
		return R ? static_cast<float>(R->Bounds.GetBox().Min.Z) : 0.f;
	}

	bool AimHitIs(UWorld* World, APlayerController* PC, URuneCasterComponent* Caster,
		ATestRoomPlayerCharacter* Pawn, AActor* Expected)
	{
		FVector AimLoc;
		FRotator AimRot;
		PC->GetPlayerViewPoint(AimLoc, AimRot);
		FHitResult AimHit;
		FCollisionQueryParams AimParams;
		AimParams.AddIgnoredActor(Pawn);
		World->SweepSingleByChannel(AimHit, AimLoc, AimLoc + AimRot.Vector() * Caster->TraceDistance,
			FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(60.f), AimParams);
		UE_LOG(LogTemp, Display, TEXT("LABUNIFY aim hit=%s expected=%s"),
			AimHit.GetActor() ? *AimHit.GetActor()->GetName() : TEXT("none"),
			Expected ? *Expected->GetName() : TEXT("none"));
		return AimHit.GetActor() == Expected;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabClawCutsTreeInGameModeTest,
	"Game.Levels.MaterialLabClawCutsTreeInGameMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabClawCutsTreeInGameModeTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabUnifyTree"));
	UWorld* Map = MaterialLabGameModePath::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabGameModePath::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabGameModePath::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Tree = MaterialLabGameModePath::FindTagged(World.Get(), TEXT("Tree_3"));
	if (!TestNotNull(TEXT("Tree_3 respawned body"), Tree))
	{
		return false;
	}
	TestNotNull(TEXT("tree is a body (MaterialState)"), Tree->FindComponentByClass<UMaterialStateComponent>());

	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	// COMPOUND-1: the crown is hittable now (T3 closed); a 45-degree aim through the
	// actor centre meets the crown edge and slices a cap. Aim through the trunk so
	// this test keeps measuring its two-halves contract; crown cuts: CompoundGeometry tests.
	if (!TestTrue(TEXT("aim setup"), MaterialLabGameModePath::AimDiagAt(World.Get(), Tree, 400.f, Pawn, PC, Loadout, Caster, 200.f)))
	{
		return false;
	}
	TestTrue(TEXT("claw hits the tree (not Floor)"),
		MaterialLabGameModePath::AimHitIs(World.Get(), PC, Caster, Pawn, Tree));

	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor());
	// Halves simulate at birth; during the ticks below they fall ~14m and
	// impact-fracture (canon height law: load 6824/6694 > thr 25.5), retiring
	// sim. The cut contract (sim, GC=0, mass) is measured AT BIRTH; the impact
	// fracture after landing is canon and gets its own assert below.
	MaterialLabSliceBody::FSliceCutLedger BirthLedger;
	SliceRouter::GetLastCutLedger(BirthLedger);
	int32 SimAtBirth = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		const UMaterialStateComponent* PieceState = It->FindComponentByClass<UMaterialStateComponent>();
		UProceduralMeshComponent* PieceMesh = Cast<UProceduralMeshComponent>(It->GetRootComponent());
		if (PieceState && PieceState->MassKg > 0.1 * BirthLedger.MSrcKg
			&& PieceMesh && PieceMesh->IsSimulatingPhysics())
		{
			++SimAtBirth;
		}
	}
	TestEqual(TEXT("both halves simulate at birth"), SimAtBirth, 2);
	TArray<AActor*> HalvesAtBirth;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		const UMaterialStateComponent* PieceState = (*It)->FindComponentByClass<UMaterialStateComponent>();
		if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))) && PieceState && PieceState->MassKg > 0.1 * BirthLedger.MSrcKg)
		{
			HalvesAtBirth.Add(*It);
		}
	}
	// SLICE-GRAZE-2: the slice path must not spawn GC fragments AT BIRTH. Counted before any
	// tick, because the halves impact-fracture on landing (canon) and that is not a slice leak.
	int32 BirthFragments = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (UGeometryCollectionComponent* Gc = (*It)->FindComponentByClass<UGeometryCollectionComponent>())
		{
			BirthFragments += MaterialLabGameModePath::CountDynamicLeaves(Gc);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY tree birthFragments=%d"), BirthFragments);
	TestEqual(TEXT("claw cut produced NO GC fragments at birth (slice path)"), BirthFragments, 0);
	// TREE-PIE-2 contract: stump = lower centroid, upper = higher (crown sections live there).
	AActor* Stump = nullptr;
	AActor* Upper = nullptr;
	for (AActor* H : HalvesAtBirth)
	{
		if (!Stump || MaterialLabGameModePath::PieceBaseZ(H) < MaterialLabGameModePath::PieceBaseZ(Stump))
		{
			Upper = Stump;
			Stump = H;
		}
		else
		{
			Upper = H;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY tree stump=%s upper=%s"), Stump ? *Stump->GetName() : TEXT("none"), Upper ? *Upper->GetName() : TEXT("none"));
	float StumpMaxMs = 0.f;
	float UpperMaxMs = 0.f;
	float StumpClosingMs = 0.f;
	float UpperClosingMs = 0.f;
	for (int32 Tick = 0; Tick < 120; ++Tick)
	{
		MaterialLabGameModePath::StepPhysics(World.Get());
		if (Stump)
		{
			StumpMaxMs = FMath::Max(StumpMaxMs, static_cast<float>(MaterialLabGameModePath::BodySpeed(Stump)) * 0.01f);
		}
		if (Upper)
		{
			UpperMaxMs = FMath::Max(UpperMaxMs, static_cast<float>(MaterialLabGameModePath::BodySpeed(Upper)) * 0.01f);
		}
	}

	int32 DynamicFragments = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (UGeometryCollectionComponent* Gc = (*It)->FindComponentByClass<UGeometryCollectionComponent>())
		{
			DynamicFragments += MaterialLabGameModePath::CountDynamicLeaves(Gc);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY tree dynamicFragments=%d"), DynamicFragments);
	// Stump: at rest, not fractured, still visible.
	URunePhysicsComponent* StumpPh = Stump ? Stump->FindComponentByClass<URunePhysicsComponent>() : nullptr;
	URunePhysicsComponent* UpperPh = Upper ? Upper->FindComponentByClass<URunePhysicsComponent>() : nullptr;
	StumpClosingMs = StumpPh ? StumpPh->GetLastImpactSpeedMs() : 0.f;
	UpperClosingMs = UpperPh ? UpperPh->GetLastImpactSpeedMs() : 0.f;
	const float StumpMassKg = Stump ? Stump->FindComponentByClass<UMaterialStateComponent>()->MassKg : 0.f;
	const float UpperMassKg = Upper ? Upper->FindComponentByClass<UMaterialStateComponent>()->MassKg : 0.f;
	const float Thr = StumpPh ? URunePhysicsComponent::EffectiveImpactThreshold(StumpPh->GetProfile()) : 0.f;
	const float K = 0.5f / URunePhysicsComponent::ImpactJoulesPerShockUnit;
	const float HCritCm = (StumpMassKg > 0.f && Thr > 0.f) ? Thr / (2.f * K * UpperMassKg * 9.81f) * 100.f : 0.f;
	// Fall height of the upper side from its peak speed: h = v^2 / 2g.
	const float FallCm = UpperMaxMs * UpperMaxMs / (2.f * 9.81f) * 100.f;
	const bool UpperFractured = UpperPh && UpperPh->IsImpactFractured();
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY tree stump m=%.1f v=%.3f closing=%.2f hid=%d frac=%d | upper m=%.1f v=%.3f h=%.1fcm h_crit=%.1fcm frac=%d"),
		StumpMassKg, StumpMaxMs, StumpClosingMs, Stump && Stump->IsHidden() ? 1 : 0, StumpPh && StumpPh->IsImpactFractured() ? 1 : 0,
		UpperMassKg, UpperMaxMs, FallCm, HCritCm, UpperFractured ? 1 : 0);
	TestTrue(TEXT("stump rests: body speed <= 1 m/s"), StumpMaxMs <= 1.f);
	TestTrue(TEXT("stump closing speed <= 1 m/s"), StumpClosingMs <= 1.f);
	TestFalse(TEXT("stump NOT impact-fractured"), StumpPh && StumpPh->IsImpactFractured());
	TestFalse(TEXT("stump not hidden"), Stump && Stump->IsHidden());
	TestTrue(TEXT("upper: fractured == (fall height > h_crit)"), UpperFractured == (FallCm > HCritCm));
	const int32 StumpSections = Stump ? Cast<UProceduralMeshComponent>(Stump->GetRootComponent())->GetNumSections() : 0;
	const int32 UpperSections = Upper ? Cast<UProceduralMeshComponent>(Upper->GetRootComponent())->GetNumSections() : 0;
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY tree sections stump=%d upper=%d"), StumpSections, UpperSections);
	TestTrue(TEXT("crown sections are in the upper side"), UpperSections > StumpSections);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	TestTrue(TEXT("slice ledger recorded"), SliceRouter::GetLastCutLedger(Ledger));
	TArray<AActor*> Halves;
	double SpawnedMassKg = 0.0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		UMaterialStateComponent* PieceState = It->FindComponentByClass<UMaterialStateComponent>();
		if (!PieceState)
		{
			continue;
		}
		SpawnedMassKg += PieceState->MassKg;
		if (PieceState->MassKg > 0.1 * Ledger.MSrcKg)
		{
			Halves.Add(*It);
		}
	}
	TestEqual(TEXT("two slice halves (not GC shards)"), Halves.Num(), 2);
	TestTrue(TEXT("mass conserved: sum + dust = m_src +/-0.1%"),
		FMath::Abs(SpawnedMassKg + Ledger.MDustKg - Ledger.MSrcKg) <= 1.e-3 * Ledger.MSrcKg);
	TestTrue(TEXT("cut tree retired (hidden source)"), IsValid(Tree) && Tree->IsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabClawCutsMetalTest,
	"Game.Levels.MaterialLabClawCutsMetal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabClawCutsMetalTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabUnifyMetal"));
	UWorld* Map = MaterialLabGameModePath::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabGameModePath::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabGameModePath::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Copper = MaterialLabGameModePath::FindTagged(World.Get(), TEXT("Metal_Cu"));
	if (!TestNotNull(TEXT("Metal_Cu respawned body"), Copper))
	{
		return false;
	}
	UMaterialStateComponent* CopperState = Copper->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStatePresentationComponent* Presentation = Copper->FindComponentByClass<UMaterialStatePresentationComponent>();
	if (!TestNotNull(TEXT("copper state"), CopperState) || !TestNotNull(TEXT("copper presentation"), Presentation))
	{
		return false;
	}

	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("aim setup"), MaterialLabGameModePath::AimDiagAt(World.Get(), Copper, -400.f, Pawn, PC, Loadout, Caster)))
	{
		return false;
	}
	TestTrue(TEXT("claw hits the copper (not Floor/Podium)"),
		MaterialLabGameModePath::AimHitIs(World.Get(), PC, Caster, Pawn, Copper));

	Loadout->AddSlotToChain(3);
	Caster->CastAtCursor();
	// Pieces inherit the catalog fracture threshold (not the source's LAB-STABLE
	// suppression), so the halves impact-fracture on landing and retire sim.
	// Assert sim at birth, before the fall.
	MaterialLabSliceBody::FSliceCutLedger BirthLedger;
	SliceRouter::GetLastCutLedger(BirthLedger);
	int32 SimAtBirth = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		const UMaterialStateComponent* PieceState = It->FindComponentByClass<UMaterialStateComponent>();
		UProceduralMeshComponent* PieceMesh = Cast<UProceduralMeshComponent>(It->GetRootComponent());
		if (PieceState && PieceState->MassKg > 0.1 * BirthLedger.MSrcKg
			&& PieceMesh && PieceMesh->IsSimulatingPhysics())
		{
			++SimAtBirth;
		}
	}
	TestEqual(TEXT("both copper halves simulate at birth"), SimAtBirth, 2);
	for (int32 Tick = 0; Tick < 60; ++Tick)
	{
		MaterialLabGameModePath::StepPhysics(World.Get());
	}

	int32 CopperFragments = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || Actor == Copper || !Actor->FindComponentByClass<UGeometryCollectionComponent>())
		{
			continue;
		}
		if (UMaterialStateComponent* FragState = Actor->FindComponentByClass<UMaterialStateComponent>())
		{
			if (FragState->Profile.MaterialName == CopperState->Profile.MaterialName)
			{
				++CopperFragments;
			}
		}
	}

	// SLICE-4: registered metals cut through the slicer (cut != shatter; the
	// LAB-STABLE shatter suppression stays intact for the GC path).
	TestEqual(TEXT("claw on metal: no GC fragments (slice path)"), CopperFragments, 0);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	TestTrue(TEXT("slice ledger recorded"), SliceRouter::GetLastCutLedger(Ledger));
	TArray<AActor*> Halves;
	double SpawnedMassKg = 0.0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		UMaterialStateComponent* PieceState = It->FindComponentByClass<UMaterialStateComponent>();
		if (!PieceState)
		{
			continue;
		}
		SpawnedMassKg += PieceState->MassKg;
		if (PieceState->MassKg > 0.1 * Ledger.MSrcKg)
		{
			Halves.Add(*It);
		}
	}
	TestEqual(TEXT("two copper slice halves"), Halves.Num(), 2);
	TestTrue(TEXT("mass conserved: sum + dust = m_src +/-0.1%"),
		FMath::Abs(SpawnedMassKg + Ledger.MDustKg - Ledger.MSrcKg) <= 1.e-3 * Ledger.MSrcKg);
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY metal slice halves=%d m_src=%.3f m_sum=%.3f hidden=%d"),
		Halves.Num(), Ledger.MSrcKg, SpawnedMassKg + Ledger.MDustKg, Copper->IsHidden());
	TestTrue(TEXT("cut copper retired (hidden source)"), Copper->IsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabWaterFrozenIsSolidTest,
	"Game.Levels.MaterialLabWaterFrozenIsSolid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabWaterFrozenIsSolidTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabUnifyIce"));
	UWorld* Map = MaterialLabGameModePath::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabGameModePath::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabGameModePath::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Water = MaterialLabGameModePath::FindTagged(World.Get(), TEXT("BasinWater"));
	if (!TestNotNull(TEXT("basin water volume"), Water))
	{
		return false;
	}
	UMaterialStateComponent* WaterState = Water->FindComponentByClass<UMaterialStateComponent>();
	UPrimitiveComponent* WaterRoot = Cast<UPrimitiveComponent>(Water->GetRootComponent());
	if (!TestNotNull(TEXT("water is a MaterialState body"), WaterState)
		|| !TestNotNull(TEXT("water root primitive"), WaterRoot))
	{
		return false;
	}
	TestTrue(TEXT("water starts Liquid"), WaterState->GetPhase() == EMaterialPhase::Liquid);
	TestTrue(TEXT("liquid water is an overlap volume"),
		WaterRoot->GetCollisionEnabled() == ECollisionEnabled::QueryOnly);

	// Isa enthalpy path (WaterFreezes idiom): cold energy -> Solid + solid fraction ~1.
	const float MassKg = FMath::Max(1.f, WaterState->MassKg);
	for (int32 Tick = 0; Tick < 240
		&& !(WaterState->GetPhase() == EMaterialPhase::Solid && WaterState->Profile.SolidFraction > 0.99f); ++Tick)
	{
		WaterState->Profile.AddHeatEnergy(-MassKg * 20000.f, MassKg);
		MaterialLabGameModePath::StepPhysics(World.Get());
	}
	// Production GameMode Tick refreshes the frozen water collider.
	for (int32 Tick = 0; Tick < 15; ++Tick)
	{
		MaterialLabGameModePath::StepPhysics(World.Get());
	}
	UE_LOG(LogTemp, Display, TEXT("LABUNIFY ice phase=%d solid=%.3f collision=%d profile=%s pawn=%d"),
		static_cast<int32>(WaterState->GetPhase()), WaterState->Profile.SolidFraction,
		static_cast<int32>(WaterRoot->GetCollisionEnabled()), *WaterRoot->GetCollisionProfileName().ToString(),
		static_cast<int32>(WaterRoot->GetCollisionResponseToChannel(ECC_Pawn)));
	TestTrue(TEXT("water fully frozen (Solid, solid fraction ~1)"),
		WaterState->GetPhase() == EMaterialPhase::Solid && WaterState->Profile.SolidFraction > 0.99f);
	TestTrue(TEXT("frozen water collision profile is BlockAll"),
		WaterRoot->GetCollisionProfileName() == FName(TEXT("BlockAll")));
	TestTrue(TEXT("frozen water is a solid collider (QueryAndPhysics)"),
		WaterRoot->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
	TestTrue(TEXT("frozen water blocks the pawn (standable)"),
		WaterRoot->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabFragmentsSimulateAndVisibleTest,
	"Game.Levels.MaterialLabFragmentsSimulateAndVisible",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabFragmentsSimulateAndVisibleTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabVisibleFrag"));
	UWorld* Map = MaterialLabGameModePath::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabGameModePath::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabGameModePath::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Tree = MaterialLabGameModePath::FindTagged(World.Get(), TEXT("Tree_3"));
	if (!TestNotNull(TEXT("Tree_3 respawned body"), Tree))
	{
		return false;
	}
	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("aim setup"), MaterialLabGameModePath::AimDownAt(World.Get(), Tree, 3200.f, Pawn, PC, Loadout, Caster)))
	{
		return false;
	}
	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor());
	for (int32 Tick = 0; Tick < 60; ++Tick)
	{
		MaterialLabGameModePath::StepPhysics(World.Get());
	}

	int32 Fragments = 0;
	int32 Simulating = 0;
	int32 Visible = 0;
	int32 DynamicLeaves = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		UGeometryCollectionComponent* Gc = (*It)->FindComponentByClass<UGeometryCollectionComponent>();
		if (!Gc)
		{
			continue;
		}
		++Fragments;
		DynamicLeaves += MaterialLabGameModePath::CountDynamicLeaves(Gc);
		if (Gc->IsSimulatingPhysics())
		{
			++Simulating;
		}
		if (!(*It)->IsHidden() && !Gc->bHiddenInGame)
		{
			++Visible;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("LABVISIBLE fragments=%d simulating=%d visible=%d leaves=%d"),
		Fragments, Simulating, Visible, DynamicLeaves);
	TestTrue(TEXT("cut produced GC fragments"), Fragments > 0 && DynamicLeaves > 0);
	TestTrue(TEXT("all fragments simulate physics"), Fragments > 0 && Simulating == Fragments);
	TestTrue(TEXT("all fragments visible (not hidden)"), Fragments > 0 && Visible == Fragments);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabWaterFreezesRealBasinTest,
	"Game.Levels.MaterialLabWaterFreezesRealBasin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabWaterFreezesRealBasinTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabVisibleIce"));
	UWorld* Map = MaterialLabGameModePath::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabGameModePath::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabGameModePath::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Water = MaterialLabGameModePath::FindTagged(World.Get(), TEXT("BasinWater"));
	if (!TestNotNull(TEXT("basin water volume"), Water))
	{
		return false;
	}
	UMaterialStateComponent* WaterState = Water->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStatePresentationComponent* Presentation = Water->FindComponentByClass<UMaterialStatePresentationComponent>();
	UPrimitiveComponent* WaterRoot = Cast<UPrimitiveComponent>(Water->GetRootComponent());
	if (!TestNotNull(TEXT("water state"), WaterState) || !TestNotNull(TEXT("water presentation"), Presentation)
		|| !TestNotNull(TEXT("water root primitive"), WaterRoot))
	{
		return false;
	}
	TestTrue(TEXT("water starts Liquid"), WaterState->GetPhase() == EMaterialPhase::Liquid);

	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("aim setup"), MaterialLabGameModePath::AimDownAt(World.Get(), Water, 1000.f, Pawn, PC, Loadout, Caster)))
	{
		return false;
	}
	TestTrue(TEXT("ice aim hits the water surface"),
		MaterialLabGameModePath::AimHitIs(World.Get(), PC, Caster, Pawn, Water));

	// Real Isa cast (slot 2 = loadout index 1) on the real basin; resonance 10
	// admits up to 5 single-rune casts, one 5e5 J cast suffices at 1 kg.
	bool bAnyCast = false;
	for (int32 Attempt = 0; Attempt < 5 && WaterState->GetPhase() != EMaterialPhase::Solid; ++Attempt)
	{
		Loadout->AddSlotToChain(1);
		bAnyCast = Caster->CastAtCursor() || bAnyCast;
		for (int32 Tick = 0; Tick < 30; ++Tick)
		{
			MaterialLabGameModePath::StepPhysics(World.Get());
		}
	}
	for (int32 Tick = 0; Tick < 15; ++Tick)
	{
		MaterialLabGameModePath::StepPhysics(World.Get());
	}
	UE_LOG(LogTemp, Display, TEXT("LABVISIBLE ice cast=%d phase=%d solid=%.3f T=%.1f profile=%s frozenFx=%d"),
		bAnyCast, static_cast<int32>(WaterState->GetPhase()), WaterState->Profile.SolidFraction,
		WaterState->SurfaceTemperatureK, *WaterRoot->GetCollisionProfileName().ToString(),
		Presentation->IsFrozenEffectActive());
	TestTrue(TEXT("Isa cast accepted"), bAnyCast);
	TestTrue(TEXT("real basin fully frozen (Solid, solid fraction ~1)"),
		WaterState->GetPhase() == EMaterialPhase::Solid && WaterState->Profile.SolidFraction > 0.99f);
	TestTrue(TEXT("frozen basin collision profile is BlockAll"),
		WaterRoot->GetCollisionProfileName() == FName(TEXT("BlockAll")));
	TestTrue(TEXT("frozen basin blocks the pawn (standable)"),
		WaterRoot->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
	TestTrue(TEXT("ice visual active on the basin surface"), Presentation->IsFrozenEffectActive());
	return true;
}