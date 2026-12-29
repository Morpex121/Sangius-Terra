// D5 field sampling interface: coordinates, units, time, generation and
// validity region. Linear superposition only where the model permits it;
// nonlinear properties are refused instead of arbitrarily summed.
#pragma once

#include "CrossSystemTypes.h"

#include <map>

namespace CrossSystemCoupling
{
enum class EFieldKind : uint8_t { Gravity = 0, Thermal, EM, Spacetime, Rune };

struct FFieldSampleDesc
{
    ObjectId FieldId;
    EFieldKind Kind = EFieldKind::Rune;
    std::string Units;
    double Value = 0.0;
    FVec3d ValidMin;
    FVec3d ValidMax;
    double TStartS = 0.0;
    double TEndS = 0.0;
    uint64_t Generation = 0;
    uint32_t Schema = 1;
    bool bLinearSuperpositionAllowed = true;
};

struct FSampleResult
{
    EStatus Status = EStatus::Ok;
    double Value = 0.0;
    bool bValid = false;
};

class FFieldRegistry
{
public:
    explicit FFieldRegistry(uint64_t InGeneration = 0) : Generation(InGeneration) {}

    EStatus Register(const FFieldSampleDesc& Desc)
    {
        if (!IsValidId(Desc.FieldId) || !IsFinite(Desc.Value)) return EStatus::InvalidInput;
        if (!IsFinite(Desc.ValidMin) || !IsFinite(Desc.ValidMax)) return EStatus::NonFinite;
        if (Desc.Generation != Generation) return EStatus::StaleGeneration;
        if (Desc.Schema != 1 || Desc.Units.empty() || Fields.count(Desc.FieldId) ||
            !IsFinite(Desc.TStartS) || !IsFinite(Desc.TEndS) || Desc.TStartS > Desc.TEndS ||
            Desc.ValidMin.X > Desc.ValidMax.X || Desc.ValidMin.Y > Desc.ValidMax.Y ||
            Desc.ValidMin.Z > Desc.ValidMax.Z) return EStatus::InvalidInput;
        Fields[Desc.FieldId] = Desc;
        return EStatus::Ok;
    }

    FSampleResult Sample(const ObjectId& FieldId, const FVec3d& PositionM, double TimeS,
                         uint64_t RequestedGeneration) const
    {
        auto It = Fields.find(FieldId);
        if (It == Fields.end()) return {EStatus::InvalidInput, 0.0, false};
        const FFieldSampleDesc& F = It->second;
        if (RequestedGeneration != Generation || F.Generation != RequestedGeneration)
            return {EStatus::StaleGeneration, 0.0, false};
        if (!IsFinite(PositionM) || !IsFinite(TimeS)) return {EStatus::NonFinite, 0.0, false};
        if (TimeS < F.TStartS || TimeS > F.TEndS) return {EStatus::Ok, 0.0, false};
        if (PositionM.X < F.ValidMin.X || PositionM.X > F.ValidMax.X
            || PositionM.Y < F.ValidMin.Y || PositionM.Y > F.ValidMax.Y
            || PositionM.Z < F.ValidMin.Z || PositionM.Z > F.ValidMax.Z)
            return {EStatus::Ok, 0.0, false};
        return {EStatus::Ok, F.Value, true};
    }

    EStatus Superpose(const std::vector<ObjectId>& FieldIds, const FVec3d& PositionM,
                      double TimeS, uint64_t RequestedGeneration, double& OutTotal)
    {
        std::vector<ObjectId> Ordered = FieldIds;
        std::sort(Ordered.begin(), Ordered.end()); // deterministic reduction order
        double Total = 0.0;
        if (std::adjacent_find(Ordered.begin(), Ordered.end()) != Ordered.end()) return EStatus::InvalidInput;
        const FFieldSampleDesc* First = nullptr;
        for (const ObjectId& Id : Ordered)
        {
            auto It = Fields.find(Id);
            if (It == Fields.end()) return EStatus::InvalidInput;
            if (!First) First = &It->second;
            if (First->Kind != It->second.Kind || First->Units != It->second.Units) return EStatus::InvalidInput;
            if (!It->second.bLinearSuperpositionAllowed) return EStatus::NonlinearSuperposition;
            const FSampleResult S = Sample(Id, PositionM, TimeS, RequestedGeneration);
            if (S.Status != EStatus::Ok) return S.Status;
            if (S.bValid) Total += S.Value;
            if (!IsFinite(Total)) return EStatus::NonFinite;
        }
        OutTotal = Total;
        return EStatus::Ok;
    }

    uint64_t Generation = 0;
    std::map<ObjectId, FFieldSampleDesc> Fields;
};
} // namespace CrossSystemCoupling
