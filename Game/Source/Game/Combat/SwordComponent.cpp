#include "SwordComponent.h"
#include "../Runes/HealthComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "CollisionQueryParams.h"
USwordComponent::USwordComponent(){ PrimaryComponentTick.bCanEverTick=true; PrimaryComponentTick.bStartWithTickEnabled=true; }
void USwordComponent::StartAttack()
{
 AActor* Owner=GetOwner(); if(!Owner||!GetWorld()) return;
 const FVector Start=Owner->GetActorLocation()+Owner->GetActorForwardVector()*40.0f;
 const FVector End=Start+Owner->GetActorForwardVector()*150.0f;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(SwordSwing),false,Owner);
 TArray<FHitResult> Hits;
 GetWorld()->SweepMultiByChannel(Hits,Start,End,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeBox(FVector(55,55,70)),Params);
 TSet<AActor*> Damaged;
 for(const FHitResult& Hit:Hits) if(AActor* Target=Hit.GetActor()) { if(Damaged.Contains(Target)) continue; Damaged.Add(Target); if(UHealthComponent* Health=Target->FindComponentByClass<UHealthComponent>()) Health->ApplyDamage(Damage); }
}
void USwordComponent::StartParry(){ ParryWindowTimer=FMath::Max(0.0f,ParryWindow); }
bool USwordComponent::IsParrying() const { return ParryWindowTimer>0.0f; }
void USwordComponent::HandleParrySuccess(AActor* Attacker)
{
 if(!Attacker) return;
 if(UHealthComponent* Health=Attacker->FindComponentByClass<UHealthComponent>()) Health->ApplyStagger(1.0f);
 OnParrySuccess.Broadcast(Attacker);
}
void USwordComponent::TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction){ Super::TickComponent(DeltaSeconds,TickType,ThisTickFunction); ParryWindowTimer=FMath::Max(0.0f,ParryWindowTimer-DeltaSeconds); }
