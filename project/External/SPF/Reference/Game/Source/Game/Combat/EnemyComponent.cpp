#include "EnemyComponent.h"
#include "../Runes/HealthComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
UEnemyComponent::UEnemyComponent(){PrimaryComponentTick.bCanEverTick=true;}
void UEnemyComponent::BeginPlay(){Super::BeginPlay();}
void UEnemyComponent::TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction){Super::TickComponent(DeltaSeconds,TickType,ThisTickFunction);UpdateAI(DeltaSeconds);}
void UEnemyComponent::UpdateAI(float DeltaSeconds)
{
 AActor* Owner=GetOwner(); if(!Owner||State==EEnemyAIState::Dead)return;
 UHealthComponent* Health=Owner->FindComponentByClass<UHealthComponent>();
 if(Health&&Health->IsDead()){State=EEnemyAIState::Dead;return;}
 ACharacter* Player=UGameplayStatics::GetPlayerCharacter(this,0); if(!Player){State=EEnemyAIState::Idle;return;}
 FVector ToPlayer=Player->GetActorLocation()-Owner->GetActorLocation(); float Distance=ToPlayer.Size();
 if(Health&&Health->MaxHealth>0&&Health->GetHealth()/Health->MaxHealth<RetreatHPThreshold) State=EEnemyAIState::Retreating;
 else if(Distance>DetectionRadius&&State==EEnemyAIState::Idle)return;
 else if(Distance<=AttackRange)State=EEnemyAIState::Attacking; else State=EEnemyAIState::Chasing;
 if(State==EEnemyAIState::Chasing||State==EEnemyAIState::Retreating)
 { FVector Direction=State==EEnemyAIState::Chasing?ToPlayer.GetSafeNormal():-ToPlayer.GetSafeNormal(); if(ACharacter* Character=Cast<ACharacter>(Owner)) Character->AddMovementInput(Direction,1.0f); else Owner->AddActorWorldOffset(Direction*300*DeltaSeconds,true); }
 else if(State==EEnemyAIState::Attacking)
 { CooldownRemaining-=DeltaSeconds; if(CooldownRemaining<=0){if(UHealthComponent* TargetHealth=Player->FindComponentByClass<UHealthComponent>())TargetHealth->ApplyDamage(AttackDamage);CooldownRemaining=AttackCooldown;} }
}
