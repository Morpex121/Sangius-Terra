// LAB-REBUILD gate: the owner-placed L_MaterialLab actors ARE the physics bodies.
// Each test copies the REAL placed StaticMeshActors (template spawn keeps mesh,
// tags, collision) into a live ticking world, then runs the production GameMode.
// Unity-blob: MaterialLabRebuild* prefixes, qualified enums, no using-directives.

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
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"

namespace MaterialLabRebuild
{
	constexpr float TickSeconds = 1.f / 30.f;

	void Step(UWorld* World)
	{
		++GFrameCounter;
		World->Tick(LEVELTICK_All, TickSeconds);
	}

	// Fixture worlds do not reliably tick physics/components (FluidGameplayTests
	// idiom): drive the Chaos frame and buoyancy explicitly each substep.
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

	// LAB-NOHANG: dynamic leaf bodies inside one GC component (TreeRealCountDynamicLeaves idiom).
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabRebuildMetalRestsOnPodiumTest,
	"Game.Levels.MaterialLabRebuildMetalRestsOnPodium",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabRebuildMetalRestsOnPodiumTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabRebuildRest"));
	UWorld* Map = MaterialLabRebuild::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabRebuild::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabRebuild::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Copper = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Metal_Cu"));
	AActor* Iron = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Metal_Fe"));
	AActor* Podium = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Podium"));
	if (!TestNotNull(TEXT("Metal_Cu placed"), Copper) || !TestNotNull(TEXT("Metal_Fe placed"), Iron)
		|| !TestNotNull(TEXT("Podium placed"), Podium))
	{
		return false;
	}

	for (int32 Tick = 0; Tick < 90; ++Tick)
	{
		MaterialLabRebuild::StepPhysics(World.Get());
	}

