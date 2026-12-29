// Gate B: cast heat is accounted through the enthalpy model AND the per-source
// magic-injection ledger. No direct Temperature mutation: gameplay T must equal
// the SI enthalpy T, the ledger must show the cast joules, and Sum(deltaU) must
// equal injected joules (no double count). Covers bodies WITH and WITHOUT a
// UMaterialStateComponent (the latter previously mutated Temperature directly).
// Unity discipline: CastHeatLedger* prefix, qualified enums, no file-scope using.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Components/StaticMeshComponent.h"

namespace CastHeatLedger
{
    struct FBody
    {
        AActor* Actor = nullptr;
        URunePhysicsComponent* Physics = nullptr;
        UMaterialStateComponent* Material = nullptr;
    };

    FBody SpawnBody(UWorld* World, const FVector& Location, bool bWithMaterial)
    {
        FBody Body;
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        if (!World || !Cube) { return Body; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Body.Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Body.Actor) { return Body; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Body.Actor);
        Body.Actor->SetRootComponent(Mesh);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Mesh->RegisterComponent();
        Body.Physics = URunePhysicsComponent::AddToActor(Body.Actor, EMaterialType::Stone, 0.f);
        if (bWithMaterial)
        {
            Body.Material = NewObject<UMaterialStateComponent>(Body.Actor);
            Body.Material->Profile = MakeStoneProfile();
            Body.Material->MassKg = 100.f;
            Body.Actor->AddInstanceComponent(Body.Material);
            Body.Material->RegisterComponent();
        }
        Body.Actor->SetActorLocation(Location);
        return Body;
    }

    bool BeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastHeatLedgerTest,
    "Game.Runes.CastHeatLedger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastHeatLedgerTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("CastHeatLedger"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), CastHeatLedger::BeginPlay(W))) { return false; }
    const FName CastSource(TEXT("Cast"));

    // --- With UMaterialStateComponent: SI enthalpy owns T, ledger sees cast J ---
    CastHeatLedger::FBody Hot = CastHeatLedger::SpawnBody(W, FVector(0.f, 0.f, 50.f), true);
    if (!TestNotNull(TEXT("physics"), Hot.Physics) || !TestNotNull(TEXT("material"), Hot.Material)) { return false; }
    // Initialize the ambient enthalpy baseline so deltaU measures injected heat
    // only (AddHeatEnergy legacy-init would otherwise fold the baseline into deltaU).
    Hot.Material->Profile.AddHeatEnergy(0.f, Hot.Material->GetMassKg());
    const float T0 = Hot.Material->Profile.Temperature_K;
    const float U0 = Hot.Material->Profile.InternalEnergy_J;
    FRuneCastContext Ctx;
    Ctx.CastDirection = FVector::ForwardVector;
    Ctx.HitPosition = Hot.Actor->GetActorLocation();
    Hot.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
    const float T1 = Hot.Material->Profile.Temperature_K;
    const float U1 = Hot.Material->Profile.InternalEnergy_J;
    TestTrue(TEXT("cast heated the SI enthalpy temperature"), T1 > T0);
    TestEqual(TEXT("gameplay T equals SI enthalpy T (no divergent stores)"),
        Hot.Physics->GetTemperature(), T1, 1e-3f);
    const float Injected1 = Hot.Physics->GetMagicInjectionJ(CastSource);
    TestTrue(TEXT("cast heat visible in the source ledger"), Injected1 > 0.f);
    TestEqual(TEXT("ledger equals deltaU (no double count)"), Injected1, U1 - U0, 1.f);

    // Second cast accumulates: ledger == total deltaU, still no double count.
    Hot.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
    const float U2 = Hot.Material->Profile.InternalEnergy_J;
    TestEqual(TEXT("two casts ledger equals total deltaU"),
        Hot.Physics->GetMagicInjectionJ(CastSource), U2 - U0, 1.f);
    TestEqual(TEXT("gameplay T still tracks SI T after second cast"),
        Hot.Physics->GetTemperature(), Hot.Material->Profile.Temperature_K, 1e-3f);

    // --- Without UMaterialStateComponent: component profile enthalpy + ledger ---
    CastHeatLedger::FBody Bare = CastHeatLedger::SpawnBody(W, FVector(1500.f, 0.f, 50.f), false);
    if (!TestNotNull(TEXT("bare physics"), Bare.Physics)) { return false; }
    FMaterialProfile& BareProfile = Bare.Physics->GetMaterialProfile();
    // Same mass derivation as the production cast-heat path (bounds * density).
    float BareMass = 1.f;
    if (const UPrimitiveComponent* BarePrim = Bare.Actor->FindComponentByClass<UPrimitiveComponent>())
    {
        const FVector BareExt = BarePrim->Bounds.BoxExtent * 2.f;
        BareMass = FMath::Max(BareExt.X * BareExt.Y * BareExt.Z * 1e-6f * BareProfile.Density_kgm3, 1.f);
    }
    BareProfile.AddHeatEnergy(0.f, BareMass);
    const float BU0 = BareProfile.InternalEnergy_J;
    const float BT0 = BareProfile.Temperature_K;
    Bare.Physics->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
    TestTrue(TEXT("bare body heated via enthalpy (not direct mutation)"), BareProfile.Temperature_K > BT0);
    TestEqual(TEXT("bare gameplay T equals its SI enthalpy T"),
        Bare.Physics->GetTemperature(), BareProfile.Temperature_K, 1e-3f);
    const float BareInjected = Bare.Physics->GetMagicInjectionJ(CastSource);
    TestTrue(TEXT("bare cast heat visible in ledger"), BareInjected > 0.f);
    TestEqual(TEXT("bare ledger equals deltaU (no double count)"),
        BareInjected, BareProfile.InternalEnergy_J - BU0, 1.f);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS