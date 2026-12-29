// D4 scheduler / local clocks / pair-clock policies. Fictional policy only;
// no claim of GR time dilation. Unaccepted policy stays OWNER_DECISION_REQUIRED.
#pragma once

#include "CrossSystemTypes.h"

#include <map>

namespace CrossSystemCoupling
{
enum class EPairClockPolicy : uint8_t { MinRate_A = 0, SymmetricMean_B = 1, Invalid = 2 };

struct FClockEvent
{
    uint64_t Seq = 0;
    ObjectId Domain;
    double LocalTimeS = 0.0;
    std::string Event;
    double EnergyJ = 0.0;
};

struct FClockSnapshot
{
    std::map<ObjectId, double> Rates;
    std::map<ObjectId, double> LocalTimeS;
    std::map<ObjectId, bool> Stopped;
    uint64_t Seq = 0;
    std::vector<FClockEvent> Events;
};

class FClockScheduler
{
public:
    EStatus AddDomain(const ObjectId& Domain, double Rate)
    {
        if (!IsValidId(Domain) || !IsFinite(Rate) || Rate < 0.0) return EStatus::InvalidInput;
        Rates[Domain] = Rate;
        LocalTimeS[Domain] = 0.0;
        Stopped[Domain] = (Rate == 0.0);
        return EStatus::Ok;
    }

    EStatus Step(double Dt, FEnergyLedger& Ledger, double FieldsWorkJ = 0.0)
    {
        EStatus S = EStatus::Ok;
        if (!ValidateDt(Dt, S)) return S;
        if (!IsFinite(FieldsWorkJ)) return EStatus::NonFinite;
        for (auto& Kv : LocalTimeS)
        {
            const ObjectId& D = Kv.first;
            if (!Stopped[D]) Kv.second += Dt * Rates[D];
        }
        ++Seq;
        if (FieldsWorkJ != 0.0)
        {
            S = Ledger.AddFlow(EFlowKind::FieldWork, EEnergyCategory::Mechanical,
                               FieldsWorkJ, "external_field", "scheduler", "clock_step");
            if (S != EStatus::Ok) return S;
        }
        return EStatus::Ok;
    }

    double PairRate(const ObjectId& A, const ObjectId& B, EPairClockPolicy Policy,
                    EStatus& Out) const
    {
        auto ItA = Rates.find(A);
        auto ItB = Rates.find(B);
        if (ItA == Rates.end() || ItB == Rates.end()) { Out = EStatus::InvalidInput; return 0.0; }
        if (Stopped.at(A) || Stopped.at(B)) { Out = EStatus::Ok; return 0.0; } // stopped domain
        if (Policy == EPairClockPolicy::MinRate_A) { Out = EStatus::Ok; return std::min(ItA->second, ItB->second); }
        if (Policy == EPairClockPolicy::SymmetricMean_B)
        {
            Out = EStatus::Ok;
            return 0.5 * (ItA->second + ItB->second);
        }
        Out = EStatus::UnknownPolicy;
        return 0.0;
    }

    EStatus PairExchange(const ObjectId& A, const ObjectId& B, double EnergyJ,
                         EPairClockPolicy Policy, FEnergyLedger& Ledger, double& OutDeliveredJ)
    {
        EStatus S = EStatus::Ok;
        if (!IsFinite(EnergyJ)) return EStatus::NonFinite;
        const double Rate = PairRate(A, B, Policy, S);
        if (S != EStatus::Ok) return S;
        if (Rate <= 0.0) { OutDeliveredJ = 0.0; return EStatus::Ok; }
        const double Ratio = Rates[B] / Rates[A];
        OutDeliveredJ = EnergyJ * Ratio;
        const double External = OutDeliveredJ - EnergyJ;
        if (External != 0.0)
        {
            Ledger.AddFlow(EFlowKind::FieldWork, EEnergyCategory::Mechanical, External,
                           "clock:" + B, "clock:" + A, "pair_exchange");
        }
        Ledger.AddPairedTransfer(EEnergyCategory::Mechanical, EnergyJ, "clock:" + A,
                                 "clock:" + B, "pair_exchange");
        ++Seq;
        Events.push_back({Seq, A, LocalTimeS[A], "exchange_out", EnergyJ});
        ++Seq;
        Events.push_back({Seq, B, LocalTimeS[B], "exchange_in", OutDeliveredJ});
        return EStatus::Ok;
    }

    void Stop(const ObjectId& Domain) { Stopped[Domain] = true; }
    void Resume(const ObjectId& Domain) { Stopped[Domain] = false; }

    FClockSnapshot Save() const { return {Rates, LocalTimeS, Stopped, Seq, Events}; }
    void Load(const FClockSnapshot& In)
    {
        Rates = In.Rates; LocalTimeS = In.LocalTimeS; Stopped = In.Stopped;
        Seq = In.Seq; Events = In.Events;
    }

    std::map<ObjectId, double> Rates;
    std::map<ObjectId, double> LocalTimeS;
    std::map<ObjectId, bool> Stopped;
    uint64_t Seq = 0;
    std::vector<FClockEvent> Events;
};
} // namespace CrossSystemCoupling
