#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLakeVolume.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainIceCapacity, "Game.Terrain.IceCapacity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainIceCapacity::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraIceCapacity"));
    UWorld* W = Fixture.Get();
    StTerrain::FLakeDef Def;
    FString Error;
    if (!StTerrain::LoadLakeFromWaterCsv(FPaths::ProjectDir() / TEXT("docs/data/world/water.csv"), Def, Error))
    {
        AddError(Error);
        return false;
    }
    auto* Lake = StTerrain::SpawnLakeVolume(*W, Def);
    auto* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!Lake || !Bridge) { AddError(TEXT("capacity lake spawn")); return false; }
    auto* State = Lake->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("catalog water"), State)) { return false; }
    Lake->Tick(.016f);
    auto& Core = Bridge->SphCore();
    const double LitreKg = RunePhysicsTuning::CastPhysReferenceMassKg(State->Profile);
    if (!TestTrue(TEXT("positive reference mass"), LitreKg > 0.)) { return false; }
    const FVector Origin(Def.CenterXM * 100., Def.CenterYM * 100., Def.SurfaceZM * 100.);
    constexpr int32 Capacity = 64;
    const auto Site = [&](int32 I)
    {
        // 32 cm spacing exceeds the 16 cm diameter. Site 64 starts a ninth row.
        return Origin + FVector(32. * (I % 8), 32. * (I / 8), 0.);
    };
    const auto TotalKg = [&]()
    {
        double Mass = Core.GetVolume().MassKg + Lake->GetLocalThermalMassKg();
        for (const auto& Grain : Core.GetParticles()) { Mass += Grain.MassKg; }
        return Mass;
    };
    const double OriginalKg = TotalKg();
    // Keep an unrelated active patch alive. A global drain would otherwise
    // be invisible in a mass-only check of an initially empty SPH core.
    const int32 Spawned = StTerrain::WakeLakePatchFromBody(*Bridge,
        Origin + FVector(-450., -450., -20.), 800.f, 16, 40.f);
    if (!TestTrue(TEXT("nonempty independent SPH patch"), Spawned > 0)) { return false; }
    const int32 Active = Core.ParticleCount();
    const double RestAfterWake = Core.GetVolume().MassKg;
    const auto CountShards = [&]()
    {
        int32 Count = 0;
        TInlineComponentArray<UProceduralMeshComponent*> Components(Lake);
        for (auto* C : Components)
        {
            if (C->IsRegistered() && C->ComponentHasTag(TEXT("LocalLakeIce"))) { ++Count; }
        }
        return Count;
    };
    const auto CheckBalance = [&](const TCHAR* Step, int32 I)
    {
        const double Delta = TotalKg() - OriginalKg;
        TestTrue(*FString::Printf(TEXT("%s %d mass residual %.12g kg"), Step, I, Delta),
            FMath::Abs(Delta) <= 1.e-6);
        TestTrue(TEXT("no global drain"), Core.ParticleCount() == Active && !Core.GetVolume().bFrozen);
    };
    const auto CastLocal = [&](ERuneId Id, int32 I)
    {
        const bool bAccepted = Lake->ApplyLocalThermalRune(Id, Site(I), -FVector::UpVector);
        CheckBalance(Id == ERuneId::Isa ? TEXT("Isa") : TEXT("Fehu"), I);
        return bAccepted;
    };
    CheckBalance(TEXT("wake"), 0);
    for (int32 I = 0; I < Capacity; ++I)
    {
        const double Before = Lake->GetLocalThermalEnergyJ();
        if (!TestTrue(*FString::Printf(TEXT("freeze site %d"), I), CastLocal(ERuneId::Isa, I))) { return false; }
        const double ExpectedKg = (I+1) * LitreKg;
        TestTrue(TEXT("one new litre per site"), FMath::Abs(Lake->GetLocalThermalMassKg()-ExpectedKg) <= 1.e-6 &&
            FMath::Abs(Lake->GetLocalIceMassKg()-ExpectedKg) <= 1.e-6 &&
            FMath::Abs(RestAfterWake-Core.GetVolume().MassKg-ExpectedKg) <= 1.e-6);
        TestTrue(TEXT("cooling entered ledger"), Lake->GetLocalThermalEnergyJ() < Before);
    }
    TestEqual(TEXT("64 distinct ice meshes"), CountShards(), Capacity);
    const double FullRest = Core.GetVolume().MassKg;
    const double FullEnergy = Lake->GetLocalThermalEnergyJ();
    const double FullMass = Lake->GetLocalThermalMassKg();
    const double FullIce = Lake->GetLocalIceMassKg();
    const double FullReturned = Lake->GetLocalReturnedHeatJ();
    const double FullCarry = Lake->GetLocalPendingHeatJ();
    TestFalse(TEXT("65th distinct site refused"), CastLocal(ERuneId::Isa, Capacity));
    TestTrue(TEXT("refusal does not touch mass"), Core.GetVolume().MassKg == FullRest &&
        Lake->GetLocalThermalMassKg() == FullMass && Lake->GetLocalIceMassKg() == FullIce);
    TestTrue(TEXT("refusal does not touch heat"), Lake->GetLocalThermalEnergyJ() == FullEnergy &&
        Lake->GetLocalReturnedHeatJ() == FullReturned && Lake->GetLocalPendingHeatJ() == FullCarry);
    TestEqual(TEXT("no phantom shard"), CountShards(), Capacity);

    TestTrue(TEXT("occupied location still accepts cooling"), CastLocal(ERuneId::Isa, 0));
    TestTrue(TEXT("repeat cools existing litre without a new reservation"),
        Lake->GetLocalThermalEnergyJ() < FullEnergy && Lake->GetLocalThermalMassKg() == FullMass &&
        Lake->GetLocalIceMassKg() == FullIce && Core.GetVolume().MassKg == FullRest);
    TestEqual(TEXT("no duplicate shard"), CountShards(), Capacity);

    // Thaw a different site, leaving the twice-cooled cell intact.
    int32 Fires = 0;
    while (Lake->GetLocalThermalMassKg() == FullMass && Fires < 8)
    {
        const double Before = Lake->GetLocalThermalEnergyJ();
        if (!TestTrue(TEXT("Fehu accepted at capacity"), CastLocal(ERuneId::Fehu, 1))) { return false; }
        TestTrue(TEXT("thaw deposits heat"), Lake->GetLocalThermalEnergyJ() > Before);
        ++Fires;
    }
    TestTrue(TEXT("exactly one litre released"), FMath::Abs(Lake->GetLocalThermalMassKg()+LitreKg-FullMass) <= 1.e-6 &&
        FMath::Abs(Core.GetVolume().MassKg-FullRest-LitreKg) <= 1.e-6);
    TestEqual(TEXT("one mesh removed"), CountShards(), Capacity-1);
    TestTrue(TEXT("previously rejected site admitted"), CastLocal(ERuneId::Isa, Capacity));
    TestEqual(TEXT("reused slot"), CountShards(), Capacity);
    TestTrue(TEXT("refilled to original capacity"), Lake->GetLocalThermalMassKg() == FullMass &&
        Lake->GetLocalIceMassKg() == FullIce && FMath::Abs(Core.GetVolume().MassKg-FullRest) <= 1.e-6);
    AddInfo(FString::Printf(TEXT("Ice capacity %d, reserved %.6f kg, active %d, thaw casts %d, residual %.12g kg"),
        Capacity, FullMass, Active, Fires, TotalKg()-OriginalKg));
    return true;
}
#endif
