// LOG-44 debris inheritance (owner playtest): fractured objects scattered into
// debris that lost the target's properties (temperature/phase/charge/material)
// because the carrier spawned with nominal Stone and the fracture snapshot was
// built from that nominal profile. SpawnFractureDebris now copies the target's
// LIVE physics state (InheritThermalState) and material-state profile before the
// scatter. This pins the inheritance through the production spawn path while
// keeping the green mesh-inheritance contract (ReworkDebrisUsesSourceMesh).
// Unity discipline (AGENTS §3): unique test class name, no file-scope
// using-directives, no shared helper names.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/FractureGC.h"
#include "Engine/World.h"
#include "Physics/EMNetworkSubsystem.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDebrisInheritsTargetStateTest,
    "Game.Levels.DebrisInheritsTargetState",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDebrisInheritsTargetStateTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("DebrisInheritState"));
    APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GameMode)) { return false; }
    GameMode->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GameMode->IsRoomBuilt())) { return false; }
    // Fixture setup, not an assert weakening: FWorld's constructor BeginPlay runs
    // BEFORE any GameMode exists, so bBegunPlay stays false and FinishSpawning
    // would skip the debris carrier's BeginPlay (which creates PhysicsComp via
    // AddToActor). StartPlay is the production sequence (PIE runs it before any
    // cast): it sets HasBegunPlay so SpawnFractureDebris' deferred spawn runs
    // BeginPlay exactly as in game, and the inheritance path under test is the
    // real one.
    GameMode->StartPlay();
    if (!TestTrue(TEXT("world has begun play (production spawn sequence)"),
        World.Get()->HasBegunPlay()))
    {
        return false;
    }

    AActor* Target = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Stone")))) { Target = Prop; break; }
    }
    if (!TestNotNull(TEXT("stone mesh prop present"), Target)) { return false; }
    URunePhysicsComponent* TargetPhys = Target->FindComponentByClass<URunePhysicsComponent>();
    UStaticMeshComponent* TargetMesh = Target->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("target carries rune physics"), TargetPhys) ||
        !TestNotNull(TEXT("target has static mesh"), TargetMesh))
    {
        return false;
    }
    UStaticMesh* SourceMesh = TargetMesh->GetStaticMesh();
    if (!TestNotNull(TEXT("target source mesh loaded"), SourceMesh)) { return false; }

    // Heat the TARGET through the production cast path. Solo Fehu adds
    // temperature but never requests thermal shock (only the Fehu<->Isa pair
    // family does), so the stone heats without fracturing mid-setup.
    FRune Fehu; Fehu.Id = ERuneId::Fehu; Fehu.Magnitude = 1.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Target->GetActorLocation();
    for (int32 i = 0; i < 20 && TargetPhys->GetTemperature() <= 300.f; ++i)
    {
        URuneMatrix::CastChainAtActorDetailed(Target, {Fehu}, Ctx);
    }
    const float TargetTemp = TargetPhys->GetTemperature();
    const EMaterialType TargetMat = TargetPhys->GetProfile().Material;
    if (!TestTrue(TEXT("Fehu casts heat the target above 300 K"), TargetTemp > 300.f)) { return false; }
    auto* Grid=World.Get()->GetSubsystem<UEMNetworkSubsystem>();
    if (!TestNotNull(TEXT("voxel grid"),Grid)) return false;
    Grid->RestoreNodeCharge(Target,-.25f);

    ARuneVoxelBlock* Debris = ARuneVoxelBlock::SpawnFractureDebris(Target, World.Get());
    if (!TestNotNull(TEXT("fracture debris spawned"), Debris)) { return false; }
    TestEqual(TEXT("voxel source releases charge"),Grid->GetNodeCharge(Target),0.f);
    TestEqual(TEXT("voxel carrier receives signed charge"),Grid->GetNodeCharge(Debris),-.25f);

    // B02-V regression guard: inheritance asserts alone were green before the
    // presentation wiring existed; pin the component's presence on the carrier.
    if (!TestNotNull(TEXT("voxel debris carries material-state presentation"),
        Debris->FindComponentByClass<UMaterialStatePresentationComponent>()))
    {
        return false;
    }

    // Mesh inheritance contract stays green (ReworkDebrisUsesSourceMesh).
    TestEqual(TEXT("debris cell uses target mesh"), Debris->GetDebrisCellMesh(0), SourceMesh);

    URunePhysicsComponent* DebrisPhys = Debris->GetDebrisPhysics();
    if (!TestNotNull(TEXT("debris physics"), DebrisPhys)) { return false; }
    TestTrue(TEXT("debris inherits target temperature"),
        FMath::IsNearlyEqual(DebrisPhys->GetTemperature(), TargetTemp, 0.5f));
    TestEqual(TEXT("debris inherits target material"), DebrisPhys->GetProfile().Material, TargetMat);
    TestTrue(TEXT("debris temperature is hot (not nominal 293)"), DebrisPhys->GetTemperature() > 300.f);

    // Material-state phase/enthalpy copy: the debris carries the target's
    // FMaterialProfile, so Phase and Temperature_K persist on the fragments.
    UMaterialStateComponent* TargetMatState = Target->FindComponentByClass<UMaterialStateComponent>();
    if (TestNotNull(TEXT("target carries material state"), TargetMatState))
    {
        UMaterialStateComponent* DebrisMatState = Debris->FindComponentByClass<UMaterialStateComponent>();
        if (TestNotNull(TEXT("debris carries copied material state"), DebrisMatState))
        {
            TestEqual(TEXT("debris material phase matches target"),
                DebrisMatState->GetPhase(), TargetMatState->GetPhase());
            TestTrue(TEXT("debris material temperature matches target"),
                FMath::IsNearlyEqual(DebrisMatState->Profile.Temperature_K,
                    TargetMatState->Profile.Temperature_K, 0.5f));
        }
    }
    return true;
}

