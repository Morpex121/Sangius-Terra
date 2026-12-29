#include "HealthComponent.h"

UHealthComponent::UHealthComponent() { PrimaryComponentTick.bCanEverTick = false; }
void UHealthComponent::BeginPlay() { Super::BeginPlay(); Health = MaxHealth; }
bool UHealthComponent::RestoreVitals(float SavedHealth,float StaggerSeconds)
{
	if(!FMath::IsFinite(SavedHealth) || SavedHealth<0.f || SavedHealth>MaxHealth ||
		!FMath::IsFinite(StaggerSeconds) || StaggerSeconds<0.f) return false;
	// Restore without dispatching damage/death and firing drops a second time.
	Health=SavedHealth;
	StaggerTime=StaggerSeconds;
	if(IsDead() && GetOwner()) GetOwner()->SetActorHiddenInGame(true);
	return true;
}

void UHealthComponent::ApplyDamage(float Amount)
{
	if (Amount <= 0.0f || IsDead()) return;
	Health = FMath::Max(0.0f, Health - Amount);
	OnDamaged.Broadcast(Amount);
	if (Health <= 0.0f)
	{
		OnDeath.Broadcast();
		if (GetOwner()) GetOwner()->SetActorHiddenInGame(true);
		UE_LOG(LogTemp, Log, TEXT("DIED: %s"), GetOwner() ? *GetOwner()->GetName() : TEXT("<no owner>"));
	}
}
void UHealthComponent::ApplyHeal(float Amount)
{
	if (Amount <= 0.0f || IsDead()) return;
	Health = FMath::Min(Health + Amount, MaxHealth);
	OnHealed.Broadcast(Amount);
}
void UHealthComponent::ApplyStagger(float Duration)
{
	if (Duration <= 0.0f) return;
	StaggerTime = FMath::Max(StaggerTime, Duration);
	OnStagger.Broadcast();
}
void UHealthComponent::TickStagger(float DeltaSeconds) { StaggerTime = FMath::Max(0.0f, StaggerTime - FMath::Max(0.0f, DeltaSeconds)); }
