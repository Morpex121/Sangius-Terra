#include "spf/Circuits.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <unordered_map>

namespace spf
{
namespace em
{
namespace
{
bool Refuse(EmStatus& OutStatus, const char* Code, const std::string& Message)
{
    OutStatus.bOk = false;
    OutStatus.Code = Code;
    OutStatus.Message = Message;
    return false;
}

bool Ok(EmStatus& OutStatus)
{
    OutStatus.bOk = true;
    OutStatus.Code = "OK";
    OutStatus.Message.clear();
    return true;
}

bool ValidResistanceDomain(double R, EmStatus& OutStatus)
{
    if (!IsFiniteNumber(R)) return Refuse(OutStatus, "REFUSED_NONFINITE", "resistance must be finite");
    if (R < kCircuitResistanceMinOhm || R > kCircuitResistanceMaxOhm)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "resistance outside declared numeric domain");
    return true;
}

struct DisjointSet
{
    std::vector<int> P;
    explicit DisjointSet(std::size_t N) : P(N) { for (std::size_t I = 0; I < N; ++I) P[I] = static_cast<int>(I); }
    int Find(int X) { return P[X] == X ? X : P[X] = Find(P[X]); }
    void Unite(int A, int B) { A = Find(A); B = Find(B); if (A != B) P[B] = A; }
};
} // namespace

bool ConductorResistance(double ResistivityOhmM, double LengthM, double AreaM2,
    double& OutResistanceOhm, EmStatus& OutStatus)
{
    OutResistanceOhm = 0.0;
    if (!IsFiniteNumber(ResistivityOhmM) || !IsFiniteNumber(LengthM) || !IsFiniteNumber(AreaM2))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "resistivity/length/area must be finite");
    if (ResistivityOhmM <= 0.0 || LengthM <= 0.0 || AreaM2 <= 0.0)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "resistivity, length and area must be > 0");
    const double R = ResistivityOhmM * LengthM / AreaM2;
    if (!IsFiniteNumber(R)) return Refuse(OutStatus, "REFUSED_NONFINITE", "resistance overflowed");
    if (!ValidResistanceDomain(R, OutStatus)) return false;
    OutResistanceOhm = R;
    return Ok(OutStatus);
}

bool LinearResistanceAtTemperature(double RhoRefOhmM, double LengthM, double AreaM2,
    double AlphaPerK, double TRefK, double TemperatureK, double ValidMinK, double ValidMaxK,
    double& OutResistanceOhm, EmStatus& OutStatus)
{
    OutResistanceOhm = 0.0;
    if (!IsFiniteNumber(RhoRefOhmM) || !IsFiniteNumber(LengthM) || !IsFiniteNumber(AreaM2) ||
        !IsFiniteNumber(AlphaPerK) || !IsFiniteNumber(TRefK) || !IsFiniteNumber(TemperatureK) ||
        !IsFiniteNumber(ValidMinK) || !IsFiniteNumber(ValidMaxK))
        return Refuse(OutStatus, "REFUSED_NONFINITE", "temperature/resistance arguments must be finite");
    if (ValidMinK > ValidMaxK)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "valid temperature range min > max");
    if (TemperatureK < ValidMinK || TemperatureK > ValidMaxK)
        return Refuse(OutStatus, "REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE", "temperature outside explicit material fixture range");
    if (RhoRefOhmM <= 0.0 || LengthM <= 0.0 || AreaM2 <= 0.0)
        return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "rho_ref, length and area must be > 0");
    const double Factor = 1.0 + AlphaPerK * (TemperatureK - TRefK);
    if (Factor <= 0.0) return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "linear R(T) factor nonpositive");
    const double R = RhoRefOhmM * LengthM / AreaM2 * Factor;
    if (!IsFiniteNumber(R)) return Refuse(OutStatus, "REFUSED_NONFINITE", "resistance overflowed");
    if (!ValidResistanceDomain(R, OutStatus)) return false;
    OutResistanceOhm = R;
    return Ok(OutStatus);
}

