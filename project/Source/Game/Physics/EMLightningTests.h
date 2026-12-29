#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "EMLightningTests.generated.h"

// C2/EM1b damage probe: records anything routed through AActor::OnTakeAnyDamage
// so the Lightning tests can assert the spell code deals no instant damage.
// Lives in a header because UHT generates .generated.h for headers only; the
// probe must stay a UCLASS with a UFUNCTION handler (OnTakeAnyDamage is a
// dynamic delegate). UDamageType/AController come via GameFramework/Actor.h.
UCLASS()
class AEMLightningDamageProbe : public AActor
{
	GENERATED_BODY()
public:
	float ReceivedDamage = 0.f;

	UFUNCTION()
	void HandleAnyDamage(AActor* DamagedActor, float Damage, const UDamageType* DamageType, AController* InstigatedBy, AActor* DamageCauser)
	{
		ReceivedDamage += Damage;
	}
};
