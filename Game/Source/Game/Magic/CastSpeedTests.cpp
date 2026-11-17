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


#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastLimitsBelowThreshold,
    "Game.Magic.CastLimits.BelowThreshold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastLimitsBelowThreshold::RunTest(const FString& Parameters)
{
    const FRuneCastLimits L = RuneCastSpeed::MakeLimits(50.f);
    TestEqual(TEXT("impulse max 2 below 100"), L.ImpulseMaxChain, 2);
    TestEqual(TEXT("cast locked below 100"), L.CastMaxChain, 0);
    TestFalse(TEXT("ritual locked"), L.bRitualUnlocked);
    TestFalse(TEXT("chain menu locked"), L.bChainMenuUnlocked);

    TestEqual(TEXT("2 runes resolve to impulse"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(2, L)),
        static_cast<uint8>(ECastSpeed::Impulse));
    TestEqual(TEXT("3 runes rejected below threshold"),
        static_cast<uint8>(RuneCastSpeed::ResolveSpeed(3, L)),
        static_cast<uint8>(ECastSpeed::None));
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
    Out.PC = Out.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params); Out.PC->Possess(Out.Pawn);
    Out.Target = Out.World->SpawnActor<ADummyTarget>(ADummyTarget::StaticClass(), PawnBase + FVector(500.f, 0.f, 0.f), FRotator::ZeroRotator, Params);
    Out.Target->SetActorScale3D(FVector(4.f, 4.f, 4.f));
    if (UStaticMeshComponent* Mesh = Out.Target->FindComponentByClass<UStaticMeshComponent>()) Mesh->SetCollisionProfileName(TEXT("BlockAll"));
    Out.World->BeginPlay(); Out.PC->SetControlRotation(FRotator::ZeroRotator); Out.PC->SetViewTarget(Out.Pawn); Out.PC->ChangeState(FName(TEXT("Playing")));
    // GetPlayerViewPoint serves the camera-manager cache whenever its timestamp
    // is > 0; the manager cached a POV before the pawn became the view target.
    // Point it at the pawn and force one update so the cache is rebuilt.
    if (Out.PC->PlayerCameraManager)
    {
        Out.PC->PlayerCameraManager->SetViewTarget(Out.Pawn);
        Out.PC->PlayerCameraManager->UpdateCamera(0.f);
    }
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCasterRitualZeroes, "Game.Magic.CastLimits.CasterRitualZeroes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCasterRitualZeroes::RunTest(const FString& Parameters)
{
    CastSpeedTest::FFixture F; if (!CastSpeedTest::MakeFixture(*this, F, 250.f)) return false;
    F.Loadout->DebugSetPendingChainForTesting(CastSpeedTest::Chain(12));
    TestTrue(TEXT("twelve rune ritual succeeds"), F.Caster->CastAtCursor());
    TestEqual(TEXT("ritual zeroes resonance"), F.Resonance->GetCurrentChannel(), 0.f, 1e-3f);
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
