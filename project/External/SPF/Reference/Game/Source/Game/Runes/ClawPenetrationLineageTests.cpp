#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/SliceRouter.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FClawPenetrationLineageTest, "Game.Runes.ClawPenetrationLineage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FClawPenetrationLineageTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("ClawPenetrationLineage"));
    UWorld* W = Fixture.Get();
    if (!W) { return false; }
    auto* Pawn = W->SpawnActor<ATestRoomPlayerCharacter>(FVector(0,0,1800), FRotator::ZeroRotator);
    auto* PC = W->SpawnActor<APlayerController>();
    if (!Pawn || !PC) { AddError(TEXT("pawn setup")); return false; }
    PC->Possess(Pawn);
    if (auto* Boom = Pawn->FindComponentByClass<USpringArmComponent>()) { Boom->TargetArmLength = 0.f; }
    const FRotator Aim(-20.,0.,0.);
    PC->SetControlRotation(Aim);
    Pawn->SetActorRotation(Aim);
    if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
    FVector Eye;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Eye, Rotation);
    const FVector Dir = Rotation.Vector();
    auto* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    auto* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    auto* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    if (!Loadout || !Caster || !Resonance) { AddError(TEXT("cast setup")); return false; }
    Caster->TraceDistance = 3000.f;
    Caster->bPenetratingCast = true;
    Resonance->DebugSetStateForTesting(100.f, 0.f);

    // Independent trees on the same ray. A newborn half in front of the
    // second tree must neither consume a toll nor mask that second hit.
    const FVector Base = Eye + Dir * 900. - FVector(0,0,150);
    AActor* First = MaterialLabSliceBody::SpawnProceduralTree(W, Base, 535.f, TEXT("Acacia"), NAME_None);
    AActor* Second = MaterialLabSliceBody::SpawnProceduralTree(W, Base + Dir * 1200., 535.f, TEXT("Acacia"), NAME_None);
    if (!First || !Second) { AddError(TEXT("tree setup")); return false; }
    FRune Rune;
    Rune.Id = ERuneId::Claw;
    Rune.Magnitude = 1.f;
    Loadout->DebugSetPendingChainForTesting({Rune});
    if (!TestTrue(TEXT("Claw accepted"), Caster->CastAtCursor())) { return false; }
    TestTrue(TEXT("both original targets cut"), First->IsHidden() && Second->IsHidden());
    TestEqual(TEXT("one additional independent target"), Caster->GetLastPenetrationHits(), 1);
    int32 Parts = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("MaterialLabSlicePiece"))) { continue; }
        TestFalse(TEXT("no newborn retired during same cast"), It->IsHidden());
        TestTrue(TEXT("newborn remains sliceable"), SliceRouter::IsProcedural(*It));
        if (It->ActorHasTag(TEXT("MaterialLabCompoundPiece"))) { ++Parts; }
    }
    TestEqual(TEXT("two halves per original tree"), Parts, 4);
    // A fresh penetration query in the same frame can see the previous
    // cast's pieces. Start BELOW the cut, through the uncut lower trunk.
    const FVector NextDir = FVector(1.,0.,-.5).GetSafeNormal();
    const FVector Start = Base + FVector(0,0,42) - NextDir * 200.;
    const int32 NextHits = Caster->PropagateCastAlongPath({Rune}, Start, NextDir, First, Start, Resonance);
    TestTrue(TEXT("fresh propagation can strike an existing half"), NextHits > 0);
    return true;
}
#endif
