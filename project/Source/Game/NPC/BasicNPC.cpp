#include "BasicNPC.h"
#include "Blueprint/UserWidget.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

ABasicNPC::ABasicNPC()
{
    PrimaryActorTick.bCanEverTick = false;
    Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
    SetRootComponent(Mesh);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (CubeMesh.Succeeded()) Mesh->SetStaticMesh(CubeMesh.Object);
    Mesh->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.0f));
}

void ABasicNPC::Interact(APlayerController* PC)
{
    const FVector InteractionOrigin = PC && PC->GetPawn()
        ? PC->GetPawn()->GetActorLocation()
        : (IsValid(PC) ? PC->GetFocalLocation() : FVector::ZeroVector);
    if (!IsValid(PC) || FVector::Dist(InteractionOrigin, GetActorLocation()) > InteractionDistance) return;
    LastInteractionText = FText::FromString(TEXT("Hello there."));
    if (!InteractionWidget)
    {
        InteractionWidget = NewObject<UBasicNPCInteractionWidget>(GetTransientPackage());
    }
    if (InteractionWidget)
    {
        InteractionWidget->SetInteractionText(LastInteractionText);
        if (!InteractionWidget->IsInViewport()) InteractionWidget->AddToViewport();
    }
}
