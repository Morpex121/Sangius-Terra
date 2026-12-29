#include "spf/RepresentationMapping.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <sstream>

namespace spf
{
namespace
{
    uint64_t FnvMix(uint64_t Hash, const void* Data, size_t Size)
    {
        const unsigned char* Bytes = static_cast<const unsigned char*>(Data);
        for (size_t I = 0; I < Size; ++I)
        {
            Hash ^= static_cast<uint64_t>(Bytes[I]);
            Hash *= 1099511628211ULL;
        }
        return Hash;
    }

    uint64_t FnvInit() { return 14695981039346656037ULL; }

    void HashU64(uint64_t& H, uint64_t V) { H = FnvMix(H, &V, sizeof(V)); }
    void HashI32(uint64_t& H, int32_t V) { H = FnvMix(H, &V, sizeof(V)); }
    void HashDouble(uint64_t& H, double V) { H = FnvMix(H, &V, sizeof(V)); }
    void HashString(uint64_t& H, const std::string& S)
    {
        const uint64_t N = static_cast<uint64_t>(S.size());
        HashU64(H, N);
        if (N > 0) H = FnvMix(H, S.data(), S.size());
    }

    std::string CellText(const CellCoord& C)
    {
        std::ostringstream O;
        O << "(" << C.X << "," << C.Y << ")";
        return O.str();
    }
}

FRepresentationController::FRepresentationController(FControllerConfig InConfig) : Cfg(InConfig)
{
    if (Cfg.CellSizeCm <= 0.0) Cfg.CellSizeCm = 1.0;
    if (Cfg.MaxSupportCollisionChunks < 0) Cfg.MaxSupportCollisionChunks = 0;
    if (Cfg.ReleaseDwellTicks < 0) Cfg.ReleaseDwellTicks = 0;
}

uint64_t FRepresentationController::CreateMatter(const std::string& MaterialId, double MassKg,
    double TemperatureK, double EnthalpyJPerKg, double ChargeC, int32_t Phase, double SolidFraction)
{
    FMatterState State;
    State.MatterId = NextMatterId++;
    State.MaterialId = MaterialId;
    State.MassKg = MassKg;
    State.TemperatureK = TemperatureK;
    State.EnthalpyJPerKg = EnthalpyJPerKg;
    State.ChargeC = ChargeC;
    State.Phase = Phase;
    State.SolidFraction = SolidFraction;
    State.Revision = 1;
    Matters[State.MatterId] = State;
    ++MaterialRevision;
    return State.MatterId;
}

const FMatterState* FRepresentationController::FindMatter(uint64_t MatterId) const
{
    auto It = Matters.find(MatterId);
    return It == Matters.end() ? nullptr : &It->second;
}

const FRepresentationSlot* FRepresentationController::FindRepresentation(uint64_t MatterId, ERepresentationKind Kind) const
{
    auto MIt = Representations.find(MatterId);
    if (MIt == Representations.end()) return nullptr;
    auto RIt = MIt->second.find(Kind);
    return RIt == MIt->second.end() ? nullptr : &RIt->second;
}

bool FRepresentationController::EnsureRepresentation(uint64_t MatterId, ERepresentationKind Kind, int32_t Lod)
{
    auto MIt = Matters.find(MatterId);
    if (MIt == Matters.end()) return false;
    auto& Map = Representations[MatterId];
    auto RIt = Map.find(Kind);
    if (RIt == Map.end())
    {
        FRepresentationSlot Slot;
        Slot.bPresent = true;
        Slot.Generation = 1;
        Slot.SyncedRevision = MIt->second.Revision;
        Slot.Lod = Lod;
        Slot.GeometryKey = std::string("matter:") + std::to_string(MatterId) + ":" + RepresentationKindName(Kind) + ":g1";
        Map[Kind] = Slot;
        return true;
    }
    if (!RIt->second.bPresent)
    {
        RIt->second.bPresent = true;
        ++RIt->second.Generation;
        RIt->second.SyncedRevision = MIt->second.Revision;
        RIt->second.Lod = Lod;
        RIt->second.GeometryKey = std::string("matter:") + std::to_string(MatterId) + ":" + RepresentationKindName(Kind)
            + ":g" + std::to_string(RIt->second.Generation);
        return true;
    }
    return false;
}

bool FRepresentationController::SetRepresentationPresent(uint64_t MatterId, ERepresentationKind Kind, bool bPresent)
{
    auto MIt = Matters.find(MatterId);
    if (MIt == Matters.end()) return false;
    if (bPresent) return EnsureRepresentation(MatterId, Kind, 0);
    auto MapIt = Representations.find(MatterId);
    if (MapIt == Representations.end()) return false;
    auto RIt = MapIt->second.find(Kind);
    if (RIt == MapIt->second.end()) return false;
    if (!RIt->second.bPresent) return false;
    RIt->second.bPresent = false;
    ++RIt->second.Generation;
    return true;
}

bool FRepresentationController::SetVisualLOD(uint64_t MatterId, int32_t Lod)
{
    auto MIt = Matters.find(MatterId);
    if (MIt == Matters.end()) return false;
    auto MapIt = Representations.find(MatterId);
    if (MapIt == Representations.end()) return false;
    auto RIt = MapIt->second.find(ERepresentationKind::Visual);
    if (RIt == MapIt->second.end() || !RIt->second.bPresent) return false;
    // Visual-only transition: matter state and all physical/thermal representations stay untouched.
    ++RIt->second.Generation;
    RIt->second.Lod = Lod;
    RIt->second.GeometryKey = std::string("matter:") + std::to_string(MatterId) + ":visual:lod"
        + std::to_string(Lod) + ":g" + std::to_string(RIt->second.Generation);
    ++VisualUpdateCount;
    return true;
}

bool FRepresentationController::UpdateMatterState(uint64_t MatterId, double TemperatureK,
    double EnthalpyJPerKg, double ChargeC, int32_t Phase, double SolidFraction)
{
    auto It = Matters.find(MatterId);
    if (It == Matters.end()) return false;
    It->second.TemperatureK = TemperatureK;
    It->second.EnthalpyJPerKg = EnthalpyJPerKg;
    It->second.ChargeC = ChargeC;
    It->second.Phase = Phase;
    It->second.SolidFraction = SolidFraction;
    ++It->second.Revision;
    ++MaterialRevision;
    return true;
}

int32_t FRepresentationController::SyncRepresentations(uint64_t MatterId)
{
    auto MIt = Matters.find(MatterId);
    if (MIt == Matters.end()) return 0;
    auto MapIt = Representations.find(MatterId);
    if (MapIt == Representations.end()) return 0;
    int32_t Synced = 0;
    for (auto& KV : MapIt->second)
    {
        if (KV.second.bPresent)
        {
            KV.second.SyncedRevision = MIt->second.Revision;
            ++Synced;
        }
    }
    return Synced;
}

uint64_t FRepresentationController::MatterStateHash(uint64_t MatterId) const
{
    auto It = Matters.find(MatterId);
    if (It == Matters.end()) return 0;
    const FMatterState& S = It->second;
    uint64_t H = FnvInit();
    HashU64(H, S.MatterId);
    HashString(H, S.MaterialId);
    HashDouble(H, S.MassKg);
    HashDouble(H, S.TemperatureK);
    HashDouble(H, S.EnthalpyJPerKg);
    HashDouble(H, S.ChargeC);
    HashI32(H, S.Phase);
    HashDouble(H, S.SolidFraction);
    HashU64(H, S.Revision);
    return H;
}

void FRepresentationController::SetFocus(double Xcm, double Ycm)
{
    if (FocusX != Xcm || FocusY != Ycm)
    {
        FocusX = Xcm;
        FocusY = Ycm;
        ++VisualUpdateCount;
    }
}

void FRepresentationController::SetVisualEnabled(bool bEnabled)
{
    if (bVisualEnabled != bEnabled)
    {
        bVisualEnabled = bEnabled;
        ++VisualUpdateCount;
    }
}

void FRepresentationController::AddOrUpdateBody(const FBodyTrack& Body)
{
    Bodies[Body.BodyId] = Body;
}

void FRepresentationController::RemoveBody(uint64_t BodyId)
{
    Bodies.erase(BodyId);
}

CellCoord FRepresentationController::CellAt(double Xcm, double Ycm) const
{
    return CellCoord{
        static_cast<int32_t>(std::floor(Xcm / Cfg.CellSizeCm)),
        static_cast<int32_t>(std::floor(Ycm / Cfg.CellSizeCm))
    };
}

void FRepresentationController::AddBoxCells(double MinX, double MaxX, double MinY, double MaxY,
    std::set<CellCoord>& Out) const
{
    if (MaxX < MinX) std::swap(MinX, MaxX);
    if (MaxY < MinY) std::swap(MinY, MaxY);
    const int32_t IX0 = static_cast<int32_t>(std::floor(MinX / Cfg.CellSizeCm));
    const int32_t IX1 = static_cast<int32_t>(std::floor(MaxX / Cfg.CellSizeCm));
    const int32_t IY0 = static_cast<int32_t>(std::floor(MinY / Cfg.CellSizeCm));
    const int32_t IY1 = static_cast<int32_t>(std::floor(MaxY / Cfg.CellSizeCm));
    for (int32_t X = IX0; X <= IX1; ++X)
        for (int32_t Y = IY0; Y <= IY1; ++Y)
            Out.insert(CellCoord{X, Y});
}

double FRepresentationController::HalfExtent(const FBodyTrack& Body) const
{
    return std::max(0.0, Body.RadiusCm) + std::max(0.0, Cfg.RequiredRadiusCm);
}

void FRepresentationController::MarkMaterialDirty(const CellCoord& Cell, const std::string& ChangeTag,
    int32_t PropagateRadiusCells)
{
    const int32_t R = std::max(0, PropagateRadiusCells);
    for (int32_t DX = -R; DX <= R; ++DX)
    {
        for (int32_t DY = -R; DY <= R; ++DY)
        {
            const CellCoord C{Cell.X + DX, Cell.Y + DY};
            const std::string Composite = ChangeTag + "|prop:" + std::to_string(DX) + "," + std::to_string(DY);
            uint64_t H = FnvInit();
            auto It = MaterialHash.find(C);
            const uint64_t Prev = It == MaterialHash.end() ? 0ULL : It->second;
            HashU64(H, Prev);
            HashI32(H, C.X);
            HashI32(H, C.Y);
            HashString(H, Composite);
            MaterialHash[C] = H;
            PendingChangeTags[C] = Composite;
            DirtyCells.insert(C);
        }
    }
    ++MaterialRevision;
}

uint64_t FRepresentationController::CellMaterialHash(const CellCoord& Cell) const
{
    auto It = MaterialHash.find(Cell);
    return It == MaterialHash.end() ? 0ULL : It->second;
}

bool FRepresentationController::IsPersistentCell(const CellCoord& Cell) const
{
    return MaterialHash.find(Cell) != MaterialHash.end();
}

int32_t FRepresentationController::ComputeDirtyWork(std::vector<CellCoord>* OutOrder)
{
    if (OutOrder) OutOrder->clear();
    const int32_t Count = static_cast<int32_t>(DirtyCells.size());
    for (const CellCoord& C : DirtyCells)
    {
        if (OutOrder) OutOrder->push_back(C);
        PendingChangeTags.erase(C);
    }
    DirtyCells.clear();
    DirtyRecomputedTotal += Count;
    return Count;
}

FResidencyPlan FRepresentationController::PlanResidency() const
{
    FResidencyPlan Plan;
    if (bVisualEnabled)
    {
        AddBoxCells(FocusX - Cfg.VisualRadiusCm, FocusX + Cfg.VisualRadiusCm,
            FocusY - Cfg.VisualRadiusCm, FocusY + Cfg.VisualRadiusCm, Plan.Visual);
    }
    for (const auto& KV : Bodies)
    {
        const FBodyTrack& Body = KV.second;
        if (Body.bRequiresSupport)
        {
            const double R = HalfExtent(Body);
            AddBoxCells(Body.Xcm - R, Body.Xcm + R, Body.Ycm - R, Body.Ycm + R, Plan.RequiredPhysical);
        }
        const double Speed = std::sqrt(Body.VxCmS * Body.VxCmS + Body.VyCmS * Body.VyCmS);
        if (Speed > 1.0e-9)
        {
            const double PredX = Body.Xcm + Body.VxCmS * Cfg.CollisionPrepareSeconds;
            const double PredY = Body.Ycm + Body.VyCmS * Cfg.CollisionPrepareSeconds;
            const double Margin = std::max(0.0, Body.RadiusCm) + std::max(0.0, Cfg.SafetyMarginCm);
            const double MinX = std::min(Body.Xcm, PredX) - Margin;
            const double MaxX = std::max(Body.Xcm, PredX) + Margin;
            const double MinY = std::min(Body.Ycm, PredY) - Margin;
            const double MaxY = std::max(Body.Ycm, PredY) + Margin;
            AddBoxCells(MinX, MaxX, MinY, MaxY, Plan.PredictivePhysical);
        }
    }
    for (const CellCoord& C : Plan.RequiredPhysical) Plan.PredictivePhysical.erase(C);
    for (const auto& KV : MaterialHash) Plan.PersistentMaterial.insert(KV.first);
    for (const CellCoord& C : Plan.RequiredPhysical) Plan.DesiredSupport.push_back(C);
    for (const CellCoord& C : Plan.PredictivePhysical) Plan.DesiredSupport.push_back(C);
    return Plan;
}

FResidencyTickResult FRepresentationController::ApplyResidencyTick()
{
    ++TickCounter;
    FResidencyTickResult Result;
    Result.Plan = PlanResidency();
    std::set<CellCoord> Desired(Result.Plan.DesiredSupport.begin(), Result.Plan.DesiredSupport.end());

    // 1) Update dwell / identify retained and releasable support colliders first.
    std::vector<CellCoord> ToRelease;
    for (auto& KV : SupportMap)
    {
        if (Desired.find(KV.first) != Desired.end())
        {
            KV.second.LastRequiredTick = TickCounter;
            Result.Retained.push_back(KV.first);
        }
        else if (TickCounter - KV.second.LastRequiredTick >= Cfg.ReleaseDwellTicks)
        {
            ToRelease.push_back(KV.first);
        }
        else
        {
            Result.Retained.push_back(KV.first);
        }
    }
    // Release before any creation so an instantaneous count never exceeds the configured cap.
    for (const CellCoord& C : ToRelease)
    {
        auto It = SupportMap.find(C);
        if (It == SupportMap.end()) continue;
        SupportMap.erase(It);
        Result.Released.push_back(C);
        ++SupportReleases;
        ++ColliderMutationsCount;
    }

    // 2) Create required cells first, then predictive preload cells, under a hard cap.
    for (const CellCoord& C : Result.Plan.DesiredSupport)
    {
        auto Existing = SupportMap.find(C);
        if (Existing != SupportMap.end())
        {
            if (Result.Plan.RequiredPhysical.find(C) != Result.Plan.RequiredPhysical.end()
                && Existing->second.bCreatedForPredictive)
            {
                ++Result.PreloadUsed;
            }
            continue;
        }
        if (static_cast<int32_t>(SupportMap.size()) >= Cfg.MaxSupportCollisionChunks)
        {
            Result.Unsatisfied.push_back(C);
            Result.bBudgetBlocked = true;
            continue;
        }
        FSupportCollider Collider;
        Collider.Cell = C;
        Collider.Generation = NextColliderGeneration++;
        Collider.CreatedTick = TickCounter;
        Collider.LastRequiredTick = TickCounter;
        Collider.bCreatedForPredictive =
            Result.Plan.RequiredPhysical.find(C) == Result.Plan.RequiredPhysical.end();
        SupportMap[C] = Collider;
        Result.Created.push_back(C);
        ++SupportCreates;
        ++ColliderMutationsCount;
        if (Collider.bCreatedForPredictive) ++Result.CreatedForPredictive;
    }

    Result.CurrentSupportChunks = static_cast<int32_t>(SupportMap.size());
    if (Result.CurrentSupportChunks > PeakSupportChunks) PeakSupportChunks = Result.CurrentSupportChunks;
    Result.PeakSupportChunks = PeakSupportChunks;
    return Result;
}

FPrototypeReport RunRepresentationPrototypeScenarios()
{
    FPrototypeReport Report;

    auto AddCheck = [&](const std::string& Name, bool bPass, const std::string& Detail)
    {
        Report.Checks.push_back(FPrototypeCheck{Name, bPass, Detail});
    };

    // Scenario 1 + thermal mapping: stable identity across visual LOD changes and representation sync.
    {
        FRepresentationController C(FControllerConfig{});
        const uint64_t Matter = C.CreateMatter("Copper", 2.0, 300.0, 266700.0, 0.5, 0, 1.0);
        const bool Created =
            C.EnsureRepresentation(Matter, ERepresentationKind::Mechanical, 0) &&
            C.EnsureRepresentation(Matter, ERepresentationKind::Collision, 0) &&
            C.EnsureRepresentation(Matter, ERepresentationKind::Visual, 0) &&
            C.EnsureRepresentation(Matter, ERepresentationKind::Thermal, 0);
        const uint64_t Hash0 = C.MatterStateHash(Matter);
        const FRepresentationSlot* Mech0 = C.FindRepresentation(Matter, ERepresentationKind::Mechanical);
        const FRepresentationSlot* Col0 = C.FindRepresentation(Matter, ERepresentationKind::Collision);
        const FRepresentationSlot* Vis0 = C.FindRepresentation(Matter, ERepresentationKind::Visual);
        const FRepresentationSlot* Therm0 = C.FindRepresentation(Matter, ERepresentationKind::Thermal);
        const uint64_t MechGen0 = Mech0 ? Mech0->Generation : 0;
        const uint64_t ColGen0 = Col0 ? Col0->Generation : 0;
        const uint64_t ThermGen0 = Therm0 ? Therm0->Generation : 0;
        const uint64_t VisGen0 = Vis0 ? Vis0->Generation : 0;
        const bool VisualChanged = C.SetVisualLOD(Matter, 2) && C.SetVisualLOD(Matter, 0);
        const FRepresentationSlot* Vis1 = C.FindRepresentation(Matter, ERepresentationKind::Visual);
        const FRepresentationSlot* Mech1 = C.FindRepresentation(Matter, ERepresentationKind::Mechanical);
        const FRepresentationSlot* Col1 = C.FindRepresentation(Matter, ERepresentationKind::Collision);
        const FRepresentationSlot* Therm1 = C.FindRepresentation(Matter, ERepresentationKind::Thermal);
        const uint64_t Hash1 = C.MatterStateHash(Matter);
        const bool PhysicalUnchanged = Mech1 && Col1 && Therm1
            && Mech1->Generation == MechGen0 && Col1->Generation == ColGen0 && Therm1->Generation == ThermGen0
            && Mech1->bPresent && Col1->bPresent && Therm1->bPresent;
        const bool VisualGenerationMoved = Vis1 && Vis1->Generation > VisGen0;
        AddCheck("stable_matter_identity_across_visual_lod_change",
            Created && VisualChanged && Hash0 == Hash1 && PhysicalUnchanged && VisualGenerationMoved,
            "matter hash preserved; mechanical/collision/thermal generations unchanged; visual generation advanced");

        // Thermal/mechanical sync after matter state update; matter persists even with visual removed.
        const bool Updated = C.UpdateMatterState(Matter, 350.0, 310000.0, 0.25, 0, 1.0);
        const int32_t Synced = C.SyncRepresentations(Matter);
        const FRepresentationSlot* Mech2 = C.FindRepresentation(Matter, ERepresentationKind::Mechanical);
        const FRepresentationSlot* Therm2 = C.FindRepresentation(Matter, ERepresentationKind::Thermal);
        const FRepresentationSlot* Vis2 = C.FindRepresentation(Matter, ERepresentationKind::Visual);
        const bool RepsSync = Updated && Synced == 4 && Mech2 && Therm2 && Vis2
            && Mech2->SyncedRevision == 2 && Therm2->SyncedRevision == 2 && Vis2->SyncedRevision == 2;
        const bool HideVisual = C.SetRepresentationPresent(Matter, ERepresentationKind::Visual, false);
        const FMatterState* StateAfterHide = C.FindMatter(Matter);
        const FRepresentationSlot* VisHidden = C.FindRepresentation(Matter, ERepresentationKind::Visual);
        AddCheck("matter_survives_visual_removal_and_thermal_mapping",
            RepsSync && HideVisual && StateAfterHide && StateAfterHide->TemperatureK == 350.0
                && StateAfterHide->EnthalpyJPerKg == 310000.0 && StateAfterHide->ChargeC == 0.25
                && VisHidden && !VisHidden->bPresent,
            "state revision=2 synced to 4 reps; visual removal leaves matter state intact");
    }

    // Scenario 2: visual LOD/focus drop must not mutate physical support colliders.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        Cfg.VisualRadiusCm = 1500.0;
        Cfg.RequiredRadiusCm = 0.0;
        Cfg.MaxSupportCollisionChunks = 10;
        Cfg.ReleaseDwellTicks = 0;
        FRepresentationController C(Cfg);
        FBodyTrack Body;
        Body.BodyId = 1;
        Body.MatterId = C.CreateMatter("Granite", 100.0, 293.0, 100000.0, 0.0);
        Body.Xcm = 100.0;
        Body.Ycm = 100.0;
        Body.RadiusCm = 50.0;
        Body.bRequiresSupport = true;
        C.AddOrUpdateBody(Body);
        const FResidencyTickResult T1 = C.ApplyResidencyTick();
        const int64_t Mutations0 = C.ColliderMutations();
        const FSupportCollider* Before = nullptr;
        if (!C.SupportColliders().empty()) Before = &C.SupportColliders().begin()->second;
        const uint64_t GenBefore = Before ? Before->Generation : 0;
        const int32_t PeakBefore = C.PeakObservedSupportChunks();
        // Visual LOD change: hide / shift visual focus away; physical body stays.
        C.SetVisualEnabled(false);
        C.SetFocus(9000.0, 9000.0);
        const FResidencyTickResult T2 = C.ApplyResidencyTick();
        const int64_t Mutations1 = C.ColliderMutations();
        const FSupportCollider* After = C.SupportColliders().empty() ? nullptr : &C.SupportColliders().begin()->second;
        const bool SameCollider = After && Before && After->Generation == GenBefore;
        Report.VisualChangeColliderMutations = static_cast<int32_t>(Mutations1 - Mutations0);
        AddCheck("visual_lod_change_does_not_swap_physical_support_collider",
            T1.Created.size() == 1 && SameCollider && Mutations1 == Mutations0 && T2.Released.empty()
                && C.PeakObservedSupportChunks() == PeakBefore,
            "support collider generation=" + std::to_string(GenBefore) + " held while visual region disabled; collider mutations=0");
    }

