#pragma once

#include "RunePhysicsSceneBinding.h"
#include "RuneRoomSourcePreparation.h"

class ARunePhysicsTestRoom;
class ARunePhysicsTestItem;

class GAME_API FRunePhysicsRoomSourceBinding final : public RunePhysicsSceneIdentity::IBodySourceBinding
{
public:
    FRunePhysicsRoomSourceBinding(ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item);
    virtual bool RevalidateComponent(const UStaticMeshComponent& Component,
        const RunePhysicsSceneIdentity::FBodyDescriptor& Descriptor, FString& Error) const override;
    virtual bool Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out, FString& Error) const override;
    virtual bool Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& Descriptor, FString& Error) const override;

private:
    TWeakObjectPtr<ARunePhysicsTestRoom> Room;
    TWeakObjectPtr<ARunePhysicsTestItem> Item;
    RuneRoomSourcePreparation::FPublished Certificate;
    RuneRoomSparseVoxel::FSource Snapshot;
    RunePhysicsSceneIdentity::FBodyDescriptor Captured;
};
