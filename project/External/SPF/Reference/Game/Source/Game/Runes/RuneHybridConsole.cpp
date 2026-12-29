#include "RuneHybridConvexActor.h"
#include "RuneEffectSolver.h"

#include "Components/DynamicMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Generators/GridBoxMeshGenerator.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputSubsystems.h"
#include "Components/DirectionalLightComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/DefaultPawn.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

DEFINE_LOG_CATEGORY_STATIC(LogRuneHybridConsole, Log, All);

namespace
{
constexpr float ReachCm = 2000;
constexpr float SpawnDistanceCm = 300;
constexpr float PointImpulseKgCmPerSecond = 1000;
constexpr float PreviewSeconds = 5;

void Notify(const FString& Message)
{
    UE_LOG(LogRuneHybridConsole, Display, TEXT("%s"), *Message);
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(INDEX_NONE, 8, FColor::Cyan, Message);
    }
}

bool PlayerView(UWorld* World, FVector& Origin, FRotator& Rotation)
{
    APlayerController* Player = World && World->IsGameWorld() ? World->GetFirstPlayerController() : nullptr;
    if (!IsValid(Player))
    {
        Notify(TEXT("HybridRefused:NoGamePlayer"));
        return false;
    }
    Player->GetPlayerViewPoint(Origin, Rotation);
    return true;
}

ARuneHybridConvexActor* SpawnHybrid(UWorld* World)
{
    FVector Origin;
    FRotator Rotation;
    if (!PlayerView(World, Origin, Rotation))
    {
        return nullptr;
    }
    const FVector Location = Origin + Rotation.Vector() * SpawnDistanceCm;
    if (World->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_PhysicsBody,
        FCollisionShape::MakeBox(FVector(51))))
    {
        Notify(TEXT("HybridRefused:SpawnBlocked"));
        return nullptr;
    }
    ARuneHybridConvexActor* Body = World->SpawnActor<ARuneHybridConvexActor>(Location, FRotator::ZeroRotator);
    if (IsValid(Body))
    {
        Body->SetOwner(World->GetFirstPlayerController());
        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridSpawn:%s %s"), *Body->GetName(), *Body->LastResult);
    }
    return Body;
}

UBoxComponent* AddStageBox(AActor* Stage, UBoxComponent* Root, const FVector& Center, const FVector& Extent)
{
    UBoxComponent* Box = NewObject<UBoxComponent>(Stage);
    Stage->AddInstanceComponent(Box);
    if (Root)
    {
        Box->SetupAttachment(Root);
    }
    else
    {
        Stage->SetRootComponent(Box);
    }
    Box->SetBoxExtent(Extent);
    Box->SetWorldLocation(Center);
    Box->SetCollisionObjectType(ECC_WorldStatic);
    Box->SetCollisionResponseToAllChannels(ECR_Block);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Box->RegisterComponent();
    UE::Geometry::FGridBoxMeshGenerator Generator;
    Generator.Box = UE::Geometry::FOrientedBox3d(FVector3d::ZeroVector, FVector3d(Extent));
    Generator.EdgeVertices = UE::Geometry::FIndex3i(2, 2, 2);
    Generator.Generate();
    UDynamicMeshComponent* Surface = NewObject<UDynamicMeshComponent>(Stage);
    Stage->AddInstanceComponent(Surface);
    Surface->SetupAttachment(Box);
    Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Surface->SetMesh(UE::Geometry::FDynamicMesh3(&Generator));
    Surface->RegisterComponent();
    return Box;
}

bool SetupStage(UWorld* World)
{
    FVector Origin;
    FRotator Rotation;
    if (!PlayerView(World, Origin, Rotation))
    {
        return false;
    }
    const FName StageTag(TEXT("RuneHybridGeneratedStage"));
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->ActorHasTag(StageTag))
        {
            UBoxComponent* Floor = Cast<UBoxComponent>(It->GetRootComponent());
            if (It->GetOwner() != World->GetFirstPlayerController() || !IsValid(Floor)
                || !Floor->IsRegistered() || !Floor->IsQueryCollisionEnabled())
            {
                Notify(TEXT("HybridRefused:StageOwnershipOrCollision"));
                return false;
            }
            return true;
        }
    }
    const FVector Center = Origin + Rotation.Vector() * SpawnDistanceCm - FVector(0, 0, 80);
    const FVector Extent(900, 700, 20);
    const FVector Offsets[] = {
        FVector::ZeroVector, FVector(900, 0, 170), FVector(-900, 0, 170),
        FVector(0, 700, 170), FVector(0, -700, 170), FVector(425, 250, 80)};
    const FVector Extents[] = {
        Extent, FVector(20, 700, 150), FVector(20, 700, 150),
        FVector(900, 20, 150), FVector(900, 20, 150), FVector(60, 100, 60)};
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridStage), false);
    Query.AddIgnoredActor(World->GetFirstPlayerController()->GetPawn());
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Offsets); ++Index)
    {
        if (World->OverlapBlockingTestByChannel(Center + Offsets[Index], FQuat::Identity, ECC_PhysicsBody,
            FCollisionShape::MakeBox(Extents[Index]), Query))
        {
            Notify(TEXT("HybridRefused:StageBlocked"));
            return false;
        }
    }
    AActor* Stage = World->SpawnActor<AActor>();
    if (!IsValid(Stage))
    {
        return false;
    }
    Stage->Tags.Add(StageTag);
    Stage->SetOwner(World->GetFirstPlayerController());
    UBoxComponent* Floor = AddStageBox(Stage, nullptr, Center, Extent);
    for (int32 Index = 1; Index < UE_ARRAY_COUNT(Offsets); ++Index)
    {
        AddStageBox(Stage, Floor, Center + Offsets[Index], Extents[Index]);
    }
    UDirectionalLightComponent* Light = NewObject<UDirectionalLightComponent>(Stage);
    Stage->AddInstanceComponent(Light);
    Light->SetupAttachment(Floor);
    Light->SetRelativeRotation(FRotator(-55, -30, 0));
    Light->SetIntensity(3);
    Light->RegisterComponent();
    DrawDebugBox(World, Center, Extent, FColor::Green, true);
    DrawDebugString(World, Center + FVector(0, 0, 160),
        TEXT("HYBRID: rune.Hybrid.Spawn | Preview | Cut | Impulse\nAim at cube; cut uses camera-right normal"),
        nullptr, FColor::Cyan, -1, true);
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(INDEX_NONE, 20, FColor::Cyan,
            TEXT("Hybrid stage ready. Console: rune.Hybrid.Spawn / Preview / Cut / Impulse"));
    }
    UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStageReady:arena=18x14m boxes=6 %s"), *Center.ToString());
    return true;
}

