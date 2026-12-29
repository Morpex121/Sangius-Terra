// WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — adaptive transfer ledger (research C++).
// STATUS: NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN (never compiled in RD-3).
// Single-authority region ledger: snapshot -> plan -> validate -> commit/rollback,
// event dedup, stale epoch/generation rejection, deterministic ordering.
// Not wired into production, WMS, ARS, SAR or SPF; API is research-only.
#pragma once
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WaterAdaptive
{
struct FVec3 { double X = 0, Y = 0, Z = 0; };

enum class ERepresentation : std::uint8_t { Rest = 0, DfsphPatch = 1, Shallow = 2, RigidIce = 3 };

struct FRegion
{
    std::int64_t RegionId = 0;
    std::string StableId;
    ERepresentation Owner = ERepresentation::Rest;
    std::uint64_t Generation = 0;
    std::uint64_t Epoch = 0;
    double MassKg = 0.0;
    FVec3 MomentumKgMS{};
    FVec3 AngularMomentum{};
    double EnthalpyJ = 0.0;
    std::vector<std::pair<std::string, double>> Species;
    std::string Phase = "liquid";
    double VolumeM3 = 0.0;
    double ExternalWorkJ = 0.0;
    double UnresolvedEnergyJ = 0.0;
};

struct FTransferPlan
{
    std::string EventId;
    std::int64_t Src = 0, Dst = 0;
    double MassKg = 0.0;
    FVec3 MomentumKgMS{};
    double EnthalpyJ = 0.0;
    std::vector<std::pair<std::string, double>> Species;
    double VolumeM3 = 0.0;
    std::string Phase; // empty = unchanged
    std::uint64_t ExpectedEpoch = 0;
    std::uint64_t ExpectedGeneration = 0;
    bool bCheckEpoch = false;
    bool bCheckGeneration = false;
};

struct FTransferResult
{
    bool bOk = false;
    std::string Reason;
};

class FTransferLedger
{
public:
    std::map<std::int64_t, FRegion> Regions;
    std::uint64_t Epoch = 0;

    FRegion* Find(std::int64_t Id) { auto It = Regions.find(Id); return It == Regions.end() ? nullptr : &It->second; }
    const FRegion* Find(std::int64_t Id) const { auto It = Regions.find(Id); return It == Regions.end() ? nullptr : &It->second; }

    FTransferResult Plan(const FTransferPlan& In, FTransferPlan& Out) const
    {
        Out = In;
        if (In.EventId.empty() || SeenEvents.count(In.EventId)) return {false, "DUPLICATE_EVENT"};
        if (In.bCheckEpoch && In.ExpectedEpoch != Epoch) return {false, "STALE_EPOCH"};
        const FRegion* S = Find(In.Src); const FRegion* D = Find(In.Dst);
        if (!S || !D || In.Src == In.Dst) return {false, "INVALID_REGION"};
        if (!Finite(In.MassKg) || !Finite(In.EnthalpyJ) || !Finite(In.VolumeM3) ||
            !Finite(In.MomentumKgMS.X) || !Finite(In.MomentumKgMS.Y) || !Finite(In.MomentumKgMS.Z))
            return {false, "NON_FINITE"};
        if (In.MassKg < 0.0 || In.EnthalpyJ < 0.0 || In.VolumeM3 < 0.0) return {false, "NEGATIVE_QUANTITY"};
        if (In.bCheckGeneration && In.ExpectedGeneration != S->Generation) return {false, "STALE_GENERATION"};
        Out.ExpectedEpoch = Epoch;
        return {true, "OK"};
    }

    FTransferResult Commit(const FTransferPlan& P)
    {
        if (SeenEvents.count(P.EventId)) return {false, "DUPLICATE_EVENT"};
        if (P.ExpectedEpoch != Epoch) return {false, "STALE_EPOCH"};
        FRegion* S = Find(P.Src); FRegion* D = Find(P.Dst);
        if (!S || !D || P.Src == P.Dst) return {false, "INVALID_REGION"};
        if (P.MassKg > S->MassKg + 1e-12) return {false, "OVERDRAW_MASS"};
        if (P.VolumeM3 > S->VolumeM3 + 1e-12) return {false, "OVERDRAW_VOLUME"};
        if (P.EnthalpyJ > S->EnthalpyJ + 1e-9) return {false, "OVERDRAW_ENTHALPY"};
        for (const auto& Sp : P.Species)
        {
            double Have = 0.0;
            for (const auto& SrcSp : S->Species) if (SrcSp.first == Sp.first) Have = SrcSp.second;
            if (Sp.second < 0.0 || Sp.second > Have + 1e-12) return {false, "OVERDRAW_SPECIES"};
        }
        // Snapshot for rollback
        const FRegion BackupSrc = *S;
        const FRegion BackupDst = *D;
        const std::uint64_t BackupEpoch = Epoch;
        ApplyRemove(*S, P);
        ApplyAdd(*D, P);
        if (!(S->MassKg >= -1e-12 && D->MassKg >= -1e-12) ||
            !(S->EnthalpyJ >= -1e-9) || !Finite(S->MassKg) || !Finite(D->MassKg))
        {
            *S = BackupSrc; *D = BackupDst; Epoch = BackupEpoch;
            return {false, "ROLLBACK_INVARIANT"};
        }
        if (!P.Phase.empty()) D->Phase = P.Phase;
        SeenEvents.insert(P.EventId);
        Events.push_back(P);
        ++Epoch;
        return {true, "OK"};
    }

    FTransferResult TransitionOwner(const std::string& EventId, std::int64_t RegionId,
                                    ERepresentation NewOwner)
    {
        if (SeenEvents.count(EventId)) return {false, "DUPLICATE_EVENT"};
        FRegion* R = Find(RegionId);
        if (!R) return {false, "INVALID_REGION"};
        R->Owner = NewOwner;
        ++R->Generation;
        R->Epoch = Epoch + 1;
        SeenEvents.insert(EventId);
        ++Epoch;
        return {true, "OK"};
    }

    // Observer channel (read-only): external field/body/wake proposes activation, never owns mass.
    static bool ShallowApplicable(double DepthM, double HorizontalScaleM, const FVec3& G,
                                  const FVec3& BasinNormal, double CosLimit = 0.8660254037844386)
    {
        if (!(DepthM > 0.0) || !(HorizontalScaleM > 0.0)) return false;
        const double Gn = std::sqrt(G.X * G.X + G.Y * G.Y + G.Z * G.Z);
        const double Nn = std::sqrt(BasinNormal.X * BasinNormal.X + BasinNormal.Y * BasinNormal.Y +
                                    BasinNormal.Z * BasinNormal.Z);
        if (!(Gn > 1e-9) || !(Nn > 1e-9) || !std::isfinite(Gn)) return false;
        const double Dot = -(G.X * BasinNormal.X + G.Y * BasinNormal.Y + G.Z * BasinNormal.Z);
        const double Cos = Dot / (Gn * Nn);
        if (Cos <= 0.0) return false; // inverted gravity
        if (Cos < CosLimit) return false; // gravity not normal to shallow basin
        if (DepthM / HorizontalScaleM > 0.1) return false;
        return true;
    }

private:
    std::vector<FTransferPlan> Events;
    std::map<std::string, bool> SeenEvents;

    static bool Finite(double V) { return std::isfinite(V); }
    static void ApplyRemove(FRegion& S, const FTransferPlan& P)
    {
        S.MassKg -= P.MassKg;
        S.MomentumKgMS.X -= P.MomentumKgMS.X; S.MomentumKgMS.Y -= P.MomentumKgMS.Y;
        S.MomentumKgMS.Z -= P.MomentumKgMS.Z;
        S.EnthalpyJ -= P.EnthalpyJ;
        S.VolumeM3 -= P.VolumeM3;
        for (const auto& Sp : P.Species)
            for (auto& SrcSp : S.Species) if (SrcSp.first == Sp.first) SrcSp.second -= Sp.second;
    }
    static void ApplyAdd(FRegion& D, const FTransferPlan& P)
    {
        D.MassKg += P.MassKg;
        D.MomentumKgMS.X += P.MomentumKgMS.X; D.MomentumKgMS.Y += P.MomentumKgMS.Y;
        D.MomentumKgMS.Z += P.MomentumKgMS.Z;
        D.EnthalpyJ += P.EnthalpyJ;
        D.VolumeM3 += P.VolumeM3;
        for (const auto& Sp : P.Species)
        {
            bool bFound = false;
            for (auto& DstSp : D.Species) if (DstSp.first == Sp.first) { DstSp.second += Sp.second; bFound = true; }
            if (!bFound) D.Species.push_back(Sp);
        }
    }
};
} // namespace WaterAdaptive
