// LOG-44 addendum PRODUCTION verification: a real cursor cast (Q -> CastAtCursor ->
// line trace -> payment -> ApplyCast) must leave a school token-trace, Knowledge must
// refund resonance for the reveal, and Illusion must spawn a resonance-lived duplicate.
// These exercise the visible crate through the real pipeline, not fixture direct calls.

#include "Misc/AutomationTest.h"

#include "PlayRoomGameMode.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneTokenTrace.h"
#include "Data/RuneData.h"
#include "Data/RuneDataRegistry.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"

namespace
{
    // Unity-blob unique prefix. Build the room, possess a pawn aimed at the wood crate.
    APlayRoomGameMode* AddendumProdBuild(UWorld* World)
    {
        APlayRoomGameMode* GM = World ? World->SpawnActor<APlayRoomGameMode>() : nullptr;
        if (GM) { GM->BuildPlayRoom(); }
        return GM;
    }

    AActor* AddendumProdFindCrate(APlayRoomGameMode* GM)
    {
        if (!GM) { return nullptr; }
        for (AActor* Prop : GM->GetProps())
        {
            if (Prop && Prop->Tags.Contains(FName(TEXT("Prop_WoodCrate")))) { return Prop; }
        }
        return nullptr;
    }

    bool AddendumProdAim(APlayRoomGameMode* GM, UWorld* World, AActor* Target,
        URuneCasterComponent*& OutCaster, URuneLoadoutComponent*& OutLoadout, UResonanceComponent*& OutResonance)
    {
        OutCaster = nullptr; OutLoadout = nullptr; OutResonance = nullptr;
        if (!GM || !World || !Target) { return false; }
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
        OutLoadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        OutCaster = Pawn->FindComponentByClass<URuneCasterComponent>();
        OutResonance = Pawn->FindComponentByClass<UResonanceComponent>();
        return OutLoadout && OutCaster && OutResonance;
    }

    bool AddendumProdFindSchool(EElement School, ERuneId& OutId)
    {
        for (int32 i = 0; i <= 43; ++i)
        {
            const URuneData* D = URuneDataRegistry::GetRuneData(static_cast<ERuneId>(i));
            if (D && D->Element == School) { OutId = D->RuneId; return true; }
        }
        return false;
    }

    int32 AddendumProdCountTokens(UWorld* World)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->Tags.Contains(FName(TEXT("RuneSchoolToken")))) { ++Count; }
        }
        return Count;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumProdTokenTest,
    "Game.Levels.AddendumTokenProduction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumProdTokenTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("AddendumProdToken"));
    APlayRoomGameMode* GM = AddendumProdBuild(World.Get());
    if (!TestNotNull(TEXT("game mode"), GM) || !TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    AActor* Crate = AddendumProdFindCrate(GM);
    if (!TestNotNull(TEXT("wood crate"), Crate)) { return false; }
    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), AddendumProdAim(GM, World.Get(), Crate, Caster, Loadout, Resonance))) { return false; }
    Resonance->DebugSetStateForTesting(50.f, 0.f);

    const int32 Before = AddendumProdCountTokens(World.Get());
    FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({R});
    const bool bAccepted = Caster->CastAtCursor();
    TestTrue(TEXT("production Fehu cast accepted"), bAccepted);
    TestTrue(TEXT("accepted fire cast leaves a school token-trace"), AddendumProdCountTokens(World.Get()) > Before);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumProdKnowledgeTest,
    "Game.Levels.AddendumKnowledgeBoost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumProdKnowledgeTest::RunTest(const FString& Parameters)
{
    ERuneId KnowledgeId;
    if (!TestTrue(TEXT("a Knowledge-school rune exists"), AddendumProdFindSchool(EElement::Knowledge, KnowledgeId))) { return false; }

    CreatureFightFixture::FWorld World(TEXT("AddendumProdKnowledge"));
    APlayRoomGameMode* GM = AddendumProdBuild(World.Get());
    if (!TestNotNull(TEXT("game mode"), GM) || !TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    AActor* Crate = AddendumProdFindCrate(GM);
    if (!TestNotNull(TEXT("wood crate"), Crate)) { return false; }
    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), AddendumProdAim(GM, World.Get(), Crate, Caster, Loadout, Resonance))) { return false; }

    // Reference: a 1-rune Fire cast spends the baseline cost (no refund).
    Resonance->DebugSetStateForTesting(50.f, 0.f);
    FRune Fire; Fire.Id = ERuneId::Fehu; Fire.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({Fire});
    TestTrue(TEXT("reference fire cast accepted"), Caster->CastAtCursor());
    const float AfterFire = Resonance->GetAvailableChannel();

    // Knowledge: same 1-rune cost, but the reveal refunds +5 resonance.
    Resonance->DebugSetStateForTesting(50.f, 0.f);
    FRune Know; Know.Id = KnowledgeId; Know.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({Know});
    TestTrue(TEXT("knowledge cast accepted"), Caster->CastAtCursor());
    const float AfterKnowledge = Resonance->GetAvailableChannel();

    TestTrue(TEXT("knowledge reveal boosts resonance (+5 over equal-cost fire)"),
        FMath::IsNearlyEqual(AfterKnowledge, AfterFire + 5.f, 0.1f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumProdIllusionTest,
    "Game.Levels.AddendumIllusionDuplicate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumProdIllusionTest::RunTest(const FString& Parameters)
{
    ERuneId IllusionId;
    if (!TestTrue(TEXT("an Illusion-school rune exists"), AddendumProdFindSchool(EElement::Illusion, IllusionId))) { return false; }

    CreatureFightFixture::FWorld World(TEXT("AddendumProdIllusion"));
    APlayRoomGameMode* GM = AddendumProdBuild(World.Get());
    if (!TestNotNull(TEXT("game mode"), GM) || !TestTrue(TEXT("room built"), GM->IsRoomBuilt())) { return false; }
    AActor* Crate = AddendumProdFindCrate(GM);
    if (!TestNotNull(TEXT("wood crate"), Crate)) { return false; }
    URuneCasterComponent* Caster; URuneLoadoutComponent* Loadout; UResonanceComponent* Resonance;
    if (!TestTrue(TEXT("aim setup"), AddendumProdAim(GM, World.Get(), Crate, Caster, Loadout, Resonance))) { return false; }
    Resonance->DebugSetStateForTesting(50.f, 0.f);

    FRune R; R.Id = IllusionId; R.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({R});
    TestTrue(TEXT("illusion cast accepted"), Caster->CastAtCursor());

    int32 Duplicates = 0;
    for (TActorIterator<ARuneIllusionDuplicate> It(World.Get()); It; ++It) { ++Duplicates; }
    TestTrue(TEXT("illusion cast spawns a temporary duplicate of the target"), Duplicates > 0);
    return true;
}
