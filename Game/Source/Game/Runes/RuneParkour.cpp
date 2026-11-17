#include "RuneParkour.h"
#include "ResonanceComponent.h"
#include "GameFramework/Character.h"
URuneParkour::URuneParkour(){PrimaryComponentTick.bCanEverTick=true;}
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
{if(!Spend(ResonanceCost))return false;GrappleTarget=TargetLocation;bGrappling=true;return true;}
void URuneParkour::TickComponent(float DeltaSeconds,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction)
{Super::TickComponent(DeltaSeconds,TickType,ThisTickFunction);if(!bGrappling)return;AActor* Owner=GetOwner();if(!Owner){bGrappling=false;return;}FVector Next=FMath::VInterpTo(Owner->GetActorLocation(),GrappleTarget,DeltaSeconds,8.0f);Owner->SetActorLocation(Next,true);if(Next.Equals(GrappleTarget,10.0f))bGrappling=false;}
