#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RuneParkour.generated.h"
class UResonanceComponent;
UCLASS(ClassGroup=(Gameplay),meta=(BlueprintSpawnableComponent))
class GAME_API URuneParkour:public UActorComponent
{GENERATED_BODY()
public:
 URuneParkour();
 UFUNCTION(BlueprintCallable,Category="Parkour") bool Dash(FVector Direction,float Distance=2000.0f,float ResonanceCost=20.0f);
 UFUNCTION(BlueprintCallable,Category="Parkour") bool ExplosionJump(float Height=1000.0f,float ResonanceCost=15.0f);
 UFUNCTION(BlueprintCallable,Category="Parkour") bool GrapplePull(FVector TargetLocation,float ResonanceCost=25.0f);
protected: virtual void TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction)override;
private:
 bool Spend(float Cost); TWeakObjectPtr<UResonanceComponent> Resonance; FVector GrappleTarget=FVector::ZeroVector; bool bGrappling=false;
};