// FIX-C (owner playtest: "деревья распадаются на воксели, которые не горят"):
// wood debris must inherit the SOURCE material class and stay flammable, then
// ignite once heated to WoodIgnitionTemperatureK (450K). The carrier used to spawn
// with a blanket Stone profile, so wood shards heated slower (~426K) and never
// reached ignition. Pins the material-correct debris path through SpawnFractureDebris.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDebrisWoodFlammableTest,
    "Game.Levels.DebrisWoodFlammable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDebrisWoodFlammableTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("DebrisWoodFlammable"));
    APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GameMode)) { return false; }
    GameMode->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GameMode->IsRoomBuilt())) { return false; }
    GameMode->StartPlay();

    AActor* Target = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Log")))) { Target = Prop; break; }
    }
    if (!TestNotNull(TEXT("wood log prop present"), Target)) { return false; }
    URunePhysicsComponent* TargetPhys = Target->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("log carries rune physics"), TargetPhys)) { return false; }
    if (!TestEqual(TEXT("log is Wood"), TargetPhys->GetProfile().Material, EMaterialType::Wood)) { return false; }

    ARuneVoxelBlock* Debris = ARuneVoxelBlock::SpawnFractureDebris(Target, World.Get());
    if (!TestNotNull(TEXT("wood fracture debris spawned"), Debris)) { return false; }
    URunePhysicsComponent* DebrisPhys = Debris->GetDebrisPhysics();
    if (!TestNotNull(TEXT("debris physics"), DebrisPhys)) { return false; }
    TestEqual(TEXT("wood debris inherits Wood material (not Stone)"),
        DebrisPhys->GetProfile().Material, EMaterialType::Wood);
    if (!TestNotNull(TEXT("wood debris carries material-state presentation"),
        Debris->FindComponentByClass<UMaterialStatePresentationComponent>()))
    {
        return false;
    }

    UMaterialStateComponent* DebrisMat = Debris->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("debris carries material state"), DebrisMat)) { return false; }
    TestTrue(TEXT("wood debris is flammable"), DebrisMat->Profile.bIsFlammable);
    TestTrue(TEXT("wood debris has fuel"), DebrisMat->RemainingFuelSeconds > 0.f);

    // Heat the debris through the production cast path until above ignition, then
    // run the contact/reaction state machine: a flammable Wood body at >=450K ignites.
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();
    if (!TestNotNull(TEXT("contact reactions"), Reactions)) { return false; }
    FRune Fehu; Fehu.Id = ERuneId::Fehu; Fehu.Magnitude = 2.f;
    FRuneCastContext Ctx; Ctx.CastDirection = FVector(0, 1, 0); Ctx.HitPosition = Debris->GetActorLocation();
    for (int32 i = 0; i < 12 && DebrisMat->Profile.Temperature_K < 460.f; ++i)
    {
        URuneMatrix::CastChainAtActorDetailed(Debris, {Fehu}, Ctx);
    }
    TestTrue(TEXT("Fehu heats wood debris above ignition (450K)"),
        DebrisMat->Profile.Temperature_K >= 450.f);
    Reactions->ProcessContacts();
    TestTrue(TEXT("heated wood debris ignites (burns)"), DebrisMat->bIsBurning);
    return true;
}

// B02-V regression guard, GC path: FractureGCProductionFracture must wire
// UMaterialStatePresentationComponent onto Result.FragmentActor (the carrier),
// same contract as the voxel path pinned above. RequestedPieces=4 matches the
// production callers (RuneCasterComponent / RunePhysicsComponent).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDebrisGcPresentationWiredTest,
    "Game.Levels.DebrisGcPresentationWired",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDebrisGcPresentationWiredTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("DebrisGcPresentation"));
    APlayRoomGameMode* GameMode = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GameMode)) { return false; }
    GameMode->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GameMode->IsRoomBuilt())) { return false; }
    GameMode->StartPlay();

    AActor* Target = nullptr;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_Stone")))) { Target = Prop; break; }
    }
    if (!TestNotNull(TEXT("stone mesh prop present"), Target)) { return false; }

    auto* Grid=World.Get()->GetSubsystem<UEMNetworkSubsystem>();
    if (!TestNotNull(TEXT("GC grid"),Grid)) return false;
    Grid->RestoreNodeCharge(Target,.375f);
    FractureGC::FRuneGcCutResult Cut;
    const int32 Spawned = FractureGC::FractureGCProductionFracture(
        Target, Target->GetActorLocation(), FVector(0, 1, 0), 4, &Cut);
    if (!TestTrue(TEXT("GC production fracture spawned"), Spawned > 0)) { return false; }
    if (!TestNotNull(TEXT("GC fragment actor"), Cut.FragmentActor)) { return false; }
    TestEqual(TEXT("GC source releases charge"),Grid->GetNodeCharge(Target),0.f);
    TestEqual(TEXT("GC cluster owns one charge"),Grid->GetNodeCharge(Cut.FragmentActor),.375f);
    Grid->RetireFracturedNode(Target,Cut.FragmentActor);
    TestEqual(TEXT("replay does not duplicate charge"),Grid->GetNodeCharge(Cut.FragmentActor),.375f);
    TestNotNull(TEXT("GC fragment carries material-state presentation"),
        Cut.FragmentActor->FindComponentByClass<UMaterialStatePresentationComponent>());
    return true;
}
