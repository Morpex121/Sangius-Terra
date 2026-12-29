#include "Characters/TerraCharacterMovement.h"
#include "CharacterPhysics/CharacterPhysicsContact.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Character.h"
#include "PhysicsEngine/BodyInstance.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Engine/World.h"

void UTerraCharacterMovement::ApplyImpactPhysicsForces(const FHitResult& Impact,
    const FVector& ImpactAcceleration,const FVector& ImpactVelocity)
{
    auto* Component=Impact.GetComponent();
    auto* Target=Component?Component->GetOwner():nullptr;
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(!Frame || !Frame->Links || !IsValid(CharacterOwner) || !IsValid(Target) ||
        !Target->ActorHasTag(TEXT("RuneCatalogBody")) || Component!=Target->GetRootComponent() ||
        !Impact.bBlockingHit || Impact.bStartPenetrating || !IsMovingOnGround() ||
        FMath::Abs(Impact.ImpactNormal.Z)>.05 || !Impact.BoneName.IsNone() ||
        !Component->IsSimulatingPhysics() || !bEnablePhysicsInteraction)
    {
        Super::ApplyImpactPhysicsForces(Impact,ImpactAcceleration,ImpactVelocity);
        return;
    }
    if(!CharacterOwner->HasAuthority() || !Frame->bReadyForSave || Frame->Writing() ||
        Target->IsHidden() || !(Mass>0.f) || Impact.ImpactPoint.ContainsNaN()) return;
    if(PushFrame!=GFrameCounter)
    {
        PushFrame=GFrameCounter;
        Pushed.Reset();
    }
    const TWeakObjectPtr<UPrimitiveComponent> Key(Component);
    if(Pushed.Contains(Key)) return;
    auto* Body=Component->GetBodyInstance();
    if(!Body || !Body->IsValidBodyInstance()) return;
    const auto Pose=Body->GetMassSpaceToWorldSpace();
    const auto Axes=Pose.GetRotation();
    const FVector Inertia=Body->GetBodyInertiaTensor()*.0001;
    if(Inertia.GetMin()<=0. || Inertia.ContainsNaN() || !Axes.IsNormalized()) return;

    // Solve in the target principal frame, at the same point on both bodies.
    // The upright capsule has no free spin. Its movement mass includes cargo.
    CharacterPhysicsNative::FPointContactInput In;
    In.PointWorldM=Axes.UnrotateVector(Impact.ImpactPoint-Pose.GetLocation())*.01;
    const FVector Direction=-Impact.ImpactNormal.GetSafeNormal2D();
    In.NormalAToB=Axes.UnrotateVector(Direction);
    In.A.MassKg=Mass;
    In.A.COMWorldM=In.PointWorldM;
    In.A.VelocityMs=Axes.UnrotateVector(ImpactVelocity)*.01;
    In.B.MassKg=Body->GetBodyMass();
    In.B.InverseInertiaDiag=FVector(1./Inertia.X,1./Inertia.Y,1./Inertia.Z);
    In.B.VelocityMs=Axes.UnrotateVector(Component->GetPhysicsLinearVelocity())*.01;
    In.B.AngularVelocityRadS=Axes.UnrotateVector(Component->GetPhysicsAngularVelocityInRadians());
    CharacterPhysicsNative::FPointContactResult Out;
    CharacterPhysicsNative::EFailure Why;
    if(!CharacterPhysicsNative::SolvePointContact(In,Out,Why) || !(Out.NormalImpulseNs>0.)) return;
    const FVector J=Direction*(100.*Out.NormalImpulseNs);
    if(J.ContainsNaN()) return;
    Pushed.Add(Key);
    Component->AddImpulseAtLocation(J,Impact.ImpactPoint);
    // Keep an already stronger wall slide. Never queue another kick next frame.
    const double Current=FVector::DotProduct(Velocity,Direction);
    const double After=FVector::DotProduct(ImpactVelocity-J/double(Mass),Direction);
    if(Current>After) Velocity-=Direction*(Current-After);
    Frame->Links->LastPushNs=Out.NormalImpulseNs;
    Frame->Links->LastPushLossJ=Out.DissipationJ;
    Frame->Links->LastPushS=GetWorld()->GetTimeSeconds();
}
