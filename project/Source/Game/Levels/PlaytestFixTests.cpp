// LOG-44 PLAYTEST-ФИКСЫ: production-path verification of the owner's playtest bugs.
// Real CastAtCursor (PC + pawn + aim + line trace + payment), not fixture direct calls.

#include "Misc/AutomationTest.h"
#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/GravityWellActor.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"

namespace
{
    // Unity-blob unique prefix. Build room + possess a pawn aimed at Target.
    bool PlaytestFixAim(UWorld* World, AActor* Target, float ResonanceStart,
        URuneCasterComponent*& OutCaster, URuneLoadoutComponent*& OutLoadout, UResonanceComponent*& OutResonance)
    {
        OutCaster = nullptr; OutLoadout = nullptr; OutResonance = nullptr;
        if (!World || !Target) { return false; }
        APlayRoomGameMode* GM = World->SpawnActor<APlayRoomGameMode>();
        if (!GM) { return false; }
        GM->BuildPlayRoom();
        ATestRoomPlayerCharacter* Pawn = World->SpawnActor<ATestRoomPlayerCharacter>(
            FVector(150, 0, 80), FRotator::ZeroRotator);
        APlayerController* PC = World->SpawnActor<APlayerController>();
        if (!Pawn || !PC) { return false; }
        PC->Possess(Pawn);
        if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>()) { Boom->TargetArmLength = 0.f; }
        FVector ViewLoc; FRotator ViewRot;
        PC->GetPlayerViewPoint(ViewLoc, ViewRot);
        const FRotator Aim = (Target->GetActorLocation() - ViewLoc).GetSafeNormal().Rotation();
        PC->SetControlRotation(Aim);
        Pawn->SetActorRotation(Aim);
        if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
        // Fixture world skips BeginPlay; dispatch the production sequence so the
        // loadout sockets initialize (Slots) and components begin play (PIE parity).
        GM->StartPlay();
        Pawn->DispatchBeginPlay();
        OutLoadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        OutCaster = Pawn->FindComponentByClass<URuneCasterComponent>();
        OutResonance = Pawn->FindComponentByClass<UResonanceComponent>();
        if (!OutLoadout || !OutCaster || !OutResonance) { return false; }
        OutResonance->DebugSetStateForTesting(ResonanceStart, 0.f);
        return true;
    }

    AActor* PlaytestFixFindProp(APlayRoomGameMode* GM, const TCHAR* Tag)
    {
        if (!GM) { return nullptr; }
        for (AActor* Prop : GM->GetProps())
        {
            if (Prop && Prop->Tags.Contains(FName(Tag))) { return Prop; }
        }
        return nullptr;
    }
}

// BUG 4: Gebo in a HUD socket, empty ritual chain, Q at resonance 10 must FIRE
// (gravity well spawns, cast accepted) — not stall with runes stuck in the tray.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaytestFixGeboSocketTest,
    "Game.Levels.GeboSocketCastFires",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlaytestFixGeboSocketTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlaytestGebo"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    AActor* Crate = PlaytestFixFindProp(GM, TEXT("Prop_WoodCrate"));
    if (!TestNotNull(TEXT("crate target"), Crate)) { return false; }
    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), PlaytestFixAim(World.Get(), Crate, 10.f, Caster, Loadout, Resonance))) { return false; }

    // Owner workflow: put Gebo in socket 1, no explicit Tab chain.
    Loadout->SetSlotRune(0, ERuneId::Gebo);
    Loadout->ClearChain();
    TestEqual(TEXT("ritual chain empty (socket-only)"), Loadout->GetPendingChain().Num(), 0);

    const bool bAccepted = Caster->CastAtCursor();
    TestTrue(TEXT("Gebo socket cast fires at resonance 10 (not stuck)"), bAccepted);

    int32 Wells = 0;
    for (TActorIterator<AGravityWellActor> It(World.Get()); It; ++It) { ++Wells; }
    TestTrue(TEXT("Gebo cast spawns a gravity well"), Wells > 0);
    return true;
}

// BUG 2: real Isa cast on the visible water crate must swap the surface material to
// ice (M_Snow) — the owner saw water "become ice" with no texture change.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlaytestFixWaterIceTest,
    "Game.Levels.WaterFreezeTextureSwap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlaytestFixWaterIceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("PlaytestWaterIce"));
    APlayRoomGameMode* GM = World.Get()->SpawnActor<APlayRoomGameMode>();
    if (!TestNotNull(TEXT("game mode"), GM)) { return false; }
    GM->BuildPlayRoom();
    AActor* Water = PlaytestFixFindProp(GM, TEXT("Prop_WaterCrate"));
    if (!TestNotNull(TEXT("water crate"), Water)) { return false; }
    UMaterialStateComponent* Material = Water->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("water material state"), Material)) { return false; }
    UStaticMeshComponent* Mesh = Water->FindComponentByClass<UStaticMeshComponent>();
    if (!TestNotNull(TEXT("water mesh"), Mesh)) { return false; }
    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), PlaytestFixAim(World.Get(), Water, 50.f, Caster, Loadout, Resonance))) { return false; }
    UMaterialContactReactions* Reactions = World.Get()->GetSubsystem<UMaterialContactReactions>();

    FRune Isa; Isa.Id = ERuneId::Isa; Isa.Magnitude = 1.f;
    for (int32 i = 0; i < 12; ++i)
    {
        Loadout->DebugSetPendingChainForTesting({Isa});
        Caster->CastAtCursor();
        if (Reactions) { Reactions->ProcessContacts(); }
    }
    // Drive the presentation as the production tick would (fixture world has no tick).
    if (UMaterialStatePresentationComponent* Pres = Water->FindComponentByClass<UMaterialStatePresentationComponent>())
    {
        Pres->RefreshState();
    }
    UE_LOG(LogTemp, Warning, TEXT("[WATERICE-DIAG] T=%.1f Phase=%d SolidFraction=%.3f mat=%s"),
        Material->Profile.Temperature_K, static_cast<int32>(Material->Profile.Phase),
        Material->Profile.SolidFraction,
        Mesh->GetMaterial(0) ? *Mesh->GetMaterial(0)->GetName() : TEXT("NULL"));
    TestTrue(TEXT("water froze (solid fraction high)"), Material->Profile.SolidFraction > 0.5f);
    UMaterialInterface* Mat = Mesh->GetMaterial(0);
    TestTrue(TEXT("frozen water surface swaps to ice material (M_Snow)"),
        Mat && Mat->GetName().Contains(TEXT("Snow")));
    return true;
}
