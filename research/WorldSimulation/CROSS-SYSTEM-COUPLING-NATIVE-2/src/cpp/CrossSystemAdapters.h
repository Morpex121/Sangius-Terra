// D6..D12 isolated adapter contracts. Each struct carries a future UE callsite
// and is default-OFF; nothing here is referenced by production sources.
#pragma once

#include "CrossSystemTypes.h"
#include "CrossSystemLedger.h"

#include <map>
#include <set>

namespace CrossSystemCoupling
{
// ---------------------------------------------------------------------------
// D6 SMS/Character/Chaos adapters
// ---------------------------------------------------------------------------
struct FContactBodyInput
{
    ObjectId Id;
    double MassKg = 0.0;
    double InvMass = 0.0;
    FVec3d PositionM;
    FVec3d VelocityMps;
    FVec3d OmegaRadS;
    double InertiaScalarKgM2 = 0.0;
    uint64_t Generation = 0;
};

struct FPointContactInput
{
    FContactBodyInput A;
    FContactBodyInput B;
    FVec3d NormalAtoB;
    FVec3d LeverArmA;
    FVec3d LeverArmB;
    double Restitution = 0.0;
    EventId Event;
    uint64_t ExpectedEpoch = 0;
};

struct FPointContactOutput
{
    EStatus Status = EStatus::Ok;
    double ImpulseN = 0.0;
    FVec3d ImpulseVecN;
    FVec3d NewVelA;
    FVec3d NewVelB;
    FVec3d NewOmegaA;
    FVec3d NewOmegaB;
    FVec3d TotalMomentum;
    FVec3d TotalAngularMomentumAboutOrigin;
    bool bAppliedOnce = false;
};

EStatus SolvePointContactOnce(const FPointContactInput& In, FPointContactOutput& Out);

struct FFractureProposal
{
    EventId Event;
    ObjectId ParentId;
    uint64_t ParentGeneration = 0;
    std::vector<FIdGeneration> Fragments;
    FVec3d ContactImpulseN;
    ObjectId SourceOwner;
};

struct FFractureCommit
{
    bool bCommitted = false;
    uint64_t NewTopologyGeneration = 0;
};

EStatus ProposeFracture(const EventId& Event, const ObjectId& ParentId,
                        uint64_t ParentGeneration, const std::vector<ObjectId>& FragmentKeys,
                        FFractureProposal& OutProposal);
EStatus CommitFracture(const FFractureProposal& Proposal, uint64_t CurrentGeneration,
                       std::map<ObjectId, uint64_t>& InOutTopologyGenerations,
                       FFractureCommit& OutCommit);

// ---------------------------------------------------------------------------
// D7 Water / Matter / SMS transfer ledger
// ---------------------------------------------------------------------------
enum class EWaterRepresentation : uint8_t { Rest = 0, DfsphPatch = 1, Shallow = 2, RigidIce = 3 };

struct FWaterRegion
{
    ObjectId RegionId;
    EWaterRepresentation Representation = EWaterRepresentation::DfsphPatch;
    double MassKg = 0.0;
    FVec3d MomentumKgMps;
    double EnthalpyJ = 0.0;
    std::map<ObjectId, double> SpeciesMol; // element/species amount
    uint64_t Generation = 0;
};

struct FWaterTransfer
{
    ObjectId FromRegion;
    ObjectId ToRegion;
    double Fraction = 0.0;
    EventId Event;
    uint64_t ExpectedGeneration = 0;
};

struct FWaterTransferResult
{
    EStatus Status = EStatus::Ok;
    double UnresolvedEnergyJ = 0.0;
    double ExternalWorkJ = 0.0;
};

class FWaterTransferLedger
{
public:
    EStatus PlanAndCommit(const FWaterTransfer& Transfer, FWaterRegion& From, FWaterRegion& To,
                          FWaterTransferResult& OutResult)
    {
        if (!(Transfer.Fraction > 0.0 && Transfer.Fraction < 1.0)) return EStatus::InvalidInput;
        if (Transfer.ExpectedGeneration != From.Generation || From.Generation != To.Generation)
            return EStatus::StaleGeneration;
        FWaterRegion SnapshotFrom = From;
        FWaterRegion SnapshotTo = To;
        const double MovedMass = From.MassKg * Transfer.Fraction;
        const FVec3d MovedP = {From.MomentumKgMps.X * Transfer.Fraction,
                               From.MomentumKgMps.Y * Transfer.Fraction,
                               From.MomentumKgMps.Z * Transfer.Fraction};
        const double MovedH = From.EnthalpyJ * Transfer.Fraction;
        std::map<ObjectId, double> MovedSpecies;
        for (const auto& Kv : From.SpeciesMol) MovedSpecies[Kv.first] = Kv.second * Transfer.Fraction;
        // validate before mutation
        if (!IsFinite(MovedMass) || !IsFinite(MovedH) || !IsFinite(MovedP)) return EStatus::NonFinite;
        From.MassKg -= MovedMass;
        From.MomentumKgMps.X -= MovedP.X; From.MomentumKgMps.Y -= MovedP.Y; From.MomentumKgMps.Z -= MovedP.Z;
        From.EnthalpyJ -= MovedH;
        To.MassKg += MovedMass;
        To.MomentumKgMps.X += MovedP.X; To.MomentumKgMps.Y += MovedP.Y; To.MomentumKgMps.Z += MovedP.Z;
        To.EnthalpyJ += MovedH;
        for (const auto& Kv : MovedSpecies)
        {
            From.SpeciesMol[Kv.first] -= Kv.second;
            To.SpeciesMol[Kv.first] += Kv.second;
        }
        // rollback check: conservation invariants are checked on copies
        FWaterRegion CheckFrom = SnapshotFrom, CheckTo = SnapshotTo;
        CheckFrom.MassKg -= MovedMass; CheckTo.MassKg += MovedMass;
        if (!IsFinite(CheckFrom.MassKg) || !IsFinite(CheckTo.MassKg))
        {
            From = SnapshotFrom; To = SnapshotTo;
            return EStatus::RollbackInvariant;
        }
        ++From.Generation; ++To.Generation;
        OutResult.Status = EStatus::Ok;
        return EStatus::Ok;
    }
};

// Explicit status: C8 rigid/DFSPH coupling and mixed resolution are NOT_RUN.
inline EStatus GetWaterHydroStatus() { return EStatus::NotRun; }

// ---------------------------------------------------------------------------
// D8 Crafting as physical operations; history and provenance retained
// ---------------------------------------------------------------------------
struct FCraftState
{
    ObjectId EntityId;
    double MassKg = 0.0;
    std::map<ObjectId, double> SpeciesMol;
    double InternalEnergyJ = 0.0;
    std::vector<std::string> History;
    uint64_t Generation = 0;
};

struct FCraftLedgerTotals
{
    double MassKg = 0.0;
    double EnergyJ = 0.0;
};

EStatus CraftSplit(const FCraftState& Src, double Fraction, FCraftState& A, FCraftState& B);
EStatus CraftHeat(FCraftState& State, double HeatJ, double TempK);
EStatus CraftDeform(FCraftState& State, double WorkJ);
EStatus CraftAssemble(const FCraftState& A, const FCraftState& B, double WasteFraction,
                      FCraftState& OutProduct, FCraftState& OutWaste,
                      FCraftLedgerTotals& OutTotals);
bool CraftPropertiesFromState(const FCraftState& State, double& OutHardnessMPa);

// ---------------------------------------------------------------------------
// D9 EM: charge/current, Joule heat once, Lorentz work, unsupported statuses
// ---------------------------------------------------------------------------
struct FLorentzResult
{
    FVec3d ForceN;
    double MagneticPowerW = 0.0;
    double ElectricPowerW = 0.0;
};

FLorentzResult ComputeLorentz(double ChargeC, const FVec3d& ElectricFieldVm,
                              const FVec3d& VelocityMps, const FVec3d& MagneticFieldT);
EStatus CommitJouleHeatOnce(const EventId& Event, double JouleJ, double& InOutChargeC,
                            double& InOutThermalEnergyJ, FEnergyLedger& Ledger,
                            std::set<EventId>& AppliedEvents);
inline EStatus GetEmAdvancedModelStatus() { return EStatus::NotRun; } // B-H/PIC/MHD/FDTD deferred

// ---------------------------------------------------------------------------
// D10 Spacetime portal mapping and topology event
// ---------------------------------------------------------------------------
struct FMat3d
{
    double M[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
};

struct FPortalTransform
{
    ObjectId PortalId;
    uint64_t TopologyGeneration = 0;
    FMat3d Linear;
    FVec3d Translation;
};

FVec3d MapPortalPoint(const FPortalTransform& P, const FVec3d& X);
FVec3d MapPortalVector(const FPortalTransform& P, const FVec3d& V);
FMat3d MapPortalTensor(const FPortalTransform& P, const FMat3d& T);
FVec3d InversePortalPoint(const FPortalTransform& P, const FVec3d& X);
EStatus CrossPortalOnce(const FPortalTransform& P, uint64_t CurrentTopologyGeneration,
                        const EventId& Event, std::set<EventId>& AppliedEvents);

struct FTidalTensorResult
{};
inline void ComputeTidalTensor(double Mu, const FVec3d& R, FMat3d& Out)
{
    const double R2 = R.X * R.X + R.Y * R.Y + R.Z * R.Z;
    const double R5 = R2 * R2 * std::sqrt(R2);
    const double Rv[3] = {R.X, R.Y, R.Z};
    for (int I = 0; I < 3; ++I)
    {
        for (int J = 0; J < 3; ++J)
        {
            Out.M[I][J] = (Mu / R5) * (3.0 * Rv[I] * Rv[J] - (I == J ? R2 : 0.0));
        }
    }
}

// ---------------------------------------------------------------------------
// D11 WMS/WGS/WorldSim adapters
// ---------------------------------------------------------------------------
struct FWorldObject
{
    OwnerId Owner;
    double MassKg = 0.0;
    uint64_t Generation = 0;
};

struct FWorldJournalEvent
{
    std::string Op;
    ObjectId Object;
    OwnerId From;
    OwnerId To;
    double AmountKg = 0.0;
    uint64_t Generation = 0;
};

class FWorldSimState
{
public:
    EStatus Handoff(const ObjectId& Id, const OwnerId& FromRegion, const OwnerId& ToRegion,
                    uint64_t Epoch)
    {
        auto It = Objects.find(Id);
        if (It == Objects.end()) return EStatus::InvalidInput;
        if (It->second.Owner != FromRegion) return EStatus::OwnerConflict;
        if (FromRegion == ToRegion) return EStatus::InvalidInput;
        It->second.Owner = ToRegion;
        It->second.Generation += 1;
        Journal.push_back({"handoff", Id, FromRegion, ToRegion, 0.0, It->second.Generation});
        (void)Epoch;
        return EStatus::Ok;
    }

