// LOG-44 addendum: resonance-scaled cosmic sphere formula + per-school token trace.

#include "Misc/AutomationTest.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTokenTrace.h"
#include "Materials/MaterialProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumCosmicScaleTest,
    "Game.Runes.AddendumCosmicScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumCosmicScaleTest::RunTest(const FString& Parameters)
{
    // Radius_uu = 200 + 40*sqrt(R); Lifetime_s = 3 + 0.3*sqrt(R).
    TestTrue(TEXT("R10 radius ~326uu"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicRadiusUU(10.f), 326.49f, 1.f));
    TestTrue(TEXT("R100 radius 600uu"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicRadiusUU(100.f), 600.f, 0.1f));
    TestTrue(TEXT("R400 radius 1000uu"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicRadiusUU(400.f), 1000.f, 0.1f));
    TestTrue(TEXT("R10 lifetime ~3.95s"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicLifetimeS(10.f), 3.949f, 0.01f));
    TestTrue(TEXT("R100 lifetime 6s"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicLifetimeS(100.f), 6.f, 0.01f));
    TestTrue(TEXT("R400 lifetime 9s"), FMath::IsNearlyEqual(RunePhysicsTuning::CosmicLifetimeS(400.f), 9.f, 0.01f));
    TestTrue(TEXT("radius grows with resonance"), RunePhysicsTuning::CosmicRadiusUU(400.f) > RunePhysicsTuning::CosmicRadiusUU(100.f));
    TestTrue(TEXT("diminishing growth (sqrt)"),
        (RunePhysicsTuning::CosmicRadiusUU(100.f) - RunePhysicsTuning::CosmicRadiusUU(10.f)) >
        (RunePhysicsTuning::CosmicRadiusUU(400.f) - RunePhysicsTuning::CosmicRadiusUU(100.f)) * 0.5f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumTokenTest,
    "Game.Runes.AddendumSchoolToken",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumTokenTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("AddendumToken"));
    int32 Before = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It) { ++Before; }

    RuneTokenTrace::SpawnSchoolToken(World.Get(), FVector(0, 0, 100), EElement::Fire);
    int32 AfterFire = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It) { ++AfterFire; }
    TestTrue(TEXT("Fire school drops a token cube"), AfterFire > Before);

    RuneTokenTrace::SpawnSchoolToken(World.Get(), FVector(200, 0, 100), EElement::Motion);
    int32 AfterMotion = 0;
    for (TActorIterator<AActor> It(World.Get()); It; ++It) { ++AfterMotion; }
    TestEqual(TEXT("Motion school leaves no cube (trail only)"), AfterMotion, AfterFire);
    return true;
}

// LOG-44: freezing is gradual — the solid fraction passes through partial values
// (slush) across the fusion plateau, not a binary liquid->solid switch.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneAddendumGradualFreezeTest,
    "Game.Materials.GradualFreezeFraction",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneAddendumGradualFreezeTest::RunTest(const FString& Parameters)
{
    FMaterialProfile W = MakeWaterProfile();
    W.Temperature_K = 293.f;
    W.Phase = EMaterialPhase::Liquid;
    W.AddHeatEnergy(0.f, 1.f); // lazy-init enthalpy from 293 K
    TestTrue(TEXT("warm water starts fully liquid (fraction 0)"), W.SolidFraction < 0.01f);

    bool bSawPartial = false;
    float Prev = W.SolidFraction;
    bool bMonotonic = true;
    for (int32 i = 0; i < 24; ++i)
    {
        W.AddHeatEnergy(-30000.f, 1.f);
        if (W.SolidFraction > 0.02f && W.SolidFraction < 0.98f) { bSawPartial = true; }
        if (W.SolidFraction < Prev - 0.001f) { bMonotonic = false; }
        Prev = W.SolidFraction;
    }
    TestTrue(TEXT("freezing passes through partial ice (slush)"), bSawPartial);
    TestTrue(TEXT("solid fraction grows monotonically while cooling"), bMonotonic);
    TestTrue(TEXT("fully cooled water is solid (fraction 1)"), W.SolidFraction > 0.99f);
    return true;
}