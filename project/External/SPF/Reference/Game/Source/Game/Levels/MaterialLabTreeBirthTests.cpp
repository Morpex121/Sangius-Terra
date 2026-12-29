// TREE-PIE-1: tree visible+hittable at spawn (GameMode path), physical birth
// velocity of cut pieces, height law end-to-end. PIE == test path.
// Unity-blob: MaterialLabTreeBirth namespace, qualified enums, no using-directives.

#include "Misc/AutomationTest.h"

#include "MaterialLabFixture.h"
#include "MaterialLabGameMode.h"
#include "TestRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Engine/OverlapResult.h"
#include "Engine/EngineTypes.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/SliceRouter.h"
#include "MaterialLabSliceBody.h"
#include "ProceduralMeshComponent.h"

namespace MaterialLabTreeBirth
{
	constexpr float TickSeconds = 1.f / 60.f;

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

	// Transient floor (copied Floor_0 carries no collision in a test world).
	AActor* AddFloor(UWorld* World)
	{
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		AActor* Floor = World->SpawnActor<AActor>(FVector(0.f, 0.f, -50.f), FRotator::ZeroRotator);
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Floor);
		Floor->SetRootComponent(Mesh);
		Mesh->SetStaticMesh(Cube);
		Mesh->SetWorldScale3D(FVector(400.f, 400.f, 1.f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Mesh->RegisterComponent();
		Floor->SetActorLocation(FVector(0.f, 0.f, -50.f));
		return Floor;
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

	TArray<AActor*> Pieces(UWorld* World)
	{
		TArray<AActor*> Out;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if ((*It)->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
			{
				Out.Add(*It);
			}
		}
		return Out;
	}

	FVector VelocityOf(AActor* Piece)
	{
		UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Piece->GetRootComponent());
		return Root ? Root->GetPhysicsLinearVelocity() : FVector::ZeroVector;
	}

	FVector AngVelOf(AActor* Piece)
	{
		UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Piece->GetRootComponent());
		return Root ? Root->GetPhysicsAngularVelocityInRadians() : FVector::ZeroVector;
	}

