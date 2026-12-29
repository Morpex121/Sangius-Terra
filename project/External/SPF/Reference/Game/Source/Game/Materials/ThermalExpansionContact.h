#pragma once
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"

namespace ThermalExpansionContact
{
inline float Rate(const UMaterialStateComponent* M)
{
    const auto* P = M->GetOwner()->FindComponentByClass<URunePhysicsComponent>();
    return P ? P->GetStellarField().TimeRate : 1.f;
}

// Contact displacement is virtual. A material that expands by dL over
// one contact period only needs a separating velocity dL/dt. Never apply
// the fully restrained E*alpha*dT pressure to an unconstrained free body.
inline void Resolve(UMaterialStateComponent* A, UMaterialStateComponent* B, FVector N,
    float& PreviousA, float& PreviousB, float Seconds, float PairRate)
{
    static const FName Tag(TEXT("RuneCatalogBody"));
    if (!A->GetOwner()->ActorHasTag(Tag) || !B->GetOwner()->ActorHasTag(Tag)) return;
    if (A->GetPhase()!=EMaterialPhase::Solid || B->GetPhase()!=EMaterialPhase::Solid ||
        PairRate<=0.f || Seconds<=0.f || A->GetOwner()->IsHidden() || B->GetOwner()->IsHidden())
    {
        PreviousA = PreviousB = -1.f;
        return;
    }
    const bool Fresh = PreviousA<0.f || PreviousB<0.f;
    const double DeltaA = A->Profile.Temperature_K-PreviousA;
    const double DeltaB = B->Profile.Temperature_K-PreviousB;
    PreviousA = A->Profile.Temperature_K;
    PreviousB = B->Profile.Temperature_K;
    if (Fresh || (DeltaA==0. && DeltaB==0.) || !N.Normalize()) return;
    auto* PA = Cast<UPrimitiveComponent>(A->GetOwner()->GetRootComponent());
    auto* PB = Cast<UPrimitiveComponent>(B->GetOwner()->GetRootComponent());
    if (!PA || !PB) return;
    const FVector Offset = PB->Bounds.Origin - PA->Bounds.Origin;
    if (N.Dot(Offset)<0.) N = -N;
    const double Growth = N.GetAbs().Dot(PA->Bounds.BoxExtent)*A->Profile.ThermalExpansion_1perK*DeltaA
        + N.GetAbs().Dot(PB->Bounds.BoxExtent)*B->Profile.ThermalExpansion_1perK*DeltaB;
    if (!(Growth>0.)) return;
    const bool MoveA = PA->IsSimulatingPhysics(), MoveB = PB->IsSimulatingPhysics();
    const double InvA = MoveA && PA->GetMass()>0.f ? 1./PA->GetMass() : 0.;
    const double InvB = MoveB && PB->GetMass()>0.f ? 1./PB->GetMass() : 0.;
    if (InvA+InvB<=0.) return;
    const double Opening = FMath::Max(0.,N.Dot(PB->GetPhysicsLinearVelocity()-PA->GetPhysicsLinearVelocity()));
    const double Required = Growth/Seconds - Opening;
    if (!(Required>0.) || !FMath::IsFinite(Required)) return;
    const FVector Impulse = N * (Required/(InvA+InvB));
    if (InvA>0.) PA->AddImpulse(-Impulse);
    if (InvB>0.) PB->AddImpulse(Impulse);
}
}
