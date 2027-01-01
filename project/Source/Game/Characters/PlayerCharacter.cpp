#include "PlayerCharacter.h"
#include "Combat/StatusEffectComponent.h"
#include "Characters/TerraCharacterMovement.h"
#include "Playable/PlayableLabMapGate.h"
#include "Engine/World.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/HealthComponent.h"
#include "Runes/RuneParkour.h"
#include "Runes/RunePhysicsTypes.h"
#include "Engine/LocalPlayer.h"
#include "UI/ChainBuilderWidget.h"

#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/PackageName.h"
#include "Engine/SkeletalMesh.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextRenderComponent.h"
#include "TimerManager.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/RuneCasterComponent.h"

APlayerCharacter::APlayerCharacter(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UTerraCharacterMovement>(ACharacter::CharacterMovementComponentName))
{
    // Fallback WASD polling (only when /Game/Input mappings are absent) reads
    // the held-key flags here; with Enhanced Input bound Tick returns immediately.
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;

    Resonance = CreateDefaultSubobject<UResonanceComponent>(TEXT("Resonance"));
    Loadout = CreateDefaultSubobject<URuneLoadoutComponent>(TEXT("Loadout"));
    Caster = CreateDefaultSubobject<URuneCasterComponent>(TEXT("Caster"));
    Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
    CreateDefaultSubobject<UStatusEffectComponent>(TEXT("WorldStatusEffects"));
    Parkour = CreateDefaultSubobject<URuneParkour>(TEXT("Parkour"));

    // First-person: zero-length boom at eye height, camera follows control rotation.
    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(RootComponent);
    CameraBoom->TargetArmLength = 0.0f;
    CameraBoom->bUsePawnControlRotation = true;
    CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, 64.0f));

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    Camera->bUsePawnControlRotation = false;

    bUseControllerRotationYaw = true;
    bUseControllerRotationPitch = false;
    bUseControllerRotationRoll = false;
    GetCharacterMovement()->bOrientRotationToMovement = false;
    GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);
    GetCharacterMovement()->MaxWalkSpeed = BaseWalkSpeed;

    // P2: the native character had NO skeletal mesh assigned, so the
    // pawn rendered as an invisible capsule. Assign the project mannequin
    // mesh here so every native subclass (ATestRoomPlayerCharacter,
    // ATestRoomEnemyCharacter) is visible without a Blueprint override.
    if (FPackageName::DoesPackageExist(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")))
    {
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MannequinMesh(
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    if (MannequinMesh.Succeeded())
    {
        GetMesh()->SetSkeletalMesh(MannequinMesh.Object);
        GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -88.0f));
        GetMesh()->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));
    }
    }
    // First-person: hide the owner's body so it does not block the camera.
    GetMesh()->SetOwnerNoSee(true);
}

void APlayerCharacter::BeginPlay()
{
    Super::BeginPlay();
    // Snappy Earth-feel platforming (owner playtest 2026-11-23): the default
    // floaty jump had long hang time and slow fall. Higher gravity scale makes
    // the apex transition and fall quicker; world gravity stays -980 (CANON).
    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->GravityScale = 1.6f;
        Move->JumpZVelocity = 620.0f;
        Move->AirControl = 0.35f;
        Move->BrakingDecelerationFalling = 0.0f;
    }
}

