#include "RunePhysicsRoomSourceBinding.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "Components/StaticMeshComponent.h"

FRunePhysicsRoomSourceBinding::FRunePhysicsRoomSourceBinding(ARunePhysicsTestRoom& InRoom,
    ARunePhysicsTestItem& InItem) : Room(&InRoom), Item(&InItem), Certificate(InItem.CertifiedSource)
{
    check(IsInGameThread());
    if (Certificate)
    {
        Snapshot = Certificate->GetSnapshot();
    }
    if (Snapshot)
    {
        Captured.PersistentId = FGuid::NewGuid();
        Captured.Body = uint64(InItem.GetUniqueID()) + 1;
        Captured.SourceId = Snapshot->SourceId();
        Captured.SourceRevision = Snapshot->Revision();
        Captured.ShapeRevision = InItem.RoomSourceGeneration;
        Captured.MaterialRevision = RuneRoomSourceMaterial::RegistryVersion;
        Captured.Certificate = InItem.RoomSourceGeneration;
    }
}

bool FRunePhysicsRoomSourceBinding::Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out,
    FString& Error) const
{
    if (!Revalidate(Captured, Error))
    {
        return false;
    }
    Out = Captured;
    return true;
}

bool FRunePhysicsRoomSourceBinding::Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& Descriptor,
    FString& Error) const
{
    check(IsInGameThread());
    const ARunePhysicsTestRoom* Owner = Room.Get();
    const ARunePhysicsTestItem* Body = Item.Get();
    if (!Owner || !Body || !Captured.IsValid() || !(Descriptor == Captured) ||
        Body->GetWorld() != Owner->GetWorld() || !Body->bActive || !Body->IsRoomSourceReady() ||
        Body->CertifiedSource != Certificate || Body->RoomCells != Snapshot || !Certificate ||
        !Certificate->IsIssuedFor(*Owner, *Body))
    {
        Error = TEXT("RoomSourceBindingMismatch");
        return false;
    }
    const auto& Lattice = Certificate->GetCanonicalLatticeSI();
    const auto Failure = Certificate->ValidateFractureFailure(Snapshot, Certificate->GetMaterials(),
        Lattice.OriginMeters(), Lattice.CellSizeMeters());
    if (Failure != RuneRoomSourcePreparation::EFractureValidationFailure::None)
    {
        Error = RuneRoomSourcePreparation::FractureValidationFailureName(Failure);
        return false;
    }
    Error.Reset();
    return true;
}

bool FRunePhysicsRoomSourceBinding::RevalidateComponent(const UStaticMeshComponent& Component,
    const RunePhysicsSceneIdentity::FBodyDescriptor& Descriptor, FString& Error) const
{
    if (!Revalidate(Descriptor, Error)) return false;
    const auto* Body = Item.Get();
    if (Component.GetOwner() != Body || Body->GetRootComponent() != &Component)
    {
        Error = TEXT("RoomSourceComponentMismatch");
        return false;
    }
    Error.Reset();
    return true;
}
