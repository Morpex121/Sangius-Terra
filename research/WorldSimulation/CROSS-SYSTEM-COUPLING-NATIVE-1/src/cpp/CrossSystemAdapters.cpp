// CROSS-SYSTEM-COUPLING-NATIVE-1 — D6..D12 adapter implementations.
// C++17, standard library only, no UE headers. Compiled status: NOT_RUN.
#include "CrossSystemAdapters.h"

namespace CrossSystemCoupling
{
namespace
{
FVec3d Add(const FVec3d& A, const FVec3d& B) { return {A.X + B.X, A.Y + B.Y, A.Z + B.Z}; }
FVec3d Sub(const FVec3d& A, const FVec3d& B) { return {A.X - B.X, A.Y - B.Y, A.Z - B.Z}; }
FVec3d Scale(const FVec3d& A, double S) { return {A.X * S, A.Y * S, A.Z * S}; }
double Dot(const FVec3d& A, const FVec3d& B) { return A.X * B.X + A.Y * B.Y + A.Z * B.Z; }
FVec3d Cross(const FVec3d& A, const FVec3d& B)
{
    return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
}
} // namespace

EStatus SolvePointContactOnce(const FPointContactInput& In, FPointContactOutput& Out)
{
    if (!IsFinite(In.NormalAtoB) || !IsFinite(In.LeverArmA) || !IsFinite(In.LeverArmB)
        || !IsFinite(In.A.VelocityMps) || !IsFinite(In.B.VelocityMps)
        || !IsFinite(In.A.OmegaRadS) || !IsFinite(In.B.OmegaRadS))
        return EStatus::NonFinite;
    if (In.Event.empty() || In.A.MassKg <= 0.0 || In.B.MassKg <= 0.0
        || In.A.InertiaScalarKgM2 <= 0.0 || In.B.InertiaScalarKgM2 <= 0.0)
        return EStatus::InvalidInput;
    if (In.Restitution < 0.0 || In.Restitution > 1.0) return EStatus::InvalidInput;
    const FVec3d VA = Add(In.A.VelocityMps, Cross(In.A.OmegaRadS, In.LeverArmA));
    const FVec3d VB = Add(In.B.VelocityMps, Cross(In.B.OmegaRadS, In.LeverArmB));
    const double Closing = Dot(Sub(VA, VB), In.NormalAtoB);
    const FVec3d RnA = Cross(In.LeverArmA, In.NormalAtoB);
    const FVec3d RnB = Cross(In.LeverArmB, In.NormalAtoB);
    const double K = In.A.InvMass + In.B.InvMass
        + Dot(RnA, RnA) / In.A.InertiaScalarKgM2
        + Dot(RnB, RnB) / In.B.InertiaScalarKgM2;
    if (!(K > 0.0) || !IsFinite(K)) return EStatus::InvalidInput;
    const double J = Closing > 0.0 ? (1.0 + In.Restitution) * Closing / K : 0.0;
    const FVec3d JVec = Scale(In.NormalAtoB, J);
    const FVec3d P_A = Scale(In.A.VelocityMps, In.A.MassKg);
    const FVec3d P_B = Scale(In.B.VelocityMps, In.B.MassKg);
    const FVec3d L_A = Scale(In.A.OmegaRadS, In.A.InertiaScalarKgM2);
    const FVec3d L_B = Scale(In.B.OmegaRadS, In.B.InertiaScalarKgM2);
    const FVec3d NEWP_A = Sub(P_A, JVec);
    const FVec3d NEWP_B = Add(P_B, JVec);
    const FVec3d NEWL_A = Sub(L_A, Cross(In.LeverArmA, JVec));
    const FVec3d NEWL_B = Add(L_B, Cross(In.LeverArmB, JVec));
    Out.NewVelA = Scale(NEWP_A, 1.0 / In.A.MassKg);
    Out.NewVelB = Scale(NEWP_B, 1.0 / In.B.MassKg);
    Out.NewOmegaA = Scale(NEWL_A, 1.0 / In.A.InertiaScalarKgM2);
    Out.NewOmegaB = Scale(NEWL_B, 1.0 / In.B.InertiaScalarKgM2);
    Out.TotalMomentum = Add(NEWP_A, NEWP_B);
    Out.TotalAngularMomentumAboutOrigin = Add(Add(NEWL_A, NEWL_B),
        Add(Cross(In.A.PositionM, NEWP_A), Cross(In.B.PositionM, NEWP_B)));
    (void)P_A; (void)P_B; (void)L_A; (void)L_B;
    Out.ImpulseN = J;
    Out.ImpulseVecN = JVec;
    Out.bAppliedOnce = true;
    Out.Status = EStatus::Ok;
    return EStatus::Ok;
}

EStatus ProposeFracture(const EventId& Event, const ObjectId& ParentId,
                        uint64_t ParentGeneration, const std::vector<ObjectId>& FragmentKeys,
                        FFractureProposal& OutProposal)
{
    if (Event.empty() || !IsValidId(ParentId) || FragmentKeys.empty()) return EStatus::InvalidInput;
    OutProposal.Event = Event;
    OutProposal.ParentId = ParentId;
    OutProposal.ParentGeneration = ParentGeneration;
    OutProposal.Fragments.clear();
    std::vector<ObjectId> Sorted = FragmentKeys;
    std::sort(Sorted.begin(), Sorted.end());
    for (const ObjectId& Key : Sorted)
    {
        if (!IsValidId(Key)) return EStatus::InvalidInput;
        std::string Seed = ParentId + "|" + std::to_string(ParentGeneration) + "|" + Key;
        const uint64_t H = Fnv1a64(Seed);
        std::string Id = "frag_" + std::to_string(H);
        OutProposal.Fragments.push_back({Id, ParentGeneration + 1, 0, 1});
    }
    return EStatus::Ok;
}

EStatus CommitFracture(const FFractureProposal& Proposal, uint64_t CurrentGeneration,
                       std::map<ObjectId, uint64_t>& InOutTopologyGenerations,
                       FFractureCommit& OutCommit)
{
    if (Proposal.Fragments.empty()) return EStatus::InvalidInput;
    if (CurrentGeneration != Proposal.ParentGeneration) return EStatus::StaleGeneration;
    for (const FIdGeneration& F : Proposal.Fragments)
    {
        if (F.Id.empty()) return EStatus::InvalidInput; // missing fragment id refused
    }
    std::set<ObjectId> Ids;
    for (const FIdGeneration& F : Proposal.Fragments)
    {
        if (!Ids.insert(F.Id).second) return EStatus::InvalidInput;
        InOutTopologyGenerations[F.Id] = F.Generation;
    }
    OutCommit.bCommitted = true;
    OutCommit.NewTopologyGeneration = Proposal.ParentGeneration + 1;
    return EStatus::Ok;
}

EStatus CraftSplit(const FCraftState& Src, double Fraction, FCraftState& A, FCraftState& B)
{
    if (!(Fraction > 0.0 && Fraction < 1.0) || !IsFinite(Src.MassKg)) return EStatus::InvalidInput;
    B = Src; A = Src;
    B.MassKg = Src.MassKg * Fraction;
    A.MassKg = Src.MassKg - B.MassKg;
    for (auto& Kv : B.SpeciesMol) Kv.second *= Fraction;
    for (const auto& Kv : Src.SpeciesMol) A.SpeciesMol[Kv.first] = Kv.second - B.SpeciesMol[Kv.first];
    B.History.push_back("split"); A.History.push_back("split");
    B.Generation += 1; A.Generation += 1;
    return EStatus::Ok;
}

EStatus CraftHeat(FCraftState& State, double HeatJ, double TempK)
{
    if (!IsFinite(HeatJ) || !IsFinite(TempK) || HeatJ < 0.0 || TempK < 0.0) return EStatus::InvalidInput;
    State.InternalEnergyJ += HeatJ;
    State.History.push_back("heat:" + std::to_string(HeatJ));
    State.Generation += 1;
    return EStatus::Ok;
}

EStatus CraftDeform(FCraftState& State, double WorkJ)
{
    if (!IsFinite(WorkJ) || WorkJ < 0.0) return EStatus::InvalidInput;
    State.InternalEnergyJ += WorkJ;
    State.History.push_back("deform:" + std::to_string(WorkJ));
    State.Generation += 1;
    return EStatus::Ok;
}

EStatus CraftAssemble(const FCraftState& A, const FCraftState& B, double WasteFraction,
                      FCraftState& OutProduct, FCraftState& OutWaste,
                      FCraftLedgerTotals& OutTotals)
{
    if (!(WasteFraction >= 0.0 && WasteFraction < 1.0) || A.MassKg <= 0.0 || B.MassKg <= 0.0)
        return EStatus::InvalidInput;
    const double TotalMass = A.MassKg + B.MassKg;
    const double WasteMass = TotalMass * WasteFraction;
    OutProduct = A;
    OutWaste = A;
    OutWaste.EntityId = A.EntityId + ":waste";
    OutProduct.MassKg = TotalMass - WasteMass;
    OutWaste.MassKg = WasteMass;
    OutProduct.SpeciesMol.clear(); OutWaste.SpeciesMol.clear();
    std::set<ObjectId> Keys;
    for (const auto& Kv : A.SpeciesMol) Keys.insert(Kv.first);
    for (const auto& Kv : B.SpeciesMol) Keys.insert(Kv.first);
    for (const ObjectId& Key : Keys)
    {
        const double AV = A.SpeciesMol.count(Key) ? A.SpeciesMol.at(Key) : 0.0;
        const double BV = B.SpeciesMol.count(Key) ? B.SpeciesMol.at(Key) : 0.0;
        const double Tot = AV + BV;
        OutWaste.SpeciesMol[Key] = Tot * WasteFraction;
        OutProduct.SpeciesMol[Key] = Tot - OutWaste.SpeciesMol[Key];
    }
    const double TotalE = A.InternalEnergyJ + B.InternalEnergyJ;
    OutWaste.InternalEnergyJ = TotalE * WasteFraction;
    OutProduct.InternalEnergyJ = TotalE - OutWaste.InternalEnergyJ;
    OutProduct.History = A.History;
    OutProduct.History.insert(OutProduct.History.end(), B.History.begin(), B.History.end());
    OutProduct.History.push_back("assemble");
    OutTotals.MassKg = TotalMass;
    OutTotals.EnergyJ = TotalE;
    return EStatus::Ok;
}

bool CraftPropertiesFromState(const FCraftState& State, double& OutHardnessMPa)
{
    if (State.MassKg <= 0.0) return false;
    const double Carbon = State.SpeciesMol.count("C") ? State.SpeciesMol.at("C") : 0.0;
    const double Fraction = Carbon / State.MassKg;
    OutHardnessMPa = 100.0 + 300.0 * Fraction + 0.002 * (State.InternalEnergyJ / State.MassKg);
    return IsFinite(OutHardnessMPa);
}

FLorentzResult ComputeLorentz(double ChargeC, const FVec3d& E, const FVec3d& V, const FVec3d& B)
{
    const FVec3d MagneticPart = Cross(V, B);
    FLorentzResult Out;
    Out.ForceN = Scale(Add(E, MagneticPart), ChargeC);
    Out.MagneticPowerW = Dot(Scale(MagneticPart, ChargeC), V);
    Out.ElectricPowerW = Dot(Scale(E, ChargeC), V);
    return Out;
}

EStatus CommitJouleHeatOnce(const EventId& Event, double JouleJ, double& InOutChargeC,
                            double& InOutThermalEnergyJ, FEnergyLedger& Ledger,
                            std::set<EventId>& AppliedEvents)
{
    if (Event.empty() || !IsFinite(JouleJ)) return EStatus::InvalidInput;
    if (AppliedEvents.find(Event) != AppliedEvents.end()) return EStatus::Ok; // idempotent
    if (JouleJ < 0.0) return EStatus::InvalidInput;
    AppliedEvents.insert(Event);
    InOutThermalEnergyJ += JouleJ;
    const EStatus S = Ledger.AddPairedTransfer(EEnergyCategory::Thermal, JouleJ,
                                               "resistor", "thermal_state", Event);
    (void)InOutChargeC;
    return S;
}

FVec3d MapPortalPoint(const FPortalTransform& P, const FVec3d& X)
{
    const FVec3d V = {P.Linear.M[0][0] * X.X + P.Linear.M[0][1] * X.Y + P.Linear.M[0][2] * X.Z,
                      P.Linear.M[1][0] * X.X + P.Linear.M[1][1] * X.Y + P.Linear.M[1][2] * X.Z,
                      P.Linear.M[2][0] * X.X + P.Linear.M[2][1] * X.Y + P.Linear.M[2][2] * X.Z};
    return Add(V, P.Translation);
}

FVec3d MapPortalVector(const FPortalTransform& P, const FVec3d& V)
{
    return {P.Linear.M[0][0] * V.X + P.Linear.M[0][1] * V.Y + P.Linear.M[0][2] * V.Z,
            P.Linear.M[1][0] * V.X + P.Linear.M[1][1] * V.Y + P.Linear.M[1][2] * V.Z,
            P.Linear.M[2][0] * V.X + P.Linear.M[2][1] * V.Y + P.Linear.M[2][2] * V.Z};
}

FMat3d MapPortalTensor(const FPortalTransform& P, const FMat3d& T)
{
    FMat3d Out;
    for (int I = 0; I < 3; ++I)
    {
        for (int J = 0; J < 3; ++J)
        {
            double Sum = 0.0;
            for (int K = 0; K < 3; ++K)
            {
                for (int L = 0; L < 3; ++L)
                {
                    Sum += P.Linear.M[I][K] * T.M[K][L] * P.Linear.M[J][L];
                }
            }
            Out.M[I][J] = Sum;
        }
    }
    return Out;
}

FVec3d InversePortalPoint(const FPortalTransform& P, const FVec3d& X)
{
    // Orthogonal inverse (fixture); non-orthogonal transforms must declare the
    // external work/energy transform before production use.
    const FVec3d D = Sub(X, P.Translation);
    return {P.Linear.M[0][0] * D.X + P.Linear.M[1][0] * D.Y + P.Linear.M[2][0] * D.Z,
            P.Linear.M[0][1] * D.X + P.Linear.M[1][1] * D.Y + P.Linear.M[2][1] * D.Z,
            P.Linear.M[0][2] * D.X + P.Linear.M[1][2] * D.Y + P.Linear.M[2][2] * D.Z};
}

EStatus CrossPortalOnce(const FPortalTransform& P, uint64_t CurrentTopologyGeneration,
                        const EventId& Event, std::set<EventId>& AppliedEvents)
{
    if (P.TopologyGeneration != CurrentTopologyGeneration) return EStatus::StaleGeneration;
    if (Event.empty()) return EStatus::InvalidInput;
    if (AppliedEvents.find(Event) != AppliedEvents.end()) return EStatus::InvalidInput; // duplicate
    AppliedEvents.insert(Event);
    return EStatus::Ok;
}
} // namespace CrossSystemCoupling