void AimCommand(UWorld* World, const FName Command)
{
    FVector Origin;
    FRotator Rotation;
    if (!PlayerView(World, Origin, Rotation))
    {
        return;
    }
    FHitResult Hit;
    if (Command == TEXT("grab"))
    {
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->IsGrabbing() && It->GetOwner() == World->GetFirstPlayerController())
            {
                It->ReleaseGrab();
                Notify(TEXT("GrabReleased:NativeConstraint"));
                return;
            }
        }
    }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridAim), false);
    Query.AddIgnoredActor(World->GetFirstPlayerController()->GetPawn());
    if (!World->LineTraceSingleByChannel(Hit, Origin, Origin + Rotation.Vector() * ReachCm, ECC_Visibility, Query))
    {
        Notify(TEXT("HybridRefused:NoTarget"));
        return;
    }
    ARuneHybridConvexActor* Body = Cast<ARuneHybridConvexActor>(Hit.GetActor());
    if (!IsValid(Body))
    {
        Notify(TEXT("HybridRefused:TargetNotEnrolled"));
        return;
    }
    const int32 Index = Body->Fragments.IndexOfByPredicate(
        [&Hit](const TObjectPtr<UDynamicMeshComponent>& Fragment) { return Fragment.Get() == Hit.GetComponent(); });
    if (Index == INDEX_NONE)
    {
        Notify(TEXT("HybridRefused:RetiredFragment"));
        return;
    }
    const FVector PlaneNormal = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y);
    if (Command == TEXT("preview"))
    {
        DrawDebugSolidPlane(World, FPlane(Hit.ImpactPoint, PlaneNormal), Hit.ImpactPoint,
            FVector2D(100, 100), FColor(0, 200, 255, 80), false, PreviewSeconds);
        DrawDebugDirectionalArrow(World, Hit.ImpactPoint, Hit.ImpactPoint + PlaneNormal * 100,
            20, FColor::Cyan, false, PreviewSeconds);
        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridPreview:%s fragment=%d point=%s normal=%s"),
            *Body->GetName(), Index, *Hit.ImpactPoint.ToString(), *PlaneNormal.ToString());
        return;
    }
    if (Command == TEXT("cut"))
    {
        Body->CutFragment(Index, Hit.ImpactPoint, PlaneNormal);
    }
    else if (Command == TEXT("grab"))
    {
        if (Body->GetOwner() != World->GetFirstPlayerController())
        {
            Notify(TEXT("GrabRefused:NotPlayerOwned"));
            return;
        }
        if (Body->GrabFragment(Index, Hit.ImpactPoint))
        {
            Body->FollowGrabView(World->GetFirstPlayerController(), FMath::Clamp(Hit.Distance, 50.f, ReachCm));
        }
    }
    else if (Command == TEXT("aftershock"))
    {
        Body->Aftershock(Hit.ImpactPoint+Hit.ImpactNormal*100,500,PointImpulseKgCmPerSecond,20000,FGuid::NewGuid());
    }
    else if (Command == TEXT("exposure"))
    {
        Body->ExposeFragment(Index,Hit.ImpactPoint,Hit.ImpactNormal,
            Rotation.Vector()*PointImpulseKgCmPerSecond,7500,FGuid::NewGuid());
    }
    else if (Command == TEXT("contact"))
    {
        const bool Slippery = IsValid(Body->ContactMaterial) && Body->ContactMaterial->Friction < .5f;
        Body->ConfigureContactProfile(Slippery ? 1 : 0, 0);
    }
    else if (Command == TEXT("gravity"))
    {
        FRune Gebo;
        Gebo.Id=ERuneId::Gebo;
        const FRuneEffectPackage Package=URuneEffectSolver::BuildEffectPackage({Gebo},FEnvironmentState(),Rotation.Vector(),0);
        if (!Package.bValid || !Package.bHasGravity)
        {
            Body->LastResult=TEXT("GravityStatusRefused:InvalidGeboPackage");
        }
        else
        {
            Body->ApplyGravityStatus(Package.GravityDelta*RunePhysicsTuning::UECmPerMeter,
                RunePhysicsTuning::GravityStatusSeconds);
        }
    }
    else if (Command == TEXT("motionfield"))
    {
        const bool Enabled = !Body->GetExtraAcceleration().IsZero() || Body->GetFieldDrag()>0;
        Body->ConfigureMotionField(Enabled ? FVector::ZeroVector : FVector(0,0,-980),Enabled ? 0 : 2);
    }
    else if (Command == TEXT("reservoir"))
    {
        Body->StartThermalReservoir(10,800,493.15,8000,2.005,FGuid::NewGuid());
    }
    else if (Command == TEXT("heat"))
    {
        Body->HeatFragment(Index, 80000, FGuid::NewGuid());
    }
    else
    {
        Body->ImpulseFragment(Index, Rotation.Vector() * PointImpulseKgCmPerSecond, Hit.ImpactPoint);
    }
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(INDEX_NONE, 5, FColor::Cyan,
            FString::Printf(TEXT("Hybrid fragment %d: %s"), Index, *Body->LastResult));
    }
    UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridCommand:%s fragment=%d %s"),
        *Body->GetName(), Index, *Body->LastResult);
}

void ResetHybrid(UWorld* World)
{
    APlayerController* Player = World && World->IsGameWorld() ? World->GetFirstPlayerController() : nullptr;
    if (!IsValid(Player))
    {
        Notify(TEXT("HybridRefused:NoGamePlayer"));
        return;
    }
    for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
    {
        if (It->GetOwner() == Player)
        {
            It->ResetBody();
            Notify(FString::Printf(TEXT("HybridReset:%s %s"), *It->GetName(), *It->LastResult));
            return;
        }
    }
    Notify(TEXT("HybridRefused:NoOwnedBody"));
}

