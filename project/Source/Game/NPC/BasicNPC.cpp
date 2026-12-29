#include "BasicNPC.h"
#include "Narrative/AuthoredInteractions.h"
#include "World/TerraSystemsSave.h"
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

bool ABasicNPC::InReach(const FVector& From,const FVector& To,double RangeCm)
{
    return !From.ContainsNaN() && !To.ContainsNaN() && FMath::IsFinite(RangeCm) &&
        RangeCm>=0. && FVector::DistSquared(From,To)<=RangeCm*RangeCm;
}

FString ABasicNPC::WorkshopDialogue(const FVector& From,const FVector& To,const FTerraWorkshop& Shift)
{
    if(!Shift.Enabled || !InReach(From,To,200.)) return {};
    const char* Key=Shift.CurrentAction==TEXT("eat")?"WORKSHOP_EAT":
        Shift.CurrentAction==TEXT("rest")?"WORKSHOP_REST":
        Shift.HaulStage==1?"WORKSHOP_PICKUP":Shift.HaulStage==2?"WORKSHOP_DELIVER":
        Shift.CastIndex!=INDEX_NONE?"WORKSHOP_CAST":Shift.Working?"WORKSHOP_WORK":"WORKSHOP_IDLE";
    const auto Line=Narrative::GetFallbackDialogue(Key);
    return FString(UTF8_TO_TCHAR(Line.c_str()));
}

void ABasicNPC::Interact(APlayerController* PC)
{
    const FVector InteractionOrigin = PC && PC->GetPawn()
        ? PC->GetPawn()->GetActorLocation()
        : (IsValid(PC) ? PC->GetFocalLocation() : FVector::ZeroVector);
    if (!IsValid(PC) || !InReach(InteractionOrigin,GetActorLocation(),InteractionDistance)) return;
    const auto Line=Narrative::GetFallbackDialogue(TCHAR_TO_UTF8(*DialogueId.ToString().ToUpper()));
    LastInteractionText = FText::FromString(Line.empty()?FString(TEXT("Hello there.")):FString(UTF8_TO_TCHAR(Line.c_str())));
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