	// TREE-PIE-1 phase 0 A: per-component dump (hidden / collision / mobility).
	void DumpTree(AActor* Tree, const TCHAR* Label)
	{
		if (!Tree)
		{
			return;
		}
		const FVector L = Tree->GetActorLocation();
		UE_LOG(LogTemp, Display, TEXT("TREEPIE %s actor=%s actorHidden=%d collEnabled=%d loc=(%.1f,%.1f,%.1f)"),
			Label, *Tree->GetName(), Tree->IsHidden() ? 1 : 0,
			Tree->GetActorEnableCollision() ? 1 : 0, L.X, L.Y, L.Z);
		for (UActorComponent* Comp : Tree->GetComponents())
		{
			UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp);
			UE_LOG(LogTemp, Display, TEXT("TREEPIE %s comp=%s cls=%s root=%d hiddenIG=%d vis=%d coll=%d mob=%d sim=%d"),
				Label, *Comp->GetName(), *Comp->GetClass()->GetName(), Comp == Tree->GetRootComponent() ? 1 : 0,
				Prim ? (Prim->bHiddenInGame ? 1 : 0) : -1,
				Prim ? (Prim->IsVisible() ? 1 : 0) : -1,
				Prim ? static_cast<int32>(Prim->GetCollisionEnabled()) : -1,
				Prim ? static_cast<int32>(Prim->Mobility) : -1,
				Prim ? (Prim->IsSimulatingPhysics() ? 1 : 0) : -1);
		}
	}

	// Claw at the target: pawn on the -X side, 45 deg down, camera through the trunk.
	bool SetupClaw(UWorld* World, AActor* Target, float HeightCm, float YawDeg,
		ATestRoomPlayerCharacter*& OutPawn, APlayerController*& OutPC,
		URuneLoadoutComponent*& OutLoadout, URuneCasterComponent*& OutCaster)
	{
		const FVector PawnLoc = Target->GetActorLocation() + FVector(-400.f, 0.f, HeightCm);
		OutPawn = World->SpawnActor<ATestRoomPlayerCharacter>(PawnLoc, FRotator(-45.f, YawDeg, 0.f));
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
		OutPC->SetControlRotation(FRotator(-45.f, YawDeg, 0.f));
		OutPawn->SetActorRotation(FRotator(-45.f, YawDeg, 0.f));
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

	AActor* AimHit(UWorld* World, APlayerController* PC, URuneCasterComponent* Caster, AActor* Pawn)
	{
		FVector AimLoc;
		FRotator AimRot;
		PC->GetPlayerViewPoint(AimLoc, AimRot);
		FHitResult AimHit;
		FCollisionQueryParams AimParams;
		AimParams.AddIgnoredActor(Pawn);
		World->SweepSingleByChannel(AimHit, AimLoc, AimLoc + AimRot.Vector() * Caster->TraceDistance,
			FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(60.f), AimParams);
		return AimHit.GetActor();
	}

void DumpPieceBirth(AActor* Piece, const TCHAR* Label)
{
	UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Piece->GetRootComponent());
	if (!Root)
	{
		return;
	}
	const FVector L0 = Piece->GetActorLocation();
	const FVector V0 = MaterialLabTreeBirth::VelocityOf(Piece);
	const FVector W0 = MaterialLabTreeBirth::AngVelOf(Piece);
	UE_LOG(LogTemp, Display, TEXT("TREEPIE %s birth loc=(%.2f,%.2f,%.2f) v=(%.3f,%.3f,%.3f)|%.3f w=(%.3f,%.3f,%.3f)"),
		Label, L0.X, L0.Y, L0.Z, V0.X, V0.Y, V0.Z, V0.Size(), W0.X, W0.Y, W0.Z);
}

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabTreeVisibleAndHittableAtSpawnTest,
	"Game.Levels.MaterialLabTreeVisibleAndHittableAtSpawn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabTreeVisibleAndHittableAtSpawnTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld WorldF(TEXT("TreePie1Visible"));
	UWorld* World = WorldF.Get();
	UWorld* Map = MaterialLabTreeBirth::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	MaterialLabTreeBirth::AddFloor(World);
	if (!TestTrue(TEXT("placed room copied"), MaterialLabTreeBirth::CopyRoom(World, Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabTreeBirth::StartLab(World)))
	{
		return false;
	}
	AActor* Tree = MaterialLabTreeBirth::FindTagged(World, TEXT("Tree_3"));
	if (!TestNotNull(TEXT("Tree_3 respawned body"), Tree))
	{
		return false;
	}
	MaterialLabTreeBirth::StepPhysics(World);
	MaterialLabTreeBirth::DumpTree(Tree, TEXT("T3-birth"));
	for (int32 Tick = 0; Tick < 120; ++Tick)
	{
		MaterialLabTreeBirth::StepPhysics(World);
	}
	MaterialLabTreeBirth::DumpTree(Tree, TEXT("T3-after120"));
	{
		FHitResult FloorHit;
		FCollisionQueryParams Q;
		Q.AddIgnoredActor(Tree);
		World->LineTraceSingleByChannel(FloorHit, Tree->GetActorLocation() + FVector(0, 0, 50.f),
			Tree->GetActorLocation() - FVector(0, 0, 1000.f), ECC_Visibility, Q);
		UE_LOG(LogTemp, Display, TEXT("TREEPIE floor hit=%s z=%.1f"), FloorHit.GetActor() ? *FloorHit.GetActor()->GetName() : TEXT("none"), FloorHit.ImpactPoint.Z);
		UPrimitiveComponent* R = Cast<UPrimitiveComponent>(Tree->GetRootComponent());
		UE_LOG(LogTemp, Display, TEXT("TREEPIE tree v=%s z=%.1f"), *MaterialLabTreeBirth::VelocityOf(Tree).ToCompactString(), Tree->GetActorLocation().Z);
	}
	int32 QueryAndPhysics = 0;
	int32 VisiblePrimitives = 0;
	for (UActorComponent* Comp : Tree->GetComponents())
	{
		UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Comp);
		if (!Prim)
		{
			continue;
		}
		if (Prim->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics)
		{
			++QueryAndPhysics;
		}
		if (!Prim->bHiddenInGame && Prim->IsVisible())
		{
			++VisiblePrimitives;
		}
	}
	TestEqual(TEXT("tree actor not hidden at spawn"), Tree->IsHidden(), false);
	TestTrue(TEXT("at least one component QueryAndPhysics"), QueryAndPhysics >= 1);
	TestTrue(TEXT("at least one visible primitive"), VisiblePrimitives >= 1);

	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("claw setup"), MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster)))
	{
		return false;
	}
	AActor* Hit = MaterialLabTreeBirth::AimHit(World, PC, Caster, Pawn);
	UE_LOG(LogTemp, Display, TEXT("TREEPIE aim hit=%s"), Hit ? *Hit->GetName() : TEXT("none"));
	TestTrue(TEXT("sphere sweep 60cm hits the tree (not Floor)"), Hit == Tree);
	return true;
}

