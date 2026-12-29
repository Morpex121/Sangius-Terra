#include "EnemyCharacter.h"
#include "Combat/EnemyComponent.h"
#include "Runes/HealthComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/PackageName.h"
#include "Engine/SkeletalMesh.h"

AEnemyCharacter::AEnemyCharacter()
{
    PrimaryActorTick.bCanEverTick = true;

    Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));
    EnemyAI = CreateDefaultSubobject<UEnemyComponent>(TEXT("EnemyAI"));

    // P2: the native enemy character had NO skeletal mesh assigned, so it
    // rendered as an invisible capsule. Assign the project mannequin mesh so
    // every native subclass (ATestRoomEnemyCharacter) is visible.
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
}

void AEnemyCharacter::BeginPlay()
{
    Super::BeginPlay();
}
