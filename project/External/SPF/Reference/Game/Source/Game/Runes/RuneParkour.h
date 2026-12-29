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
 UFUNCTION(BlueprintCallable,Category="Parkour") bool ExplosionJump(float Height=600.0f,float ResonanceCost=15.0f);
 UFUNCTION(BlueprintCallable,Category="Parkour") bool GrapplePull(FVector TargetLocation,float ResonanceCost=25.0f);
 // PA1 (CANON 8, Gebo): trace along AimDirection, attach to the first surface
 // hit and pull the owner toward it through the existing GrapplePull mechanic.
 UFUNCTION(BlueprintCallable,Category="Parkour") bool GrappleAttach(FVector AimDirection,float MaxDistance=1500.0f);
 UFUNCTION(BlueprintCallable,Category="Parkour") void ReleaseGrapple();
 UFUNCTION(BlueprintPure,Category="Parkour") bool IsGrappling() const {return bGrappling;}
 UFUNCTION(BlueprintPure,Category="Parkour") FVector GetGrappleTarget() const {return GrappleTarget;}
 // PA1 (CANON 7-8, Aether): short blink along Direction that passes through
 // obstacles. The exit point is validated for free space: occupied exit is
 // refused, or corrected to just past the obstacle's far face. CANON names
 // Teleport as a canonical spell but gives no numbers or key
 // (CANON_AMBIGUITY), so balance lives in EditAnywhere properties.
 UFUNCTION(BlueprintCallable,Category="Parkour") bool AetherTeleport(FVector Direction);
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float GrappleCost=25.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float GrappleStandoff=100.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float GrapplePullSpeed=1200.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float TeleportDistance=800.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float TeleportCost=30.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float TeleportCooldown=1.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float TeleportExitMargin=60.0f;
 UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="Parkour|Balance") float TeleportProbeRadius=40.0f;
protected: virtual void TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction)override;
private:
 bool Spend(float Cost);
 // True when the owner's collision volume fits at Location without blocking
 // overlaps (1 cm skin so resting floor contact is not a false positive).
 bool ParkourDestinationFree(const FVector& Location) const;
 TWeakObjectPtr<UResonanceComponent> Resonance; FVector GrappleTarget=FVector::ZeroVector; bool bGrappling=false;
 double LastTeleportTime=-1000.0;
};