// Shared: copy room, start GameMode, return Tree_3 after one settle tick.
bool MakeLab(UWorld* World, AActor*& OutTree)
{
	UWorld* Map = MaterialLabTreeBirth::LoadLabMap();
	MaterialLabTreeBirth::AddFloor(World);
	if (!Map || MaterialLabTreeBirth::CopyRoom(World, Map) <= 0 || !MaterialLabTreeBirth::StartLab(World))
	{
		return false;
	}
	OutTree = MaterialLabTreeBirth::FindTagged(World, TEXT("Tree_3"));
	return OutTree != nullptr;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabBirthVelocityPhysicalTest,
	"Game.Levels.MaterialLabBirthVelocityPhysical",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabBirthVelocityPhysicalTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld WorldF(TEXT("TreePie1Birth"));
	UWorld* World = WorldF.Get();
	AActor* Tree = nullptr;
	if (!TestTrue(TEXT("lab ready"), MakeLab(World, Tree)))
	{
		return false;
	}
	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("claw setup"), MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster)))
	{
		return false;
	}
	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor());
	TArray<AActor*> Pieces = MaterialLabTreeBirth::Pieces(World);
	// Big sides only: kerf chips are spawned inside the kerf and depenetrate.
	TArray<AActor*> Sides;
	for (AActor* P : Pieces)
	{
		UMaterialStateComponent* St = P->FindComponentByClass<UMaterialStateComponent>();
		if (St && St->MassKg > 100.f) { Sides.Add(P); }
	}
	TestTrue(TEXT("two big sides"), Sides.Num() == 2);
	TArray<FVector> Loc0;
	for (int32 i = 0; i < Sides.Num(); ++i)
	{
		Loc0.Add(Sides[i]->GetActorLocation());
		MaterialLabTreeBirth::DumpPieceBirth(Sides[i], *FString::Printf(TEXT("S%d"), i));
		TestTrue(TEXT("v_birth <= 1 m/s"), MaterialLabTreeBirth::VelocityOf(Sides[i]).Size() <= 100.f);
	}
	// Height law: lift side by h, drop, sample v just before contact.
	float PeakMs = 0.f;
	const float h = 200.f;
	{
		UPrimitiveComponent* FallRoot = Cast<UPrimitiveComponent>(Sides[0]->GetRootComponent());
		FallRoot->SetWorldLocation(FallRoot->GetComponentLocation() + FVector(0.f, 0.f, h), false, nullptr, ETeleportType::TeleportPhysics);
		FallRoot->SetPhysicsLinearVelocity(FVector::ZeroVector);
		for (int32 Tick = 0; Tick < 60; ++Tick)
		{
			MaterialLabTreeBirth::StepPhysics(World);
			PeakMs = FMath::Max(PeakMs, static_cast<float>(FMath::Abs(MaterialLabTreeBirth::VelocityOf(Sides[0]).Z)) * 0.01f);
		}
	}
	const float ExpectedMs = FMath::Sqrt(2.f * 9.81f * (h * 0.01f));
	UE_LOG(LogTemp, Display, TEXT("TREEPIE fall h=%.0fcm peakV=%.2f m/s expected=%.2f"), h, PeakMs, ExpectedMs);
	TestTrue(TEXT("fall from h: v = sqrt(2gh) +/-5%"), FMath::Abs(PeakMs - ExpectedMs) <= 0.05f * ExpectedMs);
	return true;
}

