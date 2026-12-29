#include "RuneTokenTrace.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"

namespace
{
    // Unity-blob unique name. School -> token colour (owner token-trace meanings).
    bool RuneTokenSchoolColor(EElement School, FLinearColor& OutColor)
    {
        switch (School)
        {
        case EElement::Fire:      OutColor = FLinearColor(1.00f, 0.35f, 0.10f); return true; // coal/ash
        case EElement::Ice:       OutColor = FLinearColor(0.55f, 0.80f, 1.00f); return true; // ice shard
        case EElement::Life:      OutColor = FLinearColor(0.30f, 0.90f, 0.40f); return true; // seed
        case EElement::Death:     OutColor = FLinearColor(0.40f, 0.40f, 0.45f); return true; // dust
        case EElement::Gravity:   OutColor = FLinearColor(0.50f, 0.30f, 0.70f); return true; // dense matter
        case EElement::Knowledge: OutColor = FLinearColor(0.30f, 0.85f, 0.90f); return true; // glyph
        case EElement::Space:     OutColor = FLinearColor(0.40f, 0.70f, 1.00f); return true; // warp shard
        case EElement::Chaos:     OutColor = FLinearColor(0.90f, 0.30f, 0.80f); return true; // unstable
        case EElement::Order:     OutColor = FLinearColor(0.90f, 0.85f, 0.40f); return true; // shield shard
        case EElement::Time:      OutColor = FLinearColor(0.80f, 0.70f, 0.30f); return true; // hourglass sand
        case EElement::Illusion:  OutColor = FLinearColor(0.85f, 0.60f, 1.00f); return true; // mirage
        case EElement::Blood:     OutColor = FLinearColor(0.70f, 0.05f, 0.10f); return true; // clot
        case EElement::Nature:    OutColor = FLinearColor(0.20f, 0.70f, 0.30f); return true; // sprout
        case EElement::Memory:    OutColor = FLinearColor(0.60f, 0.80f, 0.90f); return true; // echo cube
        default: return false; // Motion/Wind/None: trail only, no cube
        }
    }
}

void RuneTokenTrace::SpawnSchoolToken(UWorld* World, const FVector& LocationCm, EElement School)
{
    FLinearColor Color;
    if (!World || !RuneTokenSchoolColor(School, Color))
    {
        return;
    }
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!Cube)
    {
        return;
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Token = World->SpawnActor<AActor>(LocationCm + FVector(0, 0, 30.f), FRotator::ZeroRotator, Params);
    if (!Token)
    {
        return;
    }
    Token->Tags.Add(FName(TEXT("RuneSchoolToken")));
    UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Token);
    Token->SetRootComponent(Mesh);
    Mesh->SetStaticMesh(Cube);
    Mesh->SetRelativeScale3D(FVector(0.3f));
    Mesh->RegisterComponent();
    if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
    {
        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, Mesh))
        {
            MID->SetVectorParameterValue(FName(TEXT("Color")), Color);
            MID->SetVectorParameterValue(FName(TEXT("BaseColor")), Color);
            Mesh->SetMaterial(0, MID);
        }
    }
    Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
    Mesh->SetSimulatePhysics(true);
}

void ARuneIllusionDuplicate::BeginPlay()
{
    Super::BeginPlay();
    if (UWorld* World = GetWorld())
    {
        FTimerHandle Handle;
        World->GetTimerManager().SetTimer(Handle, this, &ARuneIllusionDuplicate::DestroySelf,
            FMath::Max(LifetimeS, 0.1f), false);
    }
}

void RuneTokenTrace::SpawnIllusionDuplicate(UWorld* World, AActor* Target, float LifetimeS)
{
    if (!World || !Target)
    {
        return;
    }
    const UStaticMeshComponent* SourceMesh = Target->FindComponentByClass<UStaticMeshComponent>();
    if (!SourceMesh || !SourceMesh->GetStaticMesh())
    {
        return;
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ARuneIllusionDuplicate* Dup = World->SpawnActor<ARuneIllusionDuplicate>(
        Target->GetActorLocation(), Target->GetActorRotation(), Params);
    if (!Dup)
    {
        return;
    }
    Dup->LifetimeS = LifetimeS;
    UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Dup);
    Dup->SetRootComponent(Mesh);
    Mesh->SetStaticMesh(SourceMesh->GetStaticMesh());
    Mesh->SetRelativeScale3D(SourceMesh->GetRelativeScale3D());
    if (UMaterialInterface* Mat = SourceMesh->GetMaterial(0))
    {
        Mesh->SetMaterial(0, Mat);
    }
    Mesh->RegisterComponent();
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetSimulatePhysics(false);
}