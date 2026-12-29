#include "PhysicsRoomLifecycleSubsystem.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "RunePhysicsTestRoom.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"

namespace
{
    TAutoConsoleVariable<int32> CVarCastOnReady(
        TEXT("Rune.PhysicsRoom.CastOnReady"), 0,
        TEXT("Opt-in: dispatch one Rune.PhysicsRoom.Cast when the test-map room is ready (use -ExecCmds at launch)."),
        ECVF_Cheat);
    // 0=not started, 1=waiting/attempting, 2=spawned/existing, 3=failed.
    TAutoConsoleVariable<int32> CVarRoomLifecycle(
        TEXT("Rune.PhysicsRoom.RoomLifecycle"), 0,
        TEXT("Physics-room lifecycle diagnostic flag: 0=idle, 1=waiting, 2=ready, 3=failed."),
        ECVF_Cheat);
}

void UPhysicsRoomLifecycleSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    if (!IsPhysicsTestMap())
    {
        UE_LOG(LogTemp, Verbose, TEXT("PHYSROOM init attempt skipped: non-physics-test map (%s)"), *InWorld.GetMapName());
        return;
    }

    UE_LOG(LogTemp, Log, TEXT("PHYSROOM init attempt: world begin play map=%s RoomLifecycle=waiting"), *InWorld.GetMapName());
    CVarRoomLifecycle->Set(1, ECVF_SetByCode);
    InWorld.GetTimerManager().SetTimer(SpawnTimer, this, &UPhysicsRoomLifecycleSubsystem::AttemptRoomSpawn, 0.25f, true, 0.0f);
}

bool UPhysicsRoomLifecycleSubsystem::IsPhysicsTestMap() const
{
    const UWorld* World = GetWorld();
    if (!World)
    {
        return false;
    }
    const FString MapName = World->GetMapName();
    return MapName.Contains(TEXT("L_PhysicsTestRoom"), ESearchCase::IgnoreCase);
}

void UPhysicsRoomLifecycleSubsystem::AttemptRoomSpawn()
{
    UWorld* World = GetWorld();
    ++AttemptCount;
    if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_Client)
    {
        CVarRoomLifecycle->Set(3, ECVF_SetByCode);
        UE_LOG(LogTemp, Warning, TEXT("PHYSROOM init fail: attempt=%d invalid world/authority RoomLifecycle=failed"), AttemptCount);
        return;
    }

    for (TActorIterator<ARunePhysicsTestRoom> It(World); It; ++It)
    {
        bSpawned = true;
        World->GetTimerManager().ClearTimer(SpawnTimer);
        CVarRoomLifecycle->Set(2, ECVF_SetByCode);
        UE_LOG(LogTemp, Log, TEXT("PHYSROOM init success: existing room=%s attempt=%d RoomLifecycle=existing"), *It->GetName(), AttemptCount);
        return;
    }

    APlayerController* Controller = World->GetFirstPlayerController();
    APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
    if (!Controller || !Pawn)
    {
        CVarRoomLifecycle->Set(1, ECVF_SetByCode);
        UE_LOG(LogTemp, Warning, TEXT("PHYSROOM init fail: attempt=%d waiting for PlayerController/Pawn possession RoomLifecycle=waiting"), AttemptCount);
        return;
    }

    // Keep the stand visible and playable: place it 4.5m ahead and 1m above the possessed pawn,
    // rather than relying on a fixed vertical offset that may be outside the camera/world bounds.
    const FVector Forward = Controller->GetControlRotation().Vector().GetSafeNormal2D();
    const FVector RoomLocation = Pawn->GetActorLocation() + Forward * 450.0f + FVector(0.0f, 0.0f, 100.0f);
    FActorSpawnParameters Parameters;
    Parameters.ObjectFlags |= RF_Transient;
    Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ARunePhysicsTestRoom* Room = World->SpawnActor<ARunePhysicsTestRoom>(RoomLocation, FRotator::ZeroRotator, Parameters);
    if (!Room)
    {
        CVarRoomLifecycle->Set(3, ECVF_SetByCode);
        UE_LOG(LogTemp, Error, TEXT("PHYSROOM init fail: attempt=%d SpawnActor returned null RoomLifecycle=spawn_failed"), AttemptCount);
        return;
    }

    bSpawned = true;
    World->GetTimerManager().ClearTimer(SpawnTimer);
    CVarRoomLifecycle->Set(2, ECVF_SetByCode);
    UE_LOG(LogTemp, Log, TEXT("PHYSROOM init success: room=%s attempt=%d location=%s RoomLifecycle=spawned"), *Room->GetName(), AttemptCount, *RoomLocation.ToCompactString());
    if (CVarCastOnReady.GetValueOnGameThread() != 0)
    {
        UE_LOG(LogTemp, Log, TEXT("PHYSROOM CastOnReady user opt-in: routing console command to active game world"));
        IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Rune.PhysicsRoom.Cast"), *GLog, World);
    }
}
