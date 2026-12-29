#include "PhysicsTestGameMode.h"
#include "Runes/RunePhysicsTestRoom.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "GameFramework/Character.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/PackageName.h"

APhysicsTestGameMode::APhysicsTestGameMode()
{
    PrimaryActorTick.bCanEverTick = false;

    // Keep the saved physics map playable without relying on a Blueprint override:
    // use the project's first-person character as the server default pawn.
    if (!FPackageName::DoesPackageExist(TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter"))) return;
    static ConstructorHelpers::FClassFinder<APawn> PawnFinder(
        TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter"));
    if (PawnFinder.Succeeded())
    {
        DefaultPawnClass = PawnFinder.Class;
    }
}

void APhysicsTestGameMode::BeginPlay()
{
    Super::BeginPlay();
    GetWorldTimerManager().SetTimerForNextTick(this, &APhysicsTestGameMode::EnsurePhysicsRoom);
}

void APhysicsTestGameMode::EnsurePhysicsRoom()
{
    UWorld* World = GetWorld();
    if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_Client)
    {
        return;
    }

    for (TActorIterator<ARunePhysicsTestRoom> It(World); It; ++It)
    {
        return;
    }

    APlayerController* Controller = World->GetFirstPlayerController();
    if (!Controller || !Controller->GetPawn())
    {
        GetWorldTimerManager().SetTimerForNextTick(this, &APhysicsTestGameMode::EnsurePhysicsRoom);
        return;
    }

    const FVector RoomLocation = Controller->GetPawn()->GetActorLocation() + FVector(0.0, 0.0, 20000.0);
    FActorSpawnParameters Parameters;
    Parameters.ObjectFlags |= RF_Transient;
    World->SpawnActor<ARunePhysicsTestRoom>(RoomLocation, FRotator::ZeroRotator, Parameters);
}
