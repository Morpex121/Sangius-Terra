#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Levels/TestRoomGameMode.h"
#include "EnhancedInputComponent.h"
#include "Engine/World.h"
#include "InputAction.h"

namespace RuneInputSingleBindingTest
{
    class ATestPlayerCharacter final : public ATestRoomPlayerCharacter
    {
    public:
        using ATestRoomPlayerCharacter::SetupPlayerInputComponent;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneInputSingleBindingTest,
    "Game.Levels.RuneInputSingleBinding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneInputSingleBindingTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(false)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr,
        true, ERHIFeatureLevel::Num, &Initialization);
    if (!TestNotNull(TEXT("Input binding test world created"), World))
    {
        return false;
    }

    RuneInputSingleBindingTest::ATestPlayerCharacter* Player =
        World->SpawnActor<RuneInputSingleBindingTest::ATestPlayerCharacter>();
    UEnhancedInputComponent* Input = NewObject<UEnhancedInputComponent>(World);
    if (!TestNotNull(TEXT("Native player spawned"), Player) ||
        !TestNotNull(TEXT("Enhanced input component created"), Input))
    {
        World->DestroyWorld(false);
        return false;
    }

    Player->SetupPlayerInputComponent(Input);

    static const TCHAR* SlotActionPaths[5] =
    {
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot1"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot2"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot3"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot4"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot5"),
    };

    const auto& Bindings = Input->GetActionEventBindings();
    for (int32 Slot = 0; Slot < 5; ++Slot)
    {
        const UInputAction* ExpectedAction = LoadObject<UInputAction>(nullptr,
            SlotActionPaths[Slot]);
        int32 Matches = 0;
        for (const TUniquePtr<FEnhancedInputActionEventBinding>& BindingPtr : Bindings)
        {
            if (BindingPtr && BindingPtr->GetAction() == ExpectedAction)
            {
                ++Matches;
            }
        }
        TestEqual(FString::Printf(TEXT("Rune slot %d has exactly one handler"), Slot + 1),
            Matches, 1);
    }

    World->DestroyWorld(false);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
