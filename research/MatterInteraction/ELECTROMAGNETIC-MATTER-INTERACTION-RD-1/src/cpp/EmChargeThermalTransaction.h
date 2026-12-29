#pragma once
// Transactional electro-thermal state candidate:
//   - explicit generation/epoch and stable event key (source id, generation, step)
//   - duplicate and stale event rejection without state mutation
//   - validations and finite checks BEFORE mutation
//   - plan / commit / rollback on a full copy (copy-on-write transaction)
//   - SI energy ledger in double (Joule only; no W/J mixing)

#include "EmTypes.h"
#include <map>
#include <utility>

namespace EmRd1
{
    struct FThermalState
    {
        double T0_K = 293.15;
        double CpSolidJPerKgK = 400.0;
        double MassKg = 0.1;
        double T_K = 293.15;
        double SpecificEnthalpyJPerKg = 0.0; // relative to T0
        double LiquidFraction = 0.0;
        bool bHasMeltPlateau = false;
        double TMeltingK = 0.0;
        double LatentFusionJPerKg = 0.0;
        std::uint32_t Generation = 0;        // current accepted epoch
        double LedgerJouleJ = 0.0;           // accepted source energy
        std::map<FEventKey, std::uint8_t> SeenEvents;

        double TotalEnthalpyJ() const { return MassKg * SpecificEnthalpyJPerKg; }

        void RecomputePhase()
        {
            if (!bHasMeltPlateau)
            {
                T_K = T0_K + SpecificEnthalpyJPerKg / CpSolidJPerKg;
                LiquidFraction = 0.0;
                return;
            }
            const double HSolid = CpSolidJPerKg * (TMeltingK - T0_K);
            const double HLatent = LatentFusionJPerKg;
            if (SpecificEnthalpyJPerKg <= HSolid)
            {
                T_K = T0_K + SpecificEnthalpyJPerKg / CpSolidJPerKg;
                LiquidFraction = 0.0;
            }
            else if (SpecificEnthalpyJPerKg <= HSolid + HLatent)
            {
                T_K = TMeltingK;
                LiquidFraction = HLatent > 0.0 ? (SpecificEnthalpyJPerKg - HSolid) / HLatent : 1.0;
            }
            else
            {
                T_K = TMeltingK + (SpecificEnthalpyJPerKg - HSolid - HLatent) / CpSolidJPerKg;
                LiquidFraction = 1.0;
            }
        }
    };

    struct FJouleEvent
    {
        FEventKey Key;
        std::uint32_t CurrentGeneration = 0;
        double EnergyJ = 0.0;
    };

    enum class ETransactionStatus : std::uint8_t { Planned = 0, Duplicate, Rejected };

    struct FTransactionPlan
    {
        ETransactionStatus Status = ETransactionStatus::Planned;
        EStatus Error = EStatus::Ok;
        FThermalState NextState;
        double AppliedEnergyJ = 0.0;
    };

    inline FTransactionPlan PlanJouleDeposit(const FThermalState& Current, const FJouleEvent& Event)
    {
        FTransactionPlan Plan;
        // validation BEFORE any state mutation
        if (!Finite(Event.EnergyJ) || Event.EnergyJ < 0.0)
        {
            Plan.Status = ETransactionStatus::Rejected;
            Plan.Error = !Finite(Event.EnergyJ) ? EStatus::NonFinite : EStatus::InvalidArgument;
            return Plan;
        }
        if (!Finite(Current.MassKg) || Current.MassKg <= 0.0 || !Finite(Current.CpSolidJPerKgK) || Current.CpSolidJPerKgK <= 0.0)
        {
            Plan.Status = ETransactionStatus::Rejected;
            Plan.Error = EStatus::InvalidArgument;
            return Plan;
        }
        if (Event.CurrentGeneration < Current.Generation || Event.Key.Generation < Current.Generation)
        {
            Plan.Status = ETransactionStatus::Rejected;
            Plan.Error = EStatus::StaleGeneration;
            return Plan;
        }
        if (Current.SeenEvents.find(Event.Key) != Current.SeenEvents.end())
        {
            Plan.Status = ETransactionStatus::Duplicate;
            Plan.Error = EStatus::Duplicate;
            return Plan;
        }
        FThermalState Next = Current; // copy-on-write plan; Current is untouched
        const double NewH = Next.SpecificEnthalpyJPerKg + Event.EnergyJ / Next.MassKg;
        if (!Finite(NewH))
        {
            Plan.Status = ETransactionStatus::Rejected;
            Plan.Error = EStatus::Overflow;
            return Plan;
        }
        Next.SpecificEnthalpyJPerKg = NewH;
        Next.RecomputePhase();
        Next.Generation = Current.Generation + 1;
        Next.LedgerJouleJ += Event.EnergyJ;
        Next.SeenEvents[Event.Key] = 1;
        if (!Finite(Next.T_K) || !Finite(Next.LedgerJouleJ))
        {
            Plan.Status = ETransactionStatus::Rejected;
            Plan.Error = EStatus::NonFinite;
            return Plan;
        }
        Plan.Status = ETransactionStatus::Planned;
        Plan.Error = EStatus::Ok;
        Plan.NextState = std::move(Next);
        Plan.AppliedEnergyJ = Event.EnergyJ;
        return Plan;
    }

    // atomic commit: move the planned state into current; returns status.
    inline EStatus CommitPlan(FTransactionPlan& Plan, FThermalState& Current)
    {
        if (Plan.Status == ETransactionStatus::Duplicate) return EStatus::Duplicate;
        if (Plan.Status != ETransactionStatus::Planned) return Plan.Error;
        Current = std::move(Plan.NextState);
        Plan.Status = ETransactionStatus::Duplicate; // committed plan is not reusable
        return EStatus::Ok;
    }
    // rollback is trivial with copy-on-write: discard the plan, Current unchanged.
    inline void RollbackPlan(FTransactionPlan& Plan) { Plan.NextState = FThermalState{}; }
}