// Cut Tree_3, take the heavy side (~1050 kg), drop from h and check the
// height law: survives below h_crit, impact-fractures above it.
bool DropSideFromHeight(UWorld* World, AActor* Tree, float hCm, URuneLoadoutComponent* Loadout,
	URuneCasterComponent* Caster, float& OutMass, bool& OutFractured)
{
	Loadout->AddSlotToChain(3);
	Caster->CastAtCursor();
	AActor* Heavy = nullptr;
	for (AActor* P : MaterialLabTreeBirth::Pieces(World))
	{
		UMaterialStateComponent* St = P->FindComponentByClass<UMaterialStateComponent>();
		if (St && St->MassKg > 100.f && (!Heavy || St->MassKg > OutMass)) { Heavy = P; OutMass = St->MassKg; }
	}
	if (!Heavy) { return false; }
	UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Heavy->GetRootComponent());
	Root->SetWorldLocation(Root->GetComponentLocation() + FVector(0.f, 0.f, hCm), false, nullptr, ETeleportType::TeleportPhysics);
	Root->SetPhysicsLinearVelocity(FVector::ZeroVector);
	Root->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	MaterialLabTreeBirth::StepPhysics(World);
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		UPrimitiveComponent* R = Cast<UPrimitiveComponent>((*It)->GetRootComponent());
		if (!R || !R->IsSimulatingPhysics()) { continue; }
		const FVector V = R->GetPhysicsLinearVelocity();
		if (V.Size() < 2000.f) { continue; }
		UE_LOG(LogTemp, Display, TEXT("TREEPIE fast actor=%s v=%s z=%.1f"), *(*It)->GetName(), *V.ToCompactString(), (*It)->GetActorLocation().Z);
	}
	for (AActor* P : MaterialLabTreeBirth::Pieces(World))
	{
		UMaterialStateComponent* St = P->FindComponentByClass<UMaterialStateComponent>();
		UE_LOG(LogTemp, Display, TEXT("TREEPIE t1 m=%.1f v=%s w=%s hidden=%d"), St ? St->MassKg : -1.f,
			*MaterialLabTreeBirth::VelocityOf(P).ToCompactString(), *MaterialLabTreeBirth::AngVelOf(P).ToCompactString(), P->IsHidden() ? 1 : 0);
	}
	for (int32 Tick = 1; Tick < 90; ++Tick)
	{
		MaterialLabTreeBirth::StepPhysics(World);
	}
	URunePhysicsComponent* Ph = Heavy->FindComponentByClass<URunePhysicsComponent>();
	OutFractured = Ph ? Ph->IsImpactFractured() : Heavy->IsHidden();
	UE_LOG(LogTemp, Display, TEXT("TREEPIE heightlaw h=%.0f m=%.1fkg fractured=%d hidden=%d"), hCm, OutMass, OutFractured ? 1 : 0, Heavy->IsHidden() ? 1 : 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabHeightLawEndToEndTest,
	"Game.Levels.MaterialLabHeightLawEndToEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabHeightLawEndToEndTest::RunTest(const FString& Parameters)
{
	float Mass = 0.f;
	bool Fractured = false;
	{
		CreatureFightFixture::FWorld WorldF(TEXT("TreePie1LawLow"));
		UWorld* World = WorldF.Get();
		AActor* Tree = nullptr;
		if (!TestTrue(TEXT("lab ready"), MakeLab(World, Tree))) { return false; }
		ATestRoomPlayerCharacter* Pawn = nullptr;
		APlayerController* PC = nullptr;
		URuneLoadoutComponent* Loadout = nullptr;
		URuneCasterComponent* Caster = nullptr;
		if (!TestTrue(TEXT("claw setup"), MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster))) { return false; }
		TestTrue(TEXT("low drop ran"), DropSideFromHeight(World, Tree, 10.f, Loadout, Caster, Mass, Fractured));
		TestTrue(TEXT("side survives h=10cm (< h_crit 24.7)"), !Fractured);
	}
	bool FracturedHigh = false;
	{
		CreatureFightFixture::FWorld WorldF(TEXT("TreePie1LawHigh"));
		UWorld* World = WorldF.Get();
		AActor* Tree = nullptr;
		if (!TestTrue(TEXT("lab ready high"), MakeLab(World, Tree))) { return false; }
		ATestRoomPlayerCharacter* Pawn = nullptr;
		APlayerController* PC = nullptr;
		URuneLoadoutComponent* Loadout = nullptr;
		URuneCasterComponent* Caster = nullptr;
		if (!TestTrue(TEXT("claw setup high"), MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster))) { return false; }
		TestTrue(TEXT("high drop ran"), DropSideFromHeight(World, Tree, 100.f, Loadout, Caster, Mass, FracturedHigh));
		TestTrue(TEXT("side impact-fractures at h=100cm (> h_crit)"), FracturedHigh);
	}
	return true;
}

