#include "MaterialRegistrySubsystem.h"
#include "RunePhysicalMaterial.h"

void URuneMaterialRegistrySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Registered.Reset();
}

void URuneMaterialRegistrySubsystem::Deinitialize()
{
    Registered.Reset();
    Super::Deinitialize();
}

URunePhysicalMaterial* URuneMaterialRegistrySubsystem::GetMaterialAt(FVector WorldLocation) const
{
    for (const FRegisteredMaterial& Entry : Registered)
    {
        if (!Entry.Material.IsValid() || !Entry.Actor.IsValid()) { continue; }

        const FBox Box = Entry.Bounds.GetBox();
        if (Box.IsInside(WorldLocation))
        {
            return Entry.Material.Get();
        }
    }
    return nullptr;
}

void URuneMaterialRegistrySubsystem::RegisterActor(AActor* Actor, URunePhysicalMaterial* Material, const FBoxSphereBounds& Bounds)
{
    if (!IsValid(Actor) || !IsValid(Material)) { return; }

    // Remove any existing entry for this actor
    UnregisterActor(Actor);

    FRegisteredMaterial& NewEntry = Registered.AddDefaulted_GetRef();
    NewEntry.Actor = Actor;
    NewEntry.Material = Material;
    NewEntry.Bounds = Bounds;
}

void URuneMaterialRegistrySubsystem::UnregisterActor(AActor* Actor)
{
    if (!IsValid(Actor)) { return; }

    Registered.RemoveAll([&Actor](const FRegisteredMaterial& Entry)
    {
        return Entry.Actor.Get() == Actor;
    });
}
