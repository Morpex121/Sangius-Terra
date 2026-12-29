#include "PhysicsRoomGameMode.h"

#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/PackageName.h"
#include "GameFramework/Pawn.h"

APhysicsRoomGameMode::APhysicsRoomGameMode()
{
    PlayerControllerClass = APhysicsRoomPlayerController::StaticClass();
    if (!FPackageName::DoesPackageExist(TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter"))) return;
    static ConstructorHelpers::FClassFinder<APawn> Character(
        TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter"));
    if (Character.Succeeded())
    {
        DefaultPawnClass = Character.Class;
    }
}

void APhysicsRoomPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    SetInputMode(FInputModeGameOnly());
    bShowMouseCursor = false;
    ApplyGameplayInputContexts();
}

void APhysicsRoomPlayerController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    ApplyGameplayInputContexts();
}

void APhysicsRoomPlayerController::ApplyGameplayInputContexts()
{
    ULocalPlayer* LocalPlayer = GetLocalPlayer();
    UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (!Input)
    {
        return;
    }

    // The retained pawn's bound handlers consume these project-owned contexts.
    const TCHAR* ContextPaths[] = {
        TEXT("/Game/Input/IMC_Default.IMC_Default"),
        TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook")
    };
    for (const TCHAR* Path : ContextPaths)
    {
        UInputMappingContext* Context = LoadObject<UInputMappingContext>(nullptr, Path);
        if (Context && !GameplayContexts.Contains(Context))
        {
            Input->AddMappingContext(Context, 0);
            GameplayContexts.Add(Context);
        }
    }
}

void APhysicsRoomPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
    ULocalPlayer* LocalPlayer = GetLocalPlayer();
    UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (Input)
    {
        for (UInputMappingContext* Context : GameplayContexts)
        {
            if (Context) Input->RemoveMappingContext(Context);
        }
    }
    GameplayContexts.Reset();
    Super::EndPlay(Reason);
}
