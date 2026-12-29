// D3 unified ledger: source/sink, paired flows, momentum/angular momentum about
// an explicit point, mechanical/thermal/chemical/EM energy, explicit residual
// buckets. Never turns numerical loss into heat automatically.
#pragma once

#include "CrossSystemTypes.h"

namespace CrossSystemCoupling
{
enum class EEnergyCategory : uint8_t { Mechanical = 0, Thermal, Chemical, EM };
enum class EFlowKind : uint8_t { Source, Sink, PairedTransfer, FieldWork, NumericalResidual, UnresolvedEnergy };

struct FLedgerEntry
{
    EFlowKind Kind = EFlowKind::PairedTransfer;
    EEnergyCategory Category = EEnergyCategory::Mechanical;
    double AmountJ = 0.0;
    ObjectId Source;
    ObjectId Sink;
    EventId Event;
};

struct FLedgerOpening
{
    double EnergyJ = 0.0;
    FVec3d MomentumKgMps;
    FVec3d AngularMomentumKgM2ps;
    FVec3d AngularPointM;
    double ChargeC = 0.0;
};

class FEnergyLedger
{
public:
    explicit FEnergyLedger(const FLedgerOpening& InOpening = {}) : Opening(InOpening) {}

    EStatus AddFlow(EFlowKind Kind, EEnergyCategory Category, double AmountJ,
                    const ObjectId& Source, const ObjectId& Sink, const EventId& Event)
    {
        if (!IsFinite(AmountJ)) return EStatus::NonFinite;
        if (Kind == EFlowKind::Source || Kind == EFlowKind::FieldWork)
        {
            if (!IsFinite(ExternalWorkJ + AmountJ)) return EStatus::Overflow;
            ExternalWorkJ += AmountJ;
        }
        else if (Kind == EFlowKind::Sink)
        {
            if (!IsFinite(PhysicalLossJ - AmountJ)) return EStatus::Overflow;
            PhysicalLossJ += -AmountJ;
        }
        else if (Kind == EFlowKind::NumericalResidual)
        {
            if (!IsFinite(NumericalResidualJ + AmountJ)) return EStatus::Overflow;
            NumericalResidualJ += AmountJ;
        }
        else if (Kind == EFlowKind::UnresolvedEnergy)
        {
            if (!IsFinite(UnresolvedEnergyJ + AmountJ)) return EStatus::Overflow;
            UnresolvedEnergyJ += AmountJ;
        }
        else if (Kind == EFlowKind::PairedTransfer)
        {
            // Paired flows are recorded and checked in pairs by AddPairedTransfer.
            return EStatus::InvalidInput;
        }
        Entries.push_back({Kind, Category, AmountJ, Source, Sink, Event});
        return EStatus::Ok;
    }

    EStatus AddConversion(EEnergyCategory Input, EEnergyCategory Output, double Joules,
                          const ObjectId& From, const ObjectId& To, const EventId& Event)
    {
        if (!IsFinite(Joules)) return EStatus::NonFinite;
        if (Joules < 0.) return EStatus::InvalidInput;
        Entries.push_back({EFlowKind::PairedTransfer, Input, -Joules, From, To, Event});
        Entries.push_back({EFlowKind::PairedTransfer, Output, Joules, To, From, Event});
        return EStatus::Ok;
    }

    // Adds both sides of a paired transfer; amount must be equal and opposite.
    EStatus AddPairedTransfer(EEnergyCategory Category, double AmountJ,
                              const ObjectId& From, const ObjectId& To, const EventId& Event)
    {
        if (!IsFinite(AmountJ)) return EStatus::NonFinite;
        Entries.push_back({EFlowKind::PairedTransfer, Category, AmountJ, From, To, Event});
        Entries.push_back({EFlowKind::PairedTransfer, Category, -AmountJ, To, From, Event});
        return EStatus::Ok;
    }

    EStatus AddNumericalResidual(double AmountJ, const EventId& Event)
    {
        if (!IsFinite(AmountJ)) return EStatus::NonFinite;
        if (!IsFinite(NumericalResidualJ + AmountJ)) return EStatus::Overflow;
        NumericalResidualJ += AmountJ;
        Entries.push_back({EFlowKind::NumericalResidual, EEnergyCategory::Mechanical,
                           AmountJ, "", "residual", Event});
        return EStatus::Ok;
    }

    EStatus AddUnresolvedEnergy(double AmountJ, const EventId& Event)
    {
        if (!IsFinite(AmountJ)) return EStatus::NonFinite;
        if (!IsFinite(UnresolvedEnergyJ + AmountJ)) return EStatus::Overflow;
        UnresolvedEnergyJ += AmountJ;
        Entries.push_back({EFlowKind::UnresolvedEnergy, EEnergyCategory::Mechanical,
                           AmountJ, "", "unresolved", Event});
        return EStatus::Ok;
    }

    EStatus AddCharge(double DeltaC)
    {
        if (!IsFinite(DeltaC)) return EStatus::NonFinite;
        if (!IsFinite(ChargeC + DeltaC)) return EStatus::Overflow;
        ChargeC += DeltaC;
        return EStatus::Ok;
    }

    double ExpectedEndEnergyJ() const
    {
        return Opening.EnergyJ + ExternalWorkJ - PhysicalLossJ
            + NumericalResidualJ + UnresolvedEnergyJ;
    }

    bool Closes(double ActualEndEnergyJ, double ToleranceJ = 1.0e-6) const
    {
        if (!IsFinite(ToleranceJ) || ToleranceJ < 0 || !IsFinite(ActualEndEnergyJ)) return false;
        return std::fabs(ActualEndEnergyJ - ExpectedEndEnergyJ()) <= ToleranceJ;
    }

    double PairedSumJ() const
    {
        double Sum = 0.0;
        for (const FLedgerEntry& E : Entries)
        {
            if (E.Kind == EFlowKind::PairedTransfer) Sum += E.AmountJ;
        }
        return Sum;
    }

    FLedgerOpening Opening;
    std::vector<FLedgerEntry> Entries;
    double ExternalWorkJ = 0.0;
    double PhysicalLossJ = 0.0;
    double NumericalResidualJ = 0.0;
    double UnresolvedEnergyJ = 0.0;
    double ChargeC = 0.0;
};
} // namespace CrossSystemCoupling
