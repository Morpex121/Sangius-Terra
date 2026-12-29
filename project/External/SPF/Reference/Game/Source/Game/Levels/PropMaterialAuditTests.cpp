// Feature 8 (owner "все через материалы"): every interact prop must be implemented
// through a real UMaterialData profile — a live UMaterialStateComponent whose profile
// has a real material name, plus a URunePhysicsComponent with a real material class.
// Walls/floor (Indestructible shell, GetPieces) are exempt; GetProps holds only the
// interact props. Unity-blob: PropAudit* prefixes, no file-scope using-directives.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    // Asset-backed classes the playroom loads from UMaterialData assets: the four
    // FindRef classes plus Soil (LabReactiveTile_Soil uses the named Loam profile).
    bool PropAuditIsRealClass(EMaterialType Type)
    {
        return Type == EMaterialType::Stone || Type == EMaterialType::Wood
            || Type == EMaterialType::Metal || Type == EMaterialType::Water
            || Type == EMaterialType::Soil;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPropMaterialAuditTest,
    "Game.Levels.InteractPropsHaveMaterials",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPropMaterialAuditTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PropMaterialAudit"));
    APlayRoomGameMode* GameMode = World.Get() ? World.Get()->SpawnActor<APlayRoomGameMode>() : nullptr;
    if (!TestNotNull(TEXT("playroom game mode spawned"), GameMode))
    {
        return false;
    }
    GameMode->BuildPlayRoom();
    if (!TestTrue(TEXT("playroom built"), GameMode->IsRoomBuilt()))
    {
        return false;
    }

    int32 AuditedCount = 0;
    for (AActor* Prop : GameMode->GetProps())
    {
        if (!TestNotNull(TEXT("prop actor alive"), Prop))
        {
            continue;
        }
        // Indestructible shell exemption (walls/floor live in GetPieces, not here).
        if (Prop->Tags.Contains(FName(TEXT("Indestructible"))))
        {
            continue;
        }
        ++AuditedCount;

        UMaterialStateComponent* Material = Prop->FindComponentByClass<UMaterialStateComponent>();
        if (!TestNotNull(TEXT("prop has a material state component"), Material))
        {
            continue;
        }
        TestTrue(TEXT("material profile name is real (asset-backed, not blank)"),
            Material->Profile.MaterialName != NAME_None);

        URunePhysicsComponent* Physics = Prop->FindComponentByClass<URunePhysicsComponent>();
        if (!TestNotNull(TEXT("prop has a rune physics component"), Physics))
        {
            continue;
        }
        TestTrue(TEXT("rune physics material type is a real class"),
            PropAuditIsRealClass(Physics->GetProfile().Material));
    }
    TestTrue(TEXT("interact props exist and were audited"), AuditedCount > 0);
    TestEqual(TEXT("every interact prop was audited (none missing)"),
        AuditedCount, GameMode->GetProps().Num());
    return true;
}