bool SolveDcCircuit(const Circuit& CircuitIn, CircuitSolution& OutSolution, EmStatus& OutStatus)
{
    OutSolution = CircuitSolution{};
    if (CircuitIn.Revision < 1)
        return Refuse(OutStatus, "REFUSED_INVALID_TOPOLOGY", "revision must be >= 1");
    if (CircuitIn.Nodes.empty() || CircuitIn.Elements.empty())
        return Refuse(OutStatus, "REFUSED_INVALID_TOPOLOGY", "circuit requires nodes and elements");
    if (CircuitIn.Nodes.size() > kCircuitMaxNodes || CircuitIn.Elements.size() > kCircuitMaxElements)
        return Refuse(OutStatus, "REFUSED_BUDGET_EXCEEDED", "circuit size exceeds node/element budget");

    std::map<std::string, int> NodeIndex;
    for (std::size_t I = 0; I < CircuitIn.Nodes.size(); ++I)
    {
        const std::string& N = CircuitIn.Nodes[I];
        if (N.empty() || NodeIndex.count(N))
            return Refuse(OutStatus, "REFUSED_INVALID_TOPOLOGY", "node IDs must be unique nonempty strings");
        NodeIndex[N] = static_cast<int>(I);
    }
    const int NodeCount = static_cast<int>(CircuitIn.Nodes.size());
    std::vector<int> NodeUse(NodeCount, 0);
    std::set<std::string> ElementIds;
    for (const CircuitElement& E : CircuitIn.Elements)
    {
        if (E.Id.empty() || !ElementIds.insert(E.Id).second)
            return Refuse(OutStatus, "REFUSED_INVALID_SOURCE_ID", "element IDs must be unique nonempty strings");
        if (!NodeIndex.count(E.NodeA) || !NodeIndex.count(E.NodeB))
            return Refuse(OutStatus, "REFUSED_UNKNOWN_NODE", "element references unknown node");
        if (E.NodeA == E.NodeB)
            return Refuse(OutStatus, "REFUSED_INVALID_ELEMENT", "element endpoints must be distinct");
        ++NodeUse[NodeIndex[E.NodeA]];
        ++NodeUse[NodeIndex[E.NodeB]];
        if (!IsFiniteNumber(E.Value))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "element value must be finite");
        if (E.Type == ECircuitElementType::Resistor)
        {
            if (E.Value <= 0.0 || E.Value < kCircuitResistanceMinOhm || E.Value > kCircuitResistanceMaxOhm)
                return Refuse(OutStatus, "REFUSED_NUMERIC_DOMAIN", "resistor must satisfy 0 < R within numeric domain");
        }
    }
    for (int U : NodeUse)
        if (U == 0) return Refuse(OutStatus, "REFUSED_UNUSED_NODE", "every node must be used by at least one element");

    // Connected components from all two-terminal elements.
    DisjointSet Dsu(NodeCount);
    for (const CircuitElement& E : CircuitIn.Elements)
        Dsu.Unite(NodeIndex[E.NodeA], NodeIndex[E.NodeB]);
    std::map<int, std::vector<int>> Components;
    for (int I = 0; I < NodeCount; ++I) Components[Dsu.Find(I)].push_back(I);

    // Validate ground/reference configuration: exactly one per component.
    std::map<int, int> GroundByComponent;
    if (!CircuitIn.GroundNodes.empty())
    {
        std::set<std::string> SeenGround;
        for (const std::string& G : CircuitIn.GroundNodes)
        {
            if (!NodeIndex.count(G) || !SeenGround.insert(G).second)
                return Refuse(OutStatus, "REFUSED_INVALID_REFERENCE_CONFIGURATION",
                    "ground nodes must be unique known nodes");
            const int Comp = Dsu.Find(NodeIndex[G]);
            if (GroundByComponent.count(Comp))
                return Refuse(OutStatus, "REFUSED_INVALID_REFERENCE_CONFIGURATION",
                    "more than one ground node in an independent component");
            GroundByComponent[Comp] = NodeIndex[G];
        }
        for (const auto& KV : Components)
        {
            if (!GroundByComponent.count(KV.first))
            {
                // Auto-reference only if user omitted all grounds; explicit list must cover every component.
                return Refuse(OutStatus, "REFUSED_INVALID_REFERENCE_CONFIGURATION",
                    "explicit ground_nodes must contain exactly one reference per component");
            }
        }
    }
    else
    {
        for (const auto& KV : Components)
        {
            int Best = KV.second.front();
            for (int Idx : KV.second)
                if (CircuitIn.Nodes[Idx] < CircuitIn.Nodes[Best]) Best = Idx;
            GroundByComponent[KV.first] = Best;
        }
    }
    std::vector<std::string> GroundsUsed;
    for (const auto& KV : Components)
    {
        const int G = GroundByComponent[KV.first];
        GroundsUsed.push_back(CircuitIn.Nodes[G]);
    }
    std::sort(GroundsUsed.begin(), GroundsUsed.end());
    std::vector<bool> IsGround(NodeCount, false);
    for (const auto& KV : GroundByComponent) IsGround[KV.second] = true;

    // Detect ideal voltage-source subgraph cycles (inconsistent or redundant/singular).
    struct VEdge { int A; int B; double V; };
    std::vector<VEdge> VEdges;
    std::vector<std::vector<std::pair<int, int>>> VAdj(NodeCount);
    double MaxAbsV = 0.0;
    for (const CircuitElement& E : CircuitIn.Elements)
    {
        if (E.Type == ECircuitElementType::VoltageSource)
        {
            const int Idx = static_cast<int>(VEdges.size());
            VEdges.push_back(VEdge{NodeIndex[E.NodeA], NodeIndex[E.NodeB], E.Value});
            VAdj[NodeIndex[E.NodeA]].push_back({NodeIndex[E.NodeB], Idx});
            VAdj[NodeIndex[E.NodeB]].push_back({NodeIndex[E.NodeA], Idx});
            MaxAbsV = std::max(MaxAbsV, std::abs(E.Value));
        }
    }
    const double VTol = 1.0e-9 * std::max(1.0, MaxAbsV);
    std::vector<bool> VP(NodeCount, false);
    std::vector<double> VPot(NodeCount, 0.0);
    std::vector<bool> VVisited(VEdges.size(), false);
    bool bInconsistentLoop = false;
    bool bRedundantLoop = false;
    for (int Start = 0; Start < NodeCount; ++Start)
    {
        if (VP[Start] || VAdj[Start].empty()) continue;
        VP[Start] = true;
        VPot[Start] = 0.0;
        std::vector<int> Stack{Start};
        while (!Stack.empty())
        {
            const int U = Stack.back();
            Stack.pop_back();
            for (const auto& EB : VAdj[U])
            {
                const int V = EB.first;
                const int EIdx = EB.second;
                if (VVisited[EIdx]) continue;
                VVisited[EIdx] = true;
                const VEdge& E = VEdges[EIdx];
                double Expected;
                if (U == E.A && V == E.B) Expected = VPot[U] - E.V;
                else if (U == E.B && V == E.A) Expected = VPot[U] + E.V;
                else { bInconsistentLoop = true; continue; }
                if (!VP[V])
                {
                    VP[V] = true;
                    VPot[V] = Expected;
                    Stack.push_back(V);
                }
                else
                {
                    if (std::abs(VPot[V] - Expected) > VTol) bInconsistentLoop = true;
                    else bRedundantLoop = true;
                }
            }
        }
    }
    if (bInconsistentLoop)
        return Refuse(OutStatus, "REFUSED_CONTRADICTORY_IDEAL_SOURCES",
            "ideal voltage-source loop violates KVL");
    if (bRedundantLoop)
        return Refuse(OutStatus, "REFUSED_SINGULAR_IDEAL_SOURCE_LOOP",
            "redundant ideal voltage-source loop has indeterminate branch current");

    // Build MNA unknowns: non-ground node voltages + voltage source branch currents.
    std::vector<int> NodeCol(NodeCount, -1);
    int NUnknown = 0;
    for (int I = 0; I < NodeCount; ++I)
        if (!IsGround[I]) NodeCol[I] = NUnknown++;
    const int NonGroundCount = NUnknown;
    for (const CircuitElement& E : CircuitIn.Elements)
    {
        if (E.Type == ECircuitElementType::VoltageSource)
            ++NUnknown;
    }
    const int N = NUnknown;
    if (N <= 0)
        return Refuse(OutStatus, "REFUSED_INVALID_TOPOLOGY", "circuit has no unknown equations");
    std::vector<std::vector<double>> A(static_cast<std::size_t>(N), std::vector<double>(static_cast<std::size_t>(N + 1), 0.0));

    // Stamp resistors, current sources, voltage sources.
    int VSourceOrdinal = 0;
    for (std::size_t EIdx = 0; EIdx < CircuitIn.Elements.size(); ++EIdx)
    {
        const CircuitElement& E = CircuitIn.Elements[EIdx];
        const int IA = NodeIndex[E.NodeA];
        const int IB = NodeIndex[E.NodeB];
        const int CA = NodeCol[IA];
        const int CB = NodeCol[IB];
        if (E.Type == ECircuitElementType::Resistor)
        {
            const double G = 1.0 / E.Value;
            if (CA >= 0) A[CA][CA] += G;
            if (CB >= 0) A[CB][CB] += G;
            if (CA >= 0 && CB >= 0)
            {
                A[CA][CB] -= G;
                A[CB][CA] -= G;
            }
        }
        else if (E.Type == ECircuitElementType::CurrentSource)
        {
            // Inject +I into NodeA, -I into NodeB.
            if (CA >= 0) A[CA][N] += E.Value;
            if (CB >= 0) A[CB][N] -= E.Value;
        }
        else
        {
            const int BranchCol = NonGroundCount + VSourceOrdinal;
            const int Row = NonGroundCount + VSourceOrdinal;
            if (CA >= 0) A[CA][BranchCol] += 1.0;
            if (CB >= 0) A[CB][BranchCol] -= 1.0;
            if (CA >= 0) A[Row][CA] += 1.0;
            if (CB >= 0) A[Row][CB] -= 1.0;
            A[Row][N] = E.Value;
            ++VSourceOrdinal;
        }
    }

    double MaxAbsA = 0.0;
    double MaxAbsRhs = 0.0;
    for (int R = 0; R < N; ++R)
    {
        MaxAbsRhs = std::max(MaxAbsRhs, std::abs(A[R][N]));
        for (int C = 0; C < N; ++C) MaxAbsA = std::max(MaxAbsA, std::abs(A[R][C]));
    }
    const double PivotTol = kCircuitSingularPivotRelTol * std::max(1.0, MaxAbsA);
    auto Original = A;
    // Gaussian elimination with partial pivoting, tracking rank.
    int Row = 0;
    for (int Col = 0; Col < N && Row < N; ++Col)
    {
        int PivotRow = Row;
        double Best = std::abs(A[Row][Col]);
        for (int R = Row + 1; R < N; ++R)
        {
            const double V = std::abs(A[R][Col]);
            if (V > Best) { Best = V; PivotRow = R; }
        }
        if (Best <= PivotTol) continue;
        if (PivotRow != Row) std::swap(A[Row], A[PivotRow]);
        const double Piv = A[Row][Col];
        for (int R = Row + 1; R < N; ++R)
        {
            const double Factor = A[R][Col] / Piv;
            if (Factor == 0.0) continue;
            for (int C = Col; C <= N; ++C) A[R][C] -= Factor * A[Row][C];
        }
        ++Row;
    }
    const int Rank = Row;
    if (Rank < N)
    {
        bool bInconsistent = false;
        const double RhsTol = kCircuitRhsConsistencyTol * std::max(1.0, MaxAbsRhs);
        for (int R = Rank; R < N; ++R)
        {
            double MaxCoef = 0.0;
            for (int C = 0; C < N; ++C) MaxCoef = std::max(MaxCoef, std::abs(A[R][C]));
            if (MaxCoef <= PivotTol && std::abs(A[R][N]) > RhsTol) bInconsistent = true;
        }
        if (bInconsistent)
            return Refuse(OutStatus, "REFUSED_CONTRADICTORY_IDEAL_SOURCES",
                "singular system with inconsistent constraints (open current source or conflicting ideal sources)");
        return Refuse(OutStatus, "REFUSED_SINGULAR_NETWORK", "MNA matrix is singular/floating network");
    }
    // Back substitution (rank == N; columns pivot may not be diagonal order if skipped none).
    // With rank == N all columns had pivots in increasing order Row==Col.
    std::vector<double> X(static_cast<std::size_t>(N), 0.0);
    for (int R = N - 1; R >= 0; --R)
    {
        double Sum = A[R][N];
        for (int C = R + 1; C < N; ++C) Sum -= A[R][C] * X[C];
        X[R] = Sum / A[R][R];
        if (!IsFiniteNumber(X[R]))
            return Refuse(OutStatus, "REFUSED_NONFINITE", "solution overflowed finite range");
    }
    // Verify linear residual.
    double SolverRes = 0.0;
    for (int R = 0; R < N; ++R)
    {
        double Sum = 0.0;
        for (int C = 0; C < N; ++C) Sum += Original[R][C] * X[C];
        SolverRes = std::max(SolverRes, std::abs(Sum - Original[R][N]));
    }

    OutSolution.Revision = CircuitIn.Revision;
    OutSolution.UnknownCount = N;
    OutSolution.Rank = Rank;
    OutSolution.GroundNodesUsed = GroundsUsed;
    std::vector<double> NodeV(NodeCount, 0.0);
    for (int I = 0; I < NodeCount; ++I)
    {
        NodeV[I] = IsGround[I] ? 0.0 : X[NodeCol[I]];
        OutSolution.NodeVoltagesV[CircuitIn.Nodes[I]] = NodeV[I];
    }
    double LoadP = 0.0;
    double SourceP = 0.0;
    // First compute resistor/current sources and branch currents.
    VSourceOrdinal = 0;
    for (std::size_t EIdx = 0; EIdx < CircuitIn.Elements.size(); ++EIdx)
    {
        const CircuitElement& E = CircuitIn.Elements[EIdx];
        const double Va = NodeV[NodeIndex[E.NodeA]];
        const double Vb = NodeV[NodeIndex[E.NodeB]];
        if (E.Type == ECircuitElementType::Resistor)
        {
            const double I = (Va - Vb) / E.Value;
            const double P = I * I * E.Value;
            OutSolution.ResistorCurrentsA[E.Id] = I;
            OutSolution.ResistorPowersW[E.Id] = P;
            LoadP += P;
        }
        else if (E.Type == ECircuitElementType::VoltageSource)
        {
            const double Ibranch = X[NonGroundCount + VSourceOrdinal++];
            const double Pdel = -E.Value * Ibranch;
            OutSolution.VoltageSourceCurrentsA[E.Id] = Ibranch;
            OutSolution.VoltageSourcePowersW[E.Id] = Pdel;
            SourceP += Pdel;
        }
        else
        {
            const double Pdel = (Va - Vb) * E.Value;
            OutSolution.CurrentSourceCurrentsA[E.Id] = E.Value;
            OutSolution.CurrentSourcePowersW[E.Id] = Pdel;
            SourceP += Pdel;
        }
    }
    // KCL residuals per non-ground node.
    double MaxKcl = 0.0;
    for (int I = 0; I < NodeCount; ++I)
    {
        if (IsGround[I]) continue;
        double Leaving = 0.0;
        double Injection = 0.0;
        for (std::size_t EIdx = 0; EIdx < CircuitIn.Elements.size(); ++EIdx)
        {
            const CircuitElement& E = CircuitIn.Elements[EIdx];
            const int IA = NodeIndex[E.NodeA];
            const int IB = NodeIndex[E.NodeB];
            if (E.Type == ECircuitElementType::Resistor)
            {
                const double Ir = OutSolution.ResistorCurrentsA[E.Id];
                if (IA == I) Leaving += Ir;
                if (IB == I) Leaving -= Ir;
            }
            else if (E.Type == ECircuitElementType::VoltageSource)
            {
                const double Ibranch = OutSolution.VoltageSourceCurrentsA[E.Id];
                if (IA == I) Leaving += Ibranch;
                if (IB == I) Leaving -= Ibranch;
            }
            else
            {
                if (IA == I) Injection += E.Value;
                if (IB == I) Injection -= E.Value;
            }
        }
        MaxKcl = std::max(MaxKcl, std::abs(Leaving - Injection));
    }
    double MaxKvl = 0.0;
    for (const CircuitElement& E : CircuitIn.Elements)
    {
        if (E.Type != ECircuitElementType::VoltageSource) continue;
        const double Va = NodeV[NodeIndex[E.NodeA]];
        const double Vb = NodeV[NodeIndex[E.NodeB]];
        MaxKvl = std::max(MaxKvl, std::abs((Va - Vb) - E.Value));
    }
    const double PowerRes = std::abs(SourceP - LoadP);
    const double PowerTol = kCircuitPowerBalanceAbsTolW + kCircuitPowerBalanceRelTol * std::max(1.0, LoadP);
    OutSolution.LoadDissipationW = LoadP;
    OutSolution.SourcePowerTotalDeliveredW = SourceP;
    OutSolution.PowerBalanceResidualW = PowerRes;
    OutSolution.MaxKclResidualA = MaxKcl;
    OutSolution.MaxKvlResidualV = MaxKvl;
    OutSolution.SolverResidualMax = SolverRes;
    if (!IsFiniteNumber(LoadP) || !IsFiniteNumber(SourceP) || !IsFiniteNumber(SolverRes))
    {
        OutSolution = CircuitSolution{};
        return Refuse(OutStatus, "REFUSED_NONFINITE", "solution power/residual overflowed");
    }
    if (MaxKcl > kCircuitKclResidualAbsTolA || MaxKvl > kCircuitKvlResidualAbsTolV ||
        PowerRes > PowerTol || SolverRes > 1.0e-7 * std::max(1.0, std::max(MaxAbsRhs, MaxAbsA)))
    {
        OutSolution = CircuitSolution{};
        return Refuse(OutStatus, "REFUSED_NUMERICAL_RESIDUAL", "KCL/KVL/power/solver residual exceeds tolerance");
    }
    OutSolution.bOk = true;
    OutSolution.StatusCode = "OK";
    return Ok(OutStatus);
}
} // namespace em
} // namespace spf
