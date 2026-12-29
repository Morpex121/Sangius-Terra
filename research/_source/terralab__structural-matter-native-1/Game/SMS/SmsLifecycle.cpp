#include "SMS/SmsFragments.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    int FSmsLifecycleManager::FindBody(const std::string& Id) const
    {
        for (int I = 0; I < static_cast<int>(Bodies.size()); ++I)
        {
            if (Bodies[static_cast<std::size_t>(I)].BodyId == Id) return I;
        }
        return -1;
    }

    FSmsRigidBody* FSmsLifecycleManager::AddBody(const std::string& Id, double Mass, double Radius,
        const FVec2& Pos, const FVec2& Vel, ESmsBodyState State)
    {
        const int Existing = FindBody(Id);
        if (Existing >= 0)
        {
            FSmsRigidBody& B = Bodies[static_cast<std::size_t>(Existing)];
            B.Mass = Mass; B.Radius = Radius; B.Pos = Pos; B.Vel = Vel; B.State = State;
            B.SleepSteps = 0; B.Updates = 0; ++B.Generation;
            return &B;
        }
        FSmsRigidBody B;
        B.BodyId = Id; B.Mass = Mass; B.Radius = Radius; B.Pos = Pos; B.Vel = Vel; B.State = State;
        Bodies.push_back(B);
        Order.push_back(Id);
        FSmsLifecycleEvent Ev;
        Ev.Type = "add"; Ev.BodyId = Id; Ev.Revision = Revision;
        Events.push_back(Ev);
        return &Bodies.back();
    }

    ESmsBodyState FSmsLifecycleManager::BreakSupport(const std::string& Id)
    {
        const int I = FindBody(Id);
        if (I < 0) return ESmsBodyState::Static;
        FSmsRigidBody& B = Bodies[static_cast<std::size_t>(I)];
        if (B.State == ESmsBodyState::Static)
        {
            B.State = ESmsBodyState::Dynamic;
            B.SleepSteps = 0;
            ++B.Generation;
            FSmsLifecycleEvent Ev;
            Ev.Type = "support_lost"; Ev.BodyId = Id; Ev.Revision = Revision;
            Events.push_back(Ev);
        }
        return B.State;
    }

    ESmsBodyState FSmsLifecycleManager::ApplyImpulse(const std::string& Id, const FVec2& Impulse)
    {
        const int I = FindBody(Id);
        if (I < 0) return ESmsBodyState::Sleeping;
        FSmsRigidBody& B = Bodies[static_cast<std::size_t>(I)];
        const double Mag = SmsNorm(Impulse);
        if (B.State == ESmsBodyState::Sleeping && Mag >= WakeImpulse)
        {
            B.State = ESmsBodyState::Dynamic;
            B.SleepSteps = 0;
            ++B.Generation;
            FSmsLifecycleEvent Ev;
            Ev.Type = "wake"; Ev.BodyId = Id; Ev.Value = Mag; Ev.Revision = Revision;
            Events.push_back(Ev);
        }
        else if (B.State == ESmsBodyState::Sleeping)
        {
            FSmsLifecycleEvent Ev;
            Ev.Type = "ignored_below_wake"; Ev.BodyId = Id; Ev.Value = Mag; Ev.Revision = Revision;
            Events.push_back(Ev);
            return B.State;
        }
        if (B.State == ESmsBodyState::Static)
        {
            FSmsLifecycleEvent Ev;
            Ev.Type = "impulse_on_static_ignored"; Ev.BodyId = Id; Ev.Revision = Revision;
            Events.push_back(Ev);
            return B.State;
        }
        B.Vel += Impulse * (1.0 / B.Mass);
        FSmsLifecycleEvent Ev;
        Ev.Type = "impulse"; Ev.BodyId = Id; Ev.Value = Mag; Ev.Revision = Revision;
        Events.push_back(Ev);
        return B.State;
    }

    ESmsBodyState FSmsLifecycleManager::ApplyImpulseAtRevision(const std::string& Id,
        const FVec2& Impulse, std::uint64_t InRevision, std::uint64_t InGeneration,
        bool& bOutRejectedStale)
    {
        bOutRejectedStale = false;
        const int I = FindBody(Id);
        if (I < 0 || InRevision != Revision ||
            Bodies[static_cast<std::size_t>(I)].Generation != InGeneration)
        {
            bOutRejectedStale = true;
            FSmsLifecycleEvent Ev;
            Ev.Type = "stale_rejected"; Ev.BodyId = Id; Ev.Revision = Revision;
            Events.push_back(Ev);
            return I >= 0 ? Bodies[static_cast<std::size_t>(I)].State : ESmsBodyState::Static;
        }
        return ApplyImpulse(Id, Impulse);
    }

    int FSmsLifecycleManager::Step(double Dt)
    {
        int Updated = 0;
        for (const std::string& Id : Order)
        {
            const int I = FindBody(Id);
            if (I < 0) continue;
            FSmsRigidBody& B = Bodies[static_cast<std::size_t>(I)];
            if (B.State != ESmsBodyState::Dynamic) continue;
            ++Updated;
            ++B.Updates;
            B.Vel.Y -= Gravity * Dt;
            B.Pos += B.Vel * Dt;
            if (B.Pos.Y - B.Radius < FloorY)
            {
                B.Pos.Y = FloorY + B.Radius;
                if (B.Vel.Y < 0.0) B.Vel.Y = 0.0;
                const double Dv = Mu * Gravity * Dt;
                if (std::fabs(B.Vel.X) <= Dv) B.Vel.X = 0.0;
                else B.Vel.X -= (B.Vel.X >= 0.0 ? 1.0 : -1.0) * Dv;
            }
            const double Speed = SmsNorm(B.Vel);
            if (Speed < SleepSpeed)
            {
                ++B.SleepSteps;
                if (B.SleepSteps >= SleepDwell)
                {
                    B.State = ESmsBodyState::Sleeping;
                    ++B.Generation;
                    FSmsLifecycleEvent Ev;
                    Ev.Type = "sleep"; Ev.BodyId = Id; Ev.SleepSteps = B.SleepSteps; Ev.Revision = Revision;
                    Events.push_back(Ev);
                }
            }
            else
            {
                B.SleepSteps = 0;
            }
        }
        return Updated;
    }

    int FSmsLifecycleManager::StepBounded(double Dt, int MaxBodies, int& InOutCursor, bool& bOutComplete)
    {
        bOutComplete = false;
        if (MaxBodies <= 0 || Order.empty()) { bOutComplete = true; return 0; }
        if (InOutCursor < 0 || InOutCursor >= static_cast<int>(Order.size())) InOutCursor = 0;
        int Processed = 0;
        while (Processed < MaxBodies && InOutCursor < static_cast<int>(Order.size()))
        {
            const std::string& Id = Order[static_cast<std::size_t>(InOutCursor)];
            ++InOutCursor;
            ++Processed;
            const int I = FindBody(Id);
            if (I < 0) continue;
            FSmsRigidBody& B = Bodies[static_cast<std::size_t>(I)];
            if (B.State != ESmsBodyState::Dynamic) continue;
            ++B.Updates;
            B.Vel.Y -= Gravity * Dt;
            B.Pos += B.Vel * Dt;
            if (B.Pos.Y - B.Radius < FloorY)
            {
                B.Pos.Y = FloorY + B.Radius;
                if (B.Vel.Y < 0.0) B.Vel.Y = 0.0;
                const double Dv = Mu * Gravity * Dt;
                if (std::fabs(B.Vel.X) <= Dv) B.Vel.X = 0.0;
                else B.Vel.X -= (B.Vel.X >= 0.0 ? 1.0 : -1.0) * Dv;
            }
            const double Speed = SmsNorm(B.Vel);
            if (Speed < SleepSpeed)
            {
                ++B.SleepSteps;
                if (B.SleepSteps >= SleepDwell)
                {
                    B.State = ESmsBodyState::Sleeping;
                    ++B.Generation;
                    FSmsLifecycleEvent Ev;
                    Ev.Type = "sleep"; Ev.BodyId = Id; Ev.SleepSteps = B.SleepSteps; Ev.Revision = Revision;
                    Events.push_back(Ev);
                }
            }
            else
            {
                B.SleepSteps = 0;
            }
        }
        if (InOutCursor >= static_cast<int>(Order.size()))
        {
            InOutCursor = 0;
            bOutComplete = true;
        }
        return Processed;
    }

    std::vector<FSmsCollisionPairResult> FSmsLifecycleManager::ResolveCollisions(double Dt, double Restitution)
    {
        (void)Dt;
        std::vector<FSmsCollisionPairResult> Results;
        const int N = static_cast<int>(Order.size());
        for (int AIdx = 0; AIdx < N; ++AIdx)
        {
            for (int BIdx = AIdx + 1; BIdx < N; ++BIdx)
            {
                const int IA = FindBody(Order[static_cast<std::size_t>(AIdx)]);
                const int IB = FindBody(Order[static_cast<std::size_t>(BIdx)]);
                if (IA < 0 || IB < 0) continue;
                FSmsRigidBody& A = Bodies[static_cast<std::size_t>(IA)];
                FSmsRigidBody& B = Bodies[static_cast<std::size_t>(IB)];
                const FVec2 D = B.Pos - A.Pos;
                const double Dist = SmsNorm(D);
                const double RSum = A.Radius + B.Radius;
                if (Dist >= RSum || Dist <= 0.0) continue;
                const FVec2 Nv = D * (1.0 / Dist);
                const double Pen = RSum - Dist;
                const bool bADyn = A.State == ESmsBodyState::Dynamic;
                const bool bBDyn = B.State == ESmsBodyState::Dynamic;
                if (bADyn && bBDyn)
                {
                    A.Pos -= Nv * (0.5 * Pen);
                    B.Pos += Nv * (0.5 * Pen);
                }
                else if (bADyn)
                {
                    A.Pos -= Nv * Pen;
                }
                else if (bBDyn)
                {
                    B.Pos += Nv * Pen;
                }
                if (!bADyn && !bBDyn) continue;
                const FVec2 VA = A.Vel, VB = B.Vel;
                const FVec2 VRel = VB - VA;
                const double Vn = SmsDot(VRel, Nv);
                bool bImpulse = false;
                if (Vn < 0.0)
                {
                    const double InvA = bADyn ? 1.0 / A.Mass : 0.0;
                    const double InvB = bBDyn ? 1.0 / B.Mass : 0.0;
                    const double J = -(1.0 + Restitution) * Vn / (InvA + InvB);
                    if (bADyn) A.Vel = A.Vel - Nv * (J / A.Mass);
                    if (bBDyn) B.Vel = B.Vel + Nv * (J / B.Mass);
                    bImpulse = true;
                }
                FSmsCollisionPairResult R;
                R.BodyA = A.BodyId; R.BodyB = B.BodyId;
                R.PenetrationBefore_m = Pen; R.bImpulseApplied = bImpulse;
                Results.push_back(R);
            }
        }
        return Results;
    }
}