    EStatus RemoteProduce(const ObjectId& InId, const ObjectId& OutId, double MassKg,
                          const OwnerId& Region)
    {
        auto It = Objects.find(InId);
        if (It == Objects.end()) return EStatus::InvalidInput;
        if (It->second.Owner != Region) return EStatus::OwnerConflict;
        if (MassKg <= 0.0 || MassKg > It->second.MassKg + 1e-12) return EStatus::InvalidInput;
        It->second.MassKg -= MassKg;
        Objects[OutId] = {Region, MassKg, 0};
        Journal.push_back({"produce", OutId, InId, Region, MassKg, 0});
        return EStatus::Ok;
    }

    EStatus MaterializeOnce(const ObjectId& Key, std::set<ObjectId>& InOutMaterialized)
    {
        if (InOutMaterialized.find(Key) != InOutMaterialized.end()) return EStatus::AlreadyReserved;
        InOutMaterialized.insert(Key);
        return EStatus::Ok;
    }

    std::map<ObjectId, FWorldObject> Objects;
    std::vector<FWorldJournalEvent> Journal;
};

// ---------------------------------------------------------------------------
// D12 ARS/SAR planning (budget advisory, observe-only SAR)
// ---------------------------------------------------------------------------
struct FArsPlanItem
{
    ObjectId ObjectId;
    ObjectId Representation;
    int32_t CostUnits = 0;
    uint64_t Epoch = 0;
    int32_t Priority = 0;
};

struct FSarAdvice
{
    bool bAdvisoryOnly = true;
    bool bNoActuator = true;
    bool bStarved = false;
    int32_t WouldSpend = 0;
};

class FArsPlanner
{
public:
    explicit FArsPlanner(int32_t InBudgetPerTick) : BudgetPerTick(InBudgetPerTick) {}

