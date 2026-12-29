#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLabGameMode.h"
#include "Terrain/StTerrainLakeVolume.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/GravityWellActor.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/SliceRouter.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "CollisionShape.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabThermalArea, "Game.Terrain.LabThermalArea",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabThermalArea::RunTest(const FString& Parameters)
{
    // One fresh world per polarity. Use a vertical sweep onto copper with
    // penetration disabled so only the world's area pass can touch neighbours.
    for (int32 Slot = 0; Slot < 2; ++Slot)
    {
        CreatureFightFixture::FWorld Fixture(Slot ? TEXT("TerraAreaCold") : TEXT("TerraAreaHeat"));
        UWorld* W = Fixture.Get();
        auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
        if (!TestNotNull(TEXT("mode"), Mode)) { return false; }
        Mode->StartPlay();
        Mode->Tick(.26f);
        Mode->Tick(.26f);
        AActor* Copper = nullptr;
        AActor* Granite = nullptr;
        AActor* Basalt = nullptr;
        AActor* NearTree = nullptr;
        AActor* FarTree = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (!It->ActorHasTag(TEXT("TerraTarget"))) { continue; }
            TestTrue(TEXT("thermal opt-in"), It->ActorHasTag(TEXT("RuneWorldThermalTarget")));
            if (It->ActorHasTag(TEXT("Copper"))) { Copper = *It; }
            if (It->ActorHasTag(TEXT("Granite"))) { Granite = *It; }
            if (It->ActorHasTag(TEXT("Basalt"))) { Basalt = *It; }
            if (It->ActorHasTag(TEXT("Acacia")))
            {
                if (It->GetActorLocation().X < 800.) { NearTree = *It; }
                else { FarTree = *It; }
            }
        }
        if (!Copper || !Granite || !Basalt || !NearTree || !FarTree)
        {
            AddError(TEXT("incomplete thermal grove")); return false;
        }
        TArray<AActor*> Neighbours = {NearTree, Basalt};
        if (!Slot) { Neighbours.Add(Granite); }
        else
        {
            if (!TestTrue(TEXT("slice granite"), SliceRouter::TrySlice(Granite,
                Granite->GetActorLocation(), FVector::UpVector, 11.f))) { return false; }
            for (TActorIterator<AActor> It(W); It; ++It)
            {
                if (!It->ActorHasTag(TEXT("MaterialLabSlicePiece")) || It->IsHidden()) { continue; }
                TestTrue(TEXT("piece inherits area response"), It->ActorHasTag(TEXT("RuneWorldThermalTarget")));
                TestFalse(TEXT("piece is not a new fixture"), It->ActorHasTag(TEXT("TerraTarget")));
                if (!It->ActorHasTag(TEXT("SliceKerfChip"))) { Neighbours.Add(*It); }
            }
            TestEqual(TEXT("both halves present"), Neighbours.Num(), 4);
        }
        auto* Pawn = W->SpawnActor<ATestRoomPlayerCharacter>(FVector(-1000,0,500), FRotator::ZeroRotator);
        auto* PC = W->SpawnActor<APlayerController>();
        auto* Camera = W->SpawnActor<ACameraActor>(Copper->GetActorLocation()+FVector(0,0,450), FRotator(-90,0,0));
        if (!Pawn || !PC || !Camera) { AddError(TEXT("camera setup")); return false; }
        PC->Possess(Pawn);
        PC->SetViewTarget(Camera);
        if (PC->PlayerCameraManager) { PC->PlayerCameraManager->UpdateCamera(0.f); }
        FVector Start;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Start, Rotation);
        FHitResult Hit;
        FCollisionQueryParams Query;
        Query.AddIgnoredActor(Pawn);
        W->SweepSingleByChannel(Hit, Start, Start + Rotation.Vector()*4000., FQuat::Identity,
            ECC_Visibility, FCollisionShape::MakeSphere(60.f), Query);
        if (!TestTrue(TEXT("direct copper hit"), Hit.GetActor() == Copper)) { return false; }
        auto* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
        auto* Loadout = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        auto* Resonance = Pawn->FindComponentByClass<UResonanceComponent>();
        if (!Caster || !Loadout || !Resonance) { AddError(TEXT("caster setup")); return false; }
        Resonance->DebugSetStateForTesting(10.f, 0.f);
        Caster->TraceDistance = 4000.f;
        Caster->bPenetratingCast = false;
        const auto Temperature = [](AActor* A)
        {
            return A->FindComponentByClass<UMaterialStateComponent>()->Profile.Temperature_K;
        };
        const float FarBefore = Temperature(FarTree), GraniteBefore = Temperature(Granite);
        TArray<float> Before;
        for (AActor* A : Neighbours) { Before.Add(Temperature(A)); }
        Loadout->AddSlotToChain(Slot);
        if (!TestTrue(TEXT("thermal cast"), Caster->CastAtCursor())) { return false; }
        for (int32 I = 0; I < Neighbours.Num(); ++I)
        {
            const float Delta = Temperature(Neighbours[I]) - Before[I];
            AddInfo(FString::Printf(TEXT("slot %d neighbour %s delta %.3f K"), Slot, *Neighbours[I]->GetName(), Delta));
            TestTrue(TEXT("neighbour follows polarity"), Slot ? Delta < 0.f : Delta > 0.f);
        }
        TestEqual(TEXT("far tree unchanged"), Temperature(FarTree), FarBefore);
        if (Slot) { TestEqual(TEXT("retired granite unchanged"), Temperature(Granite), GraniteBefore); }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabTargetsTest, "Game.Terrain.LabRuneTargets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabTargetsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraTargets"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("mode"), Mode)) { return false; }
    Mode->StartPlay();
    Mode->Tick(.26f);
    Mode->Tick(.26f);
    TArray<AActor*> Bodies;
    int32 Trees = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("TerraTarget"))) { continue; }
        Bodies.Add(*It);
        if (It->ActorHasTag(TEXT("Acacia"))) { ++Trees; }
    }
    TestEqual(TEXT("one activation"), Bodies.Num(), 6);
    TestEqual(TEXT("trees"), Trees, 3);
    for (const TCHAR* Id : {TEXT("Granite"), TEXT("Basalt"), TEXT("Copper")})
    {
        TestTrue(Id, Bodies.ContainsByPredicate([Id](AActor* A){ return A->ActorHasTag(FName(Id)); }));
    }
    auto* Star = AGravityWellActor::SpawnWell(W, FVector(500,0,350), 1800.f, 0.f, 3.f, FString(), 1);
    if (!TestNotNull(TEXT("star"), Star)) { return false; }
    if (!Star->HasActorBegunPlay()) { Star->DispatchBeginPlay(); }
    TArray<float> Initial;
    for (AActor* A : Bodies)
    {
        auto* S = A->FindComponentByClass<UMaterialStateComponent>();
        auto* Root = Cast<UPrimitiveComponent>(A->GetRootComponent());
        if (!TestNotNull(TEXT("state"), S) || !TestNotNull(TEXT("root"), Root)) { return false; }
        TestTrue(TEXT("physical and traceable"), Root->IsSimulatingPhysics() &&
            Root->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block);
        TestTrue(TEXT("registered SLICE source"), SliceRouter::IsCompound(A));
        Initial.Add(S->Profile.Temperature_K);
    }
    Star->Tick(.05f);
    Star->Destroy();
    for (int32 I=0; I<Bodies.Num(); ++I)
    {
        AActor* A = Bodies[I];
        auto* S = A->FindComponentByClass<UMaterialStateComponent>();
        auto* R = A->FindComponentByClass<URunePhysicsComponent>();
        if (!TestNotNull(TEXT("rune physics"), R)) { return false; }
        const float Heated = S->Profile.Temperature_K;
        TestTrue(TEXT("area field heated target"), Heated > Initial[I]);
        FRuneCastContext Ctx;
        Ctx.CastDirection = FVector::ForwardVector;
        Ctx.HitPosition = A->GetActorLocation();
        R->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}}, Ctx);
        AddInfo(FString::Printf(TEXT("TerraTarget %s %.2f -> field %.2f -> Fehu %.2f K"),
            *A->GetName(), Initial[I], Heated, S->Profile.Temperature_K));
        TestTrue(TEXT("fire injected heat"), S->Profile.Temperature_K > Heated &&
            R->GetMagicInjectionJ(TEXT("Cast")) > 0.f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLabPhaseTest, "Game.Terrain.LabRuneLake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLabPhaseTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("TerraPhase"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("mode"), Mode)) { return false; }
    Mode->StartPlay();
    auto* Lake = Mode->GetLakeVolume();
    auto* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("lake"), Lake) || !TestNotNull(TEXT("bridge"), Bridge)) { return false; }
    auto* S = Lake->FindComponentByClass<UMaterialStateComponent>();
    auto* R = Lake->FindComponentByClass<URunePhysicsComponent>();
    auto* P = Lake->FindComponentByClass<UMaterialStatePresentationComponent>();
    if (!S || !R || !P) { AddError(TEXT("lake components missing")); return false; }
    auto& Core = Bridge->SphCore();
    auto* Mesh = Lake->GetWaterCollider();
    const FBox Bounds = Core.GetVolume().Bounds;
    const FVector Point = Bounds.GetCenter() + FVector(.7 * Bounds.GetExtent().X,0,0);
    P->RefreshState();
    Lake->Tick(.016f);
    TestEqual(TEXT("water starts liquid"), S->GetPhase(), EMaterialPhase::Liquid);
    TestEqual(TEXT("REST temperature"), Core.GetVolume().TemperatureK, double(S->Profile.Temperature_K), double(.001f));
    TestTrue(TEXT("query reaches outer lake"), Mesh->Bounds.GetBox().IsInside(Point));
    FHitResult Hit;
    W->LineTraceSingleByChannel(Hit, Point + FVector(0,0,Bounds.GetExtent().Z+100.), Point, ECC_Visibility);
    TestTrue(TEXT("outer ray hits lake"), Hit.GetActor() == Lake);
    const double Mass = Core.GetVolume().MassKg;
    const int32 Count = StTerrain::WakeLakePatchFromBody(*Bridge, Point, 800.f, 32);
    TestTrue(TEXT("live patch"), Count > 0);
    FRuneCastContext Ctx;
    Ctx.CastDirection = -FVector::UpVector;
    Ctx.HitPosition = Hit.ImpactPoint;
    R->ApplyCast({FRune{ERuneId::Isa,1.f,FVector::ZeroVector}}, Ctx);
    P->RefreshState();
    Lake->Tick(.016f);
    TestEqual(TEXT("Isa solid"), S->GetPhase(), EMaterialPhase::Solid);
    TestTrue(TEXT("ice blocks"), Mesh->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block);
    TestTrue(TEXT("freeze drained patch"), Core.GetVolume().bFrozen && Core.ParticleCount()==0);
    TestTrue(TEXT("mass retained"), FMath::Abs(Core.GetVolume().MassKg-Mass)<1.e-6);
    R->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}}, Ctx);
    P->RefreshState();
    Lake->Tick(.016f);
    TestEqual(TEXT("Fehu liquid"), S->GetPhase(), EMaterialPhase::Liquid);
    TestTrue(TEXT("thaw restored patch"), !Core.GetVolume().bFrozen && Core.ParticleCount()>0);
    TestTrue(TEXT("query restored"), Mesh->GetCollisionEnabled()==ECollisionEnabled::QueryOnly &&
        Mesh->Bounds.GetBox().IsInside(Point));
    double Total = Core.GetVolume().MassKg;
    for (const auto& Grain : Core.GetParticles()) { Total += Grain.MassKg; }
    TestTrue(TEXT("thaw global mass"), FMath::Abs(Total-Mass)<1.e-6);
    AddInfo(FString::Printf(TEXT("TerraLake %.3f kg grains %d -> %d T=%.2f"), Mass, Count,
        Core.ParticleCount(), S->Profile.Temperature_K));
    return true;
}
#endif