void PlayHybrid(UWorld* World)
{
    APlayerController* Player = World && World->IsGameWorld() ? World->GetFirstPlayerController() : nullptr;
    ULocalPlayer* Local = IsValid(Player) ? Player->GetLocalPlayer() : nullptr;
    if (!Local || !Cast<UEnhancedPlayerInput>(Player->PlayerInput)
        || !Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
    {
        Notify(TEXT("HybridRefused:PlayRequiresLocalEnhancedPlayer"));
        return;
    }
    ARuneHybridConvexActor* Body = nullptr;
    for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
    {
        if (!Body && It->GetOwner() == Player)
        {
            Body = *It;
        }
    }
    if (!SetupStage(World))
    {
        return;
    }
    if (!Body)
    {
        Body = SpawnHybrid(World);
    }
    if (!IsValid(Body) || Body->Fragments.IsEmpty() || !Body->EnableHybridControls(Player))
    {
        Notify(TEXT("HybridRefused:PlayBodyOrControlsNotReady"));
        return;
    }
    for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
    {
        if (*It != Body)
        {
            It->DisableHybridControls();
        }
    }
    Player->SetInputMode(FInputModeGameOnly());
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(0x48594252, 3600, FColor::Cyan,
            TEXT("HYBRID | aim at solid (hole misses) | F6 plane | F7 cut | F8 impulse\n"
                 "I/K forward/back | J/L strafe | U/O up/down | arrows look\n"
                 "G grab/release | H finite Gebo 3s | N indefinite gravity+drag\n"
                 "B local aftershock | F10 shallow chip | F9 heat +80kJ | F5 reset original\n"
                 "M friction 0/1 | Console: rune.Hybrid.Reservoir / Ring / ControlsOff\n"
                 "Uniform proxy mass | full-plane cuts | unsupported targets refuse"));
    }
    Notify(FString::Printf(TEXT("HybridPlayReady:%s fragments=%d"), *Body->GetName(), Body->Fragments.Num()));
}

void ToggleControls(UWorld* World)
{
    APlayerController* Player = World && World->IsGameWorld() ? World->GetFirstPlayerController() : nullptr;
    if (!IsValid(Player))
    {
        return;
    }
    ARuneHybridConvexActor* First = nullptr;
    for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
    {
        It->DisableHybridControls();
        if (!First)
        {
            First = *It;
        }
    }
    const bool Enabled = First && First->EnableHybridControls(Player);
    UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridControls:%s"), Enabled ? TEXT("Enabled:F6Preview F7Cut F8Impulse") : TEXT("Refused:NoBodyOrLocalPlayer"));
    if (GEngine)
    {
        GEngine->AddOnScreenDebugMessage(INDEX_NONE, 20, FColor::Cyan,
            Enabled ? TEXT("Hybrid: F6 preview | F7 cut | F8 impulse. rune.Hybrid.ControlsOff disables")
                : TEXT("Hybrid controls refused: spawn a body and use a local game player"));
    }
}

void DisableControls(UWorld* World)
{
    if (!World)
    {
        return;
    }
    for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
    {
        It->DisableHybridControls();
    }
    if (GEngine)
    {
        GEngine->RemoveOnScreenDebugMessage(0x48594252);
    }
}

FAutoConsoleCommandWithWorld ViewCommand(TEXT("rune.Hybrid.View"),
    TEXT("Report the actual game viewpoint and native pawn for navigation diagnostics."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        FVector Origin;
        FRotator Rotation;
        if (PlayerView(World, Origin, Rotation))
        {
            APlayerController* Player = World->GetFirstPlayerController();
            Notify(FString::Printf(TEXT("HybridView:position=%s rotation=%s pawn=%s"),
                *Origin.ToString(), *Rotation.ToString(), *GetNameSafe(Player->GetPawn())));
        }
    }));

FAutoConsoleCommandWithWorld ResetCommand(TEXT("rune.Hybrid.Reset"),
    TEXT("Restore the first player-owned original hybrid composition at its original origin. Other bodies/blockers refuse; no scene deletion."),
    FConsoleCommandWithWorldDelegate::CreateStatic(&ResetHybrid));

FAutoConsoleCommandWithWorld PlayCommand(TEXT("rune.Hybrid.Play"),
    TEXT("Opt-in generated support, cube and local Enhanced Input. Repeated calls reuse the stage and body."),
    FConsoleCommandWithWorldDelegate::CreateStatic(&PlayHybrid));

FAutoConsoleCommandWithWorld ControlsCommand(TEXT("rune.Hybrid.Controls"),
    TEXT("Opt in to F6 preview, F7 cut, F8 impulse for the first local player. Spawn a hybrid body first."),
    FConsoleCommandWithWorldDelegate::CreateStatic(&ToggleControls));
FAutoConsoleCommandWithWorld ControlsOffCommand(TEXT("rune.Hybrid.ControlsOff"),
    TEXT("Remove only hybrid input contexts and components; preserves legacy controls."),
    FConsoleCommandWithWorldDelegate::CreateStatic(&DisableControls));

FAutoConsoleCommandWithWorld StageCommand(TEXT("rune.Hybrid.Stage"),
    TEXT("Create one generated collision support below the spawn point with visible console instructions."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { SetupStage(World); }));
FAutoConsoleCommandWithWorld SpawnCommand(TEXT("rune.Hybrid.Spawn"),
    TEXT("Spawn a generated Chaos cube 3m ahead of the game player; refuses blocked space."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { SpawnHybrid(World); }));
FAutoConsoleCommandWithWorld ContactRoomCommand(TEXT("rune.Hybrid.ContactRoom"),
    TEXT("Opt-in four horizontal eight-cell rings on existing generated support. Refuses duplicate owned campaign. Native contacts; no assets."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (!SetupStage(World)) { return; }
        const FName Tag(TEXT("RuneHybridContactCampaign"));
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(Tag))
            {
                Notify(TEXT("HybridRefused:ContactRoomAlreadyExists"));
                return;
            }
        }
        AActor* Stage = nullptr;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(TEXT("RuneHybridGeneratedStage"))) { Stage = *It; break; }
        }
        if (!Stage) { return; }
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        Cells.Reserve(8);
        Materials.Reserve(8);
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                if (X || Y) { Cells.Add(FIntVector(X, Y, 0)); Materials.Add(TEXT("Stone")); }
            }
        }
        RuneHybridVoxelSource::FRegion Region;
        RuneHybridVoxelSource::EFailure Failure;
        if (!RuneHybridVoxelSource::Create(Cells, Materials, 20, FVector3d::ZeroVector, Region, Failure))
        {
            Notify(TEXT("HybridRefused:ContactRoomSource"));
            return;
        }
        TArray<FVector> Locations;
        Locations.Reserve(4);
        for (int32 I = 0; I < 4; ++I)
        {
            const FVector Location = Stage->GetActorLocation() + FVector(-120 + (I / 2) * 240, -120 + (I % 2) * 240, 100);
            if (World->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_PhysicsBody,
                FCollisionShape::MakeBox(FVector(31, 31, 11))))
            {
                Notify(TEXT("HybridRefused:ContactRoomBlocked"));
                return;
            }
            Locations.Add(Location);
        }
        TArray<ARuneHybridConvexActor*> Created;
        Created.Reserve(4);
        for (int32 I = 0; I < Locations.Num(); ++I)
        {
            const FTransform Transform(FRotator::ZeroRotator, Locations[I]);
            ARuneHybridConvexActor* Body = World->SpawnActorDeferred<ARuneHybridConvexActor>(
                ARuneHybridConvexActor::StaticClass(), Transform, World->GetFirstPlayerController(), nullptr,
                ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
            if (Body) { Created.Add(Body); }
            if (!Body || !Body->InitializeComposition(Region) || !Body->ConfigureContactProfile(I % 2, I < 2 ? 0 : 0.8))
            {
                for (ARuneHybridConvexActor* Part : Created) { Part->Destroy(); }
                Notify(TEXT("HybridRefused:ContactRoomInitialization"));
                return;
            }
            Body->Tags.Add(Tag);
            Body->FinishSpawning(Transform);
        }
        Notify(TEXT("HybridContactRoomReady:actors=4 cells=32 friction=0/1 restitution=0/0.8 horizontal rings; aim F7 cut F5 reset M contact"));
    }));

