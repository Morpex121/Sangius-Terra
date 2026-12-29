#include "Levels/SliceContinuation.h"
#include "Materials/MaterialStateComponent.h"
#include "Components/PrimitiveComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Runes/RuneAggregateSI.h"
#include "World/TerraWorldFrame.h"
#include "Engine/World.h"

namespace TerraFragmentMotion
{
    struct FPart
    {
        UPrimitiveComponent* Root=nullptr;
        double Kg=0.;
        FVector X,V,W,Principal;
        FQuat Axes;
        FVector Spin(FVector Omega) const
        {
            return Axes.RotateVector(Principal*Axes.UnrotateVector(Omega));
        }
        double KineticJ() const
        {
            return .5*(Kg*V.SizeSquared()+FVector::DotProduct(W,Spin(W)));
        }
        bool Read(AActor* Owner)
        {
            if(!IsValid(Owner)) return false;
            Root=Cast<UPrimitiveComponent>(Owner->GetRootComponent());
            const auto* State=Owner->FindComponentByClass<UMaterialStateComponent>();
            if(!Root || !State || !Root->IsSimulatingPhysics()) return false;
            const auto* Body=Root->GetBodyInstance();
            if(!Body || !Body->IsValidBodyInstance()) return false;
            const auto Frame=Body->GetMassSpaceToWorldSpace();
            if(!Frame.IsValid()) return false;
            Kg=State->GetMassKg();
            X=Frame.GetLocation()*.01;
            Axes=Frame.GetRotation();
            Principal=Body->GetBodyInertiaTensor()*.0001;
            V=Root->GetPhysicsLinearVelocity()*.01;
            W=Root->GetPhysicsAngularVelocityInRadians();
            return Kg>0. && FMath::IsFinite(Kg) && !V.ContainsNaN() && !W.ContainsNaN() &&
                !Principal.ContainsNaN() && Principal.GetMin()>0.;
        }
    };
}

