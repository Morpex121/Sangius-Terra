#pragma once
#include "RuneCaptureBoundsEligibility.h"

class AActor;
class UStaticMeshComponent;
class UWorld;

namespace RunePhysicsSceneIdentity {
// Decorates an existing certified source binding; never mints source authority.
// GT only. Physical bounds are read under the engine's body read lock, in cm,
// then converted to SI. No visual bounds, movement or ownership mutation.
class GAME_API FStaticMeshWholeBodyBounds final : public IWholeBodyBoundsBinding {
public:
    FStaticMeshWholeBodyBounds(UStaticMeshComponent& Component,
        const TSharedRef<const IBodySourceBinding>& Source);
    bool SetSourceWorldTransform(const FTransform& Transform, FString& Error);
    bool RecreateSourcePhysicsState(FString& Error);
    bool StopSourceSimulation(FString& Error);
    bool SetSourceOwner(AActor* NewOwner, FString& Error);
    virtual TSharedPtr<FCaptureAuthorization, ESPMode::ThreadSafe> SourceAuthorization() const override
    {
        return Authorization;
    }
    virtual bool Describe(FBodyDescriptor& Out, FString& Error) const override;
    virtual bool Revalidate(const FBodyDescriptor& Descriptor, FString& Error) const override;
    virtual bool ReadPhysicalBounds(RuneAggregateSI::FVector& MinimumMeters,
        RuneAggregateSI::FVector& MaximumMeters, FString& Error) const override;
private:
    bool Supported(FString& Error) const;
    TWeakObjectPtr<UStaticMeshComponent> Component;
    TWeakObjectPtr<UWorld> World;
    TSharedRef<const IBodySourceBinding> Source;
    TSharedRef<FCaptureAuthorization, ESPMode::ThreadSafe> Authorization =
        MakeShared<FCaptureAuthorization, ESPMode::ThreadSafe>();
};
}