float PieceBaseZ(AActor* A);
// TREE-PIE-2: one cut cell. Chips by mode (0 legacy / 1 none / 2 outside contour).
struct FTreeCutCell
{
	int32 Chips = 0, Sides = 0;
	float StumpMassKg = 0.f, UpperMassKg = 0.f;
	int32 StumpSections = 0, UpperSections = 0;
	float StumpMaxBodyMs = 0.f, UpperMaxBodyMs = 0.f;
	float StumpClosingMs = 0.f, UpperClosingMs = 0.f;
	float StumpLoad = 0.f, UpperLoad = 0.f;
	int32 StumpFractured = 0, UpperFractured = 0;
	int32 StumpHidden = 0, UpperHidden = 0;
};

bool RunTreeCutCell(UWorld* World, int32 ChipMode, FTreeCutCell& R)
{
	AActor* Tree = nullptr;
	if (!MakeLab(World, Tree))
	{
		return false;
	}
	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster))
	{
		return false;
	}
	Loadout->AddSlotToChain(3);
	MaterialLabSliceBody::ChipPlacementMode() = ChipMode;
	const bool Accepted = Caster->CastAtCursor();
	MaterialLabSliceBody::ChipPlacementMode() = 0;
	if (!Accepted)
	{
		return false;
	}
	AActor* Stump = nullptr;
	AActor* Upper = nullptr;
	for (AActor* P : MaterialLabTreeBirth::Pieces(World))
	{
		UMaterialStateComponent* St = P->FindComponentByClass<UMaterialStateComponent>();
		UProceduralMeshComponent* M = Cast<UProceduralMeshComponent>(P->GetRootComponent());
		if (!St || !M)
		{
			continue;
		}
		if (St->MassKg <= 100.f)
		{
			++R.Chips;
			continue;
		}
		++R.Sides;
		if (!Stump || PieceBaseZ(P) < PieceBaseZ(Stump))
		{
			Upper = Stump;
			Stump = P;
		}
		else
		{
			Upper = P;
		}
	}
	if (!Stump || !Upper)
	{
		return false;
	}
	R.StumpMassKg = Stump->FindComponentByClass<UMaterialStateComponent>()->MassKg;
	R.UpperMassKg = Upper->FindComponentByClass<UMaterialStateComponent>()->MassKg;
	R.StumpSections = Cast<UProceduralMeshComponent>(Stump->GetRootComponent())->GetNumSections();
	R.UpperSections = Cast<UProceduralMeshComponent>(Upper->GetRootComponent())->GetNumSections();
	URunePhysicsComponent* StumpPh = Stump->FindComponentByClass<URunePhysicsComponent>();
	URunePhysicsComponent* UpperPh = Upper->FindComponentByClass<URunePhysicsComponent>();
	for (int32 Tick = 0; Tick < 120; ++Tick)
	{
		MaterialLabTreeBirth::StepPhysics(World);
		R.StumpMaxBodyMs = FMath::Max(R.StumpMaxBodyMs, static_cast<float>(MaterialLabTreeBirth::VelocityOf(Stump).Size()) * 0.01f);
		R.UpperMaxBodyMs = FMath::Max(R.UpperMaxBodyMs, static_cast<float>(MaterialLabTreeBirth::VelocityOf(Upper).Size()) * 0.01f);
		if (StumpPh)
		{
			R.StumpClosingMs = FMath::Max(R.StumpClosingMs, StumpPh->GetLastImpactSpeedMs());
			R.StumpLoad = FMath::Max(R.StumpLoad, StumpPh->GetLastImpactLoad());
		}
		if (UpperPh)
		{
			R.UpperClosingMs = FMath::Max(R.UpperClosingMs, UpperPh->GetLastImpactSpeedMs());
			R.UpperLoad = FMath::Max(R.UpperLoad, UpperPh->GetLastImpactLoad());
		}
	}
	R.StumpFractured = StumpPh && StumpPh->IsImpactFractured() ? 1 : 0;
	R.UpperFractured = UpperPh && UpperPh->IsImpactFractured() ? 1 : 0;
	R.StumpHidden = Stump->IsHidden() ? 1 : 0;
	R.UpperHidden = Upper->IsHidden() ? 1 : 0;
	return true;
}