void APlayerCharacter::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);

    if (Loadout && Camera)
    {
        int32 ClawSlot = INDEX_NONE;
        for (int32 Index = 0; Index < 5; ++Index)
        {
            if (Loadout->GetSlotRune(Index) == ERuneId::Claw) { ClawSlot = Index; break; }
        }
        if (ClawSlot != INDEX_NONE)
        {
            UTextRenderComponent* Toast = NewObject<UTextRenderComponent>(this);
            Toast->SetupAttachment(Camera);
            Toast->SetRelativeLocation(FVector(150.f, 0.f, 0.f));
            Toast->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
            Toast->SetText(FText::FromString(FString::Printf(
                TEXT("Коготь (слот %d) + Q = разрубить объект"), ClawSlot + 1)));
            Toast->SetWorldSize(8.f);
            Toast->SetHorizontalAlignment(EHTA_Center);
            Toast->SetVerticalAlignment(EVRTA_TextCenter);
            Toast->SetTextRenderColor(FColor(235, 244, 255));
            Toast->RegisterComponent();
            if (UWorld* World = GetWorld())
            {
                FTimerHandle ToastTimer;
                World->GetTimerManager().SetTimer(ToastTimer, FTimerDelegate::CreateLambda([Toast]()
                {
                    if (IsValid(Toast)) { Toast->DestroyComponent(); }
                }), 8.f, false);
            }
        }
    }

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
    // LOG-44 balance: no playtest resonance seed. Canon start is BaseCapacity (10);
    // cast power grows +1/rune so the owner can feel progression (impulse<=3 at 10,
    // cast 100, ritual+menu 200, long 400). The old RefundChannel(400) seed unlocked
    // everything instantly and hid the progression curve.
    // PlayRoom/TestRoom modes never applied the project IMCs (only the PhysicsRoom
    // controller did), so Q/slots/mouselook were dead in PIE. Apply them here.
    if (ULocalPlayer* LP = PlayerController->GetLocalPlayer())
    {
        if (UEnhancedInputLocalPlayerSubsystem* Input = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
        {
            const TCHAR* ContextPaths[] = {
                TEXT("/Game/Input/IMC_Default.IMC_Default"),
                TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook")
            };
            for (const TCHAR* Path : ContextPaths)
            {
                if (UInputMappingContext* Context = LoadObject<UInputMappingContext>(nullptr, Path))
                {
                    Input->AddMappingContext(Context, 0);
                }
            }
        }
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
    // Clear chain (manual) and toggle 15 s auto-clear.
    PlayerInputComponent->BindKey(EKeys::BackSpace, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleClearChain);
    PlayerInputComponent->BindKey(EKeys::Y, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleToggleAutoClear);
    // CANON 8: C Gebo grapple, V Raido dash (legacy key path, no extra IA assets).
    PlayerInputComponent->BindKey(EKeys::C, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleGrappleInput);
    PlayerInputComponent->BindKey(EKeys::C, EInputEvent::IE_Released, this,
        &APlayerCharacter::HandleGrappleRelease);
    PlayerInputComponent->BindKey(EKeys::V, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleDashInput);
    // Raido dash also on double-tap Shift (owner preferred binding).
    PlayerInputComponent->BindKey(EKeys::LeftShift, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleShiftInput);
    PlayerInputComponent->BindKey(EKeys::RightShift, EInputEvent::IE_Pressed, this,
        &APlayerCharacter::HandleRightShiftInput);
    PlayerInputComponent->BindKey(EKeys::LeftShift, EInputEvent::IE_Released, this,
        &APlayerCharacter::HandleShiftReleased);
    PlayerInputComponent->BindKey(EKeys::RightShift, EInputEvent::IE_Released, this,
        &APlayerCharacter::HandleRightShiftReleased);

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
    // Mouse look lives in IA_MouseLook (IMC_MouseLook: Mouse2D + Negate), not IA_Look
    // (which only has a gamepad dead-zone row). Bind it so mouse aim works.
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_MouseLook")),
        ETriggerEvent::Triggered, this, &APlayerCharacter::Look);
    EnhancedInput->BindAction(
        LoadObject<UInputAction>(nullptr, TEXT("/Game/Input/Actions/IA_Jump")),
        ETriggerEvent::Triggered, this, &APlayerCharacter::HandleJumpAction);

    // TERRALAB-PLAYABLE-EXPERIENCE-1: /Game/Input (IMC_Default, IA_Move/Look/Jump)
    // is not tracked content, so an isolated checkout has no action mappings and
    // keyboard/mouse movement would be dead. Bind legacy key axes only when that
    // context is missing; the authored project keeps its single Enhanced Input path.
    const bool bTerraLab = GetWorld() && PlayableLabMapGate::IsTerraLabMap(GetWorld()->GetMapName());
    bFallbackInputBound = bTerraLab &&
        LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Input/IMC_Default.IMC_Default")) == nullptr;
    SetActorTickEnabled(bFallbackInputBound);
    if (bFallbackInputBound)
    {
        PlayerInputComponent->BindAxisKey(EKeys::MouseX, this, &APlayerCharacter::FallbackLookYaw);
        PlayerInputComponent->BindAxisKey(EKeys::MouseY, this, &APlayerCharacter::FallbackLookPitch);
        PlayerInputComponent->BindKey(EKeys::W, IE_Pressed, this, &APlayerCharacter::FallbackForwardPressed);
        PlayerInputComponent->BindKey(EKeys::W, IE_Released, this, &APlayerCharacter::FallbackForwardReleased);
        PlayerInputComponent->BindKey(EKeys::S, IE_Pressed, this, &APlayerCharacter::FallbackBackPressed);
        PlayerInputComponent->BindKey(EKeys::S, IE_Released, this, &APlayerCharacter::FallbackBackReleased);
        PlayerInputComponent->BindKey(EKeys::D, IE_Pressed, this, &APlayerCharacter::FallbackRightPressed);
        PlayerInputComponent->BindKey(EKeys::D, IE_Released, this, &APlayerCharacter::FallbackRightReleased);
        PlayerInputComponent->BindKey(EKeys::A, IE_Pressed, this, &APlayerCharacter::FallbackLeftPressed);
        PlayerInputComponent->BindKey(EKeys::A, IE_Released, this, &APlayerCharacter::FallbackLeftReleased);
        PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &APlayerCharacter::JumpStarted);
        PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &APlayerCharacter::JumpEnded);
        PlayerInputComponent->BindKey(EKeys::One, IE_Pressed, this, &APlayerCharacter::HandleSlot1);
        PlayerInputComponent->BindKey(EKeys::Two, IE_Pressed, this, &APlayerCharacter::HandleSlot2);
        PlayerInputComponent->BindKey(EKeys::Three, IE_Pressed, this, &APlayerCharacter::HandleSlot3);
        PlayerInputComponent->BindKey(EKeys::Four, IE_Pressed, this, &APlayerCharacter::HandleSlot4);
        PlayerInputComponent->BindKey(EKeys::Five, IE_Pressed, this, &APlayerCharacter::HandleSlot5);
        PlayerInputComponent->BindKey(EKeys::Q, IE_Pressed, this, &APlayerCharacter::HandleCastInput);
    }
}

