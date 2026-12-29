// CS3: per-speed cast presentation (CANON 7-8, plan CS3).
//
// Fixture combines the two proven idioms:
//  - CS2 camera fixture (CastSpeedTests.cpp): real ULocalPlayer via
//    NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass) + SetPlayer,
//    spawned camera manager, active pawn camera, TimeSeconds bump + UpdateCamera
//    so GetPlayerViewPoint trusts the cache and the trace starts at the pawn.
//  - MAT-C2 world hygiene (MaterialContactGraphTests.cpp): UNIQUE world name
//    (NAME_None collides with WorldSettings, LevelActor.cpp:586), registered
//    FWorldContext (UWorld::Tick asserts without one), TStrongObjectPtr rooting.
//
// Damage goes through the production path UHealthComponent::ApplyDamage ->
// OnDamaged. Refunds are asserted on the resonance channel itself.
//
// CANON 7 overrides the stale plan-CS3 line "0 Void on interrupt": an
// interrupted ritual GROWS Void (it already touched the void); the tests below
// assert growth, not zero.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Magic/CastPresentationComponent.h"
#include "Runes/RuneCastSpeed.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/HealthComponent.h"
#include "Runes/DummyTarget.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"
#include "HAL/IConsoleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CastPresentationTest
{
struct FFixture
{
    TStrongObjectPtr<UWorld> World;
    APawn* Pawn = nullptr;
    APlayerController* PC = nullptr;
    URuneLoadoutComponent* Loadout = nullptr;
    UResonanceComponent* Resonance = nullptr;
    URuneCasterComponent* Caster = nullptr;
    UHealthComponent* Health = nullptr;
    UCastPresentationComponent* Presentation = nullptr;
    AActor* Target = nullptr;

    ~FFixture()
    {
        if (World.IsValid())
        {
            UWorld* RawWorld = World.Get();
            RawWorld->DestroyWorld(false);
            if (GEngine)
            {
                GEngine->DestroyWorldContext(RawWorld);
            }
        }
        // Restore the cosmetic VFX cvar the fixture disabled.
        if (IConsoleVariable* VfxVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Rune.CastVFX")))
        {
            VfxVar->Set(1);
        }
    }
};

static bool MakeFixture(FAutomationTestBase& Test, FFixture& Out, float ResonanceValue, const TCHAR* WorldName)
{
    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    Out.World.Reset(UWorld::CreateWorld(EWorldType::Game, false, FName(WorldName),
        GetTransientPackage(), false, ERHIFeatureLevel::Num, &Initialization));
    if (!Test.TestNotNull(TEXT("automation world"), Out.World.Get())) return false;
    // UWorld::Tick asserts without a registered world context (MAT-C2 idiom).
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(Out.World.Get());
    // These tests assert timing and accounting, not Niagara spawns: disable
    // the presentation-only VFX cvar so the accepted-cast effect stays out.
    if (IConsoleVariable* VfxVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Rune.CastVFX")))
    {
        VfxVar->Set(0);
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector PawnBase(15000.f, 500.f, 300.f);
    Out.Pawn = Out.World->SpawnActor<APawn>(ADefaultPawn::StaticClass(), PawnBase, FRotator::ZeroRotator, Params);
    if (!Test.TestNotNull(TEXT("fixture pawn"), Out.Pawn)) return false;

    Out.Loadout = NewObject<URuneLoadoutComponent>(Out.Pawn, TEXT("Loadout"));
    Out.Pawn->AddInstanceComponent(Out.Loadout); Out.Loadout->RegisterComponent();
    Out.Resonance = NewObject<UResonanceComponent>(Out.Pawn, TEXT("Resonance"));
    Out.Pawn->AddInstanceComponent(Out.Resonance); Out.Resonance->RegisterComponent();
    Out.Resonance->DebugSetStateForTesting(ResonanceValue, 0.f);
    Out.Health = NewObject<UHealthComponent>(Out.Pawn, TEXT("Health"));
    Out.Pawn->AddInstanceComponent(Out.Health); Out.Health->RegisterComponent();
    Out.Caster = NewObject<URuneCasterComponent>(Out.Pawn, TEXT("Caster"));
    Out.Pawn->AddInstanceComponent(Out.Caster); Out.Caster->RegisterComponent();
    UCameraComponent* Camera = NewObject<UCameraComponent>(Out.Pawn, TEXT("CastCamera"));
    Camera->SetupAttachment(Out.Pawn->GetRootComponent());
    Out.Pawn->AddInstanceComponent(Camera); Camera->RegisterComponent();
    Camera->SetActive(true);
    Camera->SetRelativeLocation(FVector::ZeroVector);
    Camera->SetRelativeRotation(FRotator::ZeroRotator);

    Out.PC = Out.World->SpawnActor<APlayerController>(APlayerController::StaticClass(), FTransform::Identity, Params);
    // CS2 closure: a spawned PC has Player=nullptr, so IsLocalController() is
    // false and the camera manager never fills its cache. Attach a real
    // ULocalPlayer exactly like UGameInstance::CreateLocalPlayer does.
    ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
    Out.PC->SetPlayer(LocalPlayer);
    if (!Out.PC->PlayerCameraManager)
    {
        Out.PC->SpawnPlayerCameraManager();
    }
    if (!Test.TestNotNull(TEXT("fixture player camera manager"), Out.PC->PlayerCameraManager.Get())) return false;
    Out.PC->Possess(Out.Pawn);

    Out.Target = Out.World->SpawnActor<ADummyTarget>(ADummyTarget::StaticClass(),
        PawnBase + FVector(500.f, 0.f, 0.f), FRotator::ZeroRotator, Params);
    if (!Test.TestNotNull(TEXT("fixture target"), Out.Target)) return false;
    Out.Target->SetActorScale3D(FVector(4.f, 4.f, 4.f));
    if (UStaticMeshComponent* Mesh = Out.Target->FindComponentByClass<UStaticMeshComponent>())
    {
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
    }

    Out.World->BeginPlay();
    // A transient world has no GameMode, so UWorld::BeginPlay alone never
    // dispatches actor BeginPlay (it routes through GameMode->StartPlay ->
    // GameState->HandleBeginPlay). NotifyBeginPlay is the canonical dispatch
    // (WorldSettings.cpp:363): BeginPlay for every actor plus SetBegunPlay(true).
    // Without it Health stays 0 (ApplyDamage no-ops on a dead owner) and the
    // caster never creates its presentation component.
    Out.World->GetWorldSettings()->NotifyBeginPlay();
    Out.PC->SetControlRotation(FRotator::ZeroRotator);
    Out.PC->SetViewTarget(Out.Pawn);
    Out.PC->ChangeState(FName(TEXT("Playing")));
    Out.PC->PlayerCameraManager->SetViewTarget(Out.Pawn);
    // FillCameraCache stamps World->TimeSeconds; GetPlayerViewPoint only trusts
    // the cache when that stamp is > 0 (CS2 closure, PlayerController.cpp:1010).
    Out.World->TimeSeconds += 0.1;
    Out.PC->PlayerCameraManager->UpdateCamera(0.f);

    // The caster creates its presentation component in BeginPlay (CS3 hook).
    Out.Presentation = Out.Pawn->FindComponentByClass<UCastPresentationComponent>();
    return Test.TestNotNull(TEXT("presentation component created by caster"), Out.Presentation);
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

static float ChainCost(const UResonanceComponent* Resonance, const TArray<FRune>& InChain)
{
    float Cost = 0.f;
    for (const float Part : Resonance->DistributeCost(InChain))
    {
        Cost += Part;
    }
    return Cost;
}

// Small fixed steps so the completion timer and the 1 s recovery timer behave
// exactly as in a live world (MAT-C2 stepping idiom, no physics drive needed).
static void StepWorld(UWorld* World, float Seconds)
{
    constexpr float Dt = 0.05f;
    const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
    for (int32 Step = 0; Step < Steps; ++Step)
    {
        // FTimerManager::Tick early-returns when LastTickedFrame == GFrameCounter
        // (TimerManager.h:466). World->Tick does not advance GFrameCounter (the
        // engine loop does), so without this the timer manager ticks once per
        // test and completion timers never fire.
        ++GFrameCounter;
        World->Tick(ELevelTick::LEVELTICK_All, Dt);
    }
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastPresentationImpulseInstantTest,
    "Game.Magic.Presentation.ImpulseInstant",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastPresentationImpulseInstantTest::RunTest(const FString& Parameters)
{
    CastPresentationTest::FFixture F;
    if (!CastPresentationTest::MakeFixture(*this, F, 250.f, TEXT("CastPresentationImpulseWorld"))) return false;

    int32 Completed = 0;
    int32 Interrupted = 0;
    ECastSpeed CompletedSpeed = ECastSpeed::None;
    F.Presentation->OnPresentationCompleted.AddLambda([&](ECastSpeed Speed) { ++Completed; CompletedSpeed = Speed; });
    F.Presentation->OnPresentationInterrupted.AddLambda([&](ECastSpeed, float) { ++Interrupted; });

    const TArray<FRune> Runes = CastPresentationTest::Chain(3);
    const float Cost = CastPresentationTest::ChainCost(F.Resonance, Runes);
    F.Loadout->DebugSetPendingChainForTesting(Runes);

    TestTrue(TEXT("three rune impulse accepted"), F.Caster->CastAtCursor());
    TestEqual(TEXT("resolved speed is impulse"),
        static_cast<uint8>(F.Caster->GetLastCastSpeed()), static_cast<uint8>(ECastSpeed::Impulse));
    TestFalse(TEXT("impulse never channels"), F.Presentation->IsChanneling());
    TestEqual(TEXT("impulse has zero delay"), F.Presentation->GetElapsedTime(), 0.f);
    TestEqual(TEXT("impulse completes immediately"), Completed, 1);
    TestEqual(TEXT("completion reports impulse"),
        static_cast<uint8>(CompletedSpeed), static_cast<uint8>(ECastSpeed::Impulse));
    TestEqual(TEXT("impulse is never interrupted"), Interrupted, 0);
    // Non-depleting resonance (owner 2026-11-23): impulse grows the counter +1/rune.
    TestEqual(TEXT("impulse grows resonance +3 (250+3)"), F.Resonance->GetCurrentChannel(), 250.f + Runes.Num(), 1e-3f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastPresentationCastWindowTest,
    "Game.Magic.Presentation.CastWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastPresentationCastWindowTest::RunTest(const FString& Parameters)
{
    // Early interrupt: inside the first 0.15 s damage refunds the full cost.
    {
        CastPresentationTest::FFixture F;
        if (!CastPresentationTest::MakeFixture(*this, F, 250.f, TEXT("CastPresentationCastEarlyWorld"))) return false;

        int32 Completed = 0;
        int32 Interrupted = 0;
        float LastRefund = 0.f;
        F.Presentation->OnPresentationCompleted.AddLambda([&](ECastSpeed) { ++Completed; });
        F.Presentation->OnPresentationInterrupted.AddLambda([&](ECastSpeed, float Refunded) { ++Interrupted; LastRefund = Refunded; });

        const TArray<FRune> Runes = CastPresentationTest::Chain(10);
        const float Cost = CastPresentationTest::ChainCost(F.Resonance, Runes);
        F.Loadout->DebugSetPendingChainForTesting(Runes);

        TestTrue(TEXT("ten rune cast accepted"), F.Caster->CastAtCursor());
        TestEqual(TEXT("resolved speed is cast"),
            static_cast<uint8>(F.Caster->GetLastCastSpeed()), static_cast<uint8>(ECastSpeed::Cast));
        TestTrue(TEXT("cast channels a short animation"), F.Presentation->IsChanneling());
        TestEqual(TEXT("cast duration 0.4 s"), F.Presentation->GetActiveDuration(), 0.4f, 1e-4f);
        TestEqual(TEXT("cast grows resonance +10 (250+10)"), F.Resonance->GetCurrentChannel(), 250.f + Runes.Num(), 1e-3f);

        CastPresentationTest::StepWorld(F.World.Get(), 0.05f);
        TestTrue(TEXT("still inside the early window"),
            F.Presentation->GetElapsedTime() <= F.Presentation->CastEarlyInterruptWindow + 1e-4f);
        F.Health->ApplyDamage(5.f);
        TestFalse(TEXT("early damage interrupts the cast"), F.Presentation->IsChanneling());
        // Non-depleting resonance (owner 2026-11-23): interrupt refunds nothing.
        TestEqual(TEXT("early interrupt refunds nothing (counter stays 260)"), F.Resonance->GetCurrentChannel(), 260.f, 1e-3f);
        TestEqual(TEXT("interrupt event reports zero refund"), LastRefund, 0.f, 1e-3f);
        TestEqual(TEXT("one interrupt"), Interrupted, 1);
        TestEqual(TEXT("no completion on interrupt"), Completed, 0);
    }

    // Late interrupt: after the window the animation is committed - no refund,
    // and the cast still completes after its full duration.
    {
        CastPresentationTest::FFixture F;
        if (!CastPresentationTest::MakeFixture(*this, F, 250.f, TEXT("CastPresentationCastLateWorld"))) return false;

        int32 Completed = 0;
        int32 Interrupted = 0;
        F.Presentation->OnPresentationCompleted.AddLambda([&](ECastSpeed) { ++Completed; });
        F.Presentation->OnPresentationInterrupted.AddLambda([&](ECastSpeed, float) { ++Interrupted; });

        const TArray<FRune> Runes = CastPresentationTest::Chain(10);
        F.Loadout->DebugSetPendingChainForTesting(Runes);
        TestTrue(TEXT("ten rune cast accepted (late case)"), F.Caster->CastAtCursor());
        TestTrue(TEXT("cast channels (late case)"), F.Presentation->IsChanneling());

        CastPresentationTest::StepWorld(F.World.Get(), 0.2f);
        TestTrue(TEXT("past the early window but still animating"), F.Presentation->IsChanneling());
        const float AfterSpend = F.Resonance->GetCurrentChannel();
        F.Health->ApplyDamage(5.f);
        TestTrue(TEXT("late damage does not interrupt"), F.Presentation->IsChanneling());
        TestEqual(TEXT("late damage refunds nothing"), F.Resonance->GetCurrentChannel(), AfterSpend, 1e-3f);
        TestEqual(TEXT("no interrupt event"), Interrupted, 0);

        CastPresentationTest::StepWorld(F.World.Get(), 0.3f);
        TestFalse(TEXT("cast completes after its duration"), F.Presentation->IsChanneling());
        TestEqual(TEXT("completion event"), Completed, 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastPresentationRitualInterruptTest,
    "Game.Magic.Presentation.RitualInterrupt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCastPresentationRitualInterruptTest::RunTest(const FString& Parameters)
{
    // Damage during the channel: 50% refund and Void growth (CANON 7).
    {
        CastPresentationTest::FFixture F;
        if (!CastPresentationTest::MakeFixture(*this, F, 250.f, TEXT("CastPresentationRitualWorld"))) return false;

        int32 Completed = 0;
        int32 Interrupted = 0;
        float LastRefund = 0.f;
        ECastSpeed InterruptedSpeed = ECastSpeed::None;
        F.Presentation->OnPresentationCompleted.AddLambda([&](ECastSpeed) { ++Completed; });
        F.Presentation->OnPresentationInterrupted.AddLambda([&](ECastSpeed Speed, float Refunded)
        {
            ++Interrupted; LastRefund = Refunded; InterruptedSpeed = Speed;
        });

        const TArray<FRune> Runes = CastPresentationTest::Chain(12);
        F.Loadout->DebugSetPendingChainForTesting(Runes);
        TestTrue(TEXT("twelve rune ritual accepted"), F.Caster->CastAtCursor());
        TestEqual(TEXT("resolved speed is ritual"),
            static_cast<uint8>(F.Caster->GetLastCastSpeed()), static_cast<uint8>(ECastSpeed::Ritual));
        TestEqual(TEXT("ritual grows resonance +12 (250+12), never zeroes"), F.Resonance->GetCurrentChannel(), 262.f, 1e-3f);
        TestTrue(TEXT("ritual channels"), F.Presentation->IsChanneling());
        TestEqual(TEXT("ritual duration 2.5 s"), F.Presentation->GetActiveDuration(), 2.5f, 1e-4f);

        const float VoidBefore = F.Resonance->GetVoidEnergy();
        F.Health->ApplyDamage(10.f);
        TestFalse(TEXT("damage cancels the ritual"), F.Presentation->IsChanneling());
        // Non-depleting resonance (owner 2026-11-23): interrupt refunds nothing.
        TestEqual(TEXT("ritual interrupt refunds nothing (counter stays 262)"), F.Resonance->GetCurrentChannel(), 262.f, 1e-3f);
        // CANON 7: ...and GROWS Void, never resets it (overrides plan-CS3 "0 Void").
        TestTrue(TEXT("ritual interrupt grows void"), F.Resonance->GetVoidEnergy() > VoidBefore);
        TestEqual(TEXT("void grows by the ritual price"), F.Resonance->GetVoidEnergy(),
            VoidBefore + F.Presentation->RitualInterruptVoidPerRune * Runes.Num(), 1e-3f);
        TestEqual(TEXT("interrupt event count"), Interrupted, 1);
        TestEqual(TEXT("interrupt reports ritual"),
            static_cast<uint8>(InterruptedSpeed), static_cast<uint8>(ECastSpeed::Ritual));
        TestEqual(TEXT("interrupt event reports zero refund"), LastRefund, 0.f, 1e-3f);
        TestEqual(TEXT("no completion on interrupt"), Completed, 0);

        // A second hit must not change the counter (no refund to double).
        F.Health->ApplyDamage(10.f);
        TestEqual(TEXT("no double refund"), F.Resonance->GetCurrentChannel(), 262.f, 1e-3f);
        TestEqual(TEXT("still one interrupt"), Interrupted, 1);
    }

    // Untouched ritual runs the full channel and completes (no refund due).
    {
        CastPresentationTest::FFixture F;
        if (!CastPresentationTest::MakeFixture(*this, F, 250.f, TEXT("CastPresentationRitualDoneWorld"))) return false;

        int32 Completed = 0;
        int32 Interrupted = 0;
        F.Presentation->OnPresentationCompleted.AddLambda([&](ECastSpeed) { ++Completed; });
        F.Presentation->OnPresentationInterrupted.AddLambda([&](ECastSpeed, float) { ++Interrupted; });

        F.Loadout->DebugSetPendingChainForTesting(CastPresentationTest::Chain(12));
        TestTrue(TEXT("ritual accepted (completion case)"), F.Caster->CastAtCursor());
        TestTrue(TEXT("ritual channels (completion case)"), F.Presentation->IsChanneling());
        CastPresentationTest::StepWorld(F.World.Get(), 2.6f);
        TestFalse(TEXT("ritual completes after its channel"), F.Presentation->IsChanneling());
        TestEqual(TEXT("ritual completion event"), Completed, 1);
        TestEqual(TEXT("untouched ritual is not interrupted"), Interrupted, 0);
    }
    return true;
}

#endif