bool SliceContinuation::BalanceMotion(AActor* Parent,TConstArrayView<AActor*> Children,double DustKg,double* BeforeJ,double* AfterJ,double LimitJ)
{
    if(!IsValid(Parent) || Children.IsEmpty() || !(DustKg>=0.)) return false;
    if(!FTerraWorldFrame::Get(Parent->GetWorld())) return true;
    const auto* Root=Cast<UPrimitiveComponent>(Parent->GetRootComponent());
    if(!Root || !FMath::IsFinite(LimitJ) || (LimitJ<0. && LimitJ!=-1.)) return false;
    // The anchor can absorb recoil but supplies no kinetic work.
    if(!Root->IsSimulatingPhysics())
    {
        if(LimitJ<0.) return true;
        TArray<TerraFragmentMotion::FPart,TInlineAllocator<8>> Released;
        double Energy=0.;
        for(auto* Child:Children)
        {
            auto& Part=Released.AddDefaulted_GetRef();
            if(!Part.Read(Child)) return false;
            Energy+=Part.KineticJ();
        }
        if(!FMath::IsFinite(Energy) || Energy<0.) return false;
        const double Scale=Energy>LimitJ?FMath::Sqrt(LimitJ/Energy):1.;
        if(Scale<1.) for(const auto& Part:Released)
        {
            Part.Root->SetPhysicsLinearVelocity(Part.V*(100.*Scale));
            Part.Root->SetPhysicsAngularVelocityInRadians(Part.W*Scale);
        }
        if(BeforeJ) *BeforeJ=0.;
        if(AfterJ) *AfterJ=Energy*Scale*Scale;
        return true;
    }
    TerraFragmentMotion::FPart Source;
    if(!Source.Read(Parent)) return false;
    TArray<TerraFragmentMotion::FPart,TInlineAllocator<8>> Parts;
    double MovingKg=0.;
    FVector First=FVector::ZeroVector;
    for(auto* Child:Children)
    {
        auto& Part=Parts.AddDefaulted_GetRef();
        if(!Part.Read(Child)) return false;
        Part.X-=Source.X;
        First+=Part.X*Part.Kg;
        MovingKg+=Part.Kg;
    }
    if(!(MovingKg>0.) || FMath::Abs(MovingKg+DustKg-Source.Kg)>Source.Kg*1.e-6) return false;
    // The persistent fines store is at rest. Redistribute total momentum over
    // resolved bodies with the minimum mass-weighted change to their velocities.
    // Work in a nearby frame to avoid cancellation at distant coordinates.
    const FVector Offset=First/MovingKg;
    const FVector SourceP=Source.V*Source.Kg;
    FVector DeltaP=SourceP;
    FVector DeltaL=Source.Spin(Source.W)-FVector::CrossProduct(Offset,SourceP);
    for(auto& Part:Parts)
    {
        Part.X-=Offset;
        const FVector P=Part.V*Part.Kg;
        DeltaP-=P;
        DeltaL-=Part.Spin(Part.W)+FVector::CrossProduct(Part.X,P);
    }
    const double Initial=Source.KineticJ();
    if(!(Initial>=0.) || !FMath::IsFinite(Initial)) return false;
    if(BeforeJ) *BeforeJ=Initial;
    auto Column=[&](FVector Axis)
    {
        FVector Total=FVector::ZeroVector;
        for(const auto& Part:Parts)
            Total+=Part.Spin(Axis)+Part.Kg*FVector::CrossProduct(Part.X,FVector::CrossProduct(Axis,Part.X));
        return Total;
    };
    const FVector X=Column(FVector::ForwardVector),Y=Column(FVector::RightVector),Z=Column(FVector::UpVector);
    const RuneAggregateSI::FTensor Tensor{X.X,Y.Y,Z.Z,.5*(X.Y+Y.X),.5*(X.Z+Z.X),.5*(Y.Z+Z.Y)};
    RuneAggregateSI::FVector Solution;
    if(!RuneAggregateSI::Solve(Tensor,{DeltaL.X,DeltaL.Y,DeltaL.Z},Solution)) return false;
    const FVector Omega(Solution.X,Solution.Y,Solution.Z);
    const FVector Shift=DeltaP/MovingKg;
    double FinalJ=0.;
    for(auto& Part:Parts)
    {
        Part.V+=Shift+FVector::CrossProduct(Omega,Part.X);
        Part.W+=Omega;
        if(Part.V.ContainsNaN() || Part.W.ContainsNaN()) return false;
        FinalJ+=Part.KineticJ();
    }
    if(!(FinalJ>=0.) || !FMath::IsFinite(FinalJ)) return false;
    // Use the same roundoff allowance as the saved mechanical ledger.
    if(LimitJ>=0. && FinalJ>Initial+LimitJ+1.e-9*FMath::Max(1.,Initial+LimitJ))
    {
        // Minimum kinetic energy at fixed P,L is the rigid mode. Scale
        // only its orthogonal complement. Uniform velocity scaling would
        // silently change both conserved quantities.
        const FVector L=Source.Spin(Source.W)-FVector::CrossProduct(Offset,SourceP);
        RuneAggregateSI::FVector Rigid;
        if(!RuneAggregateSI::Solve(Tensor,{L.X,L.Y,L.Z},Rigid)) return false;
        const FVector Spin(Rigid.X,Rigid.Y,Rigid.Z);
        const FVector Translation=SourceP/MovingKg;
        const double Minimum=.5*(FVector::DotProduct(Translation,SourceP)+FVector::DotProduct(Spin,L));
        const double Budget=Initial+LimitJ;
        if(!(Minimum>=0. && Minimum<=Budget+1.e-9*FMath::Max(1.,Budget) && FinalJ>Minimum)) return false;
        const double Scale=FMath::Sqrt(FMath::Max(0.,Budget-Minimum)/(FinalJ-Minimum));
        FinalJ=0.;
        for(auto& Part:Parts)
        {
            const FVector Base=Translation+FVector::CrossProduct(Spin,Part.X);
            Part.V=Base+(Part.V-Base)*Scale;
            Part.W=Spin+(Part.W-Spin)*Scale;
            FinalJ+=Part.KineticJ();
        }
        if(!(FinalJ>=0. && FinalJ<=Budget+1.e-9*FMath::Max(1.,Budget))) return false;
    }
    FVector ErrorP=SourceP;
    FVector ErrorL=Source.Spin(Source.W)-FVector::CrossProduct(Offset,SourceP);
    double ScaleP=1.,ScaleL=1.;
    for(const auto& Part:Parts)
    {
        const FVector P=Part.V*Part.Kg;
        const FVector L=Part.Spin(Part.W)+FVector::CrossProduct(Part.X,P);
        ErrorP-=P;
        ErrorL-=L;
        ScaleP+=P.Size();
        ScaleL+=L.Size();
    }
    if(!(ErrorP.Size()<=1.e-9*ScaleP && ErrorL.Size()<=1.e-9*ScaleL)) return false;
    if(AfterJ) *AfterJ=FinalJ;
    for(const auto& Part:Parts)
    {
        Part.Root->SetPhysicsLinearVelocity(Part.V*100.);
        Part.Root->SetPhysicsAngularVelocityInRadians(Part.W);
    }
    return true;
}