FAutoConsoleCommandWithWorld StackRoomCommand(TEXT("rune.Hybrid.StackRoom"),
    TEXT("Opt-in two stacked eight-cell rings plus two wall-contact rings. Native contacts; no assets. Refuses duplicate/blocked fixture."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        if (!SetupStage(World)) { return; }
        const FName Tag(TEXT("RuneHybridStackCampaign"));
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(Tag))
            {
                Notify(TEXT("HybridRefused:StackRoomAlreadyExists"));
                return;
            }
        }
        AActor* Stage = nullptr;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(TEXT("RuneHybridGeneratedStage"))) { Stage = *It; break; }
        }
        if (!Stage) { return; }
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        Cells.Reserve(8);
        Materials.Reserve(8);
        for (int32 X = -1; X <= 1; ++X)
        {
            for (int32 Y = -1; Y <= 1; ++Y)
            {
                if (X || Y) { Cells.Add(FIntVector(X, Y, 0)); Materials.Add(TEXT("Stone")); }
            }
        }
        RuneHybridVoxelSource::FRegion Region;
        RuneHybridVoxelSource::EFailure Failure;
        if (!RuneHybridVoxelSource::Create(Cells, Materials, 20, FVector3d::ZeroVector, Region, Failure))
        {
            Notify(TEXT("HybridRefused:StackRoomSource"));
            return;
        }
        TArray<FVector> Locations;
        Locations.Reserve(4);
        for (int32 I = 0; I < 4; ++I)
        {
            const FVector Location = Stage->GetActorLocation() + FVector(I < 2 ? -120 : 800, I < 2 ? -150 : (I == 2 ? 100 : 200), I == 1 ? 95 : 70);
            if (World->OverlapBlockingTestByChannel(Location, FQuat::Identity, ECC_PhysicsBody,
                FCollisionShape::MakeBox(FVector(31, 31, 11))))
            {
                Notify(TEXT("HybridRefused:StackRoomBlocked"));
                return;
            }
            Locations.Add(Location);
        }
        TArray<ARuneHybridConvexActor*> Created;
        Created.Reserve(4);
        for (int32 I = 0; I < Locations.Num(); ++I)
        {
            const FTransform Transform(FRotator::ZeroRotator, Locations[I]);
            ARuneHybridConvexActor* Body = World->SpawnActorDeferred<ARuneHybridConvexActor>(
                ARuneHybridConvexActor::StaticClass(), Transform, World->GetFirstPlayerController(), nullptr,
                ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
            if (Body) { Created.Add(Body); }
            if (!Body || !Body->InitializeComposition(Region) || !Body->ConfigureContactProfile(1, 0))
            {
                for (ARuneHybridConvexActor* Part : Created) { Part->Destroy(); }
                Notify(TEXT("HybridRefused:StackRoomInitialization"));
                return;
            }
            Body->Tags.Add(Tag);
            Body->FinishSpawning(Transform);
        }
        Notify(TEXT("HybridStackRoomReady:actors=4 cells=32 stack=2 wall=2 friction=1 restitution=0; safe reset top before bottom"));
    }));

FAutoConsoleCommandWithWorld ContactCaptureCommand(TEXT("rune.Hybrid.ContactCapture"),
    TEXT("Measure 720 whole engine frame wall intervals in supported ContactRoom; native slide, repeated cut, reset. No OS input. Excludes 120 warmup frames. Not GPU timing."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        static bool Active = false;
        if (Active) { Notify(TEXT("HybridRefused:CaptureActive")); return; }
        TArray<TWeakObjectPtr<ARuneHybridConvexActor>> Bodies;
        Bodies.Reserve(4);
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(TEXT("RuneHybridContactCampaign")) && It->GetOwner() == World->GetFirstPlayerController())
            {
                Bodies.Add(*It);
            }
        }
        if (Bodies.Num() != 4) { Notify(TEXT("HybridRefused:CaptureNeedsFourContactRings")); return; }
        Active = true;
        TWeakObjectPtr<UWorld> CapturedWorld(World);
        TSharedRef<TArray<double>> Intervals = MakeShared<TArray<double>>();
        Intervals->Reserve(720);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [CapturedWorld, Bodies, Intervals, Frame = 0, Previous = FPlatformTime::Seconds(), Accepted = true](float) mutable
            {
                if (!CapturedWorld.IsValid()) { Active = false; return false; }
                const double Now = FPlatformTime::Seconds();
                if (Frame >= 120) { Intervals->Add((Now - Previous) * 1000); }
                Previous = Now;
                ++Frame;
                for (const TWeakObjectPtr<ARuneHybridConvexActor>& Weak : Bodies)
                {
                    if (!Weak.IsValid()) { Active = false; return false; }
                    ARuneHybridConvexActor* Body = Weak.Get();
                    if (Frame == 120)
                    {
                        for (UDynamicMeshComponent* Part : Body->Fragments) { Part->SetPhysicsLinearVelocity(FVector(100, 0, 0)); }
                    }
                    if (Frame == 240 && !Body->Fragments.IsEmpty())
                    {
                        const FVector Center = Body->Fragments[0]->GetComponentLocation();
                        const bool First = Body->CutFragment(0, Center, FVector::ForwardVector);
                        const bool Second = First && Body->CutFragment(0, Center, FVector::RightVector);
                        Accepted &= First && Second;
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridContactCaptureCut:%s accepted=%d parts=%d result=%s"),
                            *Body->GetName(), First && Second, Body->Fragments.Num(), *Body->LastResult);
                    }
                    if (Frame == 540)
                    {
                        for (int32 I = 0; I < Body->Fragments.Num(); ++I)
                        {
                            UDynamicMeshComponent* Part = Body->Fragments[I];
                            UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridContactCapturePart:%s index=%d center=%s velocity=%s ready=%d"),
                                *Body->GetName(), I, *Part->GetCenterOfMass().ToString(), *Part->GetPhysicsLinearVelocity().ToString(),
                                Part->BodyInstance.IsValidBodyInstance());
                        }
                        const bool Reset = Body->ResetBody();
                        Accepted &= Reset;
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridContactCaptureReset:%s accepted=%d result=%s"),
                            *Body->GetName(), Reset, *Body->LastResult);
                    }
                }
                if (Frame < 840) { return true; }
                Intervals->Sort();
                UE_LOG(LogRuneHybridConsole, Display,
                    TEXT("HybridContactCaptureComplete:samples=%d p50_ms=%.6f p95_ms=%.6f worst_ms=%.6f operationsAccepted=%d metric=whole_engine_frame_wall_interval"),
                    Intervals->Num(), (*Intervals)[Intervals->Num()/2], (*Intervals)[FMath::CeilToInt(Intervals->Num()*0.95)-1],
                    Intervals->Last(), Accepted);
                Active = false;
                return false;
            }));
        Notify(TEXT("HybridContactCaptureStarted:warmup=120 measured=720 slide120 cut240 reset540 end840; wall intervals include pacing, not GPU/physics-only"));
    }));