void APlayerCharacter::FallbackLookYaw(float Value)
{
    if (Value != 0.f)
    {
        AddControllerYawInput(Value);
    }
}

void APlayerCharacter::FallbackLookPitch(float Value)
{
    if (Value != 0.f)
    {
        AddControllerPitchInput(Value);
    }
}

void APlayerCharacter::FallbackForwardPressed() { bFallbackForward = true; }
void APlayerCharacter::FallbackForwardReleased() { bFallbackForward = false; }
void APlayerCharacter::FallbackBackPressed() { bFallbackBack = true; }
void APlayerCharacter::FallbackBackReleased() { bFallbackBack = false; }
void APlayerCharacter::FallbackRightPressed() { bFallbackRight = true; }
void APlayerCharacter::FallbackRightReleased() { bFallbackRight = false; }
void APlayerCharacter::FallbackLeftPressed() { bFallbackLeft = true; }
void APlayerCharacter::FallbackLeftReleased() { bFallbackLeft = false; }

void APlayerCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!bFallbackInputBound || !Controller)
    {
        return;
    }
    const float Forward = (bFallbackForward ? 1.f : 0.f) - (bFallbackBack ? 1.f : 0.f);
    const float Right = (bFallbackRight ? 1.f : 0.f) - (bFallbackLeft ? 1.f : 0.f);
    if (Forward == 0.f && Right == 0.f)
    {
        return;
    }
    const FRotator YawRotation(0.0f, Controller->GetControlRotation().Yaw, 0.0f);
    if (Forward != 0.f)
    {
        AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X), Forward);
    }
    if (Right != 0.f)
    {
        AddMovementInput(FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y), Right);
    }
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

void APlayerCharacter::HandleClearChain()
{
    if (Loadout) { Loadout->ClearChain(); }
}

void APlayerCharacter::HandleToggleAutoClear()
{
    if (Loadout) { Loadout->ToggleAutoClear(); }
}

void APlayerCharacter::HandleGrappleInput()
{
    if (Parkour) { Parkour->GrappleAttach(GetViewRotation().Vector()); }
}
void APlayerCharacter::HandleGrappleRelease()
{
    if (Parkour) { Parkour->ReleaseGrapple(); }
}
void APlayerCharacter::HandleDashInput()
{
    if (Parkour)
    {
        // LOG-44 playtest design: V dash distance scales with resonance
        // (sqrt, diminishing); fallback R10 matches the canon start capacity.
        const float R = Resonance ? Resonance->GetAvailableChannel() : 10.f;
        Parkour->Dash(GetViewRotation().Vector(), RunePhysicsTuning::VDashDistanceUU(R));
    }
}

void APlayerCharacter::HandleShiftInput()
{
    PressSprintKey(1);
}

void APlayerCharacter::HandleRightShiftInput()
{
    PressSprintKey(2);
}

