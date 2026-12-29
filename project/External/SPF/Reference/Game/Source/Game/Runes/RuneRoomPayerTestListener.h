#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ResonanceComponent.h"
#include "RuneRoomPayerTestListener.generated.h"

class URuneCasterComponent;
class URuneLoadoutComponent;

// Reflected shell is unconditional so UHT and C++ see the same class layout.
UCLASS()
class GAME_API URuneRoomPayerTestListener : public UObject
{
 GENERATED_BODY()
public:
 UFUNCTION()
 void ReceiveOverload(const FResonanceOverloadRecord& Record);
#if WITH_DEV_AUTOMATION_TESTS
 int32 Calls=0;
 FResonanceOverloadRecord Last;
 TWeakObjectPtr<URuneCasterComponent> Caster;
 TWeakObjectPtr<URuneLoadoutComponent> Loadout;
 TArray<FRune> Replacement;
 bool bRecast=false,bUnregisterCaster=false;
 bool RecastResult=false;
#endif
};
