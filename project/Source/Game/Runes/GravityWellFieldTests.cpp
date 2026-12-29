// Feature 6 (owner-approved): star/black hole are "aware" — they spread a REAL
// temperature field into nearby material bodies, scaled by resonance exactly like
// the sphere radius formula CosmicRadiusUU(R) = 200 + 40*sqrt(R). This gate pins:
//   1) a plain well (kind 0) heats nothing;
//   2) a star heats a STATIC material body inside its radius (not just sim props);
//   3) the field RADIUS scales with R: a target beyond R10 reach but inside R100
//      is heated only by the R100 well;
//   4) at the SAME distance the R100 well deposits strictly more heat than R10;
//   5) a black hole (accretion) heats ~2x the star baseline at equal radius.
// Fixture idiom from PlayRoomReworkTests.cpp: transient FWorld, deferred-spawned
// well gets DispatchBeginPlay when the fixture skipped it, Well->Tick pumped
// directly (no world tick -> no thermal dissipation interference).

#include "Misc/AutomationTest.h"

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RunePhysicsTypes.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace
{
    // Unity-blob: file-prefixed helpers (RuneWellField*), no file-scope using.
    // Static target: scene-root only, deliberately NOT simulating — the cosmic
    // field must heat static bodies (trees/rocks) too. Stone profile: melting
    // 1700 K, far above this gate's heat budget, so no phase plateau interferes.
    AActor* RuneWellFieldSpawnTarget(UWorld* World, const FVector& Location,
        UMaterialStateComponent*& OutMaterial)
    {
        OutMaterial = nullptr;
        if (!World)
        {
            return nullptr;
        }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor)
        {
            return nullptr;
        }
        CreatureFightFixture::AnchorLocation(Actor, Location);
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = MakeStoneProfile();
        Material->Profile.Temperature_K = 293.15f;
        Material->AmbientTemperatureK = 293.15f;
        Material->MassKg = 1.f; // explicit: enthalpy round-trip is mass-independent anyway
        Actor->AddInstanceComponent(Material);
        Material->RegisterComponent();
        OutMaterial = Material;
        return Actor;
    }

    AGravityWellActor* RuneWellFieldSpawnWell(UWorld* World, float RadiusCm, float Mu, int32 CosmicKind)
    {
        AGravityWellActor* Well = AGravityWellActor::SpawnWell(
            World, FVector::ZeroVector, RadiusCm, Mu, 8.f, FString(), CosmicKind);
        // Fixture world may skip BeginPlay on deferred spawns; force the gather.
        if (Well && !Well->HasActorBegunPlay())
        {
            Well->DispatchBeginPlay();
        }
        return Well;
    }

    void RuneWellFieldPump(AGravityWellActor* Well, int32 Frames, float Dt)
    {
        for (int32 i = 0; i < Frames; ++i)
        {
            Well->Tick(Dt);
        }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGravityWellFieldResonanceTest,
    "Game.Runes.CosmicFieldScalesWithResonance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGravityWellFieldResonanceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("RuneWellFieldResonance"));

    const float R10Radius = RunePhysicsTuning::CosmicRadiusUU(10.f);   // ~326.5uu
    const float R100Radius = RunePhysicsTuning::CosmicRadiusUU(100.f); // 600uu
    if (!TestTrue(TEXT("R100 field radius exceeds R10"), R100Radius > R10Radius + 100.f))
    {
        return false;
    }

    // Near target: inside BOTH radii. Far target: midpoint of the two radii —
    // strictly beyond R10 reach, strictly inside R100 reach.
    const float NearDist = 200.f;
    const float FarDist = 0.5f * (R10Radius + R100Radius);
    UMaterialStateComponent* NearMat = nullptr;
    UMaterialStateComponent* FarMat = nullptr;
    AActor* Near = RuneWellFieldSpawnTarget(World.Get(), FVector(NearDist, 0.f, 0.f), NearMat);
    AActor* Far = RuneWellFieldSpawnTarget(World.Get(), FVector(FarDist, 0.f, 0.f), FarMat);
    if (!TestNotNull(TEXT("near static target spawned"), Near)
        || !TestNotNull(TEXT("far static target spawned"), Far)
        || !TestNotNull(TEXT("near target carries material state"), NearMat)
        || !TestNotNull(TEXT("far target carries material state"), FarMat))
    {
        return false;
    }
    const float T0 = NearMat->Profile.Temperature_K;
    TestTrue(TEXT("targets start at ambient 293.15 K"),
        FMath::IsNearlyEqual(T0, 293.15f, 0.01f)
        && FMath::IsNearlyEqual(FarMat->Profile.Temperature_K, 293.15f, 0.01f));

    // Feature 6 tuning pinned by this gate: star 200 K/s, BH 400 K/s at the R10
    // baseline radius; rate scales with RadiusCm/CosmicRadiusUU(10); linear
    // falloff (1 - Dist/Radius) to zero at the field edge. 1 s exposure per well.
    constexpr float StarBaseKPerS = 200.f;
    constexpr float BlackHoleBaseKPerS = 400.f;
    constexpr float Dt = 0.1f;
    constexpr int32 Frames = 10;
    constexpr float ExposureS = static_cast<float>(Frames) * Dt;
    constexpr float ToleranceK = 1.0f; // enthalpy round-trip float error is << 1 K
    const float BaselineRadius = RunePhysicsTuning::CosmicRadiusUU(10.f);
    const float Scale10 = R10Radius / BaselineRadius;   // == 1 by construction
    const float Scale100 = R100Radius / BaselineRadius; // ~1.84
    const float ExpectedNear10 = StarBaseKPerS * Scale10 * (1.f - NearDist / R10Radius) * ExposureS;   // ~77.5 K
    const float ExpectedNear100 = StarBaseKPerS * Scale100 * (1.f - NearDist / R100Radius) * ExposureS; // ~245 K
    const float ExpectedFar100 = StarBaseKPerS * Scale100 * (1.f - FarDist / R100Radius) * ExposureS;   // ~84 K
    const float ExpectedNearBH10 = BlackHoleBaseKPerS * Scale10 * (1.f - NearDist / R10Radius) * ExposureS; // ~155 K

    // --- Phase 0: plain well (kind 0) covers both targets but must heat NOTHING ---
    AGravityWellActor* Plain = RuneWellFieldSpawnWell(World.Get(), 1500.f, 800.f, 0);
    if (!TestNotNull(TEXT("plain well spawns"), Plain))
    {
        return false;
    }
    RuneWellFieldPump(Plain, Frames, Dt);
    TestTrue(TEXT("plain well does not heat the near target"),
        FMath::IsNearlyEqual(NearMat->Profile.Temperature_K, T0, 0.01f));
    TestTrue(TEXT("plain well does not heat the far target"),
        FMath::IsNearlyEqual(FarMat->Profile.Temperature_K, T0, 0.01f));
    Plain->Destroy();

    // --- Phase 1: R10 star — near target heats, far target is OUT of reach ---
    AGravityWellActor* Well10 = RuneWellFieldSpawnWell(World.Get(), R10Radius, 2500.f, 1);
    if (!TestNotNull(TEXT("R10 star well spawns"), Well10))
    {
        return false;
    }
    RuneWellFieldPump(Well10, Frames, Dt);
    const float NearGain10 = NearMat->Profile.Temperature_K - T0;
    TestTrue(TEXT("R10 star heats the static near target by the resonance-scaled rate"),
        FMath::IsNearlyEqual(NearGain10, ExpectedNear10, ToleranceK));
    TestTrue(TEXT("R10 star does NOT reach the far target (field radius = R10)"),
        FMath::IsNearlyEqual(FarMat->Profile.Temperature_K, T0, 0.01f));
    Well10->Destroy();

    // --- Phase 2: R100 star — far target now in reach; same-distance heat is stronger ---
    AGravityWellActor* Well100 = RuneWellFieldSpawnWell(World.Get(), R100Radius, 2500.f, 1);
    if (!TestNotNull(TEXT("R100 star well spawns"), Well100))
    {
        return false;
    }
    const float NearBefore100 = NearMat->Profile.Temperature_K;
    const float FarBefore100 = FarMat->Profile.Temperature_K;
    RuneWellFieldPump(Well100, Frames, Dt);
    const float NearGain100 = NearMat->Profile.Temperature_K - NearBefore100;
    const float FarGain100 = FarMat->Profile.Temperature_K - FarBefore100;
    TestTrue(TEXT("R100 star heats the near target by the stronger resonance-scaled rate"),
        FMath::IsNearlyEqual(NearGain100, ExpectedNear100, ToleranceK));
    TestTrue(TEXT("R100 star reaches the far target that R10 could not (radius scales with R)"),
        FarGain100 > 10.f && FMath::IsNearlyEqual(FarGain100, ExpectedFar100, ToleranceK));
    TestTrue(TEXT("at the same distance R100 deposits strictly more heat than R10"),
        NearGain100 > NearGain10 * 1.5f);
    Well100->Destroy();

    // --- Phase 3: R10 black hole — accretion heat ~2x the star at equal radius ---
    AGravityWellActor* WellBH = RuneWellFieldSpawnWell(World.Get(), R10Radius, 6000.f, 2);
    if (!TestNotNull(TEXT("R10 black-hole well spawns"), WellBH))
    {
        return false;
    }
    const float NearBeforeBH = NearMat->Profile.Temperature_K;
    RuneWellFieldPump(WellBH, Frames, Dt);
    const float NearGainBH = NearMat->Profile.Temperature_K - NearBeforeBH;
    TestTrue(TEXT("black hole heats by accretion at ~2x the star baseline"),
        FMath::IsNearlyEqual(NearGainBH, ExpectedNearBH10, ToleranceK)
        && NearGainBH > NearGain10 * 1.5f);
    WellBH->Destroy();

    // Sanity: the whole gate stayed below stone's 1700 K melt — no plateau lied.
    TestTrue(TEXT("near target stayed solid below the melt point"),
        NearMat->Profile.Temperature_K < 1700.f
        && NearMat->GetPhase() == EMaterialPhase::Solid);
    return true;
}
