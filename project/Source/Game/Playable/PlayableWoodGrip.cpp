#include "Playable/PlayableLabDirector.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "CharacterPhysics/CharacterPhysicsContact.h"
#include "CharacterPhysics/MatterSeparationSoftMaterial.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Terrain/StTerrainWorld.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "TimerManager.h"

void APlayableLabDirector::SaveForestForPlayer()
{
    if (FTerraWorldFrame::Get(GetWorld())) { SaveJournal(); return; }
    const bool YardSaved = SaveYard();
    for (TActorIterator<AStTerrainWorld> It(GetWorld()); It; ++It)
    {
        const bool Ok = It->SaveForest();
        UE_LOG(LogTemp, Display, TEXT("FOREST_KEY success=%d"), Ok);
        SetFeedback(FString::Printf(TEXT("Лес • %s    Настил • %s"),
            Ok ? TEXT("сохранён") : TEXT("без записи"),
            YardSaved ? TEXT("сохранён") : TEXT("без записи")),
            Ok || YardSaved ? FLinearColor::Green : FLinearColor::Yellow);
        return;
    }
}

void APlayableLabDirector::ReleaseWoodGrip()
{
    if (auto* Body = HeldWood.Get())
    {
        // A balanced grip can let Chaos sleep at zero speed without support.
        if (Body->IsSimulatingPhysics() && IsValid(Body->GetOwner()) && !Body->GetOwner()->IsHidden())
        {
            if (auto* Rune = Body->GetOwner()->FindComponentByClass<URunePhysicsComponent>())
                Rune->MarkInteracted();
            UE_LOG(LogTemp, Display, TEXT("WOOD_BEFORE_RELEASE awake=%d gravity=%d"),
                Body->IsAnyRigidBodyAwake(), Body->IsGravityEnabled());
            Body->WakeAllRigidBodies();
            if (FParse::Param(FCommandLine::Get(), TEXT("TerraGeboProbe")))
            {
                FTimerHandle Timer;
                GetWorld()->GetTimerManager().SetTimer(Timer, [Weak = HeldWood]()
                {
                    if (const auto* FreeBody = Weak.Get())
                    {
                        UE_LOG(LogTemp, Display, TEXT("WOOD_FREE pos=%s yaw=%.1f vz=%.2f sim=%d"),
                            *FreeBody->GetComponentLocation().ToString(), FreeBody->GetComponentRotation().Yaw,
                            FreeBody->GetPhysicsLinearVelocity().Z, FreeBody->IsSimulatingPhysics());
                    }
                }, .55f, false);
            }
        }
        UE_LOG(LogTemp, Display, TEXT("WOOD_RELEASE pos=%s yaw=%.1f sim=%d"),
            *Body->GetComponentLocation().ToString(), Body->GetComponentRotation().Yaw,
            Body->IsSimulatingPhysics());
    }
    HeldWood.Reset();
    SetFeedback(TEXT("Бревно отпущено"), FLinearColor::White);
}

namespace PlayableGrip
{
    static bool SolidCatalogBody(const AActor* Actor)
    {
        if(!IsValid(Actor) || !Actor->ActorHasTag(TEXT("RuneCatalogBody")) ||
            Actor->ActorHasTag(TEXT("MaterialLabTree")) || Actor->ActorHasTag(TEXT("SliceKerfChip")) ||
            Actor->ActorHasTag(TEXT("FluidWaterVolume"))) return false;
        const auto* State=Actor->FindComponentByClass<UMaterialStateComponent>();
        return State && State->IsRegistered() && State->GetPhase()==EMaterialPhase::Solid &&
            State->GetMassKg()>0.f && FMath::IsFinite(State->GetMassKg());
    }
}

