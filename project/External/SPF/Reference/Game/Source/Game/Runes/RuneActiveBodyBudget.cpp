#include "RuneActiveBodyBudget.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"

URuneActiveBodyBudget::URuneActiveBodyBudget()
{
}

bool URuneActiveBodyBudget::TryActivate(UPrimitiveComponent* Body)
{
    if (!IsValid(Body)) { return false; }

    // Clean up stale weak pointers
    ActiveBodies.RemoveAll([](const TWeakObjectPtr<UPrimitiveComponent>& Ptr)
    {
        return !Ptr.IsValid();
    });

    if (ActiveBodies.Num() >= MaxActiveBodies)
    {
        EnforceBudget();
        if (ActiveBodies.Num() >= MaxActiveBodies)
        {
            return false;
        }
    }

    ActiveBodies.Add(Body);
    return true;
}

void URuneActiveBodyBudget::Deactivate(UPrimitiveComponent* Body)
{
    if (!IsValid(Body)) { return; }
    ActiveBodies.RemoveAll([&Body](const TWeakObjectPtr<UPrimitiveComponent>& Ptr)
    {
        return Ptr.Get() == Body;
    });
}

void URuneActiveBodyBudget::EnforceBudget()
{
    while (ActiveBodies.Num() > MaxActiveBodies)
    {
        // Freeze oldest (index 0)
        TWeakObjectPtr<UPrimitiveComponent> Oldest = ActiveBodies[0];
        ActiveBodies.RemoveAt(0);

        if (UPrimitiveComponent* Body = Oldest.Get())
        {
            // Despawn small fragments first (cheap); otherwise sleep the settled body but
            // KEEP collision so load-bearing ice/platforms still support the player.
            if (Body->GetOwner() && Body->GetOwner()->Tags.Contains(FName(TEXT("SmallFragment"))))
            {
                Body->GetOwner()->Destroy();
            }
            else if (Body->IsRegistered())
            {
                Body->SetSimulatePhysics(false);
            }
        }
    }
}
