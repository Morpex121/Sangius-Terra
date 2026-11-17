#include "PlayerCharacter.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/HealthComponent.h"
#include "UI/ChainBuilderWidget.h"

#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/SkeletalMesh.h"
#include "Blueprint/UserWidget.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneCasterComponent.h"

APlayerCharacter::APlayerCharacter()
{
    PrimaryActorTick.bCanEverTick = false;

    Resonance = CreateDefaultSubobject<UResonanceComponent>(TEXT("Resonance"));
    Loadout = CreateDefaultSubobject<URuneLoadoutComponent>(TEXT("Loadout"));
    Caster = CreateDefaultSubobject<URuneCasterComponent>(TEXT("Caster"));
    Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));

    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(RootComponent);
    CameraBoom->TargetArmLength = 400.0f;
    CameraBoom->bUsePawnControlRotation = true;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    Camera->bUsePawnControlRotation = false;

    bUseControllerRotationYaw = false;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

    // P2: the native character had NO skeletal mesh assigned, so the
    // pawn rendered as an invisible capsule. Assign the project mannequin
    // mesh here so every native subclass (ATestRoomPlayerCharacter,
    // ATestRoomEnemyCharacter) is visible without a Blueprint override.
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannequinMesh(
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    if (MannequinMesh.Succeeded())
    {
        GetMesh()->SetSkeletalMesh(MannequinMesh.Object);
        GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
        GetMesh()->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));
    }
}

void APlayerCharacter::BeginPlay()
{
    Super::BeginPlay();
}

void APlayerCharacter::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);

    APlayerController* PlayerController = Cast<APlayerController>(NewController);
    if (!PlayerController || !PlayerController->IsLocalPlayerController())
    {
        return;
    }

    if (!ChainBuilderWidget)
    {
        ChainBuilderWidget = CreateWidget<UChainBuilderWidget>(PlayerController);
        if (ChainBuilderWidget)
        {
            ChainBuilderWidget->AddToViewport();
        }
    }
    if (ChainBuilderWidget)
    {
        ChainBuilderWidget->BindComponents(Loadout, Resonance);
    }
}

void APlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    // P3: this override was EMPTY, so no Enhanced Input action was ever
    // bound on the native character. The disk IMC_Default maps
    // IA_RuneSlot1..5 <- One..Five and IA_CastRune <- Q, but the
    // character had no handler for them, so the keys did nothing.
    // Bind the actions here (Enhanced Input component, per project
    // DefaultInput.ini).
    BindRuneAndLocomotionActions(PlayerInputComponent);
}

void APlayerCharacter::BindRuneAndLocomotionActions(UInputComponent* PlayerInputComponent)
{
    if (!PlayerInputComponent)
    {
        return;
    }

    // Tab opens/closes the chain builder menu through the legacy key binding
    // path: no extra input assets, and a collapsed menu would never see the
    // key itself (NativeOnKeyDown only fires while the widget is visible).
    PlayerInputComponent->BindKey(EKeys::Tab, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::ToggleChainBuilderMenu);

    UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent);
    if (!EnhancedInput)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("PlayerCharacter: input component is not an EnhancedInputComponent; "
                "rune input not bound"));
        return;
    }

    static const TCHAR* SlotActionPaths[5] =
    {
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot1"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot2"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot3"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot4"),
        TEXT("/Game/SangiusTerra/Input/IA_RuneSlot5"),
    };

    // Slot handlers: one thin wrapper per action (BindAction needs a
    // member function pointer with no extra parameters).
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, SlotActionPaths[0]),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleSlot1);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, SlotActionPaths[1]),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleSlot2);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, SlotActionPaths[2]),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleSlot3);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, SlotActionPaths[3]),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleSlot4);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, SlotActionPaths[4]),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleSlot5);

    // Cast: cast the pending chain at the cursor.
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/SangiusTerra/Input/IA_CastRune")),
        ETriggerEvent::Started, this, &APlayerCharacter::HandleCastInput);

    // Locomotion: IA_Move (Axis2D) and IA_Jump, per the disk IMC_Default rows.
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Move")),
        ETriggerEvent::Triggered, this, &APlayerCharacter::Move);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Look")),
        ETriggerEvent::Triggered, this, &APlayerCharacter::Look);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump")),
        ETriggerEvent::Started, this, &APlayerCharacter::JumpStarted);
}

void APlayerCharacter::HandleSlot1() { if (Loadout) { Loadout->AddSlotToChain(0); } }
void APlayerCharacter::HandleSlot2() { if (Loadout) { Loadout->AddSlotToChain(1); } }
void APlayerCharacter::HandleSlot3() { if (Loadout) { Loadout->AddSlotToChain(2); } }
void APlayerCharacter::HandleSlot4() { if (Loadout) { Loadout->AddSlotToChain(3); } }
void APlayerCharacter::HandleSlot5() { if (Loadout) { Loadout->AddSlotToChain(4); } }

void APlayerCharacter::HandleCastInput()
{
    if (ChainBuilderWidget && ChainBuilderWidget->IsAimBlocked())
    {
        return;
    }
    if (Caster)
    {
        Caster->CastAtCursor();
    }
}

void APlayerCharacter::ToggleChainBuilderMenu()
{
    if (ChainBuilderWidget)
    {
        ChainBuilderWidget->ToggleMenu();
    }
}

void APlayerCharacter::Move(const FInputActionValue& Value)
{
    const FVector2D MovementVector = Value.Get<FVector2D>();
    if (!Controller) { return; }

    const FRotator Rotation = Controller->GetControlRotation();
    const FRotator YawRotation(0.0f, Rotation.Yaw, 0.0f);

    const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);
    const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

    AddMovementInput(ForwardDirection, MovementVector.Y);
    AddMovementInput(RightDirection, MovementVector.X);
}

void APlayerCharacter::Look(const FInputActionValue& Value)
{
    const FVector2D LookAxisVector = Value.Get<FVector2D>();
    if (!Controller) { return; }

    AddControllerYawInput(LookAxisVector.X);
    AddControllerPitchInput(LookAxisVector.Y);
}

void APlayerCharacter::JumpStarted()
{
    Jump();
}

void APlayerCharacter::JumpEnded()
{
    StopJumping();
}
