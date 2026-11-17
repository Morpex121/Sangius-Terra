#pragma once
#include "RunePhysicsSceneBinding.h"
#include "RuneCaptureAdmissionSI.h"

namespace RunePhysicsSceneIdentity {
// Implementations must read current whole-body world bounds on the game thread,
// and reject welded/anchored/skeletal/nested or non-simulated sources. Cached
// visual bounds are not an authority for physical admission.
class GAME_API IWholeBodyBoundsBinding : public IBodySourceBinding
{
public:
    virtual TSharedPtr<FCaptureAuthorization, ESPMode::ThreadSafe> SourceAuthorization() const
    {
        return nullptr;
    }
    virtual bool ReadPhysicalBounds(RuneAggregateSI::FVector& MinimumMeters,
        RuneAggregateSI::FVector& MaximumMeters, FString& Error) const = 0;
};

class GAME_API FWholeBodySphereEligibility final : public ICaptureFieldEligibility
{
public:
    FWholeBodySphereEligibility(const TSharedRef<const IWholeBodyBoundsBinding>& InBinding,
        const RuneAggregateSI::FVector& InCenterMeters, double InRadiusMeters)
        : ICaptureFieldEligibility(InBinding->SourceAuthorization()),
          Binding(InBinding), Center(InCenterMeters), Radius(InRadiusMeters) {}

    void SetSphere(const RuneAggregateSI::FVector& InCenterMeters, double InRadiusMeters)
    {
        MutateAuthorization([&]() { Center = InCenterMeters; Radius = InRadiusMeters; });
    }
    void InvalidateSourceAuthorization()
    {
        MutateAuthorization([]() {});
    }

    virtual bool Evaluate(const FSourceAuthority& Source, bool& bEligible, FString& Error) const override
    {
        check(IsInGameThread());
        FBodyDescriptor Current;
        RuneAggregateSI::FVector Minimum, Maximum;
        if (!Binding->Describe(Current, Error)) { return false; }
        // A field policy bound to a different source must not claim this body.
        if (!(Current == Source.Descriptor)) { bEligible = false; Error.Reset(); return true; }
        if (!Binding->ReadPhysicalBounds(Minimum, Maximum, Error) ||
            !Binding->Revalidate(Current, Error)) { return false; }
        bEligible = RuneCaptureSI::WholeBodyInsideSphere(Minimum, Maximum, Center, Radius);
        Error.Reset();
        return true;
    }
private:
    TSharedRef<const IWholeBodyBoundsBinding> Binding;
    RuneAggregateSI::FVector Center;
    double Radius;
};
}
