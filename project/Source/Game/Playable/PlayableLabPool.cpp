#include "Playable/PlayableLabDirector.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Terrain/TerraWetContact.h"

void APlayableLabDirector::AdvanceLabPool(float DeltaSeconds)
{
    if(!IsValid(LabPool) || !(DeltaSeconds>0.f) || !FMath::IsFinite(DeltaSeconds)) return;
    auto* Basin=Cast<UPrimitiveComponent>(LabPool->GetRootComponent());
    auto* Water=LabPool->FindComponentByClass<UMaterialStateComponent>();
    if(!Basin || !Water) return;
    const bool Ice=Water->GetPhase()==EMaterialPhase::Solid;
    const auto Mode=Ice?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::QueryOnly;
    if(Basin->GetCollisionEnabled()!=Mode)
    {
        Basin->SetCollisionResponseToAllChannels(Ice?ECR_Block:ECR_Overlap);
        Basin->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        Basin->SetCollisionEnabled(Mode);
    }
    if(Water->GetPhase()!=EMaterialPhase::Liquid || !HasAuthority())
    {
        PoolContacts.Reset();
        PendingPoolContacts.Reset();
        return;
    }
    const auto* Clock=LabPool->FindComponentByClass<URunePhysicsComponent>();
    const float WaterRate=Clock?Clock->GetStellarField().TimeRate:1.f;
    const FVector Origin=Basin->Bounds.Origin, Half=Basin->Bounds.BoxExtent;
    const double Top=Origin.Z+Half.Z;
    FCollisionObjectQueryParams Objects;
    Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
    Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
    Objects.AddObjectTypesToQuery(ECC_Pawn);
    TArray<FOverlapResult> Hits;
    GetWorld()->OverlapMultiByObjectType(Hits,Origin,FQuat::Identity,Objects,FCollisionShape::MakeBox(Half),
        FCollisionQueryParams(SCENE_QUERY_STAT(LabPoolContact),false,LabPool.Get()));
    TSet<TWeakObjectPtr<AActor>> Wet;
    for(const auto& Hit:Hits)
    {
        AActor* Other=Hit.GetActor();
        if(!IsValid(Other) || Other==this || Other==LabPool.Get() || Other->IsHidden() || Wet.Contains(Other)) continue;
        auto* Root=Cast<UPrimitiveComponent>(Other->GetRootComponent());
        if(!Root || Root!=Hit.GetComponent()) continue;
        const FBox Box=Root->Bounds.GetBox();
        FVector Point=Box.GetClosestPointTo(Origin);
        if(FVector::DistSquared2D(Point,Origin)>=FMath::Square(Half.X)) continue;
        const double Depth=FMath::Min(Top,Box.Max.Z)-FMath::Max(Origin.Z-Half.Z,Box.Min.Z);
        if(!(Depth>0.)) continue;
        // Clip the projected footprint at the circular rim. Interior contacts
        // take the constant-cost path. Edge contacts integrate four strips.
        double AreaRatio=1.;
        const auto Far=(Box.GetCenter()-Origin).GetAbs()+Box.GetExtent();
        if(Far.X*Far.X+Far.Y*Far.Y>Half.X*Half.X)
        {
            const double Width=Box.Max.X-Box.Min.X, Length=Box.Max.Y-Box.Min.Y;
            if(!(Width>0. && Length>0.)) continue;
            const double Start=FMath::Max(Box.Min.X,Origin.X-Half.X);
            const double DX=(FMath::Min(Box.Max.X,Origin.X+Half.X)-Start)*.25;
            double Area=0.;
            for(int32 I=0;I<4;++I)
            {
                const double X=Start+(I+.5)*DX-Origin.X;
                const double Y=FMath::Sqrt(FMath::Max(0.,Half.X*Half.X-X*X));
                Area+=DX*FMath::Max(0.,FMath::Min(Box.Max.Y,Origin.Y+Y)-FMath::Max(Box.Min.Y,Origin.Y-Y));
            }
            AreaRatio=FMath::Clamp(Area/(Width*Length),0.,1.);
            if(!(AreaRatio>0.)) continue;
        }
        const double Fraction=AreaRatio*Depth/(Box.Max.Z-Box.Min.Z);
        const auto* Local=Other->FindComponentByClass<URunePhysicsComponent>();
        const double Dt=DeltaSeconds*RunePhysicsTuning::TimeRatePairClock(
            Local?Local->GetStellarField().TimeRate:1.f,WaterRate);
        if(!(Dt>0.)) continue;
        Wet.Add(Other);
        FVector2D Saved;
        if(!PendingPoolContacts.IsEmpty() &&
            PendingPoolContacts.RemoveAndCopyValue(ZoneBodyPersistence::ExchangeId(Other),Saved))
            PoolContacts.Add(Other,Saved);
        const FVector Velocity=Root->IsSimulatingPhysics()?Root->GetPhysicsLinearVelocity():Other->GetVelocity();
        const double Speed=Velocity.Size();
        if(!PoolContacts.Contains(Other) && Speed>60. && FMath::IsFinite(Speed))
        {
            Point.Z=Top;
            if(auto* FX=URuneShallowWaterSubsystem::Get(GetWorld()))
                FX->SplashAtSurface(Point,FMath::CeilToInt(FMath::Min(32.,Speed/60.)));
        }
        auto& Time=PoolContacts.FindOrAdd(Other,FVector2D::ZeroVector);
        auto* State=Other->FindComponentByClass<UMaterialStateComponent>();
        if(!State || !State->IsRegistered() || State==Water) continue;
        URuneBuoyancyComponent::ApplyLakeForces(Root,LabPool.Get(),float(Fraction),DeltaSeconds,nullptr,nullptr);
        TerraWetContact::Exchange(State,Water,Water->GetMassKg(),LabPoolCarryJ,Fraction,Dt,
            Time.X,Time.Y,[this,Water](double J)
            {
                LabPoolCarryJ+=J;
                const double Before=Water->Profile.InternalEnergy_J;
                if(Before+LabPoolCarryJ>0. && float(Before+LabPoolCarryJ)!=Before)
                {
                    Water->ApplyHeatEnergy(float(LabPoolCarryJ));
                    LabPoolCarryJ-=double(Water->Profile.InternalEnergy_J)-Before;
                }
            });
        if(Water->GetPhase()!=EMaterialPhase::Liquid) break;
    }
    PendingPoolContacts.Reset();
    for(auto It=PoolContacts.CreateIterator();It;++It)
        if(!Wet.Contains(It.Key())) It.RemoveCurrent();
}