FAutoConsoleCommandWithWorld FrameContactsCommand(TEXT("rune.Hybrid.FrameContacts"),
    TEXT("Opt-in close default navigation pawn view of owned StackRoom contacts. Refuses non-default navigation pawn; no OS focus/input."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
        ADefaultPawn* Pawn = Player ? Cast<ADefaultPawn>(Player->GetPawn()) : nullptr;
        if (!Pawn) { Notify(TEXT("HybridRefused:FrameContactsNeedsDefaultNavigationPawn")); return; }
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(TEXT("RuneHybridGeneratedStage")) && It->GetOwner() == Player)
            {
                const FVector Eye = It->GetActorLocation() + FVector(-120,-205,220);
                const FVector Aim = It->GetActorLocation() + FVector(-100,-150,40);
                USphereComponent* Collision = Pawn->GetCollisionComponent();
                FCollisionQueryParams Query(SCENE_QUERY_STAT(RuneHybridFrameContacts), false);
                Query.AddIgnoredActor(Pawn);
                if (!Collision || World->OverlapBlockingTestByChannel(Eye, FQuat::Identity, ECC_Pawn,
                    FCollisionShape::MakeSphere(Collision->GetScaledSphereRadius()), Query))
                {
                    Notify(TEXT("HybridRefused:FrameContactsNavigationPawnBlocked"));
                    return;
                }
                if (!Pawn->SetActorLocation(Eye, false, nullptr, ETeleportType::TeleportPhysics))
                {
                    Notify(TEXT("HybridRefused:FrameContactsNavigationMove"));
                    return;
                }
                Player->SetViewTarget(Pawn);
                Player->SetControlRotation((Aim-Eye).Rotation());
                const FVector Hole = It->GetActorLocation() + FVector(-120,-150,0);
                FHitResult HoleHit;
                FHitResult RimHit;
                const bool HoleBlocked = World->LineTraceSingleByChannel(HoleHit, Hole+FVector(0,0,180),
                    Hole+FVector(0,0,10), ECC_Visibility, Query);
                const bool RimBlocked = World->LineTraceSingleByChannel(RimHit, Hole+FVector(20,0,180),
                    Hole+FVector(20,0,10), ECC_Visibility, Query);
                UE_LOG(LogRuneHybridConsole, Display,
                    TEXT("HybridContactViewProbe:eye=%s aim=%s holeActor=%s holeZ=%.3f rimActor=%s rimZ=%.3f cavityToStage=%d rimHybrid=%d"),
                    *Eye.ToString(), *Aim.ToString(), *GetNameSafe(HoleHit.GetActor()), HoleHit.ImpactPoint.Z,
                    *GetNameSafe(RimHit.GetActor()), RimHit.ImpactPoint.Z,
                    HoleBlocked && HoleHit.GetActor()==*It,
                    RimBlocked && IsValid(Cast<ARuneHybridConvexActor>(RimHit.GetActor())));
                Notify(TEXT("HybridFrameContacts:default-navigation-pawn-only camera; IJKL/arrows remain available"));
                return;
            }
        }
        Notify(TEXT("HybridRefused:FrameContactsNeedsOwnedStage"));
    }));