void APlayableLabDirector::ToggleWoodGrip()
{
    if (LastWoodGripFrame == GFrameCounter) return;
    LastWoodGripFrame = GFrameCounter;
    if (HeldWood.IsValid()) { ReleaseWoodGrip(); return; }
    APawn* Pawn = BoundPawn.Get();
    auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!PC) return;
    FVector Eye;
    FRotator View;
    PC->GetPlayerViewPoint(Eye, View);
    FHitResult Hit;
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(WoodGrip), false, Pawn);
    GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + View.Vector() * 650., ECC_Visibility, Params);
    AActor* Wood = Hit.GetActor();
    auto* Body = Hit.GetComponent();
    if (!IsValid(Wood) || Wood->IsHidden() || !Body || !Body->IsSimulatingPhysics() ||
        Wood->GetRootComponent() != Body || Wood->ActorHasTag(TEXT("SliceKerfChip")) ||
        !((FTerraWorldFrame::Get(GetWorld()) && PlayableGrip::SolidCatalogBody(Wood)) ||
          Wood->ActorHasTag(TEXT("YardWood")) || Wood->ActorHasTag(TEXT("PlayableSliceLog")) || Wood->ActorHasTag(TEXT("PlayableLogPiece")) ||
          (Wood->ActorHasTag(TEXT("ForestBody")) && !Wood->ActorHasTag(TEXT("MaterialLabTree")))))
    {
        UE_LOG(LogTemp, Display, TEXT("WOOD_MISS target=%s"), *GetNameSafe(Wood));
        SetFeedback(TEXT("G — наведите на подвижную твёрдую заготовку или бревно"), FLinearColor::Yellow);
        return;
    }
    if(FTerraWorldFrame::Get(GetWorld()) && Wood->ActorHasTag(TEXT("RuneCatalogBody")) &&
        !PlayableGrip::SolidCatalogBody(Wood)) return;
    HeldWood = Body;
    if(auto* Rune=Wood->FindComponentByClass<URunePhysicsComponent>()) Rune->MarkInteracted();
    WoodLocalContact = Body->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);
    WoodRotation = Body->GetComponentQuat();
    WoodDistance = FMath::Max(260., Body->Bounds.SphereRadius + 115.);
    if (YardDeck.IsValid() && (Wood == YardNorth.Get() || Wood == YardSouth.Get()))
    {
        if (auto* Deck = Cast<UPrimitiveComponent>(YardDeck->GetRootComponent()))
            Deck->WakeAllRigidBodies();
    }
    Body->SetUseCCD(true);
    Body->WakeAllRigidBodies();
    SetFeedback(TEXT("T — повернуть на 30°    G — отпустить"), FLinearColor::Green);
    UE_LOG(LogTemp, Display, TEXT("WOOD_GRIP target=%s pos=%s yaw=%.1f distance=%.1f"),
        *Wood->GetName(), *Body->GetComponentLocation().ToString(), Body->GetComponentRotation().Yaw, WoodDistance);
}

void APlayableLabDirector::RotateWoodGrip()
{
    if (LastWoodTurnFrame == GFrameCounter) return;
    LastWoodTurnFrame = GFrameCounter;
    if (!HeldWood.IsValid()) { ToggleYardJoint(); return; }
    WoodRotation = (FQuat(FVector::UpVector, UE_DOUBLE_PI / 6.) * WoodRotation).GetNormalized();
    UE_LOG(LogTemp, Display, TEXT("WOOD_TURN yaw=%.1f"), WoodRotation.Rotator().Yaw);
}

void APlayableLabDirector::UpdateWoodGrip(float DeltaSeconds)
{
    auto* Body = HeldWood.Get();
    if (!Body || DeltaSeconds <= 0.f)
    {
        GripSampleS=-1.;
        return;
    }
    auto* Pawn = BoundPawn.Get();
    auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    AActor* Wood = Body->GetOwner();
    if (!PC || !IsValid(Wood) || Wood->IsHidden() || !Body->IsSimulatingPhysics() ||
        (FTerraWorldFrame::Get(GetWorld()) && Wood->ActorHasTag(TEXT("RuneCatalogBody")) &&
            !PlayableGrip::SolidCatalogBody(Wood)))
    {
        ReleaseWoodGrip();
        return;
    }
    FVector Eye;
    FRotator View;
    PC->GetPlayerViewPoint(Eye, View);
    const FVector Pos = Body->GetComponentLocation();
    const FVector Goal = Eye + View.Vector() * WoodDistance;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WoodGripWall), false, Pawn);
    Params.AddIgnoredActor(Wood);
    if (FVector::DistSquared(Pos, Eye) > FMath::Square(WoodDistance + 500.) ||
        GetWorld()->LineTraceTestByChannel(Eye, Body->GetComponentTransform().TransformPosition(WoodLocalContact),
            ECC_Visibility, Params))
    {
        ReleaseWoodGrip();
        return;
    }
    // A damped magical tether. Leave contact, inertia and gravity enabled.
    // Stop driving into a wall, never teleport or parent the held body.
    FHitResult Wall;
    FVector Target = Goal;
    if (GetWorld()->LineTraceSingleByChannel(Wall, Pos, Goal, ECC_Visibility, Params))
    {
        // A shelf blocks lifting a support but permits sliding it along the underside.
        const FVector Slide = FVector::VectorPlaneProject(Goal - Pos, Wall.ImpactNormal);
        Target = Pos + Slide;
    }
    const double WorldStep=FMath::Min(double(DeltaSeconds),.05);
    const auto* ObjectClock=Body->GetOwner()->FindComponentByClass<URunePhysicsComponent>();
    const auto* CarrierClock=Pawn->FindComponentByClass<URunePhysicsComponent>();
    const double Dt=WorldStep*RunePhysicsTuning::TimeRatePairClock(
        ObjectClock?ObjectClock->GetStellarField().TimeRate:1.f,
        CarrierClock?CarrierClock->GetStellarField().TimeRate:1.f);
    if(!(Dt>0.) || !FMath::IsFinite(Dt)) return;
    const double Gain = 1. - FMath::Exp(-16. * Dt);
    const FVector Desired = ((Target - Pos) * 6.).GetClampedToMaxSize(480.);
    const FVector Change = ((Desired - Body->GetPhysicsLinearVelocity()) * Gain).GetClampedToMaxSize(4800. * Dt);
    FVector DeltaV=Change-FVector(0.,0.,GetWorld()->GetGravityZ()*Dt);
    // Both velocity changes use the same pre-impulse state.
    FQuat Error = WoodRotation * Body->GetComponentQuat().Inverse();
    Error.EnforceShortestArcWith(FQuat::Identity);
    const FVector Spin = (Error.ToRotationVector() * 6.).GetClampedToMaxSize(2.5);
    const FVector Omega=Body->GetPhysicsAngularVelocityInRadians();
    const FVector DeltaOmega=(Spin-Omega)*Gain;
    if(auto* Frame=FTerraWorldFrame::Get(GetWorld()); Frame && Frame->Links)
    {
        auto* Instance=Body->GetBodyInstance();
        if(!Instance || !Instance->IsValidBodyInstance()) return;
        const double Kg=Body->GetMass();
        auto* Move=Cast<UCharacterMovementComponent>(Pawn->GetMovementComponent());
        if(!Move || !Move->IsActive() || Move->MovementMode==MOVE_None || !Pawn->HasAuthority()) return;
        // Two translational DOFs at the grip. Rotation is driven independently below.
        // Ground support cancels vertical player movement while lifting upwards.
        CharacterPhysicsNative::FContactBodyState Object,Carrier;
        Object.MassKg=Kg;
        Carrier.MassKg=Move->Mass;
        const double Reduced=CharacterPhysicsNative::EffectiveMassAtPoint(
            Object,Carrier,FVector::ZeroVector,FVector::ForwardVector);
        if(!(Reduced>0.)) return;
        const bool Supported=Move->IsMovingOnGround();
        const FVector Relative=Body->GetPhysicsLinearVelocity()-Move->Velocity;
        const FVector Correction=((Desired-Relative)*Gain).GetClampedToMaxSize(4800.*Dt);
        DeltaV=Correction*(Reduced/Kg);
        if(Supported)
        {
            const double Lift=Correction.Z-GetWorld()->GetGravityZ()*WorldStep;
            DeltaV.Z=Lift>=0.?Lift:Lift*(Reduced/Kg);
        }
        // Use the last admissible constitutive state of the synthetic grip.
        // Limit the single common impulse before computing either body's work.
        static const double MaxGripN=MatterSeparationRd::GripForceN(.5);
        if(!(MaxGripN>0.) || !FMath::IsFinite(MaxGripN) || !(Kg>0.)) return;
        DeltaV=DeltaV.GetClampedToMaxSize(MaxGripN*Dt*100./Kg);
        // UE impulses are kg cm/s. The floor takes the downward support reaction.
        FVector Reaction=-Kg*DeltaV;
        if(Supported && Reaction.Z<0.) Reaction.Z=0.;
        const FVector ReactionNs=Reaction*.01;
        const double RecoilJ=FVector::DotProduct(ReactionNs,Move->Velocity*.01+ReactionNs*(.5/Move->Mass));
        const double Speed=FVector::DotProduct(Body->GetPhysicsLinearVelocity(),DeltaV.GetSafeNormal())*.01;
        const auto Work=CharacterPhysicsNative::OffcenterImpulseLedger(Kg,1.,0.,0.,Kg*DeltaV.Size()*.01,0.,Speed,0.,0.);
        // Chaos principal axes can differ from the mesh axes. Convert kg cm² to kg m².
        const FQuat Axes=Instance->GetMassSpaceToWorldSpace().GetRotation();
        const FVector Inertia=Instance->GetBodyInertiaTensor()*1.e-4;
        const FVector AngularImpulse=Inertia*Axes.UnrotateVector(DeltaOmega);
        const double TurnJ=FVector::DotProduct(AngularImpulse,Axes.UnrotateVector(Omega+DeltaOmega*.5));
        const double Total=Frame->Links->GripWorkJ+Work.DkeAnalyticJ+TurnJ;
        const double CarrierTotal=Frame->Links->GripCarrierWorkJ+RecoilJ;
        if(!Work.bFinite || !FMath::IsFinite(Total) || !FMath::IsFinite(CarrierTotal) ||
            Reaction.ContainsNaN() || DeltaV.ContainsNaN()) return;
        const double Now=GetWorld()->GetTimeSeconds();
        if(GripSampleS<0. || Now<GripSampleS || Now-GripSampleS>=.1)
        {
            GripSampleS=Now;
            GripTensionN=Kg*DeltaV.Size()*.01/Dt;
            GripExtension=MatterSeparationRd::GripStrain(GripTensionN);
        }
        Move->AddImpulse(Reaction,false);
        Frame->Links->GripCarrierWorkJ=CarrierTotal;
        Frame->Links->GripWorkJ=Total;
    }
    Body->AddImpulse(DeltaV, NAME_None, true);
    Body->AddAngularImpulseInRadians(DeltaOmega, NAME_None, true);
}
