// SLICE-4 wiring gate: the cut trigger routes registered bodies through the
// slicer (SliceRouter), unregistered bodies keep the production GC path, the
// cut ledger is exact, and piece actors sit on their mass centroids.
// Unity-blob: SliceWiringLocal namespace, qualified names, no using-directives.

#include "Misc/AutomationTest.h"

#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"
#include "TestRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/SliceRouter.h"
#include "Runes/RuneTypes.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "GeometryCollection/GeometryCollection.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "GeometryCollection/GeometryCollectionObject.h"
#include "Materials/MaterialStateComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsProxy/GeometryCollectionPhysicsProxy.h"
#include "ProceduralMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SliceWiringLocal
{
	constexpr float TickSeconds = 1.f / 30.f;

	void StepPhysics(UWorld* World)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, TickSeconds);
		if (FPhysScene_Chaos* Scene = World->GetPhysicsScene())
		{
			const FVector Gravity(0.f, 0.f, -981.f);
			Scene->SetUpForFrame(&Gravity, TickSeconds, 0.f, 1.f, TickSeconds, 1, false);
			Scene->StartFrame();
			Scene->WaitPhysScenes();
			Scene->EndFrame();
		}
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
		for (int32 Index = 0; Index < C->Parent.Num(); Index++)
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

	TArray<AActor*> FindPieces(UWorld* World)
	{
		TArray<AActor*> Pieces;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
			{
				Pieces.Add(*It);
			}
		}
		return Pieces;
	}

	AActor* SpawnCubeBody(UWorld* World, FVector Loc, FName MaterialId)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!Cube)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(Loc, FRotator::ZeroRotator, Params);
		if (!Actor)
		{
			return nullptr;
		}
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
		Actor->SetRootComponent(Mesh);
		Mesh->SetStaticMesh(Cube);
		Mesh->RegisterComponent();
		Actor->SetActorLocation(Loc);
		return UMaterialLabFixture::AttachBody(Actor, MaterialId);
	}

	SliceGeometry::FConvexPoly MakeCubePoly(double L, FVector Center)
	{
		const double H = L * 0.5;
		SliceGeometry::FConvexPoly C;
		C.V = {
			Center + FVector(-H, -H, -H), Center + FVector(H, -H, -H),
			Center + FVector(H, H, -H), Center + FVector(-H, H, -H),
			Center + FVector(-H, -H, H), Center + FVector(H, -H, H),
			Center + FVector(H, H, H), Center + FVector(-H, H, H) };
		const int32 Tris[36] = {
			0, 2, 1, 0, 3, 2,
			4, 5, 6, 4, 6, 7,
			0, 1, 5, 0, 5, 4,
			3, 7, 6, 3, 6, 2,
			0, 4, 7, 0, 7, 3,
			1, 2, 6, 1, 6, 5 };
		for (int32 Idx : Tris)
		{
			C.I.Add(Idx);
		}
		for (int32 t = 0; t < 12; ++t)
		{
			C.TriSlot.Add(0);
		}
		return C;
	}

	// Same diagonal aim as the updated GameMode contract tests: a top-down aim
	// contacts the top face and the cut plane would miss the hull.
	bool AimDiag(UWorld* World, AActor* Target, float OffsetCm)
	{
		const FVector TargetLoc = Target->GetActorLocation();
		ATestRoomPlayerCharacter* Pawn = World->SpawnActor<ATestRoomPlayerCharacter>(
			TargetLoc + FVector(OffsetCm, 0.f, OffsetCm), FRotator(-45.f, 180.f, 0.f));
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
		PC->SetControlRotation(FRotator(-45.f, 180.f, 0.f));
		Pawn->SetActorRotation(FRotator(-45.f, 180.f, 0.f));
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
		Caster->TraceDistance = 4000.f;
		Caster->bPenetratingCast = false;
		Resonance->DebugSetStateForTesting(10.f, 0.f);
		// Bare world (no GameMode): the loadout Slots may not be BeginPlay-ready,
		// so seed the Claw chain through the test seam instead of AddSlotToChain.
		FRune ClawRune;
		ClawRune.Id = ERuneId::Claw;
		ClawRune.Magnitude = 1.f;
		Loadout->DebugSetPendingChainForTesting({ ClawRune });
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceWiringNonSliceableUsesGCTest,
	"Game.Levels.MaterialLabSliceWiring.NonSliceableUsesGC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceWiringNonSliceableUsesGCTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("SliceWiringGC"));
	const FName WoodId = UMaterialLabFixture::FirstWoodId();
	if (!TestTrue(TEXT("wood catalog id"), !WoodId.IsNone()))
	{
		return false;
	}
	AActor* Body = SliceWiringLocal::SpawnCubeBody(World.Get(), FVector(0.f, 0.f, 300.f), WoodId);
	if (!TestNotNull(TEXT("unregistered wood body"), Body))
	{
		return false;
	}
	if (!TestTrue(TEXT("aim setup"), SliceWiringLocal::AimDiag(World.Get(), Body, 400.f)))
	{
		return false;
	}
	ATestRoomPlayerCharacter* Pawn = nullptr;
	for (TActorIterator<ATestRoomPlayerCharacter> It(World.Get()); It; ++It)
	{
		Pawn = *It;
		break;
	}
	URuneCasterComponent* Caster = Pawn ? Pawn->FindComponentByClass<URuneCasterComponent>() : nullptr;
	if (!TestNotNull(TEXT("caster found"), Caster))
	{
		return false;
	}
	TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor());
	for (int32 Tick = 0; Tick < 60; ++Tick)
	{
		SliceWiringLocal::StepPhysics(World.Get());
	}
	int32 DynamicFragments = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (UGeometryCollectionComponent* Gc = (*It)->FindComponentByClass<UGeometryCollectionComponent>())
		{
			DynamicFragments += SliceWiringLocal::CountDynamicLeaves(Gc);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SLICE4 wiring GC dynamicFragments=%d pieces=%d"),
		DynamicFragments, SliceWiringLocal::FindPieces(World.Get()).Num());
	TestTrue(TEXT("unregistered body keeps GC path (dynamicFragments > 0)"), DynamicFragments > 0);
	TestEqual(TEXT("no slice pieces for unregistered body"), SliceWiringLocal::FindPieces(World.Get()).Num(), 0);
	TestTrue(TEXT("GC source retired (hidden)"), Body->IsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceWiringSliceLedgerExactTest,
	"Game.Levels.MaterialLabSliceWiring.SliceLedgerExact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceWiringSliceLedgerExactTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("SliceWiringLedger"));
	const FName StoneId = UMaterialLabFixture::FirstStoneId();
	if (!TestTrue(TEXT("stone catalog id"), !StoneId.IsNone()))
	{
		return false;
	}
	const FVector Loc(0.f, 0.f, 200.f);
	AActor* Body = SliceWiringLocal::SpawnCubeBody(World.Get(), Loc, StoneId);
	if (!TestNotNull(TEXT("registered stone body"), Body))
	{
		return false;
	}
	UMaterialStateComponent* State = Body->FindComponentByClass<UMaterialStateComponent>();
	if (!TestNotNull(TEXT("material state"), State))
	{
		return false;
	}
	State->Profile.InternalEnergy_J = 1.e6f;
	SliceRouter::RegisterSliceable(Body);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice succeeded"), SliceRouter::TrySlice(Body, Loc, FVector(0, 0, 1), 1.f, &Ledger)))
	{
		return false;
	}
	const double Rho = State->Profile.Density_kgm3;
	// Engine BasicShapes/Cube is 200cm a side (Vsrc=8e6 cm^3 proven in run2 log).
	TestTrue(TEXT("m_src = rho * 8m^3 (+/-1%)"), FMath::Abs(Ledger.MSrcKg - 8.0 * Rho) <= 0.08 * Rho);
	TestTrue(TEXT("m_pieces + m_kerf = m_src (+/-0.01%)"),
		FMath::Abs(Ledger.MPiecesKg + Ledger.MKerfKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("m_pieces + m_chips + m_dust = m_src (+/-0.01%)"),
		FMath::Abs(Ledger.MSumKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("E_pieces + E_kerf = E_src (+/-0.1%)"),
		FMath::Abs(Ledger.EPiecesJ + Ledger.EKerfJ - Ledger.ESrcJ) <= 1.e-3 * Ledger.ESrcJ);
	TestTrue(TEXT("chips bounded 1..8"), Ledger.ChipCount >= 1 && Ledger.ChipCount <= 8);

	const TArray<AActor*> Pieces = SliceWiringLocal::FindPieces(World.Get());
	TestEqual(TEXT("pieces = 2 halves + chips"), Pieces.Num(), 2 + Ledger.ChipCount);
	TestTrue(TEXT("pieces per source <= 12"), Pieces.Num() <= 12);
	int32 Halves = 0;
	double MassSum = 0.0;
	FVector MassMoment = FVector::ZeroVector;
	for (AActor* Piece : Pieces)
	{
		const UMaterialStateComponent* PieceState = Piece->FindComponentByClass<UMaterialStateComponent>();
		if (!PieceState)
		{
			continue;
		}
		MassSum += PieceState->MassKg;
		MassMoment += PieceState->MassKg * Piece->GetActorLocation();
		if (PieceState->MassKg > 0.1 * Ledger.MSrcKg)
		{
			++Halves;
		}
	}
	TestEqual(TEXT("two halves"), Halves, 2);
	TestTrue(TEXT("spawned mass + dust = m_src (+/-0.01%)"),
		FMath::Abs(MassSum + Ledger.MDustKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	// Mass centroid closes: pieces at their COMs + ledger dust at the cut point.
	const FVector ExpectedMoment = Ledger.MSrcKg * Ledger.CSrc;
	const FVector Residual = MassMoment + Ledger.MDustKg * Loc - ExpectedMoment;
	UE_LOG(LogTemp, Display, TEXT("SLICE4 wiring ledger m_src=%.3f m_sum=%.3f E_src=%.1f chips=%d residual=(%.3f,%.3f,%.3f)"),
		Ledger.MSrcKg, MassSum + Ledger.MDustKg, Ledger.ESrcJ, Ledger.ChipCount,
		Residual.X, Residual.Y, Residual.Z);
	TestTrue(TEXT("mass centroid closes (|residual| <= 0.5cm * m_src)"),
		Residual.Size() <= 0.5 * Ledger.MSrcKg);
	TestTrue(TEXT("source retired (hidden)"), Body->IsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceWiringPiecesRebasedTest,
	"Game.Levels.MaterialLabSliceWiring.PiecesRebased",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceWiringPiecesRebasedTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("SliceWiringRebase"));
	const FName StoneId = UMaterialLabFixture::FirstStoneId();
	if (!TestTrue(TEXT("stone catalog id"), !StoneId.IsNone()))
	{
		return false;
	}
	const FVector Loc(0.f, 0.f, 200.f);
	AActor* Body = SliceWiringLocal::SpawnCubeBody(World.Get(), Loc, StoneId);
	if (!TestNotNull(TEXT("registered stone body"), Body))
	{
		return false;
	}
	UMaterialStateComponent* State = Body->FindComponentByClass<UMaterialStateComponent>();
	if (!TestNotNull(TEXT("material state"), State))
	{
		return false;
	}
	SliceRouter::RegisterSliceable(Body);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice succeeded"), SliceRouter::TrySlice(Body, Loc, FVector(0, 0, 1), 1.f, &Ledger)))
	{
		return false;
	}
	// Expected half centroids: same clipper + same uniform field on the known
	// 200cm engine cube.
	const SliceGeometry::FConvexPoly Cube = SliceWiringLocal::MakeCubePoly(200.0, Loc);
	SliceGeometry::FConvexPoly A, B;
	TArray<FVector> Cap;
	const float Kerf = static_cast<float>(SliceField::KerfWidthCm(1.f));
	if (!TestTrue(TEXT("reference clip ok"), SliceGeometry::ClipByPlane(Cube, Loc, FVector(0, 0, 1), Kerf, A, B, Cap)))
	{
		return false;
	}
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = StoneId;
	E.Fraction = 1.f;
	E.Rho = State->Profile.Density_kgm3;
	E.Cp = State->Profile.HeatCapacity_JkgK;
	Field.Entries.Add(E);
	SliceField::FMassProps PA, PB;
	if (!TestTrue(TEXT("props A"), SliceField::ComputeMassProps(A, Field, PA))
		|| !TestTrue(TEXT("props B"), SliceField::ComputeMassProps(B, Field, PB)))
	{
		return false;
	}
	int32 Checked = 0;
	for (AActor* Piece : SliceWiringLocal::FindPieces(World.Get()))
	{
		const UMaterialStateComponent* PieceState = Piece->FindComponentByClass<UMaterialStateComponent>();
		if (!PieceState || PieceState->MassKg <= 0.1 * Ledger.MSrcKg)
		{
			continue;
		}
		const FVector LocP = Piece->GetActorLocation();
		const double Dist = FMath::Min((LocP - PA.CGeo).Size(), (LocP - PB.CGeo).Size());
		UE_LOG(LogTemp, Display, TEXT("SLICE4 wiring rebase loc=(%.2f,%.2f,%.2f) dist=%.4fcm"),
			LocP.X, LocP.Y, LocP.Z, Dist);
		TestTrue(TEXT("ActorLocation == Centroid +/-0.1cm"), Dist <= 0.1);
		UProceduralMeshComponent* Mesh = Cast<UProceduralMeshComponent>(Piece->GetRootComponent());
		TestTrue(TEXT("half simulates"), Mesh && Mesh->IsSimulatingPhysics());
		++Checked;
	}
	TestEqual(TEXT("both halves checked"), Checked, 2);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS