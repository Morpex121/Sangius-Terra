#include "RuneParkour.h"
#include "ResonanceComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
// CANON 2: no per-frame tick by default. Grapple interpolation is the only
// tick work, so the tick function starts disabled; GrapplePull enables it and
// it is disabled again when the pull completes or is released.
URuneParkour::URuneParkour(){PrimaryComponentTick.bCanEverTick=true;PrimaryComponentTick.bStartWithTickEnabled=false;}
bool URuneParkour::Spend(float Cost)
{
 if(!Resonance.IsValid()){if(AActor* Owner=GetOwner())Resonance=Owner->FindComponentByClass<UResonanceComponent>();}
 if(!Resonance.IsValid())return false;
 TArray<FRune> Chain; FRune CostRune; CostRune.Magnitude=FMath::Clamp(Cost,0.1f,10.0f); Chain.Add(CostRune); return Resonance->TrySpend(Chain);
}
bool URuneParkour::Dash(FVector Direction,float Distance,float ResonanceCost)
{
 if(!Spend(ResonanceCost))return false; AActor* Owner=GetOwner();if(!Owner)return false; Direction=Direction.GetSafeNormal();
 if(ACharacter* Character=Cast<ACharacter>(Owner))Character->LaunchCharacter(Direction*Distance,true,true);else Owner->SetActorLocation(Owner->GetActorLocation()+Direction*Distance,true);return true;
}
bool URuneParkour::ExplosionJump(float Height,float ResonanceCost)
{if(!Spend(ResonanceCost))return false;AActor* Owner=GetOwner();if(!Owner)return false;if(ACharacter* Character=Cast<ACharacter>(Owner))Character->LaunchCharacter(FVector(0,0,Height),false,true);else Owner->SetActorLocation(Owner->GetActorLocation()+FVector(0,0,Height),true);return true;}
bool URuneParkour::GrapplePull(FVector TargetLocation,float ResonanceCost)
{if(!Spend(ResonanceCost))return false;GrappleTarget=TargetLocation;bGrappling=true;SetComponentTickEnabled(true);return true;}
void URuneParkour::TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction)
{Super::TickComponent(DeltaSeconds,TickType,ThisTickFunction);if(!bGrappling){SetComponentTickEnabled(false);return;}AActor* Owner=GetOwner();if(!Owner){bGrappling=false;SetComponentTickEnabled(false);return;}
 // LOG-09: authorship by force/impulse, not distance/duration. Additive launch impulse
 // toward the anchor each tick; no SetActorLocation interpolation/teleport.
 const FVector ToTarget=GrappleTarget-Owner->GetActorLocation();
 if(ToTarget.Size()<=GrappleStandoff){bGrappling=false;SetComponentTickEnabled(false);return;}
 if(ACharacter* Character=Cast<ACharacter>(Owner))Character->LaunchCharacter(ToTarget.GetSafeNormal()*GrapplePullSpeed,true,true);}
bool URuneParkour::GrappleAttach(FVector AimDirection,float MaxDistance)
{
 AActor* Owner=GetOwner();UWorld* World=GetWorld();if(!Owner||!World)return false;
 const FVector Dir=AimDirection.GetSafeNormal();if(Dir.IsNearlyZero())return false;
 FVector Start=Owner->GetActorLocation();
 if(const APawn* Pawn=Cast<APawn>(Owner))Start=Pawn->GetPawnViewLocation();
 FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourGrappleTrace),false,Owner);
 FHitResult Hit;
 if(!World->LineTraceSingleByChannel(Hit,Start,Start+Dir*MaxDistance,ECC_Visibility,Params))return false;
 // Stand off the surface so the pull target is not embedded in the wall.
 return GrapplePull(Hit.ImpactPoint-Dir*GrappleStandoff,GrappleCost);
}
void URuneParkour::ReleaseGrapple(){bGrappling=false;SetComponentTickEnabled(false);}
bool URuneParkour::ParkourDestinationFree(const FVector& Location) const
{
 const AActor* Owner=GetOwner();const UWorld* World=GetWorld();if(!Owner||!World)return false;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourTeleportExit),false,Owner);
 FCollisionShape Shape;
 if(const ACharacter* Character=Cast<ACharacter>(Owner))
 {
  float Radius=34.0f,HalfHeight=88.0f;
  if(const UCapsuleComponent* Capsule=Character->GetCapsuleComponent()){Radius=Capsule->GetScaledCapsuleRadius();HalfHeight=Capsule->GetScaledCapsuleHalfHeight();}
  Shape=FCollisionShape::MakeCapsule(FMath::Max(1.0f,Radius-1.0f),FMath::Max(1.0f,HalfHeight-1.0f));
 }
 else Shape=FCollisionShape::MakeSphere(TeleportProbeRadius);
 return !World->OverlapBlockingTestByChannel(Location,FQuat::Identity,ECC_Pawn,Shape,Params);
}
bool URuneParkour::AetherTeleport(FVector Direction)
{
 AActor* Owner=GetOwner();UWorld* World=GetWorld();if(!Owner||!World)return false;
 const FVector Dir=Direction.GetSafeNormal();if(Dir.IsNearlyZero())return false;
 if(World->GetTimeSeconds()-LastTeleportTime<TeleportCooldown)return false;
 const FVector Start=Owner->GetActorLocation();
 const FVector DesiredEnd=Start+Dir*TeleportDistance;
 FCollisionQueryParams Params(SCENE_QUERY_STAT(ParkourTeleportTrace),false,Owner);
 FHitResult EntryHit;
 const bool bPathBlocked=World->LineTraceSingleByChannel(EntryHit,Start,DesiredEnd,ECC_Pawn,Params);
 FVector Destination=DesiredEnd;
 if(!ParkourDestinationFree(DesiredEnd))
 {
  // Occupied exit without an obstacle on the path: plain refusal.
  if(!bPathBlocked)return false;
  // Correction: land just past the obstacle's far face (the reverse trace
  // from the desired end finds it), never in front of the entry face.
  FHitResult ExitHit;
  if(!World->LineTraceSingleByChannel(ExitHit,DesiredEnd,Start,ECC_Pawn,Params))return false;
  Destination=ExitHit.ImpactPoint+Dir*TeleportExitMargin;
  if(FVector::DotProduct(Destination-Start,Dir)<=EntryHit.Distance)return false;
  if(!ParkourDestinationFree(Destination))return false;
 }
 if(!Spend(TeleportCost))return false;
 ReleaseGrapple();
 // Blink, not a sweep: passing through the obstacle is the point (CANON 8).
 Owner->SetActorLocation(Destination,false);
 LastTeleportTime=World->GetTimeSeconds();
 return true;
}
