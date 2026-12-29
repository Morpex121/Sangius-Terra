// ARS-01-NATIVE test-only fixture core (no production hooks, no serialization).
// Compiled only when WITH_DEV_AUTOMATION_TESTS; never referenced by game runtime.
#pragma once

#include "CoreMinimal.h"
#include "Algo/Sort.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ArsNative
{
    enum class ERepresentationMode : uint8
    {
        Near,
        Far,
        Impostor,
        Fallback,
        Unavailable
    };

    inline const TCHAR* ModeToString(ERepresentationMode Mode)
    {
        switch (Mode)
        {
        case ERepresentationMode::Near: return TEXT("NEAR");
        case ERepresentationMode::Far: return TEXT("FAR");
        case ERepresentationMode::Impostor: return TEXT("IMPOSTOR");
        case ERepresentationMode::Fallback: return TEXT("FALLBACK");
        case ERepresentationMode::Unavailable: return TEXT("UNAVAILABLE");
        default: return TEXT("UNKNOWN");
        }
    }

    inline bool HasMode(const TArray<ERepresentationMode>& Modes, ERepresentationMode Mode)
    {
        return Modes.Contains(Mode);
    }

    struct FNativeEntity
    {
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        bool bProtected = false;
        TArray<ERepresentationMode> AllowedModes;
        FString MaterialId = TEXT("Acacia");
        FVector Location = FVector::ZeroVector;
    };

    struct FNativeSnapshot
    {
        FString SchemaVersion = TEXT("ars.representation.v1");
        FString WorldId;
        int32 Epoch = 1;
        int64 Sequence = 0;
        TArray<FNativeEntity> Entities;
        TArray<FString> Tombstones;
    };

    struct FNativeProxy
    {
        FString StableKey;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        bool bProtected = false;
        bool bManual = false;
        ERepresentationMode Mode = ERepresentationMode::Near;
        FString Status = TEXT("ACTIVE");
        TArray<ERepresentationMode> AllowedModes;
        FString MaterialRecipe = TEXT("wood.acacia");
    };

    struct FNativeTransitionToken
    {
        FString TokenId;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        ERepresentationMode Mode = ERepresentationMode::Near;
    };

    struct FNativeEvent
    {
        FString SchemaVersion = TEXT("ars.representation.v1");
        FString WorldId;
        int32 Epoch = 1;
        int64 Sequence = 0;
        FString Type;
        FString EntityId;
        int32 Generation = 1;
        int32 Revision = 1;
        bool bProtected = false;
    };

    // Stable logical identity table: array slots compact/swap, keys never do.
    class FNativeStableSlots
    {
    public:
        TArray<FString> Slots;
        TMap<FString, int32> KeyToSlot;

        int32 Add(const FString& StableKey)
        {
            if (const int32* Existing = KeyToSlot.Find(StableKey))
            {
                return *Existing;
            }
            int32 HoleIndex = INDEX_NONE;
            for (int32 Index = 0; Index < Slots.Num(); ++Index)
            {
                if (Slots[Index].IsEmpty())
                {
                    HoleIndex = Index;
                    break;
                }
            }
            if (HoleIndex == INDEX_NONE)
            {
                HoleIndex = Slots.Add(StableKey);
            }
            else
            {
                Slots[HoleIndex] = StableKey;
            }
            KeyToSlot.Add(StableKey, HoleIndex);
            return HoleIndex;
        }

        void Remove(const FString& StableKey)
        {
            int32* Found = KeyToSlot.Find(StableKey);
            if (!Found)
            {
                return;
            }
            const int32 Index = *Found;
            KeyToSlot.Remove(StableKey);
            const int32 LastIndex = Slots.Num() - 1;
            if (Index != LastIndex)
            {
                const FString LastKey = Slots[LastIndex];
                Slots[Index] = LastKey;
                if (!LastKey.IsEmpty())
                {
                    KeyToSlot.Add(LastKey, Index);
                }
            }
            Slots.RemoveAt(LastIndex);
        }

        int32 SlotOf(const FString& StableKey) const
        {
            const int32* Found = KeyToSlot.Find(StableKey);
            return Found ? *Found : INDEX_NONE;
        }

        FString KeyAt(int32 Slot) const
        {
            return Slots.IsValidIndex(Slot) ? Slots[Slot] : FString();
        }
    };

    class FNativeFixtureManager
    {
    public:
        FString WorldId;
        int32 Epoch = 1;
        int32 MaxInstances = 256;
        int32 MaxQueue = 64;
        TMap<FString, FNativeProxy> Proxies;
        TArray<FString> Deferred;
        TArray<FString> ProtectedUnsatisfied;
        TArray<FNativeTransitionToken> Queue;
        TMap<FString, FString> ManualOverrides;
        TMap<FString, int32> Counters;
        TSet<FString> TombstoneRegistry;
        TArray<FNativeEntity> AcceptedEntities;
        TArray<FString> AcceptedTombstones;
        int64 LastSequence = 0;
        int64 LastEventSequence = 0;
        int32 TokenCounter = 0;
        bool bLastApplied = false;
        bool bAutomaticActuator = false;
        FString ActuatorGrant = TEXT("NONE_IN_THIS_GATE");

        FNativeFixtureManager(const FString& InWorldId, int32 InEpoch, int32 InMaxInstances = 256, int32 InMaxQueue = 64)
            : WorldId(InWorldId)
            , Epoch(InEpoch)
            , MaxInstances(FMath::Max(1, InMaxInstances))
            , MaxQueue(FMath::Max(1, InMaxQueue))
        {
        }

        FString MakeKey(const FString& EntityId) const
        {
            return WorldId + TEXT("|") + EntityId;
        }

        void Bump(const FString& CounterName, int32 Delta = 1)
        {
            Counters.FindOrAdd(CounterName) += Delta;
        }

        int32 GetCounter(const FString& CounterName) const
        {
            const int32* Found = Counters.Find(CounterName);
            return Found ? *Found : 0;
        }

        const FNativeProxy* FindProxy(const FString& EntityId) const
        {
            return Proxies.Find(MakeKey(EntityId));
        }

        FString GetAcceptedAuthoritativeDigest() const
        {
            TArray<FNativeEntity> Sorted = AcceptedEntities;
            Sorted.Sort([](const FNativeEntity& A, const FNativeEntity& B)
            {
                return A.EntityId < B.EntityId;
            });
            TArray<FString> SortedTombstones = AcceptedTombstones;
            SortedTombstones.Sort();
            FString Digest;
            for (const FNativeEntity& Entity : Sorted)
            {
                Digest += FString::Printf(TEXT("%s|%d|%d|%d:"), *Entity.EntityId, Entity.Generation, Entity.Revision, Entity.bProtected ? 1 : 0);
                for (ERepresentationMode Mode : Entity.AllowedModes)
                {
                    Digest += FString::Printf(TEXT("%d,"), static_cast<int32>(Mode));
                }
                Digest += TEXT(";");
            }
            for (const FString& Tombstone : SortedTombstones)
            {
                Digest += FString::Printf(TEXT("T:%s;"), *Tombstone);
            }
            return Digest;
        }

        const FNativeProxy* FindProxyByKey(const FString& Key) const
        {
            return Proxies.Find(Key);
        }

        TArray<FString> SortedProxyKeys() const
        {
            TArray<FString> Keys;
            Proxies.GetKeys(Keys);
            Keys.Sort();
            return Keys;
        }

        static ERepresentationMode ResolveDefaultMode(const FNativeEntity& Entity)
        {
            if (HasMode(Entity.AllowedModes, ERepresentationMode::Near))
            {
                return ERepresentationMode::Near;
            }
            if (HasMode(Entity.AllowedModes, ERepresentationMode::Fallback))
            {
                return ERepresentationMode::Fallback;
            }
            return ERepresentationMode::Unavailable;
        }

        bool Enqueue(const FString& EntityId, int32 Generation, int32 Revision, ERepresentationMode Mode)
        {
            if (Queue.Num() >= MaxQueue)
            {
                Bump(TEXT("queue_dropped"));
                return false;
            }
            FNativeTransitionToken Token;
            ++TokenCounter;
            Token.TokenId = FString::Printf(TEXT("tok-%d"), TokenCounter);
            Token.EntityId = EntityId;
            Token.Generation = Generation;
            Token.Revision = Revision;
            Token.Mode = Mode;
            Queue.Add(Token);
            return true;
        }

        void CancelTokensForEntity(const FString& EntityId)
        {
            Queue.RemoveAll([&EntityId](const FNativeTransitionToken& Token)
            {
                return Token.EntityId == EntityId;
            });
        }

        void CreateProxy(const FNativeEntity& Entity)
        {
            FNativeProxy Proxy;
            Proxy.StableKey = MakeKey(Entity.EntityId);
            Proxy.EntityId = Entity.EntityId;
            Proxy.Generation = Entity.Generation;
            Proxy.Revision = Entity.Revision;
            Proxy.bProtected = Entity.bProtected;
            Proxy.AllowedModes = Entity.AllowedModes;
            Proxy.Mode = ResolveDefaultMode(Entity);
            Proxy.MaterialRecipe = Entity.MaterialId == TEXT("Stone") ? TEXT("rock.stone") : TEXT("wood.acacia");
            Proxy.Status = (Proxy.Mode == ERepresentationMode::Unavailable) ? TEXT("UNAVAILABLE") : TEXT("WARMING");
            Proxies.Add(Proxy.StableKey, Proxy);
            FNativeProxy* Stored = Proxies.Find(Proxy.StableKey);
            Bump(TEXT("proxies_created"));
            if (Stored && Stored->Mode != ERepresentationMode::Unavailable)
            {
                if (Enqueue(Entity.EntityId, Entity.Generation, Entity.Revision, Stored->Mode))
                {
                    Stored->Status = TEXT("WARMING");
                }
                else
                {
                    Stored->Status = TEXT("ACTIVE_NO_TOKEN");
                }
            }
        }

        bool IsProtectedKey(const FString& Key, const TMap<FString, const FNativeEntity*>& EntityById) const
        {
            const FNativeProxy* Proxy = Proxies.Find(Key);
            if (!Proxy)
            {
                return false;
            }
            const FNativeEntity* const* Found = EntityById.Find(Proxy->EntityId);
            return Found && (*Found)->bProtected;
        }

        bool EvictOneOptional(const TMap<FString, const FNativeEntity*>& EntityById)
        {
            TArray<FString> OptionalKeys;
            for (const TPair<FString, FNativeProxy>& Pair : Proxies)
            {
                if (!IsProtectedKey(Pair.Key, EntityById))
                {
                    OptionalKeys.Add(Pair.Key);
                }
            }
            if (OptionalKeys.Num() == 0)
            {
                return false;
            }
            OptionalKeys.Sort();
            const FString VictimKey = OptionalKeys.Last();
            const FString VictimEntityId = Proxies[VictimKey].EntityId;
            Proxies.Remove(VictimKey);
            Deferred.Add(VictimEntityId);
            Bump(TEXT("proxies_removed"));
            return true;
        }

        bool ApplySnapshot(const FNativeSnapshot& Snapshot, FString& OutReason)
        {
            OutReason.Reset();
            bLastApplied = false;
            if (Snapshot.SchemaVersion != TEXT("ars.representation.v1"))
            {
                OutReason = TEXT("WRONG_SCHEMA");
                Bump(TEXT("snapshots_rejected"));
                return false;
            }
            if (Snapshot.WorldId != WorldId || Snapshot.Epoch != Epoch)
            {
                OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
                Bump(TEXT("snapshots_rejected"));
                return false;
            }
            if (Snapshot.Sequence <= LastSequence)
            {
                OutReason = TEXT("STALE_SEQUENCE");
                Bump(TEXT("snapshots_rejected"));
                return false;
            }
            TSet<FString> SeenEntityIds;
            for (const FNativeEntity& Entity : Snapshot.Entities)
            {
                if (Entity.EntityId.IsEmpty())
                {
                    OutReason = TEXT("MALFORMED_ENTITY_ID");
                    Bump(TEXT("snapshots_rejected"));
                    return false;
                }
                if (SeenEntityIds.Contains(Entity.EntityId))
                {
                    OutReason = TEXT("DUPLICATE_ENTITY_ID");
                    Bump(TEXT("snapshots_rejected"));
                    return false;
                }
                SeenEntityIds.Add(Entity.EntityId);
            }
            LastSequence = Snapshot.Sequence;
            bLastApplied = true;
            AcceptedEntities = Snapshot.Entities;
            AcceptedTombstones = Snapshot.Tombstones;
            Bump(TEXT("snapshots_applied"));

            TSet<FString> TombstoneSet;
            for (const FString& Tomb : Snapshot.Tombstones)
            {
                TombstoneSet.Add(Tomb);
                CancelTokensForEntity(Tomb);
                const FString Key = MakeKey(Tomb);
                if (Proxies.Remove(Key) > 0)
                {
                    Bump(TEXT("proxies_removed"));
                }
                ManualOverrides.Remove(Key);
            }

            TArray<FString> ExistingKeys = SortedProxyKeys();
            for (const FString& Key : ExistingKeys)
            {
                const FNativeProxy* Proxy = Proxies.Find(Key);
                if (!Proxy)
                {
                    continue;
                }
                bool bPresent = false;
                for (const FNativeEntity& Entity : Snapshot.Entities)
                {
                    if (Entity.EntityId == Proxy->EntityId)
                    {
                        bPresent = true;
                        break;
                    }
                }
                if (!bPresent && !TombstoneSet.Contains(Proxy->EntityId))
                {
                    CancelTokensForEntity(Proxy->EntityId);
                    ManualOverrides.Remove(Key);
                    Proxies.Remove(Key);
                    Bump(TEXT("proxies_removed"));
                }
            }

            TArray<const FNativeEntity*> SortedEntities;
            SortedEntities.Reserve(Snapshot.Entities.Num());
            for (const FNativeEntity& Entity : Snapshot.Entities)
            {
                if (!TombstoneSet.Contains(Entity.EntityId))
                {
                    SortedEntities.Add(&Entity);
                }
            }
            SortedEntities.Sort([](const FNativeEntity& A, const FNativeEntity& B)
            {
                return A.EntityId < B.EntityId;
            });

            TMap<FString, const FNativeEntity*> EntityById;
            for (const FNativeEntity* Entity : SortedEntities)
            {
                EntityById.Add(Entity->EntityId, Entity);
            }

            TArray<const FNativeEntity*> NewEntities;
            for (const FNativeEntity* Entity : SortedEntities)
            {
                const FString Key = MakeKey(Entity->EntityId);
                FNativeProxy* Existing = Proxies.Find(Key);
                if (Existing)
                {
                    if (Existing->Generation != Entity->Generation || Existing->Revision != Entity->Revision)
                    {
                        Bump(TEXT("invalidations"));
                        CancelTokensForEntity(Entity->EntityId);
                        Existing->Generation = Entity->Generation;
                        Existing->Revision = Entity->Revision;
                        Existing->AllowedModes = Entity->AllowedModes;
                        Existing->bProtected = Entity->bProtected;
                        Existing->Status = TEXT("DIRTY");
                        if (ManualOverrides.Contains(Key) && Existing->bManual && HasMode(Entity->AllowedModes, Existing->Mode))
                        {
                            // Keep explicit manual mode only while still allowed by authority.
                        }
                        else
                        {
                            Existing->Mode = ResolveDefaultMode(*Entity);
                            Existing->bManual = false;
                            ManualOverrides.Remove(Key);
                        }
                        if (Existing->Mode == ERepresentationMode::Unavailable)
                        {
                            Existing->Status = TEXT("UNAVAILABLE");
                        }
                        else
                        {
                            Existing->Status = TEXT("WARMING");
                            Enqueue(Entity->EntityId, Entity->Generation, Entity->Revision, Existing->Mode);
                        }
                    }
                    else
                    {
                        Existing->MaterialRecipe = Entity->MaterialId == TEXT("Stone") ? TEXT("rock.stone") : TEXT("wood.acacia");
                    }
                    continue;
                }
                NewEntities.Add(Entity);
            }

            Deferred.Reset();
            ProtectedUnsatisfied.Reset();

            for (const FNativeEntity* Entity : NewEntities)
            {
                if (!Entity->bProtected)
                {
                    continue;
                }
                const FString Key = MakeKey(Entity->EntityId);
                if (!Proxies.Contains(Key) && Proxies.Num() >= MaxInstances)
                {
                    if (!EvictOneOptional(EntityById))
                    {
                        Bump(TEXT("protected_over_cap"));
                        ProtectedUnsatisfied.Add(Entity->EntityId);
                        continue;
                    }
                }
                CreateProxy(*Entity);
            }
            for (const FNativeEntity* Entity : NewEntities)
            {
                if (Entity->bProtected)
                {
                    continue;
                }
                const FString Key = MakeKey(Entity->EntityId);
                if (!Proxies.Contains(Key) && Proxies.Num() >= MaxInstances)
                {
                    Bump(TEXT("deferred_capacity"));
                    Deferred.Add(Entity->EntityId);
                    continue;
                }
                CreateProxy(*Entity);
            }
            return true;
        }

        bool SelectRepresentation(const FString& EntityId, ERepresentationMode Mode, FString& OutReason)
        {
            OutReason.Reset();
            const FString Key = MakeKey(EntityId);
            FNativeProxy* Proxy = Proxies.Find(Key);
            if (!Proxy)
            {
                OutReason = TEXT("NOT_ADMITTED");
                return false;
            }
            if (!HasMode(Proxy->AllowedModes, Mode) || Mode == ERepresentationMode::Unavailable)
            {
                OutReason = TEXT("MODE_NOT_ALLOWED_FOR_ENTITY");
                return false;
            }
            ManualOverrides.Add(Key, ModeToString(Mode));
            Proxy->bManual = true;
            Proxy->Mode = Mode;
            Proxy->Status = TEXT("DIRTY");
            if (!Enqueue(EntityId, Proxy->Generation, Proxy->Revision, Mode))
            {
                Proxy->Status = TEXT("ACTIVE_NO_TOKEN");
            }
            return true;
        }

        bool CompleteTransition(const FString& TokenId, FString& OutResult)
        {
            OutResult.Reset();
            int32 TokenIndex = INDEX_NONE;
            for (int32 Index = 0; Index < Queue.Num(); ++Index)
            {
                if (Queue[Index].TokenId == TokenId)
                {
                    TokenIndex = Index;
                    break;
                }
            }
            if (TokenIndex == INDEX_NONE)
            {
                OutResult = TEXT("DROPPED_CANCELLED");
                Bump(TEXT("stale_completions_dropped"));
                return false;
            }
            const FNativeTransitionToken Token = Queue[TokenIndex];
            Queue.RemoveAt(TokenIndex);
            FNativeProxy* Proxy = Proxies.Find(MakeKey(Token.EntityId));
            if (!Proxy)
            {
                OutResult = TEXT("DROPPED_REMOVED");
                Bump(TEXT("stale_completions_dropped"));
                return false;
            }
            if (Proxy->Generation != Token.Generation || Proxy->Revision != Token.Revision || Proxy->Mode != Token.Mode)
            {
                OutResult = TEXT("DROPPED_STALE_REVISION");
                Bump(TEXT("stale_completions_dropped"));
                return false;
            }
            Proxy->Status = TEXT("ACTIVE");
            OutResult = TEXT("APPLIED");
            return true;
        }

        bool ApplyEvent(const FNativeEvent& Event, FString& OutReason)
        {
            OutReason.Reset();
            if (Event.SchemaVersion != TEXT("ars.representation.v1"))
            {
                OutReason = TEXT("WRONG_SCHEMA");
                return false;
            }
            if (Event.WorldId != WorldId || Event.Epoch != Epoch)
            {
                OutReason = TEXT("WRONG_WORLD_OR_EPOCH");
                return false;
            }
            if (Event.Sequence <= LastEventSequence)
            {
                OutReason = TEXT("OUT_OF_ORDER_EVENT");
                return false;
            }
            if (Event.EntityId.IsEmpty())
            {
                OutReason = TEXT("MALFORMED_EVENT");
                return false;
            }
            if (Event.Type == TEXT("UPSERT"))
            {
                if (TombstoneRegistry.Contains(Event.EntityId))
                {
                    OutReason = TEXT("TOMBSTONED_NO_REGEN");
                    return false;
                }
            }
            else if (Event.Type == TEXT("REMOVE"))
            {
                TombstoneRegistry.Add(Event.EntityId);
            }
            else if (Event.Type == TEXT("REVISION"))
            {
                if (TombstoneRegistry.Contains(Event.EntityId))
                {
                    OutReason = TEXT("TOMBSTONED_NO_REGEN");
                    return false;
                }
            }
            else
            {
                OutReason = TEXT("UNKNOWN_EVENT");
                return false;
            }
            LastEventSequence = Event.Sequence;
            return true;
        }

        bool RequestActuator(const FString& ActuatorName, FString& OutReason)
        {
            OutReason = TEXT("ACTUATOR_DENIED");
            Bump(TEXT("actuator_requests_denied"));
            return false;
        }
    };
}

#endif // WITH_DEV_AUTOMATION_TESTS
