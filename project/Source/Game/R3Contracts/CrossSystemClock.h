// D4 scheduler / local clocks / pair-clock policies. Fictional policy only;
// no claim of GR time dilation. Unaccepted policy stays OWNER_DECISION_REQUIRED.
#pragma once

#include "CrossSystemTypes.h"
#include "CrossSystemLedger.h"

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
        if (Rates.count(Domain)) return EStatus::InvalidInput;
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
        if (Seq == UINT64_MAX) return EStatus::InvalidInput;
        auto Next = LocalTimeS;
        for (auto& Kv : Next)
        {
            const ObjectId& D = Kv.first;
            if (!Stopped.count(D) || !Rates.count(D)) return EStatus::InvalidInput;
            if (!Stopped.at(D)) Kv.second += Dt * Rates.at(D);
            if (!IsFinite(Kv.second)) return EStatus::NonFinite;
        }
        if (FieldsWorkJ != 0.0)
        {
            S = Ledger.AddFlow(EFlowKind::FieldWork, EEnergyCategory::Mechanical,
                               FieldsWorkJ, "external_field", "scheduler", "clock_step:" + std::to_string(Seq + 1));
            if (S != EStatus::Ok) return S;
        }
        LocalTimeS.swap(Next);
        ++Seq;
        return EStatus::Ok;
    }

    double PairRate(const ObjectId& A, const ObjectId& B, EPairClockPolicy Policy,
                    EStatus& Out) const
    {
        if (Policy != EPairClockPolicy::MinRate_A && Policy != EPairClockPolicy::SymmetricMean_B)
        { Out = EStatus::UnknownPolicy; return 0.0; }
        auto ItA = Rates.find(A);
        auto ItB = Rates.find(B);
        if (ItA == Rates.end() || ItB == Rates.end()) { Out = EStatus::InvalidInput; return 0.0; }
        if (Stopped.at(A) || Stopped.at(B)) { Out = EStatus::Ok; return 0.0; } // stopped domain
        if (Policy == EPairClockPolicy::MinRate_A) { Out = EStatus::Ok; return std::min(ItA->second, ItB->second); }
        if (Policy == EPairClockPolicy::SymmetricMean_B)
        {
            Out = EStatus::Ok;
            return 0.5 * ItA->second + 0.5 * ItB->second;
        }
        Out = EStatus::UnknownPolicy;
        return 0.0;
    }

    FClockSnapshot Capture() const
    {
        FClockSnapshot S;
        S.Rates = Rates;
        S.LocalTimeS = LocalTimeS;
        S.Stopped = Stopped;
        S.Seq = Seq;
        S.Events = Events;
        return S;
    }

    EStatus Restore(const FClockSnapshot& In)
    {
        if (In.Rates.size() != In.LocalTimeS.size() || In.Rates.size() != In.Stopped.size())
            return EStatus::InvalidInput;
        for (const auto& Kv : In.Rates)
        {
            if (!IsValidId(Kv.first) || !IsFinite(Kv.second) || Kv.second < 0.0)
                return EStatus::InvalidInput;
            const auto Time = In.LocalTimeS.find(Kv.first);
            const auto Stop = In.Stopped.find(Kv.first);
            if (Time == In.LocalTimeS.end() || Stop == In.Stopped.end() ||
                !IsFinite(Time->second) || Time->second < 0.0 ||
                Stop->second != (Kv.second == 0.0))
                return EStatus::InvalidInput;
        }
        for (const FClockEvent& E : In.Events)
        {
            if (!IsFinite(E.LocalTimeS) || !IsFinite(E.EnergyJ))
                return EStatus::InvalidInput;
        }
        Rates = In.Rates;
        LocalTimeS = In.LocalTimeS;
        Stopped = In.Stopped;
        Seq = In.Seq;
        Events = In.Events;
        return EStatus::Ok;
    }

    std::map<ObjectId, double> Rates;
    std::map<ObjectId, double> LocalTimeS;
    std::map<ObjectId, bool> Stopped;
    uint64_t Seq = 0;
    std::vector<FClockEvent> Events;
};
} // namespace CrossSystemCoupling
