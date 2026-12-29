// LOG-44 addendum: the playroom pool and the player-level water target must show
// the imported Water Materials lake surface (M_Lake, living waves), so freezing
// with Isa reads as partial ice on a real water surface instead of a bare cube.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Materials/MaterialInterface.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRoomWaterAssetSurfaceTest,
    "Game.Levels.WaterPoolSurfaceMaterial",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayRoomWaterAssetSurfaceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterAsset"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    if (!TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }

    // The pool water piece carries the imported swamp-water PBR on slot 0.
    AActor* WaterActor = nullptr;
    for (const FPlayRoomPiece& P : GM->GetPieces())
    {
        if (P.Role == EPlayRoomRole::Water) { WaterActor = P.Actor; break; }
    }
    if (!TestNotNull(TEXT("water piece present"), WaterActor)) { return false; }
    UStaticMeshComponent* WM = WaterActor->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("water mesh"), WM)) { return false; }
    UMaterialInterface* Mat = WM->GetMaterial(0);
    if (!TestNotNull(TEXT("water material"), Mat)) { return false; }
    TestTrue(TEXT("pool uses imported lake water material (M_Lake)"),
        Mat->GetName().Contains(TEXT("Lake")));

    // The near water crate target is wired to the same swamp-water surface.
    AActor* Crate = nullptr;
    for (AActor* Prop : GM->GetProps())
    {
        if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_WaterCrate")))) { Crate = Prop; break; }
    }
    if (!TestNotNull(TEXT("water crate present"), Crate)) { return false; }
    UStaticMeshComponent* CM = Crate->FindComponentByClass<UStaticMeshComponent>();
    UMaterialInterface* CMat = CM ? CM->GetMaterial(0) : nullptr;
    TestTrue(TEXT("water crate uses lake water material"),
        CMat && CMat->GetName().Contains(TEXT("Lake")));
    return true;
}
