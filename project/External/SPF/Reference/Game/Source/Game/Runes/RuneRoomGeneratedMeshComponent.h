#pragma once
#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "RuneRoomRenderAdapter.h"
#include "RuneRoomGeneratedMeshComponent.generated.h"

/** Immutable renderer only. World query routing is an explicit integration obligation. */
UCLASS()
class GAME_API URuneRoomGeneratedMeshComponent : public UMeshComponent
{
    GENERATED_BODY()
public:
    URuneRoomGeneratedMeshComponent();
    bool Publish(const RuneRoomRenderAdapter::FPublication& Bundle);
    void ClearPublication();
    virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
    virtual int32 GetNumMaterials() const override { return RuneRoomRenderAdapter::SectionSlots; }
    const RuneRoomRenderAdapter::FPublication& QueryBundle() const { return Published; }
private:
    RuneRoomRenderAdapter::FPublication Published;
};