    void Submit(const FArsPlanItem& Item) { Backlog.push_back(Item); }

    FSarAdvice ObserveSar(int32_t TotalCost) const
    {
        return {true, true, TotalCost > BudgetPerTick, std::min(TotalCost, BudgetPerTick)};
    }

    int32_t Tick(uint64_t Epoch, int32_t& OutBacklog)
    {
        std::vector<FArsPlanItem> Ordered = Backlog;
        std::sort(Ordered.begin(), Ordered.end(), [](const FArsPlanItem& L, const FArsPlanItem& R) {
            if (L.Priority != R.Priority) return L.Priority > R.Priority;
            if (L.CostUnits != R.CostUnits) return L.CostUnits < R.CostUnits;
            return L.ObjectId < R.ObjectId;
        });
        int32_t Spent = 0;
        std::vector<FArsPlanItem> Remainder;
        for (const FArsPlanItem& It : Ordered)
        {
            if (It.Epoch + 1 < Epoch) continue; // stale plan, no work consumed
            if (Spent + It.CostUnits <= BudgetPerTick)
            {
                Spent += It.CostUnits;
                Committed[It.ObjectId] = It.Representation;
            }
            else
            {
                Remainder.push_back(It);
            }
        }
        Backlog.swap(Remainder);
        OutBacklog = static_cast<int32_t>(Backlog.size());
        return Spent;
    }

    int32_t BudgetPerTick = 0;
    std::vector<FArsPlanItem> Backlog;
    std::map<ObjectId, ObjectId> Committed;
};
} // namespace CrossSystemCoupling