	// Podium top Z=20, 60 cm cube -> rest center Z=50.
	const FVector CuLoc = Copper->GetActorLocation();
	UPrimitiveComponent* CuRoot = Cast<UPrimitiveComponent>(Copper->GetRootComponent());
	UE_LOG(LogTemp, Display, TEXT("LABREBUILD Rest Cu=(%.1f,%.1f,%.1f) sim=%d mob=%d podium=(%.1f,%.1f,%.1f) pscale=(%.2f,%.2f,%.2f)"),
		CuLoc.X, CuLoc.Y, CuLoc.Z,
		CuRoot ? CuRoot->IsSimulatingPhysics() : false,
		CuRoot ? static_cast<int32>(CuRoot->Mobility) : -1,
		Podium->GetActorLocation().X, Podium->GetActorLocation().Y, Podium->GetActorLocation().Z,
		Podium->GetActorScale3D().X, Podium->GetActorScale3D().Y, Podium->GetActorScale3D().Z);
	TestTrue(TEXT("copper rests on podium top (Z~50)"), FMath::Abs(CuLoc.Z - 50.f) < 5.f);
	TestTrue(TEXT("copper stays at its podium XY"), FVector::Dist2D(CuLoc, FVector(-40.f, 500.f, 0.f)) < 10.f);
	TestFalse(TEXT("resting copper visible"), Copper->IsHidden());
	TestNotNull(TEXT("copper is a body (MaterialState)"), Copper->FindComponentByClass<UMaterialStateComponent>());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabRebuildMetalMeltsNotShatterTest,
	"Game.Levels.MaterialLabRebuildMetalMeltsNotShatter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabRebuildMetalMeltsNotShatterTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabRebuildMelt"));
	UWorld* Map = MaterialLabRebuild::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabRebuild::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabRebuild::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Copper = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Metal_Cu"));
	AActor* Iron = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Metal_Fe"));
	if (!TestNotNull(TEXT("Metal_Cu placed"), Copper) || !TestNotNull(TEXT("Metal_Fe placed"), Iron))
	{
		return false;
	}
	UMaterialStateComponent* CopperState = Copper->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* IronState = Iron->FindComponentByClass<UMaterialStateComponent>();
	if (!TestNotNull(TEXT("copper state"), CopperState) || !TestNotNull(TEXT("iron state"), IronState))
	{
		return false;
	}

	for (int32 Tick = 0; Tick < 60 * 30; ++Tick)
	{
		MaterialLabRebuild::StepPhysics(World.Get());
		if (CopperState->GetPhase() == EMaterialPhase::Liquid)
		{
			break;
		}
	}

	UE_LOG(LogTemp, Display, TEXT("LABREBUILD Melt CuPhase=%d CuT=%.1f FePhase=%d FeT=%.1f CuZ=%.1f"),
		static_cast<int32>(CopperState->GetPhase()), CopperState->SurfaceTemperatureK,
		static_cast<int32>(IronState->GetPhase()), IronState->SurfaceTemperatureK,
		Copper->GetActorLocation().Z);
	TestTrue(TEXT("copper reaches Liquid on the podium pad"), CopperState->GetPhase() == EMaterialPhase::Liquid);
	TestFalse(TEXT("liquid copper NOT hidden (no thermal shatter)"), Copper->IsHidden());
	TestTrue(TEXT("iron stays Solid"), IronState->GetPhase() == EMaterialPhase::Solid);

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
	TestEqual(TEXT("no copper GC fragments (metals non-fracturable)"), CopperFragments, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabRebuildTreeCutVisibleDebrisTest,
	"Game.Levels.MaterialLabRebuildTreeCutVisibleDebris",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabRebuildTreeCutVisibleDebrisTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabRebuildCut"));
	UWorld* Map = MaterialLabRebuild::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabRebuild::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabRebuild::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Tree = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Tree_3"));
	if (!TestNotNull(TEXT("Tree_3 placed"), Tree))
	{
		return false;
	}
	TestNotNull(TEXT("tree is a body (MaterialState)"), Tree->FindComponentByClass<UMaterialStateComponent>());
	const FVector TreeLoc = Tree->GetActorLocation();

	// LiveCut idiom: pawn above the target, camera straight down, claw+Q cut.
	ATestRoomPlayerCharacter* Pawn = World.Get()->SpawnActor<ATestRoomPlayerCharacter>(
		TreeLoc + FVector(0.f, 0.f, 3200.f), FRotator::ZeroRotator);
	APlayerController* PC = World.Get()->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("pawn"), Pawn) || !TestNotNull(TEXT("controller"), PC))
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
	if (!TestNotNull(TEXT("loadout"), Loadout) || !TestNotNull(TEXT("caster"), Caster)
		|| !TestNotNull(TEXT("resonance"), Resonance))
	{
		return false;
	}
	// LAB-NOHANG: pawn stands 3200cm above the trunk-carrier CENTER; 1000cm trace
	// ended above the carrier top (RUNECAST-ABORT nohit, run-20261130-170809).
	Caster->TraceDistance = 4000.f;
	Caster->bPenetratingCast = false;
	Resonance->DebugSetStateForTesting(10.f, 0.f);

	// LAB-STABLE: mirror the caster's own aim (RuneCasterComponent.cpp: sphere sweep
	// 60cm, ECC_Visibility, pawn ignored) - the claw must land on the tree, not Floor.
	FVector AimLoc;
	FRotator AimRot;
	PC->GetPlayerViewPoint(AimLoc, AimRot);
	FHitResult AimHit;
	FCollisionQueryParams AimParams;
	AimParams.AddIgnoredActor(Pawn);
	World.Get()->SweepSingleByChannel(AimHit, AimLoc, AimLoc + AimRot.Vector() * Caster->TraceDistance,
		FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(60.f), AimParams);
	UE_LOG(LogTemp, Display, TEXT("LABSTABLE aim hit=%s tree=%s"),
		AimHit.GetActor() ? *AimHit.GetActor()->GetName() : TEXT("none"), *Tree->GetName());
	TestTrue(TEXT("claw hits the tree (not Floor)"), AimHit.GetActor() == Tree);

	TSet<AActor*> ExistingActors;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		ExistingActors.Add(*It);
	}

	Loadout->AddSlotToChain(3);
	TestTrue(TEXT("cut cast accepted"), Caster->CastAtCursor());

	// LAB-NOHANG: 60 solver frames so the deferred crumble fires and proxies exist.
	for (int32 Tick = 0; Tick < 60; ++Tick)
	{
		MaterialLabRebuild::StepPhysics(World.Get());
	}

	TestTrue(TEXT("cut tree retired (hidden source)"), IsValid(Tree) && Tree->IsHidden());
	int32 DynamicFragments = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (UGeometryCollectionComponent* Gc = (*It)->FindComponentByClass<UGeometryCollectionComponent>())
		{
			DynamicFragments += MaterialLabRebuild::CountDynamicLeaves(Gc);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("LABNOHANG dynamicFragments=%d"), DynamicFragments);
	TestTrue(TEXT("crumble bounded: dynamic fragments < 1000 (no PIE hang)"), DynamicFragments < 1000);
	int32 DebrisCount = 0;
	int32 VisibleDebris = 0;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || ExistingActors.Contains(Actor) || Actor == Pawn || Actor == PC)
		{
			continue;
		}
		if (Actor->FindComponentByClass<UMaterialStatePresentationComponent>())
		{
			++DebrisCount;
			if (!Actor->IsHidden())
			{
				++VisibleDebris;
			}
		}
	}
	TestTrue(TEXT("cut produced debris"), DebrisCount > 0);
	TestTrue(TEXT("debris is VISIBLE (no hidden proxy)"), VisibleDebris > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabRebuildWoodFloatsStoneSinksTest,
	"Game.Levels.MaterialLabRebuildWoodFloatsStoneSinks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabRebuildWoodFloatsStoneSinksTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabRebuildFloat"));
	UWorld* Map = MaterialLabRebuild::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabRebuild::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabRebuild::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Wood = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Wood_Float"));
	AActor* Stone = MaterialLabRebuild::FindTagged(World.Get(), TEXT("Stone_Sink"));
	AActor* Water = MaterialLabRebuild::FindTagged(World.Get(), TEXT("BasinWater"));
	if (!TestNotNull(TEXT("Wood_Float placed"), Wood) || !TestNotNull(TEXT("Stone_Sink placed"), Stone)
		|| !TestNotNull(TEXT("basin water volume"), Water))
	{
		return false;
	}
	URuneBuoyancyComponent* WoodBuoy = Wood->FindComponentByClass<URuneBuoyancyComponent>();
	URuneBuoyancyComponent* StoneBuoy = Stone->FindComponentByClass<URuneBuoyancyComponent>();
	if (!TestNotNull(TEXT("wood buoyancy"), WoodBuoy) || !TestNotNull(TEXT("stone buoyancy"), StoneBuoy))
	{
		return false;
	}

	for (int32 Tick = 0; Tick < 150; ++Tick)
	{
		WoodBuoy->StepBuoyancy(MaterialLabRebuild::TickSeconds);
		StoneBuoy->StepBuoyancy(MaterialLabRebuild::TickSeconds);
		MaterialLabRebuild::StepPhysics(World.Get());
	}

	const float WoodZ = Wood->GetActorLocation().Z;
	const float StoneZ = Stone->GetActorLocation().Z;
	UE_LOG(LogTemp, Display, TEXT("LABREBUILD Float WoodZ=%.1f StoneZ=%.1f woodInWater=%d stoneInWater=%d woodSim=%d stoneSim=%d"),
		WoodZ, StoneZ, WoodBuoy->IsInWater(), StoneBuoy->IsInWater(),
		Cast<UPrimitiveComponent>(Wood->GetRootComponent())->IsSimulatingPhysics(),
		Cast<UPrimitiveComponent>(Stone->GetRootComponent())->IsSimulatingPhysics());
	// Water surface Z=100, basin floor top Z=20. Wood (600) floats near the
	// surface; stone (2600) settles on the floor.
	TestTrue(TEXT("stone simulates physics"), Cast<UPrimitiveComponent>(Stone->GetRootComponent())->IsSimulatingPhysics());
	TestTrue(TEXT("wood floats above stone"), WoodZ > StoneZ + 5.f);
	TestTrue(TEXT("stone sunk below water surface"), StoneZ < 100.f);
	TestTrue(TEXT("wood not resting on basin floor"), WoodZ > 70.f);
	TestFalse(TEXT("floating wood visible"), Wood->IsHidden());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabRebuildWaterFreezesTest,
	"Game.Levels.MaterialLabRebuildWaterFreezes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabRebuildWaterFreezesTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabRebuildFreeze"));
	UWorld* Map = MaterialLabRebuild::LoadLabMap();
	if (!TestNotNull(TEXT("L_MaterialLab map loaded"), Map))
	{
		return false;
	}
	if (!TestTrue(TEXT("placed room copied"), MaterialLabRebuild::CopyRoom(World.Get(), Map) > 0)
		|| !TestNotNull(TEXT("GameMode started"), MaterialLabRebuild::StartLab(World.Get())))
	{
		return false;
	}

	AActor* Water = MaterialLabRebuild::FindTagged(World.Get(), TEXT("BasinWater"));
	if (!TestNotNull(TEXT("basin water volume"), Water))
	{
		return false;
	}
	UMaterialStateComponent* WaterState = Water->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStatePresentationComponent* Presentation = Water->FindComponentByClass<UMaterialStatePresentationComponent>();
	if (!TestNotNull(TEXT("water is a MaterialState body"), WaterState)
		|| !TestNotNull(TEXT("water presentation"), Presentation))
	{
		return false;
	}
	TestTrue(TEXT("water starts Liquid"), WaterState->GetPhase() == EMaterialPhase::Liquid);

	// Isa enthalpy path (LOG-44 F1): cold energy -> solid fraction -> SetFrozen.
	// Drive by Phase: catalog Water ships SolidFraction=1 while Phase=Liquid,
	// so a SolidFraction-only loop condition would skip cooling entirely.
	const float MassKg = FMath::Max(1.f, WaterState->MassKg);
	for (int32 Tick = 0; Tick < 240
		&& !(WaterState->GetPhase() == EMaterialPhase::Solid && WaterState->Profile.SolidFraction > 0.99f); ++Tick)
	{
		WaterState->Profile.AddHeatEnergy(-MassKg * 20000.f, MassKg);
		Presentation->RefreshState();
	}
	UE_LOG(LogTemp, Display, TEXT("LABSTABLE WaterFreezes phase=%d solid=%.3f T=%.1f frozenFx=%d fluid=%d"),
		static_cast<int32>(WaterState->GetPhase()), WaterState->Profile.SolidFraction,
		WaterState->SurfaceTemperatureK, Presentation->IsFrozenEffectActive(), Presentation->IsFluidActive());
	TestTrue(TEXT("water fully frozen (Solid, solid fraction ~1)"),
		WaterState->GetPhase() == EMaterialPhase::Solid && WaterState->Profile.SolidFraction > 0.99f);
	TestTrue(TEXT("frozen water stops flowing"), !Presentation->IsFluidActive());
	return true;
}