    // Scenario 3: predictive region uses motion + prep time; preload is ready before body enters.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        Cfg.VisualRadiusCm = 500.0;
        Cfg.RequiredRadiusCm = 0.0;
        Cfg.CollisionPrepareSeconds = 0.5;
        Cfg.SafetyMarginCm = 50.0;
        Cfg.MaxSupportCollisionChunks = 10;
        Cfg.ReleaseDwellTicks = 0;
        FRepresentationController C(Cfg);
        C.SetFocus(-9000.0, -9000.0); // player-only visual region empty near body
        FBodyTrack Body;
        Body.BodyId = 1;
        Body.MatterId = C.CreateMatter("Copper", 50.0, 300.0, 100000.0, 0.0);
        Body.Xcm = 900.0;
        Body.Ycm = 100.0;
        Body.VxCmS = 400.0; // travel 200 cm in 0.5 s; margin 100 cm -> next chunk predicted
        Body.RadiusCm = 50.0;
        Body.bRequiresSupport = true;
        C.AddOrUpdateBody(Body);
        const FResidencyTickResult T1 = C.ApplyResidencyTick();
        const bool Preloaded = T1.CreatedForPredictive > 0;
        const size_t SupportBeforeMove = C.SupportColliders().size();
        const uint64_t NextGenBefore = C.SupportColliders().count(CellCoord{1, 0})
            ? C.SupportColliders().at(CellCoord{1, 0}).Generation : 0;
        // Move body into next chunk; support should already exist and be used without a create.
        Body.Xcm = 1300.0;
        Body.Ycm = 100.0;
        C.AddOrUpdateBody(Body);
        const FResidencyTickResult T2 = C.ApplyResidencyTick();
        const bool NextExisted = NextGenBefore != 0 && C.SupportColliders().count(CellCoord{1, 0}) > 0
            && C.SupportColliders().at(CellCoord{1, 0}).Generation == NextGenBefore;
        const bool NoNewNextCreate = std::find(T2.Created.begin(), T2.Created.end(), CellCoord{1, 0}) == T2.Created.end();
        Report.PredictivePreloadsCreated = T1.CreatedForPredictive;
        Report.PredictivePreloadsUsed = T2.PreloadUsed;
        AddCheck("predictive_physical_region_uses_velocity_and_prep_time",
            Preloaded && SupportBeforeMove >= 2 && NextExisted && T2.PreloadUsed > 0 && NoNewNextCreate,
            "body at x=900 vx=400 cm/s prepared chunk (1,0) before entry; preload used=" + std::to_string(T2.PreloadUsed));
        // Distance-only baseline (player visual distance) would miss cells near the tracked body.
        const bool BaselineWouldMiss = T1.Plan.Visual.count(CellCoord{0, 0}) == 0
            && T1.Plan.RequiredPhysical.count(CellCoord{0, 0}) == 1
            && T1.Plan.Visual.count(CellCoord{1, 0}) == 0
            && T1.Plan.RequiredPhysical.empty() == false;
        AddCheck("player_distance_only_baseline_misses_required_support",
            BaselineWouldMiss,
            "player visual region contains neither (0,0) nor (1,0) while tracked body requires support and preloads (1,0)");
    }

    // Scenario 4: persistent material state survives visual exit and reentry uses same state hash.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        Cfg.VisualRadiusCm = 500.0;
        Cfg.MaxSupportCollisionChunks = 10;
        FRepresentationController C(Cfg);
        C.SetFocus(2500.0, 2500.0);
        const CellCoord Cell{2, 2};
        C.MarkMaterialDirty(Cell, "excavated:0.35m3", 0);
        const uint64_t Hash0 = C.CellMaterialHash(Cell);
        const FResidencyPlan P1 = C.PlanResidency();
        const bool PersistentListed = P1.PersistentMaterial.count(Cell) == 1;
        // Leave visual region completely.
        C.SetVisualEnabled(false);
        C.SetFocus(-90000.0, -90000.0);
        C.ApplyResidencyTick();
        const bool StillPersistent = C.IsPersistentCell(Cell) && C.CellMaterialHash(Cell) == Hash0;
        // Re-enter visual region; state must be restored from persistent material state, not generator.
        C.SetVisualEnabled(true);
        C.SetFocus(2500.0, 2500.0);
        const FResidencyPlan P2 = C.PlanResidency();
        const bool ReentrySame = P2.Visual.count(Cell) == 1 && P2.PersistentMaterial.count(Cell) == 1
            && C.CellMaterialHash(Cell) == Hash0;
        Report.PersistentReentryHashStable = (StillPersistent && ReentrySame) ? 1 : 0;
        AddCheck("persistent_material_region_survives_visual_exit",
            PersistentListed && StillPersistent && ReentrySame,
            "modified cell (2,2) hash stable across visual exit/reentry");
    }

    // Scenario 5: hard budget cap without transient overshoot; required never silently dropped.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        Cfg.VisualRadiusCm = 100.0;
        Cfg.RequiredRadiusCm = 0.0;
        Cfg.MaxSupportCollisionChunks = 2;
        Cfg.ReleaseDwellTicks = 0;
        FRepresentationController C(Cfg);
        for (int I = 0; I < 3; ++I)
        {
            FBodyTrack B;
            B.BodyId = static_cast<uint64_t>(I + 1);
            B.MatterId = C.CreateMatter("Granite", 10.0, 293.0, 10000.0, 0.0);
            B.Xcm = 100.0 + I * 1000.0;
            B.Ycm = 100.0;
            B.RadiusCm = 50.0;
            B.bRequiresSupport = true;
            C.AddOrUpdateBody(B);
        }
        C.SetFocus(-9000.0, -9000.0);
        const FResidencyTickResult T1 = C.ApplyResidencyTick();
        const bool HardCap = C.SupportColliders().size() <= 2 && C.PeakObservedSupportChunks() <= 2
            && T1.bBudgetBlocked && !T1.Unsatisfied.empty();
        // Free one required cell and ensure new required cell is admitted with peak still <=2.
        C.RemoveBody(1);
        const FResidencyTickResult T2 = C.ApplyResidencyTick();
        const bool SwapSafe = C.PeakObservedSupportChunks() <= 2 && T2.bBudgetBlocked == false
            && T2.Created.size() == 1 && T2.Released.size() == 1;
        Report.OverBudgetRequiredCount = static_cast<int32_t>(T1.Unsatisfied.size());
        AddCheck("budget_hard_cap_no_transient_overshoot_and_required_retained",
            HardCap && SwapSafe,
            "max=2, peak observed=" + std::to_string(C.PeakObservedSupportChunks())
                + "; third required reported unsatisfied instead of silently dropped; swap peak<=2");
        Report.MaxSupportLimit = Cfg.MaxSupportCollisionChunks;
        Report.PeakObservedSupportChunks = C.PeakObservedSupportChunks();
    }

    // Scenario 6: dirty volume localization + deterministic order + cross-chunk propagation.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        FRepresentationController C(Cfg);
        C.MarkMaterialDirty(CellCoord{5, 5}, "heat:fehu", 1); // 3x3 propagation = 9 cells
        std::vector<CellCoord> Order;
        const int32_t N1 = C.ComputeDirtyWork(&Order);
        const int32_t N2 = C.ComputeDirtyWork();
        bool SortedOrder = true;
        for (size_t I = 1; I < Order.size(); ++I)
            if (Order[I] < Order[I - 1]) SortedOrder = false;
        const bool Expected9 = N1 == 9 && N2 == 0 && SortedOrder;
        Report.DirtyCellsRecomputedSingleTick = N1;
        Report.DirtyCellsRecomputedSecondTick = N2;
        AddCheck("dirty_volume_localization_and_deterministic_propagation",
            Expected9 && C.ComputeDirtyWork() == 0,
            "one dirty cell with radius=1 propagated to 9 cells, recomputed once in sorted order; second tick 0");
    }

    // Example plan for independent Python oracle.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        Cfg.VisualRadiusCm = 1500.0;
        Cfg.RequiredRadiusCm = 0.0;
        Cfg.CollisionPrepareSeconds = 0.5;
        Cfg.SafetyMarginCm = 100.0;
        FRepresentationController C(Cfg);
        C.SetFocus(0.0, 0.0);
        FBodyTrack B;
        B.BodyId = 7;
        B.MatterId = C.CreateMatter("Copper", 1.0, 300.0, 266700.0, 0.0);
        B.Xcm = 900.0;
        B.Ycm = 100.0;
        B.VxCmS = 400.0;
        B.VyCmS = 0.0;
        B.RadiusCm = 50.0;
        B.bRequiresSupport = true;
        C.AddOrUpdateBody(B);
        const FResidencyPlan P = C.PlanResidency();
        Report.ExampleCellSizeCm = Cfg.CellSizeCm;
        Report.ExampleVisualRadiusCm = Cfg.VisualRadiusCm;
        Report.ExampleRequiredRadiusCm = Cfg.RequiredRadiusCm;
        Report.ExampleCollisionPrepareSeconds = Cfg.CollisionPrepareSeconds;
        Report.ExampleSafetyMarginCm = Cfg.SafetyMarginCm;
        Report.ExampleFocusXcm = 0.0;
        Report.ExampleFocusYcm = 0.0;
        Report.ExampleBodyXcm = B.Xcm;
        Report.ExampleBodyYcm = B.Ycm;
        Report.ExampleBodyVxCmS = B.VxCmS;
        Report.ExampleBodyVyCmS = B.VyCmS;
        Report.ExampleBodyRadiusCm = B.RadiusCm;
        Report.ExampleRequired.assign(P.RequiredPhysical.begin(), P.RequiredPhysical.end());
        Report.ExamplePredictive.assign(P.PredictivePhysical.begin(), P.PredictivePhysical.end());
        Report.ExampleVisual.assign(P.Visual.begin(), P.Visual.end());
    }

    // Benchmark 1: residency planning/apply over a moving body set with many persistent cells.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 3200.0;
        Cfg.VisualRadiusCm = 16000.0; // keep benchmark local (11x11 visual cells)
        Cfg.RequiredRadiusCm = 0.0;
        Cfg.MaxSupportCollisionChunks = 40;
        FRepresentationController C(Cfg);
        for (int I = 0; I < 200; ++I)
        {
            C.MarkMaterialDirty(CellCoord{I % 20, I / 20}, "persistent", 0);
        }
        for (int I = 0; I < 4; ++I)
        {
            FBodyTrack B;
            B.BodyId = static_cast<uint64_t>(I + 1);
            B.MatterId = C.CreateMatter("Water", 100.0, 293.0, 100000.0, 0.0);
            B.Xcm = 100.0 + I * 100.0;
            B.Ycm = 100.0;
            B.VxCmS = 300.0;
            B.RadiusCm = 50.0;
            C.AddOrUpdateBody(B);
        }
        const int32_t Ticks = 500;
        const auto Start = std::chrono::steady_clock::now();
        for (int I = 0; I < Ticks; ++I)
        {
            for (uint64_t Id = 1; Id <= 4; ++Id)
            {
                FBodyTrack Move;
                Move.BodyId = Id;
                Move.MatterId = Id;
                Move.Xcm = 100.0 + static_cast<double>(Id - 1) * 100.0 + static_cast<double>(I) * 2.0;
                Move.Ycm = 100.0;
                Move.VxCmS = 300.0;
                Move.RadiusCm = 50.0;
                Move.bRequiresSupport = true;
                C.AddOrUpdateBody(Move);
            }
            C.ApplyResidencyTick();
        }
        const auto End = std::chrono::steady_clock::now();
        const double TotalUs = std::chrono::duration_cast<std::chrono::duration<double, std::micro>>(End - Start).count();
        Report.BenchmarkResidencyTicks = Ticks;
        Report.BenchmarkResidencyUsPerTick = TotalUs / static_cast<double>(Ticks);
    }

    // Benchmark 2: dirty-work dispatch on a large persistent set, one new dirty cell per call.
    {
        FControllerConfig Cfg;
        Cfg.CellSizeCm = 1000.0;
        FRepresentationController C(Cfg);
        const int32_t PersistentCells = 20000;
        for (int I = 0; I < PersistentCells; ++I)
        {
            C.MarkMaterialDirty(CellCoord{I % 200, I / 200}, "init", 0);
        }
        C.ComputeDirtyWork();
        const int32_t Calls = 500;
        const auto Start = std::chrono::steady_clock::now();
        for (int I = 0; I < Calls; ++I)
        {
            C.MarkMaterialDirty(CellCoord{I % 200, (I * 7) % 100}, "local_edit", 0);
            C.ComputeDirtyWork();
        }
        const auto End = std::chrono::steady_clock::now();
        const double TotalUs = std::chrono::duration_cast<std::chrono::duration<double, std::micro>>(End - Start).count();
        Report.BenchmarkDirtyCells = PersistentCells;
        Report.BenchmarkDirtyWorkUsPerCall = TotalUs / static_cast<double>(Calls);
    }

    Report.Notes.push_back("Isolated C++17 policy prototype; no UE/Chaos runtime verification.");
    Report.Notes.push_back("40 chunks / 45000 verts are TerraLab project limits, not universal SPF laws.");
    Report.Notes.push_back("Candidate A1 (preserve collider identity while physically required) is only prototyped at policy level; Chaos collider-swap wake still requires independent UE verification.");
    Report.Notes.push_back("No SOFA/AGX code used; concepts were independently re-expressed for SPF.");
    Report.bPassed = !Report.Checks.empty();
    for (const FPrototypeCheck& Check : Report.Checks)
        if (!Check.bPass) Report.bPassed = false;
    return Report;
}

} // namespace spf