FAutoConsoleCommandWithWorld LinkedCaptureCommand(TEXT("rune.Hybrid.LinkedCapture"),
    TEXT("Diagnostic elapsed-time room chain on one owned intact cube: cold work, finite reservoir, hot chip, finite Gebo, child cut, expiry, reset. No OS input; no closed reset-energy claim."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        static bool Active = false;
        if (Active || !World) { Notify(TEXT("HybridRefused:LinkedCaptureActiveOrNoWorld")); return; }
        ARuneHybridConvexActor* Body = nullptr;
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->GetOwner() == World->GetFirstPlayerController() && It->Fragments.Num() == 1
                && It->GetCompositionCellCount(0) == 8 && FMath::Abs(It->GetSourceVolumeCm3(0)-1000000) < .01
                && FMath::Abs(It->GetTemperatureK(0)-293.15) < .01)
            {
                Body = *It;
                break;
            }
        }
        if (!Body) { Notify(TEXT("HybridRefused:LinkedCaptureNeedsOwnedColdIntactCube")); return; }
        Active = true;
        TWeakObjectPtr<ARuneHybridConvexActor> Captured(Body);
        TWeakObjectPtr<UWorld> CapturedWorld(World);
        TSharedRef<TArray<double>> Intervals = MakeShared<TArray<double>>();
        Intervals->Reserve(4096);
        TSharedRef<TArray<double>> PhaseIntervals = MakeShared<TArray<double>>();
        PhaseIntervals->Reserve(4096);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [Captured, CapturedWorld, Intervals, PhaseIntervals, Phase = 0, Started = World->GetTimeSeconds(),
                PhaseTime = World->GetTimeSeconds(), Previous = FPlatformTime::Seconds(), Accepted = true](float) mutable
            {
                if (!Captured.IsValid() || !CapturedWorld.IsValid()) { Active = false; return false; }
                ARuneHybridConvexActor* Target = Captured.Get();
                const double Now = CapturedWorld->GetTimeSeconds();
                const double Wall = FPlatformTime::Seconds();
                const double IntervalMs = (Wall-Previous)*1000;
                if (Intervals->Num() < 16384) { Intervals->Add(IntervalMs); }
                if (PhaseIntervals->Num() < 16384) { PhaseIntervals->Add(IntervalMs); }
                if (IntervalMs > 25)
                {
                    UE_LOG(LogRuneHybridConsole, Display,
                        TEXT("HybridLinkedSlowFrame:phase=%d elapsed=%.6f frame_ms=%.6f parts=%d"),
                        Phase, Now-Started, IntervalMs, Target->Fragments.Num());
                }
                Previous = Wall;
                if (Now-PhaseTime < (Phase == 0 ? 1.0 : Phase == 1 ? 2.2 : Phase == 2 ? 1.0 : Phase == 3 ? 2.2 : 1.0))
                {
                    return true;
                }
                const auto Snapshot = [Target, Now, Started](int32 Step)
                {
                    for (int32 I=0; I<Target->Fragments.Num(); ++I)
                    {
                        UDynamicMeshComponent* Part = Target->Fragments[I];
                        UE_LOG(LogRuneHybridConsole, Display,
                            TEXT("HybridLinkedPart:phase=%d elapsed=%.6f index=%d parts=%d mass=%.6f T=%.9f resistance=%.6f reservoirT=%.9f thermalRemaining=%.6f gravityRemaining=%.6f center=%s velocity=%s ready=%d result=%s"),
                            Step, Now-Started, I, Target->Fragments.Num(), Part->GetMass(), Target->GetTemperatureK(I),
                            Target->GetResistanceFraction(I), Target->GetReservoirTemperatureK(), Target->GetThermalExchangeRemaining(),
                            Target->GetGravityStatusRemaining(), *Part->GetCenterOfMass().ToString(),
                            *Part->GetPhysicsLinearVelocity().ToString(), Part->BodyInstance.IsValidBodyInstance(), *Target->LastResult);
                    }
                };
                PhaseIntervals->Sort();
                UE_LOG(LogRuneHybridConsole, Display,
                    TEXT("HybridLinkedPhaseTiming:phase=%d elapsed=%.6f samples=%d p50_ms=%.6f p95_ms=%.6f worst_ms=%.6f includes_operation_from_previous_boundary=1"),
                    Phase, Now-Started, PhaseIntervals->Num(), (*PhaseIntervals)[PhaseIntervals->Num()/2],
                    (*PhaseIntervals)[FMath::CeilToInt(PhaseIntervals->Num()*.95)-1], PhaseIntervals->Last());
                PhaseIntervals->Reset();
                Snapshot(Phase);
                const double OperationStarted = FPlatformTime::Seconds();
                if (Phase == 0)
                {
                    UDynamicMeshComponent* Part = Target->Fragments[0];
                    const FTransform Transform = Part->GetComponentTransform();
                    Accepted &= Target->ExposeFragment(0, Transform.TransformPosition(FVector(50,0,0)),
                        Transform.GetUnitAxis(EAxis::X), FVector::ZeroVector, 7500, FGuid::NewGuid());
                    Accepted &= Target->Fragments.Num()==1 && Target->LastResult.Contains(TEXT("MomentumOnly"));
                    Accepted &= Target->StartThermalReservoir(10,800,493.15,8000,2.005,FGuid::NewGuid());
                }
                else if (Phase == 1)
                {
                    Accepted &= FMath::Abs(Target->GetTemperatureK(0)-391.336660476)<.01
                        && Target->GetThermalExchangeRemaining()==0;
                    UDynamicMeshComponent* Part = Target->Fragments[0];
                    const FTransform Transform = Part->GetComponentTransform();
                    Accepted &= Target->ExposeFragment(0, Transform.TransformPosition(FVector(50,0,0)),
                        Transform.GetUnitAxis(EAxis::X), FVector::ZeroVector,7500,FGuid::NewGuid());
                    Accepted &= Target->Fragments.Num()==2 && Target->LastResult.Contains(TEXT("ShallowPlaneChip"));
                    FRune Gebo;
                    Gebo.Id = ERuneId::Gebo;
                    const FRuneEffectPackage Package = URuneEffectSolver::BuildEffectPackage({Gebo},FEnvironmentState(),FVector::ForwardVector,0);
                    Accepted &= Package.bValid && Package.bHasGravity && Target->ApplyGravityStatus(
                        Package.GravityDelta*RunePhysicsTuning::UECmPerMeter,RunePhysicsTuning::GravityStatusSeconds);
                    for (UDynamicMeshComponent* Child : Target->Fragments)
                    {
                        Child->AddImpulse(FVector(0,0,400)*Child->GetMass());
                    }
                }
                else if (Phase == 2)
                {
                    Accepted &= Target->GetGravityStatusRemaining()>1.8 && Target->GetGravityStatusRemaining()<2.1;
                    const FVector Center = Target->Fragments[0]->GetComponentTransform().TransformPosition(FVector::ZeroVector);
                    Accepted &= Target->CutFragment(0,Center,FVector::RightVector);
                    Accepted &= Target->Fragments.Num()==3;
                }
                else if (Phase == 3)
                {
                    Accepted &= Target->GetGravityStatusRemaining()==0 && Target->GetThermalExchangeRemaining()==0;
                    double Mass = 0;
                    for (int32 I=0; I<Target->Fragments.Num(); ++I)
                    {
                        Mass += Target->Fragments[I]->GetMass();
                        Accepted &= Target->Fragments[I]->BodyInstance.IsValidBodyInstance()
                            && FMath::Abs(Target->GetTemperatureK(I)-391.336660476)<.01;
                    }
                    Accepted &= FMath::Abs(Mass-10)<.001;
                    Accepted &= Target->ResetBody();
                }
                else
                {
                    Accepted &= Target->Fragments.Num()==1 && FMath::Abs(Target->GetTemperatureK(0)-293.15)<.01;
                    Intervals->Sort();
                    UE_LOG(LogRuneHybridConsole, Display,
                        TEXT("HybridLinkedComplete:accepted=%d elapsed=%.6f samples=%d p50_ms=%.6f p95_ms=%.6f worst_ms=%.6f scope=rendered_or_headless_diagnostic_elapsed_game_time_not_manual_input"),
                        Accepted, Now-Started, Intervals->Num(), (*Intervals)[Intervals->Num()/2],
                        (*Intervals)[FMath::CeilToInt(Intervals->Num()*.95)-1], Intervals->Last());
                    Notify(Accepted ? TEXT("Linked room chain PASS: cold/hot chip, reservoir, Gebo/child expiry, reset")
                        : TEXT("Linked room chain FAIL: inspect HybridLinkedPart evidence"));
                    Active = false;
                    return false;
                }
                UE_LOG(LogRuneHybridConsole, Display,
                    TEXT("HybridLinkedOperationTiming:phase=%d elapsed=%.6f operation_ms=%.6f result=%s"),
                    Phase, Now-Started, (FPlatformTime::Seconds()-OperationStarted)*1000, *Target->LastResult);
                Snapshot(Phase+10);
                PhaseTime = Now;
                ++Phase;
                return true;
            }));
        Notify(TEXT("HybridLinkedStarted:elapsed game-time chain; supplies finite external heat and explicit lift impulse; reset is open-system"));
    }));

