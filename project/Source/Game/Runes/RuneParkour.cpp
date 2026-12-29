#include "RuneParkour.h"
#include "CharacterPhysics/CharacterPhysicsTransition.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "ResonanceComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
// LaunchCharacter replaces the pending launch, even when two input events
// reach the character before the movement update. Preserve both increments.
static bool ParkourAddLaunch(ACharacter* Character,const FVector& DeltaCmS,CharacterPhysicsNative::EImpulseKind Kind)
{
    auto* Move=Character->GetCharacterMovement();
    if (!Move || DeltaCmS.ContainsNaN() || DeltaCmS.IsZero()) return false;
    const FVector Base=Move->PendingLaunchVelocity.IsZero()?Move->Velocity:Move->PendingLaunchVelocity;
    auto* Frame=FTerraWorldFrame::Get(Character->GetWorld());
    auto* Links=Frame && Frame->bReadyForSave && Frame->Links && Character->IsPlayerControlled() &&
        Character->HasAuthority()?Frame->Links.Get():nullptr;
    if(Links) Links->SyncCarrier(Character);
    const double Unloaded=Links?Links->UnloadedMassKg(Move):double(Move->Mass);
    const double Kg=Move->Mass;
    // Keep the rune impulse unchanged. The carried lot shares the velocity increment.
    const FVector Effective=Kg>Unloaded && Unloaded>0.?DeltaCmS*(Unloaded/Kg):DeltaCmS;
    const FVector Result=Base+Effective;
    if (Result.ContainsNaN()) return false;
    // Record commanded increments once, before launch callbacks can issue another command.
    // The movement component still owns collision response and the resulting trajectory.
    if(Links)
    {
        CharacterPhysicsNative::FImpulseLedger Ledger;
        CharacterPhysicsNative::EFailure Failure{};
        // Effective mass includes the material exactly once.
        if(Ledger.Record(Kind,Kg,Effective*(.01*Kg),Base*.01,0.,Failure) && Ledger.Events.Num()==1)
        {
            const auto& Event=Ledger.Events[0];
            auto& L=*Links;
            const double Work=L.LaunchWorkJ+Event.EnergyDeltaMeasuredJ;
            const FVector Impulse=L.LaunchImpulseNs+Event.ImpulseNs;
            if(FMath::IsFinite(Work) && !Impulse.ContainsNaN())
            {
                L.LaunchWorkJ=Work;
                L.LaunchImpulseNs=Impulse;
            }
        }
    }
    Character->LaunchCharacter(Result,true,true);
    // Zero is the engine's no-pending-launch sentinel. Exact cancellation
    // must be visible to subsequent inputs before the next update.
    if (Result.IsZero()) Move->Velocity=Result;
    return true;
}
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
 if(ACharacter* Character=Cast<ACharacter>(Owner))return ParkourAddLaunch(Character,Direction*Distance,CharacterPhysicsNative::EImpulseKind::Dash);else Owner->SetActorLocation(Owner->GetActorLocation()+Direction*Distance,true);return true;
}
bool URuneParkour::ExplosionJump(float Height,float ResonanceCost)
{if(!Spend(ResonanceCost))return false;AActor* Owner=GetOwner();if(!Owner)return false;if(ACharacter* Character=Cast<ACharacter>(Owner))return ParkourAddLaunch(Character,FVector(0,0,Height),CharacterPhysicsNative::EImpulseKind::Generic);else Owner->SetActorLocation(Owner->GetActorLocation()+FVector(0,0,Height),true);return true;}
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
