#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Runes/RuneCastSpeed.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/DummyTarget.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/LocalPlayer.h"


#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsBelowThreshold,
    "Game.Magic.CastLimits.BelowThreshold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsBelowThreshold::RunTest(const FString& Parameters)
{
    const FRuneCastLimits L = RuneCastSpeed::MakeLimits(50.f);
    TestEqual(TEXT("impulse max 3 below 100 (LOG-37)"), L.ImpulseMaxChain, 3);
    TestEqual(TEXT("cast locked below 100"), L.CastMaxChain, 0);
    TestFalse(TEXT("ritual locked"), L.bRitualUnlocked);
    TestFalse(TEXT("chain menu locked"), L.bChainMenuUnlocked);

    TestEqual(TEXT("3 runes resolve to impulse"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(3, L)),
        static_cast<uint8>(ECastSpeed::Impulse));
    TestEqual(TEXT("4 runes rejected below threshold"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(4, L)),
        static_cast<uint8>(ECastSpeed::None));
    return true;
}

// LOG-37 / owner 22.11: explicit ritual mode honoured when unlocked, else auto.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsExplicitRitual,
    "Game.Magic.CastLimits.ExplicitRitual",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsExplicitRitual::RunTest(const FString& Parameters)
{
    const FRuneCastLimits Ritual = RuneCastSpeed::MakeLimits(250.f);
    TestTrue(TEXT("ritual unlocked at 250"), Ritual.bRitualUnlocked);
    TestEqual(TEXT("explicit ritual honoured for 8 runes"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeedWithRequest(8, Ritual, true)),
        static_cast<uint8>(ECastSpeed::Ritual));
    TestEqual(TEXT("auto speed stays table-based (8 runes = cast)"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeedWithRequest(8, Ritual, false)),
        static_cast<uint8>(ECastSpeed::Cast));
    const FRuneCastLimits Low = RuneCastSpeed::MakeLimits(50.f);
    TestEqual(TEXT("explicit ritual falls back when locked"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeedWithRequest(3, Low, true)),
        static_cast<uint8>(ECastSpeed::Impulse));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsAtCastThreshold,
    "Game.Magic.CastLimits.AtCastThreshold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsAtCastThreshold::RunTest(const FString& Parameters)
{
    const FRuneCastLimits L = RuneCastSpeed::MakeLimits(150.f);
    TestEqual(TEXT("impulse max 4 at 150"), L.ImpulseMaxChain, 4);
    TestEqual(TEXT("cast max 5 at 150"), L.CastMaxChain, 5);
    TestFalse(TEXT("ritual still locked"), L.bRitualUnlocked);

    TestEqual(TEXT("4 runes = impulse"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(4, L)),
        static_cast<uint8>(ECastSpeed::Impulse));
    TestEqual(TEXT("5 runes = cast"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(5, L)),
        static_cast<uint8>(ECastSpeed::Cast));
    TestEqual(TEXT("6 runes rejected"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(6, L)),
        static_cast<uint8>(ECastSpeed::None));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsAtRitualThreshold,
    "Game.Magic.CastLimits.AtRitualThreshold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsAtRitualThreshold::RunTest(const FString& Parameters)
{
    const FRuneCastLimits L = RuneCastSpeed::MakeLimits(250.f);
    TestEqual(TEXT("impulse max 5 at 250"), L.ImpulseMaxChain, 5);
    TestEqual(TEXT("cast max 10 at 250"), L.CastMaxChain, 10);
    TestEqual(TEXT("ritual max 15 at 250"), L.RitualMaxChain, 15);
    TestTrue(TEXT("ritual unlocked"), L.bRitualUnlocked);
    TestTrue(TEXT("chain menu unlocked"), L.bChainMenuUnlocked);

    TestEqual(TEXT("3 runes still impulse at 250 because impulse allows 5"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(3, L)),
        static_cast<uint8>(ECastSpeed::Impulse));
    TestEqual(TEXT("8 runes = cast"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(8, L)),
        static_cast<uint8>(ECastSpeed::Cast));
    TestEqual(TEXT("12 runes = ritual"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(12, L)),
        static_cast<uint8>(ECastSpeed::Ritual));
    TestEqual(TEXT("16 runes rejected"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(16, L)),
        static_cast<uint8>(ECastSpeed::None));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsLongChain,
    "Game.Magic.CastLimits.LongChain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsLongChain::RunTest(const FString& Parameters)
{
    const FRuneCastLimits L = RuneCastSpeed::MakeLimits(450.f);
    TestEqual(TEXT("impulse max 6 at 450"), L.ImpulseMaxChain, 6);
    TestEqual(TEXT("cast max 12 at 450"), L.CastMaxChain, 12);
    TestEqual(TEXT("ritual max 15 at 450"), L.RitualMaxChain, 15);
    TestEqual(TEXT("max chain 15"), L.GetMaxChain(), 15);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastCostTable,
    "Game.Magic.CastLimits.CostTable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastCostTable::RunTest(const FString& Parameters)
{
    const FCastCost Imp = RuneCastSpeed::MakeCost(ECastSpeed::Impulse);
    TestEqual(TEXT("impulse void 0.01"), Imp.VoidPerRune, 0.01f);
    TestFalse(TEXT("impulse zeroes nothing"), Imp.bZeroesResonance);
    TestFalse(TEXT("impulse no burn"), Imp.bCanCauseRuneBurn);

    const FCastCost Cast = RuneCastSpeed::MakeCost(ECastSpeed::Cast);
    TestEqual(TEXT("cast void 0.02"), Cast.VoidPerRune, 0.02f);
    TestTrue(TEXT("cast can burn"), Cast.bCanCauseRuneBurn);

    const FCastCost Rit = RuneCastSpeed::MakeCost(ECastSpeed::Ritual);
    TestEqual(TEXT("ritual void 0.05"), Rit.VoidPerRune, 0.05f);
    TestTrue(TEXT("ritual zeroes resonance"), Rit.bZeroesResonance);
    TestTrue(TEXT("ritual can burn"), Rit.bCanCauseRuneBurn);
    return true;
}


namespace CastSpeedTest
{
struct FFixture
{
    UWorld* World = nullptr;
    APawn* Pawn = nullptr;
    APlayerController* PC = nullptr;
    URuneLoadoutComponent* Loadout = nullptr;
    UResonanceComponent* Resonance = nullptr;
    URuneCasterComponent* Caster = nullptr;
    UCameraComponent* Camera = nullptr;
    AActor* Target = nullptr;
};

static bool MakeFixture(FAutomationTestBase& Test, FFixture& Out, float ResonanceValue)
{
    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    Out.World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr,
        true, ERHIFeatureLevel::Num, &Initialization);
    if (!Test.TestNotNull(TEXT("automation world"), Out.World)) return false;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector PawnBase(15000.f, 500.f, 300.f);
    Out.Pawn = Out.World->SpawnActor<APawn>(ADefaultPawn::StaticClass(), PawnBase, FRotator::ZeroRotator, Params);
    Out.Loadout = NewObject<URuneLoadoutComponent>(Out.Pawn, TEXT("Loadout")); Out.Pawn->AddInstanceComponent(Out.Loadout); Out.Loadout->RegisterComponent();
    Out.Resonance = NewObject<UResonanceComponent>(Out.Pawn, TEXT("Resonance")); Out.Pawn->AddInstanceComponent(Out.Resonance); Out.Resonance->RegisterComponent(); Out.Resonance->DebugSetStateForTesting(ResonanceValue, 0.f);
    Out.Caster = NewObject<URuneCasterComponent>(Out.Pawn, TEXT("Caster")); Out.Pawn->AddInstanceComponent(Out.Caster); Out.Caster->RegisterComponent();
    Out.Camera = NewObject<UCameraComponent>(Out.Pawn, TEXT("CastCamera")); Out.Camera->SetupAttachment(Out.Pawn->GetRootComponent()); Out.Pawn->AddInstanceComponent(Out.Camera); Out.Camera->RegisterComponent(); Out.Camera->SetActive(true); Out.Camera->SetRelativeLocation(FVector::ZeroVector); Out.Camera->SetRelativeRotation(FRotator::ZeroRotator);
    Out.PC = Out.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
    // CS2 root cause: a spawned PC has Player=nullptr, so IsLocalController() is false
    // (PlayerController.cpp:333-341) and APlayerCameraManager::UpdateCamera skips
    // DoUpdateCamera unless the owner is a local player (PlayerCameraManager.cpp:816,
    // bUseClientSideCameraUpdates defaults true at PlayerCameraManager.cpp:66).
    // Attach a real ULocalPlayer exactly like UGameInstance::CreateLocalPlayer does
    // (GameInstance.cpp:895); SetPlayer marks the PC local (PlayerController.cpp:5371-5377).
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
    Out.PC->SetPlayer(LocalPlayer);
    // PostInitializeComponents spawns the manager (PlayerController.cpp:1079), but the
    // CS2 diagnostic proved it null here (Tests-20261117-094129.log:2504, CacheTime=-1).
    // With a null manager SetViewTarget is a no-op (PlayerController.cpp:594-600) and
    // GetViewTarget returns the PC itself at the origin (PlayerController.cpp:587-592),
    // so the cast trace started at (0,0,0). Spawn it explicitly when missing.
    if (!Out.PC->PlayerCameraManager)
    {
        Out.PC->SpawnPlayerCameraManager();
    }
    if (!Test.TestNotNull(TEXT("fixture player camera manager"), Out.PC->PlayerCameraManager.Get())) return false;
    Out.PC->Possess(Out.Pawn);
    Out.Target = Out.World->SpawnActor<ADummyTarget>(ADummyTarget::StaticClass(), PawnBase + FVector(500.f, 0.f, 0.f), FRotator::ZeroRotator, Params);
    Out.Target->SetActorScale3D(FVector(4.f, 4.f, 4.f));
    if (UStaticMeshComponent* Mesh = Out.Target->FindComponentByClass<UStaticMeshComponent>()) Mesh->SetCollisionProfileName(TEXT("BlockAll"));
    Out.World->BeginPlay(); Out.PC->SetControlRotation(FRotator::ZeroRotator); Out.PC->SetViewTarget(Out.Pawn); Out.PC->ChangeState(FName(TEXT("Playing")));
    Out.PC->PlayerCameraManager->SetViewTarget(Out.Pawn);
    // FillCameraCache stamps World->TimeSeconds (PlayerCameraManager.cpp:1062) and
    // GetPlayerViewPoint only trusts the cache when that stamp is > 0
    // (PlayerController.cpp:1010-1014). The fresh fixture world never ticks, so advance
    // its play time once; UpdateCamera then calcs the view through the pawn's active
    // UCameraComponent (UpdateViewTargetInternal -> AActor::CalcCamera) at PawnBase,
    // looking down +X at the dummy target 500cm ahead.
    Out.World->TimeSeconds += 0.1;
    Out.PC->PlayerCameraManager->UpdateCamera(0.f);
    FVector DiagLoc; FRotator DiagRot; Out.PC->GetPlayerViewPoint(DiagLoc, DiagRot);
    const AActor* DiagViewTarget = Out.PC->GetViewTarget();
    UE_LOG(LogTemp, Warning, TEXT("CS2DIAG State=%s PawnLoc=%s ViewTarget=%s ViewTargetLoc=%s CamLoc=%s CamRot=%s CacheTime=%.3f"),
        *Out.PC->StateName.ToString(), *Out.Pawn->GetActorLocation().ToString(),
        DiagViewTarget ? *DiagViewTarget->GetName() : TEXT("NULL"),
        DiagViewTarget ? *DiagViewTarget->GetActorLocation().ToString() : TEXT("(none)"),
        *DiagLoc.ToString(), *DiagRot.ToString(),
        Out.PC->PlayerCameraManager ? Out.PC->PlayerCameraManager->GetCameraCacheTime() : -1.f);
    FCollisionQueryParams DiagParams; DiagParams.AddIgnoredActor(Out.Pawn);
    FHitResult DiagHit;
    const FVector DiagEnd = DiagLoc + DiagRot.Vector() * 5000.f;
    const bool bDiagHit = Out.World->LineTraceSingleByChannel(DiagHit, DiagLoc, DiagEnd, ECC_Visibility, DiagParams);
    UE_LOG(LogTemp, Warning, TEXT("CS2DIAG Trace bHit=%d HitActor=%s"), bDiagHit, DiagHit.GetActor() ? *DiagHit.GetActor()->GetName() : TEXT("NULL"));
    return Test.TestNotNull(TEXT("fixture target"), Out.Target);
}
static TArray<FRune> Chain(int32 Count)
{
    TArray<FRune> Result; Result.SetNum(Count);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Result[Index].Id = Index % 2 == 0 ? ERuneId::Fehu : ERuneId::Isa;
    }
    return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCasterRejectsLong, "Game.Magic.CastLimits.CasterRejectsLong", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCasterRejectsLong::RunTest(const FString& Parameters)
{
    CastSpeedTest::FFixture F; if (!CastSpeedTest::MakeFixture(*this, F, 150.f)) return false;
    F.Loadout->DebugSetPendingChainForTesting(CastSpeedTest::Chain(6));
    TestFalse(TEXT("six runes rejected at resonance 150"), F.Caster->CastAtCursor());
    TestEqual(TEXT("rejection preserves resonance"), F.Resonance->GetCurrentChannel(), 150.f, 1e-3f);
    return true;
}

// Non-depleting resonance (owner decision 2026-11-23): a ritual no longer zeroes
// the counter; it grows +1 per rune like any cast (изменён под решение владельца).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCasterRitualZeroes, "Game.Magic.CastLimits.CasterRitualGrows", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCasterRitualZeroes::RunTest(const FString& Parameters)
{
    CastSpeedTest::FFixture F; if (!CastSpeedTest::MakeFixture(*this, F, 250.f)) return false;
    F.Loadout->DebugSetPendingChainForTesting(CastSpeedTest::Chain(12));
    TestTrue(TEXT("twelve rune ritual succeeds"), F.Caster->CastAtCursor());
    TestEqual(TEXT("ritual grows resonance +12 (250+12), never zeroes"), F.Resonance->GetCurrentChannel(), 262.f, 1e-3f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCasterVoidScales, "Game.Magic.CastLimits.CasterVoidScales", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCasterVoidScales::RunTest(const FString& Parameters)
{
    CastSpeedTest::FFixture Impulse; if (!CastSpeedTest::MakeFixture(*this, Impulse, 250.f)) return false;
    Impulse.Loadout->DebugSetPendingChainForTesting(CastSpeedTest::Chain(3));
    TestTrue(TEXT("impulse succeeds"), Impulse.Caster->CastAtCursor());
    CastSpeedTest::FFixture Cast; if (!CastSpeedTest::MakeFixture(*this, Cast, 250.f)) return false;
    Cast.Loadout->DebugSetPendingChainForTesting(CastSpeedTest::Chain(10));
    TestTrue(TEXT("cast succeeds"), Cast.Caster->CastAtCursor());
    TestTrue(TEXT("cast charges more void than impulse"), Cast.Resonance->GetVoidEnergy() > Impulse.Resonance->GetVoidEnergy());
    return true;
}

#endif