FAutoConsoleCommandWithWorld StackCaptureCommand(TEXT("rune.Hybrid.StackCapture"),
    TEXT("Measure real game-time stack/wall contact, repeated cuts and safe ordered reset. Whole frame wall timing; no OS input."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        static bool Active = false;
        if (Active) { Notify(TEXT("HybridRefused:CaptureActive")); return; }
        TArray<TWeakObjectPtr<ARuneHybridConvexActor>> Bodies;
        Bodies.Reserve(4);
        for (TActorIterator<ARuneHybridConvexActor> It(World); It; ++It)
        {
            if (It->ActorHasTag(TEXT("RuneHybridStackCampaign")) && It->GetOwner() == World->GetFirstPlayerController())
            {
                Bodies.Add(*It);
            }
        }
        if (Bodies.Num() != 4) { Notify(TEXT("HybridRefused:CaptureNeedsFourStackRings")); return; }
        Bodies.Sort([](const TWeakObjectPtr<ARuneHybridConvexActor>& A, const TWeakObjectPtr<ARuneHybridConvexActor>& B)
        {
            const FVector LA = A->GetActorLocation();
            const FVector LB = B->GetActorLocation();
            if (!FMath::IsNearlyEqual(LA.X, LB.X, 1.0)) { return LA.X < LB.X; }
            if (!FMath::IsNearlyEqual(LA.Z, LB.Z, 1.0)) { return LA.Z < LB.Z; }
            return LA.Y < LB.Y;
        });
        const double Started = World->GetTimeSeconds();
        Active = true;
        TWeakObjectPtr<UWorld> CapturedWorld(World);
        TSharedRef<TArray<double>> Intervals = MakeShared<TArray<double>>();
        Intervals->Reserve(720);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [CapturedWorld, Bodies, Intervals, Frame = 0, Phase = 0, Started, Previous = FPlatformTime::Seconds(), Accepted = true](float) mutable
            {
                if (!CapturedWorld.IsValid()) { Active = false; return false; }
                const double Now = FPlatformTime::Seconds();
                if (Frame >= 120) { Intervals->Add((Now - Previous) * 1000); }
                Previous = Now;
                ++Frame;
                const double Elapsed = CapturedWorld->GetTimeSeconds() - Started;
                const int32 NextPhase = Elapsed >= 8 ? 4 : (Elapsed >= 6 ? 3 : (Elapsed >= 3 ? 2 : (Elapsed >= 2 ? 1 : 0)));
                for (int32 BodyIndex = 0; BodyIndex < Bodies.Num(); ++BodyIndex)
                {
                    const TWeakObjectPtr<ARuneHybridConvexActor>& Weak = Bodies[BodyIndex];
                    if (!Weak.IsValid()) { Active = false; return false; }
                    ARuneHybridConvexActor* Body = Weak.Get();
                    if (Phase < 1 && NextPhase >= 1)
                    {
                        const FVector Relative = Body->Fragments[0]->GetCenterOfMass();
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackSettled:body=%d center=%s velocity=%s"),
                            BodyIndex, *Relative.ToString(), *Body->Fragments[0]->GetPhysicsLinearVelocity().ToString());
                        Accepted &= Body->Fragments[0]->GetPhysicsLinearVelocity().Size() < 5;
                        if (BodyIndex >= 2) { Body->Fragments[0]->SetPhysicsLinearVelocity(FVector(300, 0, 0)); }
                    }
                    if (Phase < 2 && NextPhase >= 2 && !Body->Fragments.IsEmpty())
                    {
                        const FVector Center = Body->Fragments[0]->GetComponentLocation();
                        if (BodyIndex >= 2)
                        {
                            const double LocalX = Center.X - Body->GetActorLocation().X;
                            Accepted &= LocalX > 40 && LocalX < 53 && FMath::Abs(Body->Fragments[0]->GetPhysicsLinearVelocity().X) < 10;
                        }
                        const bool First = Body->CutFragment(0, Center, FVector::ForwardVector);
                        const bool Second = First && Body->CutFragment(0, Center, FVector::RightVector);
                        Accepted &= First && Second;
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackCaptureCut:%s accepted=%d parts=%d result=%s"),
                            *Body->GetName(), First && Second, Body->Fragments.Num(), *Body->LastResult);
                    }
                    if (Phase < 3 && NextPhase >= 3)
                    {
                        for (int32 I = 0; I < Body->Fragments.Num(); ++I)
                        {
                            UDynamicMeshComponent* Part = Body->Fragments[I];
                            const FVector Relative = Part->GetCenterOfMass() - Body->GetActorLocation();
                            Accepted &= Part->BodyInstance.IsValidBodyInstance() && Part->GetPhysicsLinearVelocity().Size() < 20
                                && Relative.Z > -70 && Relative.Z < 10 && Relative.X < (BodyIndex >= 2 ? 80 : 100);
                            UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackCapturePart:%s index=%d center=%s velocity=%s ready=%d"),
                                *Body->GetName(), I, *Part->GetCenterOfMass().ToString(), *Part->GetPhysicsLinearVelocity().ToString(),
                                Part->BodyInstance.IsValidBodyInstance());
                        }
                    }
                }
                if (Phase < 3 && NextPhase >= 3)
                {
                    const TArray<TObjectPtr<UDynamicMeshComponent>> Before = Bodies[0]->Fragments;
                    const bool Refused = !Bodies[0]->ResetBody() && Bodies[0]->LastResult == TEXT("ResetRefused:SpawnBlocked")
                        && Before == Bodies[0]->Fragments;
                    Accepted &= Refused;
                    UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackBlockedReset:retained=%d"), Refused);
                    for (int32 I = Bodies.Num()-1; I >= 0; --I)
                    {
                        const bool Reset = Bodies[I]->ResetBody();
                        Accepted &= Reset;
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackCaptureReset:body=%d accepted=%d result=%s"),
                            I, Reset, *Bodies[I]->LastResult);
                    }
                }
                if (Phase < 4 && NextPhase >= 4)
                {
                    for (int32 I = 0; I < Bodies.Num(); ++I)
                    {
                        ARuneHybridConvexActor* Body = Bodies[I].Get();
                        const bool Ready = Body->Fragments.Num() == 1 && Body->Fragments[0]->BodyInstance.IsValidBodyInstance();
                        const double Speed = Ready ? Body->Fragments[0]->GetPhysicsLinearVelocity().Size() : -1;
                        const double RelativeZ = Ready ? Body->Fragments[0]->GetCenterOfMass().Z - Body->GetActorLocation().Z : 0;
                        const double ExpectedZ = I == 1 ? -45 : -40;
                        Accepted &= Ready && Speed >= 0 && Speed < 5 && FMath::Abs(RelativeZ - ExpectedZ) < 3;
                        UE_LOG(LogRuneHybridConsole, Display, TEXT("HybridStackResetSettled:body=%d ready=%d speed=%.6f relative_z=%.6f"),
                            I, Ready, Speed, RelativeZ);
                    }
                }
                Phase = NextPhase;
                if (Elapsed < 8) { return true; }
                if (Intervals->IsEmpty()) { Active = false; return false; }
                Intervals->Sort();
                UE_LOG(LogRuneHybridConsole, Display,
                    TEXT("HybridStackCaptureComplete:samples=%d p50_ms=%.6f p95_ms=%.6f worst_ms=%.6f operationsAccepted=%d metric=whole_engine_frame_wall_interval"),
                    Intervals->Num(), (*Intervals)[Intervals->Num()/2], (*Intervals)[FMath::CeilToInt(Intervals->Num()*0.95)-1],
                    Intervals->Last(), Accepted);
                Active = false;
                return false;
            }));
        Notify(TEXT("HybridStackCaptureStarted:warmup=120frames elapsed2s push,3s cut,6s reset,8s settled; variable sample count wall intervals include pacing"));
    }));

