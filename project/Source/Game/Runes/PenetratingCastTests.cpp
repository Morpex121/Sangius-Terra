// OWNER FEATURE 14: penetrating energy cast. Verifies the production cursor path
// (Q -> CastAtCursor -> line trace -> payment -> PropagateCastAlongPath) carries a
// resonance-derived ENERGY budget along the aim path and applies the school effect
// to several objects: higher resonance penetrates more targets. Propagation is
// energy-driven (the old 8-hit cap is gone; only a large safety ceiling remains).
// Also pins LOG-43: propagation never depletes the resonance counter (it grows
// +1/rune, not shrinks).
//
// Fixture mirrors PlayRoomReworkTests ReworkProductionFire: transient FWorld,
// possessed ATestRoomPlayerCharacter, boom length 0, forced camera POV. Wood
// crates lie ON the camera ray at increasing distance, spaced beyond the fire-spread
// radius (3000 cm) so a crate only ignites from its OWN cast heat, not neighbour spread.

#include "Misc/AutomationTest.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/MaterialProfile.h"
#include "Levels/TestRoomGameMode.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/PlayerCameraManager.h"

namespace
{
    // Unity-blob: PenCast* prefix for every file-local helper.
    constexpr int32 PenCastCrateCount = 3;
    // > fire-spread radius (3000 uu, raised for the polygon forest): isolates the
    // penetration count from neighbour fire spread so a crate heats ONLY from its
    // own cast hit. 1800 uu let spread reach the next crate (R10 heated 2, R900 11).
    constexpr float PenCastCrateSpacingCm = 3600.f;
    constexpr float PenCastFirstCrateCm = 1000.f;
    constexpr int32 PenCastCastCount = 3;           // resonance grows +3 total; R10 stays single-target

    struct FPenCastResult
    {
        int32 BurningCount = 0;
        int32 LastPenetrationHits = 0;
        int32 Accepted = 0;
        int32 HeatedCount = 0;       // crates whose temperature rose above ambient
        float ResonanceBefore = 0.f;
        float ResonanceAfter = 0.f;
        bool bSetupOk = false;
    };

    AActor* PenCastSpawnWoodCrate(UWorld* World, const FVector& Location)
    {
        UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(
            UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        if (!Cube || !World) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->RegisterComponent();
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Actor->SetActorLocation(Location);

        // Live flammable wood material (ignition authority) + rune physics (the
        // production cast target via CastChainAtActorDetailed -> ApplyCast).
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = MakeWoodProfile();
        Material->MassKg = 50.f;
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        URunePhysicsComponent::AddToActor(Actor, EMaterialType::Wood, 0.f);
        return Actor;
    }

    FPenCastResult PenCastRunScenario(const TCHAR* WorldName, float ResonanceSeed,
        int32 CrateCount = PenCastCrateCount)
    {
        FPenCastResult Result;
        CreatureFightFixture::FWorld World(WorldName);
        UWorld* W = World.Get();
        if (!W) { return Result; }

        ATestRoomPlayerCharacter* Pawn = W->SpawnActor<ATestRoomPlayerCharacter>(
            FVector(0, 0, 80), FRotator::ZeroRotator);
        APlayerController* PC = W->SpawnActor<APlayerController>();
        if (!Pawn || !PC) { return Result; }
        PC->Possess(Pawn);
        if (USpringArmComponent* Boom = Pawn->FindComponentByClass<USpringArmComponent>())
        {
            Boom->TargetArmLength = 0.f;
        }
        // Aim along +X; force the headless camera cache to the aim POV (no tick).
        PC->SetControlRotation(FRotator::ZeroRotator);
        Pawn->SetActorRotation(FRotator::ZeroRotator);
        if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
        FVector ViewLoc; FRotator ViewRot;
        PC->GetPlayerViewPoint(ViewLoc, ViewRot);
        const FVector Dir = ViewRot.Vector();

        // Place the crates ON the camera ray so the trace hits them in order.
        TArray<AActor*> Crates;
        TArray<UMaterialStateComponent*> Materials;
        Crates.Reserve(CrateCount);
        Materials.Reserve(CrateCount);
        for (int32 i = 0; i < CrateCount; ++i)
        {
            const FVector Loc = ViewLoc + Dir * (PenCastFirstCrateCm + PenCastCrateSpacingCm * i);
            AActor* Crate = PenCastSpawnWoodCrate(W, Loc);
            Crates.Add(Crate);
            Materials.Add(Crate ? Crate->FindComponentByClass<UMaterialStateComponent>() : nullptr);
        }

        URuneLoadoutComponent* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        URuneCasterComponent* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
        UResonanceComponent* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
        UMaterialContactReactions* Reactions = W->GetSubsystem<UMaterialContactReactions>();
        if (!Loadout || !Caster || !Resonance || !Reactions) { return Result; }
        for (int32 i = 0; i < CrateCount; ++i)
        {
            if (!Crates[i] || !Materials[i]) { return Result; }
        }
        // Reach the far crate with margin (scales with the crate count).
        Caster->TraceDistance = PenCastFirstCrateCm + PenCastCrateSpacingCm * CrateCount + 1000.f;
        Caster->bPenetratingCast = true;
        Resonance->DebugSetStateForTesting(ResonanceSeed, 0.f);
        Result.ResonanceBefore = Resonance->GetAvailableChannel();
        Result.bSetupOk = true;

        // Magnitude 2 drives wood well past the 450 K ignition point in one hit so
        // the per-hit school effect (bIsBurning) is unambiguous; resonance grows
        // +1 per RUNE regardless of magnitude (LOG-43).
        FRune R; R.Id = ERuneId::Fehu; R.Magnitude = 2.f;
        for (int32 i = 0; i < PenCastCastCount; ++i)
        {
            Loadout->DebugSetPendingChainForTesting({ R });
            if (Caster->CastAtCursor()) { ++Result.Accepted; }
            Reactions->ProcessContacts();
            Result.LastPenetrationHits = Caster->GetLastPenetrationHits();
        }
        Result.ResonanceAfter = Resonance->GetAvailableChannel();
        for (int32 i = 0; i < CrateCount; ++i)
        {
            if (Materials[i]->bIsBurning) { ++Result.BurningCount; }
            if (Materials[i]->Profile.Temperature_K > Materials[i]->AmbientTemperatureK + 1.f)
            {
                ++Result.HeatedCount;
            }
        }
        return Result;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPenetratingCastMultiHitTest,
    "Game.Runes.PenetratingCastMultiHit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPenetratingCastMultiHitTest::RunTest(const FString& Parameters)
{
    const FPenCastResult Low = PenCastRunScenario(TEXT("PenCastLowR"), 10.f);
    const FPenCastResult High = PenCastRunScenario(TEXT("PenCastHighR"), 100.f);
    if (!TestTrue(TEXT("R10 fixture setup"), Low.bSetupOk) ||
        !TestTrue(TEXT("R100 fixture setup"), High.bSetupOk))
    {
        return false;
    }

    // Higher resonance carries more energy and penetrates further along the path.
    TestTrue(TEXT("R100 affects more targets than R10"), High.BurningCount > Low.BurningCount);
    TestEqual(TEXT("R100 penetrates to two additional crates"), High.LastPenetrationHits, 2);
    TestEqual(TEXT("R10 stays single-target (no penetration)"), Low.LastPenetrationHits, 0);

    // Each affected target received the school effect (Fehu -> burning wood).
    TestEqual(TEXT("R100 ignites all three crates"), High.BurningCount, PenCastCrateCount);
    TestEqual(TEXT("R10 ignites only the first crate"), Low.BurningCount, 1);
    TestEqual(TEXT("R100 heats all three crates"), High.HeatedCount, PenCastCrateCount);
    TestEqual(TEXT("R10 heats only the first crate"), Low.HeatedCount, 1);

    // LOG-43: propagation never depletes resonance; the counter grows +1/rune per
    // accepted cast and propagation adds no extra spend (delta == accepted casts).
    TestTrue(TEXT("resonance grows at R10 (not depleted)"), Low.ResonanceAfter > Low.ResonanceBefore);
    TestTrue(TEXT("resonance grows at R100 (not depleted)"), High.ResonanceAfter > High.ResonanceBefore);
    TestTrue(TEXT("casts were accepted at R10"), Low.Accepted > 0);
    TestTrue(TEXT("casts were accepted at R100"), High.Accepted > 0);
    TestEqual(TEXT("R10 resonance delta equals accepted casts (no propagation spend)"),
        Low.ResonanceAfter - Low.ResonanceBefore, static_cast<float>(Low.Accepted));
    TestEqual(TEXT("R100 resonance delta equals accepted casts (no propagation spend)"),
        High.ResonanceAfter - High.ResonanceBefore, static_cast<float>(High.Accepted));

    // OWNER FEATURE 14 improvement: propagation is limited ONLY by energy, not by
    // the removed 8-hit cap. R900 budget = 100 + 50*sqrt(900) = 1600 affords ten
    // wood hits (150 each): NINE additional targets (beyond the old cap), while an
    // extra crate on the ray stays untouched because energy ran out first.
    const float WoodCost = RunePhysicsTuning::RuneCastEnergyCost(MakeWoodProfile());
    const int32 MegaTotalHits = FMath::FloorToInt(RunePhysicsTuning::CastEnergyBudget(900.f) / WoodCost);
    const FPenCastResult Mega = PenCastRunScenario(TEXT("PenCastMegaR"), 900.f, MegaTotalHits + 1);
    if (!TestTrue(TEXT("R900 fixture setup"), Mega.bSetupOk))
    {
        return false;
    }
    TestTrue(TEXT("R900 penetrates beyond the old 8-hit cap (energy-driven)"), Mega.LastPenetrationHits > 8);
    TestEqual(TEXT("R900 additional hits = budget/cost minus the first hit"),
        Mega.LastPenetrationHits, MegaTotalHits - 1);
    TestEqual(TEXT("R900 ignites exactly the energy-affordable crates"), Mega.BurningCount, MegaTotalHits);
    TestEqual(TEXT("R900 heats exactly the energy-affordable crates"), Mega.HeatedCount, MegaTotalHits);
    TestTrue(TEXT("resonance grows at R900 (not depleted)"), Mega.ResonanceAfter > Mega.ResonanceBefore);
    TestEqual(TEXT("R900 resonance delta equals accepted casts (no propagation spend)"),
        Mega.ResonanceAfter - Mega.ResonanceBefore, static_cast<float>(Mega.Accepted));
    return true;
}

// Tuning sanity: the energy budget grows with resonance and a wood branch is cheaper
// to penetrate than stone (per-hit cost from material). Pure values, no world needed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPenetratingCastEnergyModelTest,
    "Game.Runes.PenetratingCastEnergyModel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPenetratingCastEnergyModelTest::RunTest(const FString& Parameters)
{
    const float EnergyLow = RunePhysicsTuning::CastEnergyBudget(10.f);
    const float EnergyHigh = RunePhysicsTuning::CastEnergyBudget(100.f);
    TestTrue(TEXT("energy budget grows with resonance"), EnergyHigh > EnergyLow);
    TestTrue(TEXT("R10 budget affords one wood hit but not two"),
        EnergyLow >= RunePhysicsTuning::RuneCastEnergyCost(MakeWoodProfile()) &&
        EnergyLow < 2.f * RunePhysicsTuning::RuneCastEnergyCost(MakeWoodProfile()));
    TestTrue(TEXT("R100 budget affords at least three wood hits"),
        EnergyHigh >= 3.f * RunePhysicsTuning::RuneCastEnergyCost(MakeWoodProfile()));
    TestTrue(TEXT("wood is cheaper to penetrate than stone"),
        RunePhysicsTuning::RuneCastEnergyCost(MakeWoodProfile()) <
        RunePhysicsTuning::RuneCastEnergyCost(MakeStoneProfile()));
    TestTrue(TEXT("propagation safety ceiling is not the old 8-hit gameplay cap"),
        RunePhysicsTuning::CastEnergySafetyMaxHits > 8);
    return true;
}