void APlayerCharacter::PressSprintKey(uint8 KeyBit)
{
    const bool AlreadyHeld=HeldSprintKeys!=0;
    HeldSprintKeys|=KeyBit;
    if (AlreadyHeld) return;
    // Held Shift = sprint.
    if (GetCharacterMovement()) { GetCharacterMovement()->MaxWalkSpeed = SprintSpeed; }
    if (!Parkour || !GetWorld()) { return; }
    const double Now = GetWorld()->GetTimeSeconds();
    // Double-tap Shift within 0.3 s = Raido dash (coexists with held-sprint).
    if (Now >= LastShiftPressTime && Now - LastShiftPressTime <= ShiftDoubleTapSeconds)
    {
        // LOG-44 playtest design: double-Shift dash is a fixed combat-control
        // distance, independent of resonance (V dash scales, Shift does not).
        Parkour->Dash(GetViewRotation().Vector(), RunePhysicsTuning::ShiftDashUU);
        LastShiftPressTime = -1000.0;
    }
    else
    {
        LastShiftPressTime = Now;
    }
}

void APlayerCharacter::HandleShiftReleased()
{
    ReleaseSprintKey(1);
}

void APlayerCharacter::HandleRightShiftReleased()
{
    ReleaseSprintKey(2);
}

void APlayerCharacter::ReleaseSprintKey(uint8 KeyBit)
{
    HeldSprintKeys &= ~KeyBit;
    if (!HeldSprintKeys && GetCharacterMovement()) { GetCharacterMovement()->MaxWalkSpeed = BaseWalkSpeed; }
}
void APlayerCharacter::HandleTeleportInput()
{
    if (Parkour) { Parkour->AetherTeleport(GetViewRotation().Vector()); }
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

// IA_Jump triggers on both edges. A release followed by a press on
// consecutive frames does not generate another Started event.
void APlayerCharacter::HandleJumpAction(const FInputActionValue& Value)
{
    if (Value.IsNonZero()) JumpStarted();
    else JumpEnded();
}

void APlayerCharacter::JumpStarted()
{
    // Second Space in air = Raido double-jump (vertical launch); ground = normal jump.
    if (Parkour && GetCharacterMovement()->IsFalling())
    {
        Parkour->ExplosionJump();
    }
    else
    {
        Jump();
        BeginMantleWindow();
    }
}

void APlayerCharacter::JumpEnded()
{
    StopJumping();
}

void APlayerCharacter::BeginMantleWindow()
{
    // Poll for a mantleable ledge while airborne; TryMantle clears the timer on
    // landing or a successful clamber. Timer-driven (no permanent per-frame tick).
    GetWorldTimerManager().SetTimer(MantleTimer, this, &APlayerCharacter::TryMantle, 0.05f, true);
}

void APlayerCharacter::TryMantle()
{
    UCharacterMovementComponent* Move = GetCharacterMovement();
    UWorld* World = GetWorld();
    if (!Move || !World) { return; }
    if (!Move->IsFalling())
    {
        GetWorldTimerManager().ClearTimer(MantleTimer);
        return;
    }

    // Mantle toward the movement direction (fall back to facing).
    FVector Dir = Move->GetCurrentAcceleration();
    Dir.Z = 0.0f;
    if (Dir.IsNearlyZero()) { Dir = GetActorForwardVector(); Dir.Z = 0.0f; }
    if (Dir.IsNearlyZero()) { return; }
    Dir.Normalize();

    const FVector Loc = GetActorLocation();
    const float CapsuleHalf = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(Mantle), false, this);

    // Forward trace at chest height to find an obstacle face.
    FHitResult WallHit;
    const FVector ChestStart = Loc + FVector(0.0f, 0.0f, CapsuleHalf * 0.5f);
    if (!World->LineTraceSingleByChannel(WallHit, ChestStart, ChestStart + Dir * 120.0f, ECC_Visibility, Params))
    {
        return;
    }

    // Trace down from above the obstacle to find a standable ledge top.
    const FVector AboveStart = WallHit.ImpactPoint + Dir * 40.0f + FVector(0.0f, 0.0f, 200.0f);
    FHitResult TopHit;
    if (!World->LineTraceSingleByChannel(TopHit, AboveStart, AboveStart - FVector(0.0f, 0.0f, 260.0f), ECC_Visibility, Params))
    {
        return;
    }
    const float FeetZ = Loc.Z - CapsuleHalf;
    const float LedgeHeight = TopHit.ImpactPoint.Z - FeetZ;
    if (LedgeHeight < 30.0f || LedgeHeight > 200.0f || TopHit.ImpactNormal.Z < 0.7f)
    {
        return; // a step, too tall, or not a walkable top
    }

    // Clamber: launch up and forward onto the ledge.
    LaunchCharacter(FVector(Dir.X * 250.0f, Dir.Y * 250.0f, 650.0f), true, true);
    GetWorldTimerManager().ClearTimer(MantleTimer);
}