FAutoConsoleCommandWithWorld RingCommand(TEXT("rune.Hybrid.Ring"),
    TEXT("Spawn bounded eight-cell compound ring. Hole stays open; F6/F7/F8 select/cut/impulse normally. Uniform proxy mass."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
    {
        FVector Origin;
        FRotator Rotation;
        if (!PlayerView(World,Origin,Rotation)) { return; }
        const FVector Location = Origin+Rotation.Vector()*SpawnDistanceCm+FVector(0,0,11);
        if (World->OverlapBlockingTestByChannel(Location,FQuat::Identity,ECC_PhysicsBody,
            FCollisionShape::MakeBox(FVector(61))))
        {
            Notify(TEXT("HybridRefused:RingSpawnBlocked"));
            return;
        }
        TArray<FIntVector> Cells;
        TArray<FName> Materials;
        for (int32 Y=-1; Y<=1; ++Y)
        {
            for (int32 Z=-1; Z<=1; ++Z)
            {
                if (Y || Z) { Cells.Add(FIntVector(0,Y,Z)); Materials.Add(TEXT("UniformPrototype")); }
            }
        }
        RuneHybridVoxelSource::FRegion Region;
        RuneHybridVoxelSource::EFailure Failure;
        if (!RuneHybridVoxelSource::Create(Cells,Materials,40,FVector3d::ZeroVector,Region,Failure))
        {
            Notify(TEXT("HybridRefused:RingSource"));
            return;
        }
        const FTransform Transform(FRotator::ZeroRotator,Location);
        ARuneHybridConvexActor* Body = World->SpawnActorDeferred<ARuneHybridConvexActor>(
            ARuneHybridConvexActor::StaticClass(),Transform,World->GetFirstPlayerController(),nullptr,
            ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!Body) { Notify(TEXT("HybridRefused:RingActor")); return; }
        if (!Body->InitializeComposition(Region))
        {
            Notify(Body->LastResult);
            Body->Destroy();
            return;
        }
        Body->FinishSpawning(Transform);
        Notify(FString::Printf(TEXT("HybridRingReady:%s cells=8 hulls=8 hole=40cm uniformProxyMass=10kg"),*Body->GetName()));
    }));

FAutoConsoleCommandWithWorld PreviewCommand(TEXT("rune.Hybrid.Preview"),
    TEXT("Preview a vertical view-aligned plane at the aimed hybrid fragment for 5 seconds."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("preview")); }));
FAutoConsoleCommandWithWorld CutCommand(TEXT("rune.Hybrid.Cut"),
    TEXT("Cut the aimed hybrid fragment at the current view-aligned plane; full infinite plane."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("cut")); }));
FAutoConsoleCommandWithWorld ContactCommand(TEXT("rune.Hybrid.Contact"),
    TEXT("M toggles aimed actor's uniform native friction0/1, restitution0; Min friction/Max restitution combine. Cut/reset retain profile."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("contact")); }));
FAutoConsoleCommandWithWorld GravityCommand(TEXT("rune.Hybrid.Gravity"),
    TEXT("H casts isolated Gebo via current matrix/solver, zero resistance, 3s replacement status across actor fragments. No legacy executor, chain UI or mana accounting."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("gravity")); }));
FAutoConsoleCommandWithWorld MotionFieldCommand(TEXT("rune.Hybrid.MotionField"),
    TEXT("Toggle actor-local extra downward acceleration980cm/s2 and native linear drag2/s. N while aiming at an enrolled fragment; persists through cuts/reset."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("motionfield")); }));
FAutoConsoleCommandWithWorld AftershockCommand(TEXT("rune.Hybrid.Aftershock"),
    TEXT("Actor-local snapshotted radial exposure, 500cm linear falloff, no occlusion; B in opt-in room."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("aftershock")); }));
FAutoConsoleCommandWithWorld ExposureCommand(TEXT("rune.Hybrid.Exposure"),
    TEXT("Aimed nominal shallow plane cap: 7.5kJ damage work separately from1000 kg cm/s impulse. Not spherical blast."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("exposure")); }));
FAutoConsoleCommandWithWorld ReservoirCommand(TEXT("rune.Hybrid.Reservoir"),
    TEXT("Aimed actor: NEW finite10kg/800J/kgK/493.15K source,8000W/K for2.005simulated seconds. All regions capacity-weighted; active replacement refuses. Not automatic contact or free energy."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("reservoir")); }));
FAutoConsoleCommandWithWorld HeatCommand(TEXT("rune.Hybrid.Heat"),
    TEXT("Deposit 80kJ into aimed uniform fragment using its captured nominal specific heat. Authored reversible resistance v1; no melting or automatic fracture."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("heat")); }));
FAutoConsoleCommandWithWorld ImpulseCommand(TEXT("rune.Hybrid.Impulse"),
    TEXT("Apply 1000 kg cm/s forward at the aimed hybrid surface point."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("impulse")); }));
}

FAutoConsoleCommandWithWorld GrabCommand(TEXT("rune.Hybrid.Grab"),
    TEXT("G toggles aimed native free-rotation spring grab; move view/navigation to drag; G releases even off target."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World) { AimCommand(World, TEXT("grab")); }));
