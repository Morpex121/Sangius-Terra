// SPF-EXTERNAL-TECH-1 isolated prototype:
// Stable Matter Identity + multi-representation mapping + physical residency controller.
//
// This is a deterministic policy/control prototype, NOT a physics solver and NOT a
// UE/Chaos integration. It demonstrates how visual LOD changes can be decoupled from
// physical support residency and how required/predictive/persistent/visual regions can
// be planned under a hard budget. Chaos collider-swap wake behavior is still an
// engine-level risk and requires independent UE verification (candidate A1).
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace spf
{
struct CellCoord
{
    int32_t X = 0;
    int32_t Y = 0;
    bool operator==(const CellCoord& Other) const { return X == Other.X && Y == Other.Y; }
    bool operator<(const CellCoord& Other) const
    {
        return X < Other.X || (X == Other.X && Y < Other.Y);
    }
};

enum class ERepresentationKind : uint8_t
{
    Mechanical = 0,
    Collision = 1,
    Visual = 2,
    Thermal = 3
};

inline const char* RepresentationKindName(ERepresentationKind Kind)
{
    switch (Kind)
    {
    case ERepresentationKind::Mechanical: return "mechanical";
    case ERepresentationKind::Collision: return "collision";
    case ERepresentationKind::Visual: return "visual";
    case ERepresentationKind::Thermal: return "thermal";
    }
    return "unknown";
}

struct FMatterState
{
    uint64_t MatterId = 0;
    std::string MaterialId;
    double MassKg = 0.0;
    double TemperatureK = 0.0;
    double EnthalpyJPerKg = 0.0;
    double ChargeC = 0.0;
    int32_t Phase = 0; // 0 Solid, 1 Liquid, 2 Gas (opaque to representation controller)
    double SolidFraction = 1.0;
    uint64_t Revision = 0;
};

struct FRepresentationSlot
{
    bool bPresent = false;
    uint64_t Generation = 0;
    uint64_t SyncedRevision = 0;
    int32_t Lod = 0;
    std::string GeometryKey;
};

struct FBodyTrack
{
    uint64_t BodyId = 0;
    uint64_t MatterId = 0;
    double Xcm = 0.0;
    double Ycm = 0.0;
    double Zcm = 0.0;
    double VxCmS = 0.0;
    double VyCmS = 0.0;
    double VzCmS = 0.0;
    double RadiusCm = 50.0;
    bool bRequiresSupport = true;
};

struct FControllerConfig
{
    double CellSizeCm = 3200.0;
    double VisualRadiusCm = 48000.0;
    double RequiredRadiusCm = 0.0;
    double CollisionPrepareSeconds = 0.25;
    double SafetyMarginCm = 100.0;
    int32_t MaxSupportCollisionChunks = 40;
    int32_t ReleaseDwellTicks = 1;
};

struct FResidencyPlan
{
    std::set<CellCoord> RequiredPhysical;
    std::set<CellCoord> PredictivePhysical;
    std::set<CellCoord> PersistentMaterial;
    std::set<CellCoord> Visual;
    std::vector<CellCoord> DesiredSupport; // deterministic order: required then predictive
};

struct FSupportCollider
{
    CellCoord Cell;
    uint64_t Generation = 0;
    int64_t CreatedTick = 0;
    int64_t LastRequiredTick = 0;
    bool bCreatedForPredictive = false;
};

struct FResidencyTickResult
{
    FResidencyPlan Plan;
    std::vector<CellCoord> Created;
    std::vector<CellCoord> Released;
    std::vector<CellCoord> Retained;
    std::vector<CellCoord> Unsatisfied;
    int32_t CurrentSupportChunks = 0;
    int32_t PeakSupportChunks = 0;
    bool bBudgetBlocked = false;
    int32_t CreatedForPredictive = 0;
    int32_t PreloadUsed = 0;
};

class FRepresentationController
{
public:
    explicit FRepresentationController(FControllerConfig InConfig = FControllerConfig());

    // --- Stable matter identity / representation mapping ---
    uint64_t CreateMatter(const std::string& MaterialId, double MassKg, double TemperatureK,
        double EnthalpyJPerKg, double ChargeC, int32_t Phase = 0, double SolidFraction = 1.0);
    const FMatterState* FindMatter(uint64_t MatterId) const;
    const FRepresentationSlot* FindRepresentation(uint64_t MatterId, ERepresentationKind Kind) const;
    bool EnsureRepresentation(uint64_t MatterId, ERepresentationKind Kind, int32_t Lod = 0);
    bool SetRepresentationPresent(uint64_t MatterId, ERepresentationKind Kind, bool bPresent);
    bool SetVisualLOD(uint64_t MatterId, int32_t Lod);
    bool UpdateMatterState(uint64_t MatterId, double TemperatureK, double EnthalpyJPerKg,
        double ChargeC, int32_t Phase, double SolidFraction);
    int32_t SyncRepresentations(uint64_t MatterId);
    uint64_t MatterStateHash(uint64_t MatterId) const;

    // --- Physical / visual / persistent regions ---
    void SetFocus(double Xcm, double Ycm);
    void SetVisualEnabled(bool bEnabled);
    void AddOrUpdateBody(const FBodyTrack& Body);
    void RemoveBody(uint64_t BodyId);
    void MarkMaterialDirty(const CellCoord& Cell, const std::string& ChangeTag, int32_t PropagateRadiusCells = 0);
    uint64_t CellMaterialHash(const CellCoord& Cell) const;
    bool IsPersistentCell(const CellCoord& Cell) const;
    int32_t ComputeDirtyWork(std::vector<CellCoord>* OutOrder = nullptr);

    FResidencyPlan PlanResidency() const;
    FResidencyTickResult ApplyResidencyTick();

    // --- Diagnostics / metrics ---
    const FControllerConfig& Config() const { return Cfg; }
    int64_t CurrentTick() const { return TickCounter; }
    int32_t PeakObservedSupportChunks() const { return PeakSupportChunks; }
    int64_t TotalSupportCreates() const { return SupportCreates; }
    int64_t TotalSupportReleases() const { return SupportReleases; }
    int64_t ColliderMutations() const { return ColliderMutationsCount; }
    int64_t VisualUpdates() const { return VisualUpdateCount; }
    int64_t DirtyWorkCellsRecomputed() const { return DirtyRecomputedTotal; }
    int64_t MaterialRevisionCounter() const { return MaterialRevision; }
    const std::map<CellCoord, FSupportCollider>& SupportColliders() const { return SupportMap; }
    const std::map<CellCoord, uint64_t>& MaterialHashes() const { return MaterialHash; }

private:
    CellCoord CellAt(double Xcm, double Ycm) const;
    void AddBoxCells(double MinX, double MaxX, double MinY, double MaxY, std::set<CellCoord>& Out) const;
    double HalfExtent(const FBodyTrack& Body) const;

    FControllerConfig Cfg;
    int64_t TickCounter = 0;
    int64_t MaterialRevision = 0;
    uint64_t NextMatterId = 1;
    uint64_t NextColliderGeneration = 1;
    int32_t PeakSupportChunks = 0;
    int64_t SupportCreates = 0;
    int64_t SupportReleases = 0;
    int64_t ColliderMutationsCount = 0;
    int64_t VisualUpdateCount = 0;
    int64_t DirtyRecomputedTotal = 0;

    double FocusX = 0.0;
    double FocusY = 0.0;
    bool bVisualEnabled = true;

    std::map<uint64_t, FMatterState> Matters;
    std::map<uint64_t, std::map<ERepresentationKind, FRepresentationSlot>> Representations;
    std::map<uint64_t, FBodyTrack> Bodies;

    std::map<CellCoord, FSupportCollider> SupportMap;
    std::map<CellCoord, uint64_t> MaterialHash;
    std::map<CellCoord, std::string> PendingChangeTags;
    std::set<CellCoord> DirtyCells;
};

struct FPrototypeCheck
{
    std::string Name;
    bool bPass = false;
    std::string Detail;
};

struct FPrototypeReport
{
    bool bPassed = false;
    std::vector<FPrototypeCheck> Checks;
    std::vector<std::string> Notes;
    // Example plan for independent Python oracle comparison
    double ExampleCellSizeCm = 1000.0;
    double ExampleVisualRadiusCm = 1500.0;
    double ExampleRequiredRadiusCm = 0.0;
    double ExampleCollisionPrepareSeconds = 0.5;
    double ExampleSafetyMarginCm = 100.0;
    double ExampleFocusXcm = 0.0;
    double ExampleFocusYcm = 0.0;
    double ExampleBodyXcm = 900.0;
    double ExampleBodyYcm = 100.0;
    double ExampleBodyVxCmS = 400.0;
    double ExampleBodyVyCmS = 0.0;
    double ExampleBodyRadiusCm = 50.0;
    std::vector<CellCoord> ExampleRequired;
    std::vector<CellCoord> ExamplePredictive;
    std::vector<CellCoord> ExampleVisual;
    // Measured metrics (real wall clock, C++ prototype only; not RHI/FPS)
    double BenchmarkResidencyUsPerTick = 0.0;
    double BenchmarkDirtyWorkUsPerCall = 0.0;
    int32_t BenchmarkResidencyTicks = 0;
    int32_t BenchmarkDirtyCells = 0;
    int32_t PeakObservedSupportChunks = 0;
    int32_t MaxSupportLimit = 0;
    int32_t VisualChangeColliderMutations = 0;
    int32_t PredictivePreloadsCreated = 0;
    int32_t PredictivePreloadsUsed = 0;
    int32_t PersistentReentryHashStable = 0;
    int64_t DirtyCellsRecomputedSingleTick = 0;
    int64_t DirtyCellsRecomputedSecondTick = 0;
    int32_t OverBudgetRequiredCount = 0;
};

FPrototypeReport RunRepresentationPrototypeScenarios();

} // namespace spf
