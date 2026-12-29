#pragma once

#include "RunePhysicsSceneIdentity.h"

class UStaticMeshComponent;

namespace RunePhysicsSceneIdentity
{
class GAME_API IBodySourceBinding
{
public:
    virtual ~IBodySourceBinding() = default;
    // Fail closed for legacy/non-component sources. Certification implementations
    // must bind the exact physical component, not merely a caller-supplied descriptor.
    virtual bool RevalidateComponent(const UStaticMeshComponent& Component,
        const FBodyDescriptor& Descriptor, FString& Error) const
    {
        Error = TEXT("SourceComponentAssociationUnsupported");
        return false;
    }
    virtual bool Describe(FBodyDescriptor& Out, FString& Error) const = 0;
    virtual bool Revalidate(const FBodyDescriptor& Descriptor, FString& Error) const = 0;
};
}
