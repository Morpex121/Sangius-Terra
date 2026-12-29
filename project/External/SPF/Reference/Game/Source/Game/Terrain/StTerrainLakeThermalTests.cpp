#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLakeVolume.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConvexElem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Levels/TestRoomGameMode.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/Paths.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneEffectSolver.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneShallowWaterSubsystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabLakeIceEnergy, "Game.Terrain.LabLakeIceEnergy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabLakeIceEnergy::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraLocalIce"));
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
    if (!Lake || !Bridge) { AddError(TEXT("lake spawn")); return false; }
    auto* Water = Lake->GetWaterCollider();
    auto* State = Lake->FindComponentByClass<UMaterialStateComponent>();
    auto* Physics = Lake->FindComponentByClass<URunePhysicsComponent>();
    if (!Water || !State || !Physics) { AddError(TEXT("lake setup")); return false; }
    Lake->Tick(.016f);
    auto& Core = Bridge->SphCore();
    const auto TotalKg = [&]()
    {
        double Mass = Core.GetVolume().MassKg + Lake->GetLocalThermalMassKg();
        for (const auto& Grain : Core.GetParticles()) { Mass += Grain.MassKg; }
        return Mass;
    };
    const double OriginalMass = TotalKg();
    const float OriginalK = State->Profile.Temperature_K;
    const FVector Point(Def.CenterXM * 100., Def.CenterYM * 100., Def.SurfaceZM * 100.);
    const FVector Far = Point + FVector(Def.RadiusM * 65.,0,0);
    auto* Pawn = W->SpawnActor<ATestRoomPlayerCharacter>(Point + FVector(-1000,0,500), FRotator::ZeroRotator);
    auto* PC = W->SpawnActor<APlayerController>();
    auto* Camera = W->SpawnActor<ACameraActor>(Point + FVector(0,0,450), FRotator(-90,0,0));
    if (!Pawn || !PC || !Camera) { AddError(TEXT("view setup")); return false; }
    PC->Possess(Pawn);
    PC->SetViewTarget(Camera);
    if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
    FVector Eye;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Eye, Rotation);
    const FVector Dir = Rotation.Vector();
    auto* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
    auto* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
    auto* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
    if (!Caster || !Loadout || !Resonance) { AddError(TEXT("caster setup")); return false; }
    Resonance->DebugSetStateForTesting(100.f, 0.f);
    Caster->TraceDistance = 1500.f;
    Caster->bPenetratingCast = true;
    const FRune Isa{ERuneId::Isa,1.f,FVector::ZeroVector};
    const FRune Fehu{ERuneId::Fehu,1.f,FVector::ZeroVector};
    const auto Direct = [&](const FRune& Rune)
    {
        Loadout->DebugSetPendingChainForTesting({Rune});
        const bool bAccepted = Caster->CastAtCursor();
        Lake->Tick(.016f);
        return bAccepted;
    };
    const auto Aim = [&]()
    {
        FHitResult Hit;
        FCollisionQueryParams Query;
        Query.AddIgnoredActor(Pawn);
        W->SweepSingleByChannel(Hit, Eye, Eye + Dir * Caster->TraceDistance, FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(60.f), Query);
        return Hit.GetComponent();
    };
    const auto VerifyRest = [&]()
    {
        TestTrue(TEXT("water remains liquid"), !Core.GetVolume().bFrozen &&
            State->GetPhase() == EMaterialPhase::Liquid);
        TestTrue(TEXT("REST + grains + cells"), FMath::Abs(TotalKg()-OriginalMass) <= 1.e-6);
        FHitResult FarHit;
        W->LineTraceSingleByChannel(FarHit, Far + FVector(0,0,200), Far - FVector(0,0,100), ECC_Visibility);
        TestTrue(TEXT("distant surface still query-only"), FarHit.GetComponent() == Water &&
            Water->GetCollisionEnabled() == ECollisionEnabled::QueryOnly &&
            Water->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Overlap);
    };
    const auto Package = URuneEffectSolver::BuildEffectPackage({Isa}, Physics->GetProfile().ToEnvironmentState(),
        Dir, Physics->GetActiveResistance());
    const double RefKg = RunePhysicsTuning::CastPhysReferenceMassKg(State->Profile);
    const double ExpectedJ = RefKg * (State->Profile.EnthalpyJPerKgAtTemperature(OriginalK + Package.TemperatureDelta)
        - State->Profile.EnthalpyJPerKgAtTemperature(OriginalK));
    if (!TestTrue(TEXT("camera hits water"), Aim() == Water) ||
        !TestTrue(TEXT("Isa accepted"), Direct(Isa))) { return false; }
    VerifyRest();
    const double ColdJ = Lake->GetLocalThermalEnergyJ();
    const double IceKg = Lake->GetLocalIceMassKg();
    TestTrue(TEXT("one litre thermal reference"), ExpectedJ < 0. && FMath::Abs(ColdJ - ExpectedJ) < 1.);
    TestTrue(TEXT("reference mass frozen"), FMath::Abs(IceKg - RefKg) < 1.e-6);
    TestTrue(TEXT("local ice only"), IceKg > 0. && IceKg <= Lake->GetLocalThermalMassKg() && IceKg < 2.);
    TestEqual(TEXT("no global cooling"), State->Profile.Temperature_K, OriginalK);
    auto* Ice = Aim();
    if (!TestTrue(TEXT("crosshair hits solid local ice"), Ice && Ice->ComponentHasTag(TEXT("LocalLakeIce")) &&
        Ice->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)) { return false; }
    auto* Shard = Cast<UProceduralMeshComponent>(Ice);
    if (!TestNotNull(TEXT("procedural ice shard"), Shard)) { return false; }
    TestTrue(TEXT("one unticked render section"), Shard->GetNumSections() == 1 &&
        !Shard->IsComponentTickEnabled() && !Shard->bUseComplexAsSimpleCollision);
    auto* Setup = Shard->GetBodySetup();
    auto* Section = Shard->GetProcMeshSection(0);
    if (!TestTrue(TEXT("one simple ice hull"), Setup && Section &&
        Setup->AggGeom.ConvexElems.Num() == 1)) { return false; }
    const auto& Hull = Setup->AggGeom.ConvexElems[0].VertexData;
    const auto& V = Section->ProcVertexBuffer;
    const auto& T = Section->ProcIndexBuffer;
    if (!TestTrue(TEXT("bounded faceted mesh"), Hull.Num() == 18 && Hull.Num() <= 64 &&
        V.Num() <= 64 && T.Num() == 96)) { return false; }
    double High = -1.e6, Low = 1.e6;
    for (const FVector& P : Hull)
    {
        High = FMath::Max(High, P.Z);
        Low = FMath::Min(Low, P.Z);
        TestTrue(TEXT("hull point in surface mesh"), V.ContainsByPredicate([&](const FProcMeshVertex& Vertex)
        {
            return Vertex.Position.Equals(P, .0001);
        }));
        TestTrue(TEXT("ice stays in eight-centimetre footprint"), P.SizeSquared2D() <= 64.);
    }
    int32 BevelCorners = 0;
    for (const FVector& P : Hull)
    {
        if (P.Z > Low + .001 && P.Z < High - .001) { ++BevelCorners; }
    }
    TestEqual(TEXT("six bevel corners"), BevelCorners, 6);
    TestTrue(TEXT("ice freeboard one centimetre"), FMath::Abs(High + Shard->GetComponentLocation().Z -
        Point.Z - 1.) < .001 && Shard->GetComponentScale().Equals(FVector::OneVector));
    for (const FProcMeshVertex& Vertex : V)
    {
        TestTrue(TEXT("render vertex in hull"), Hull.ContainsByPredicate([&](const FVector& P)
        {
            return Vertex.Position.Equals(P, .0001);
        }));
    }
    // Measure the actual indexed surface. UE uses clockwise exterior faces.
    double VolumeCm3 = 0.;
    for (int32 I=0; I<T.Num(); I+=3)
    {
        const FVector A = V[T[I]].Position, B = V[T[I+2]].Position, C = V[T[I+1]].Position;
        const FVector N = ((B-A) ^ (C-A)).GetSafeNormal();
        TestTrue(TEXT("oriented convex ice face"), !N.IsNearlyZero() &&
            !Hull.ContainsByPredicate([&](const FVector& P) { return ((P-A) | N) > .0001; }));
        VolumeCm3 += (A | (B ^ C)) / 6.;
    }
    TestTrue(TEXT("physical reference litre from rendered triangles"), FMath::Abs(VolumeCm3 -
        RunePhysicsTuning::CastEnergyReferenceVolumeM3 * 1.e6) < .001);
    AddInfo(FString::Printf(TEXT("Lake shard volume %.6f cm3, %d hull points, %d vertices, %d triangles"),
        VolumeCm3, Hull.Num(), V.Num(), T.Num()/3));
    int32 FireCount = 0;
    do
    {
        const double Before = Lake->GetLocalThermalEnergyJ();
        if (!TestTrue(TEXT("Fehu accepted"), Direct(Fehu))) { return false; }
        TestTrue(TEXT("Fehu injects heat"), Lake->GetLocalThermalEnergyJ() > Before);
        VerifyRest();
        ++FireCount;
    } while (Lake->GetLocalThermalMassKg() > 0. && FireCount < 8);
    TestTrue(TEXT("local thaw releases water"), Lake->GetLocalThermalMassKg() == 0. &&
        Lake->GetLocalIceMassKg() == 0. && Aim() == Water);
    TestTrue(TEXT("returned heat balances casts"),
        FMath::Abs(Lake->GetLocalThermalEnergyJ() - Lake->GetLocalReturnedHeatJ()) < 1.);
    AddInfo(FString::Printf(TEXT("Local ice %.6f kg, Isa %.3f J, Fehu count %d, returned %.3f J"),
        IceKg, ColdJ, FireCount, Lake->GetLocalReturnedHeatJ()));

    // Exercise the line-trace continuation separately at a distant point.
    Resonance->DebugSetStateForTesting(900.f, 0.f);
    const FVector Above = Far + FVector(0,0,500);
    const double BeforePen = Lake->GetLocalThermalEnergyJ();
    TestEqual(TEXT("one penetrated lake"), Caster->PropagateCastAlongPath({Isa}, Above, -FVector::UpVector,
        Camera, Above, Resonance), 1);
    TestTrue(TEXT("penetration charges local reservoir"), Lake->GetLocalThermalEnergyJ() < BeforePen &&
        Lake->GetLocalIceMassKg() > 0.);
    TestTrue(TEXT("penetration keeps bulk liquid"), State->GetPhase() == EMaterialPhase::Liquid &&
        !Core.GetVolume().bFrozen && Aim() == Water);
    TestTrue(TEXT("penetration conservation"), FMath::Abs(TotalKg() - OriginalMass) <= 1.e-6);
    return true;
}
#endif
