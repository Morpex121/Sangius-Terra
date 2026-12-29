#include "DummyTarget.h"
#include "HealthComponent.h"
#include "Components/StaticMeshComponent.h"

ADummyTarget::ADummyTarget()
{
	PrimaryActorTick.bCanEverTick = false;

	MeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComp"));
	RootComponent = MeshComp;

	HealthComp = CreateDefaultSubobject<UHealthComponent>(TEXT("HealthComp"));

	MeshComp->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
	MeshComp->SetRelativeScale3D(FVector(0.5f, 0.5f, 1.0f));
}
