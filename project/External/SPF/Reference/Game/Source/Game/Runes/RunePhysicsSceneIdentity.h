#pragma once

#include "CoreMinimal.h"
#include "Misc/ScopeLock.h"

namespace RunePhysicsSceneIdentity
{
struct GAME_API FBodyHandle
{
    FGuid Scene;
    uint64 Body = 0;
    uint64 Generation = 0;

    bool IsValid() const { return Scene.IsValid() && Body != 0 && Generation != 0; }
    bool operator==(const FBodyHandle& Other) const
    {
        return Scene == Other.Scene && Body == Other.Body && Generation == Other.Generation;
    }
};

struct GAME_API FBodyDescriptor
{
    FGuid PersistentId;
    uint64 Body = 0;
    uint64 SourceId = 0;
    uint64 SourceRevision = 0;
    uint64 ShapeRevision = 0;
    uint64 MaterialRevision = 0;
    uint64 Certificate = 0;

    bool IsValid() const;
    bool operator==(const FBodyDescriptor& Other) const;
};

struct GAME_API FSourceAuthority
{
    FBodyHandle Handle;
    FBodyDescriptor Descriptor;
};

class GAME_API ISourceAuthorityProvider
{
public:
    virtual ~ISourceAuthorityProvider() = default;
    virtual bool Revalidate(const FSourceAuthority& Authority, FString& Error) const = 0;
};

// Immutable, scene-owned admission policy. False means evaluation failed, not ineligible.
// Evaluation is on the game thread and may not mutate the registry.
struct GAME_API FCaptureAuthorization
{
    FCriticalSection Mutex;
    uint64 Revision = 1;
};

class GAME_API ICaptureFieldEligibility
{
public:
    explicit ICaptureFieldEligibility(
        TSharedPtr<FCaptureAuthorization, ESPMode::ThreadSafe> InAuthority = nullptr)
        : Authority(InAuthority.IsValid() ? InAuthority.ToSharedRef() :
            MakeShared<FCaptureAuthorization, ESPMode::ThreadSafe>()) {}
    virtual ~ICaptureFieldEligibility() = default;
    TSharedRef<FCaptureAuthorization, ESPMode::ThreadSafe> Authorization() const { return Authority; }
protected:
    template<typename FMutation> void MutateAuthorization(FMutation&& Mutation)
    {
        check(IsInGameThread());
        FScopeLock Lock(&Authority->Mutex);
        ++Authority->Revision;
        Mutation();
    }
private:
    TSharedRef<FCaptureAuthorization, ESPMode::ThreadSafe> Authority =
        MakeShared<FCaptureAuthorization, ESPMode::ThreadSafe>();
public:
    virtual bool Evaluate(const FSourceAuthority& Source, bool& bEligible, FString& Error) const = 0;
};

// A prepared decision is valid only for this exact field registration and body generation.
struct GAME_API FCapturePermit
{
    FSourceAuthority Source;
    uint64 FieldId = 0;
    uint64 Incarnation = 0;
    TSharedPtr<FCaptureAuthorization, ESPMode::ThreadSafe> Authorization;
    uint64 AuthorizationRevision = 0;
};

class GAME_API FSceneRegistry
{
public:
    FSceneRegistry(const TSharedRef<const ISourceAuthorityProvider>& InProvider, int32 InCapacity);
    FSceneRegistry(const FSceneRegistry&) = delete;
    FSceneRegistry& operator=(const FSceneRegistry&) = delete;
    FSceneRegistry(FSceneRegistry&&) = delete;
    FSceneRegistry& operator=(FSceneRegistry&&) = delete;

    const FGuid& Scene() const { return SceneId; }
    bool Enroll(const FBodyDescriptor& Descriptor, FSourceAuthority& Out, FString& Error);
    bool Revoke(const FBodyHandle& Handle, FString& Error);
    bool IsCurrent(const FBodyHandle& Handle) const;
    bool Resolve(const FBodyHandle& Handle, FSourceAuthority& Out, FString& Error) const;
    bool RegisterCaptureField(uint64 FieldId, FString& Error);
    bool RegisterCaptureField(uint64 FieldId,
        const TSharedRef<const RunePhysicsSceneIdentity::ICaptureFieldEligibility>& Eligibility, FString& Error);
    bool DiscoverCaptureWinner(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
        uint64& WinningField, FString& Error) const;
    bool RevokeCaptureField(uint64 FieldId, FString& Error);
    bool ArbitrateCaptureFields(const FBodyHandle& Handle, const TArray<uint64>& CompleteEligibleFields,
        uint64& WinningField, FString& Error) const;
    bool PrepareCapture(const FBodyHandle& Handle, FCapturePermit& Out, FString& Error) const;
    bool ValidateCapture(const FCapturePermit& Permit, FString& Error) const;
    int32 ActiveBodyCount() const { return ActiveCount; }
    int32 ActiveCaptureFieldCount() const { return CaptureFields.Num(); }

private:
    struct FRecord
    {
        FBodyDescriptor Descriptor;
        uint64 Generation = 0;
        bool bActive = false;
    };

    FGuid SceneId;
    TSharedRef<const ISourceAuthorityProvider> Provider;
    TMap<uint64, FRecord> Bodies;
    int32 Capacity = 0;
    int32 ActiveCount = 0;
    TSet<uint64> CaptureFields;
    TMap<uint64, TSharedRef<const ICaptureFieldEligibility>> CapturePolicies;
    TMap<uint64, uint64> FieldIncarnations;
    uint64 NextFieldIncarnation = 0;
    mutable bool bOperationInProgress = false;
};
}
