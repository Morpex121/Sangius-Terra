#pragma once

#include "SMS/SmsTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace SmsNative
{
    struct FSmsFragmentBounds
    {
        double MinX = 0.0, MaxX = 0.0, MinY = 0.0, MaxY = 0.0;
        double RadiusMax = 0.0;
        int Count = 0;
    };

    struct FSmsFragment
    {
        std::string StableId;
        std::string ParentId;
        int Label = -1;
        int RootParticleIndex = -1;
        std::vector<int> ParticleIndices;
        int NParticles = 0;
        double MassKg = 0.0;
        FVec2 Com;
        FVec2 Momentum;
        FVec2 VCom;
        double LOrigin = 0.0;
        double LCom = 0.0;
        double ICom = 0.0;
        double Omega = 0.0;
        double KParticles = 0.0;
        double KRigid = 0.0;
        double KInternal = 0.0;
        FSmsFragmentBounds Bounds;
    };

    void SmsAggregateFragments(const std::vector<FVec2>& X, const std::vector<FVec2>& V,
        const std::vector<double>& M, const std::vector<int>& Labels,
        std::vector<FSmsFragment>& OutFragments);

    struct FSmsConservationResult
    {
        bool bOk = false;
        int NFragments = 0;
        std::vector<int> Labels;
        double MassBefore = 0.0, MassAfter = 0.0, MassRelError = 0.0;
        FVec2 PBefore, PAfter;
        double PRelError = 0.0;
        double LBefore = 0.0, LAfter = 0.0, LRelError = 0.0;
        FVec2 ComBefore, ComAfter;
        double ComRelError = 0.0;
        std::vector<FSmsFragment> Fragments;
    };
    FSmsConservationResult SmsConservationFromEdges(const std::vector<FVec2>& X,
        const std::vector<FVec2>& V, const std::vector<double>& M,
        const std::vector<std::pair<int, int>>& Edges);

    FSmsFragmentBounds SmsCollisionProxyOracle(const std::vector<FVec2>& X,
        const std::vector<int>& Labels, int Lab);

    struct FSmsDiskCollisionResult
    {
        bool bCollided = false;
        double Penetration_m = 0.0;
        FVec2 Normal;
        double Vn = 0.0;
        double VnAfter = 0.0;
        FVec2 PBefore, PAfter;
        double PConservedRel = 0.0;
        double KELossPred = 0.0;
        double KELossActual = 0.0;
        double KELossRelError = 0.0;
        FVec2 V1New, V2New;
    };
    FSmsDiskCollisionResult SmsDiskCollision(double M1, double M2, double R1, double R2,
        const FVec2& P1, const FVec2& V1, const FVec2& P2, const FVec2& V2, double E = 0.8);

    enum class ESmsBodyState : std::uint8_t
    {
        Static = 0,
        Dynamic,
        Sleeping
    };

    inline const char* SmsBodyStateName(ESmsBodyState S)
    {
        switch (S)
        {
        case ESmsBodyState::Static: return "static";
        case ESmsBodyState::Dynamic: return "dynamic";
        case ESmsBodyState::Sleeping: return "sleeping";
        }
        return "unknown";
    }

    struct FSmsRigidBody
    {
        std::string BodyId;
        double Mass = 1.0;
        double Radius = 0.1;
        FVec2 Pos;
        FVec2 Vel;
        ESmsBodyState State = ESmsBodyState::Dynamic;
        int SleepSteps = 0;
        int Updates = 0;
        std::uint64_t Generation = 1;
    };

    struct FSmsLifecycleEvent
    {
        std::string Type;
        std::string BodyId;
        double Value = 0.0;
        int SleepSteps = 0;
        std::uint64_t Revision = 0;
    };

    struct FSmsCollisionPairResult
    {
        std::string BodyA, BodyB;
        double PenetrationBefore_m = 0.0;
        bool bImpulseApplied = false;
    };

    class FSmsLifecycleManager
    {
    public:
        double SleepSpeed = 0.05;
        int SleepDwell = 10;
        double WakeImpulse = 0.5;
        double Gravity = 9.81;
        double FloorY = 0.0;
        double Mu = 0.5;
        std::vector<std::string> Order;
        std::vector<FSmsRigidBody> Bodies;
        std::vector<FSmsLifecycleEvent> Events;
        std::uint64_t Revision = 0;

        int FindBody(const std::string& Id) const;
        FSmsRigidBody* AddBody(const std::string& Id, double Mass, double Radius,
            const FVec2& Pos, const FVec2& Vel, ESmsBodyState State = ESmsBodyState::Dynamic);
        ESmsBodyState BreakSupport(const std::string& Id);
        ESmsBodyState ApplyImpulse(const std::string& Id, const FVec2& Impulse);
        ESmsBodyState ApplyImpulseAtRevision(const std::string& Id, const FVec2& Impulse,
            std::uint64_t InRevision, std::uint64_t InGeneration, bool& bOutRejectedStale);
        int Step(double Dt);
        std::vector<FSmsCollisionPairResult> ResolveCollisions(double Dt, double Restitution = 0.5);
        int StepBounded(double Dt, int MaxBodies, int& InOutCursor, bool& bOutComplete);
        std::uint64_t CommitRevision() { return ++Revision; }
    };

    // Fragment split transaction DTO: stale/duplicate/invalid split is rejected before
    // any mutation; one committed revision publishes exactly one authoritative handoff.
    struct FSmsSplitTransaction
    {
        std::uint64_t BaseRevision = 0;
        std::uint64_t NewRevision = 0;
        bool bCommitted = false;
        std::string Code;
        std::vector<FSmsFragment> Children;
        std::vector<std::string> RetiredParents;
        std::vector<FSmsFragment> RestoredParents;
    };
    class FSmsFragmentRegistry
    {
    public:
        std::uint64_t Revision = 0;
        std::vector<std::string> ActiveIds;
        std::vector<FSmsFragment> ActiveFragments;
        bool TryCommitSplit(std::uint64_t BaseRevision, const std::string& ParentId,
            const std::vector<FSmsFragment>& Children, FSmsSplitTransaction& OutTx,
            std::uint64_t& OutRevision);
        bool Rollback(const FSmsSplitTransaction& Tx);
    };

    // Proposed/disabled integration DTOs; no WMS/ARS/SAR/Chaos runtime is linked here.
    struct FSmsChaosHandoff
    {
        std::uint64_t Revision = 0;
        std::string Authority = "sms";
        bool bSingleAuthoritativeBody = true;
        std::vector<FSmsFragment> Fragments;
    };
    struct FSmsWmsIdentityMapping
    {
        std::string FragmentId;
        std::string ProposedStableKey;
        std::uint64_t SmsRevision = 0;
        bool bProviderAvailable = false;
    };
    struct FSmsBoundedWorkToken
    {
        std::uint32_t NextIndex = 0;
        std::uint32_t Budget = 0;
        bool bComplete = false;
        std::uint64_t Revision = 0;
    };
}