// Stump = the piece whose bounds reach lowest (it stands on the floor).
float PieceBaseZ(AActor* A)
{
	UPrimitiveComponent* R = A ? Cast<UPrimitiveComponent>(A->GetRootComponent()) : nullptr;
	return R ? static_cast<float>(R->Bounds.GetBox().Min.Z) : 0.f;
}

void LogTreeCutCell(const TCHAR* Label, int32 Mode, const FTreeCutCell& R)
{
	UE_LOG(LogTemp, Display, TEXT("TREEPIE CELL %s mode=%d chips=%d sides=%d stump m=%.1f sec=%d bodyV=%.3f closing=%.2f load=%.1f frac=%d hid=%d | upper m=%.1f sec=%d bodyV=%.3f closing=%.2f load=%.1f frac=%d hid=%d"),
		Label, Mode, R.Chips, R.Sides,
		R.StumpMassKg, R.StumpSections, R.StumpMaxBodyMs, R.StumpClosingMs, R.StumpLoad, R.StumpFractured, R.StumpHidden,
		R.UpperMassKg, R.UpperSections, R.UpperMaxBodyMs, R.UpperClosingMs, R.UpperLoad, R.UpperFractured, R.UpperHidden);
}

// Height law from the body's own mass and the material threshold:
// load = k*m*v^2 with k = 0.5/J_per_shock, v^2 = 2 g h  ->  h_crit = thr / (2 k m g).
float HeightCritCm(float MassKg, float Threshold)
{
	const float K = 0.5f / URunePhysicsComponent::ImpactJoulesPerShockUnit;
	return Threshold / (2.f * K * MassKg * 9.81f) * 100.f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabChipPhase0ClosingSpeedTest,
	"Game.Levels.MaterialLabChipPhase0ClosingSpeed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabChipPhase0ClosingSpeedTest::RunTest(const FString& Parameters)
{
	// Discriminating measurement, no fix: A = chips as now, B = no chips, C = chips outside the contour.
	const TCHAR* Labels[3] = { TEXT("A"), TEXT("B"), TEXT("C") };
	const int32 Modes[3] = { 0, 1, 2 };
	for (int32 i = 0; i < 3; ++i)
	{
		CreatureFightFixture::FWorld WorldF(*FString::Printf(TEXT("TreePie2Cell%s"), Labels[i]));
		FTreeCutCell R;
		if (!TestTrue(*FString::Printf(TEXT("cell %s ran"), Labels[i]), RunTreeCutCell(WorldF.Get(), Modes[i], R)))
		{
			return false;
		}
		LogTreeCutCell(Labels[i], Modes[i], R);
		TestEqual(*FString::Printf(TEXT("cell %s: two sides"), Labels[i]), R.Sides, 2);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabChipClearOfPiecesTest,
	"Game.Levels.MaterialLabChipClearOfPieces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabChipClearOfPiecesTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld WorldF(TEXT("TreePie2ChipClear"));
	UWorld* World = WorldF.Get();
	AActor* Tree = nullptr;
	if (!TestTrue(TEXT("lab ready"), MakeLab(World, Tree))) { return false; }
	ATestRoomPlayerCharacter* Pawn = nullptr;
	APlayerController* PC = nullptr;
	URuneLoadoutComponent* Loadout = nullptr;
	URuneCasterComponent* Caster = nullptr;
	if (!TestTrue(TEXT("claw setup"), MaterialLabTreeBirth::SetupClaw(World, Tree, 200.f, 0.f, Pawn, PC, Loadout, Caster))) { return false; }
	Loadout->AddSlotToChain(3);
	if (!TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor())) { return false; }
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	SliceRouter::GetLastCutLedger(Ledger);
	const float s = static_cast<float>(Ledger.CellCm);
	TArray<AActor*> Pieces = MaterialLabTreeBirth::Pieces(World);
	int32 Chips = 0, Overlapping = 0;
	for (AActor* P : Pieces)
	{
		UMaterialStateComponent* St = P->FindComponentByClass<UMaterialStateComponent>();
		if (!St || St->MassKg > 100.f) { continue; }
		++Chips;
		const FVector C = P->GetActorLocation();
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Q;
		Q.AddIgnoredActor(P);
		World->OverlapMultiByChannel(Hits, C, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeBox(FVector(s * 0.5f)), Q);
		int32 Deep = 0;
		for (const FOverlapResult& H : Hits)
		{
			AActor* Other = H.GetActor();
			if (Other && Other != Tree && Other->Tags.Contains(FName(TEXT("MaterialLabSlicePiece")))) { ++Deep; }
		}
		if (Deep > 0)
		{
			++Overlapping;
			UE_LOG(LogTemp, Display, TEXT("TREEPIE CHIP OVERLAP %s at (%.1f,%.1f,%.1f) s=%.2f hits=%d"), *P->GetName(), C.X, C.Y, C.Z, s, Deep);
		}
		UE_LOG(LogTemp, Display, TEXT("TREEPIE CHIP %s c=(%.1f,%.1f,%.1f) s=%.2f overlaps=%d"), *P->GetName(), C.X, C.Y, C.Z, s, Deep);
	}
	UE_LOG(LogTemp, Display, TEXT("TREEPIE CHIP CLEAR chips=%d overlapping=%d mode=%d"), Chips, Overlapping, MaterialLabSliceBody::ChipPlacementMode());
	TestTrue(TEXT("kerf chips spawned"), Chips > 0);
	TestEqual(TEXT("no chip intersects a piece at birth"), Overlapping, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabClosingSpeedAtRestTest,
	"Game.Levels.MaterialLabClosingSpeedAtRest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabClosingSpeedAtRestTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld WorldF(TEXT("TreePie2AtRest"));
	FTreeCutCell R;
	if (!TestTrue(TEXT("cell ran"), RunTreeCutCell(WorldF.Get(), MaterialLabSliceBody::ChipPlacementMode(), R))) { return false; }
	LogTreeCutCell(TEXT("REST"), MaterialLabSliceBody::ChipPlacementMode(), R);
	TestEqual(TEXT("two sides"), R.Sides, 2);
	TestTrue(TEXT("stump body speed <= 1 m/s"), R.StumpMaxBodyMs <= 1.f);
	TestTrue(TEXT("stump closing speed <= 1 m/s"), R.StumpClosingMs <= 1.f);
	TestFalse(TEXT("stump NOT impact-fractured"), R.StumpFractured != 0);
	TestFalse(TEXT("stump not hidden"), R.StumpHidden != 0);
	return true;
}
