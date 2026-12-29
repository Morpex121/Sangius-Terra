// SPF standalone C++ CLI vertical slice: thermal material state experiment.
// The physical calculation is the adapted Sangius Terra MaterialProfile algorithm;
// this file only parses arguments and emits structured JSON.
#include "spf/MaterialCsv.h"
#include "spf/PropertyFunctions.h"
#include "spf/RepresentationMapping.h"
#include "spf/ThermalMaterial.h"
#include "spf/ThermalSnapshot.h"
#include "spf/Version.h"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string Escape(const std::string& S)
{
    std::ostringstream O;
    for (unsigned char C : S)
    {
        switch (C)
        {
        case '"': O << "\\\""; break;
        case '\\': O << "\\\\"; break;
        case '\b': O << "\\b"; break;
        case '\f': O << "\\f"; break;
        case '\n': O << "\\n"; break;
        case '\r': O << "\\r"; break;
        case '\t': O << "\\t"; break;
        default:
            if (C < 0x20) O << "\\u" << std::hex << std::setw(4) << std::setfill('0') << int(C) << std::dec;
            else O << char(C);
        }
    }
    return O.str();
}

std::string Quote(const std::string& S) { return "\"" + Escape(S) + "\""; }

std::string Num(double V, int Precision = 9)
{
    if (!std::isfinite(V)) return "null";
    std::ostringstream O;
    O << std::setprecision(Precision) << V;
    return O.str();
}

std::string DefaultCatalogPath()
{
    namespace fs = std::filesystem;
    const fs::path Candidates[] = {
        fs::path("Data/Materials/materials.csv"),
        fs::path("../Data/Materials/materials.csv"),
        fs::path("../../Data/Materials/materials.csv"),
        fs::path("Core/../Data/Materials/materials.csv")
    };
    for (const fs::path& P : Candidates)
    {
        std::error_code Ec;
        if (fs::exists(P, Ec)) return fs::absolute(P).string();
    }
    return "Data/Materials/materials.csv";
}

std::string DefaultFunctionsPath()
{
    namespace fs = std::filesystem;
    const fs::path Candidates[] = {
        fs::path("Data/MaterialFunctions/property_functions.json"),
        fs::path("../Data/MaterialFunctions/property_functions.json"),
        fs::path("../../Data/MaterialFunctions/property_functions.json")
    };
    for (const fs::path& P : Candidates)
    {
        std::error_code Ec;
        if (fs::exists(P, Ec)) return fs::absolute(P).string();
    }
    return "Data/MaterialFunctions/property_functions.json";
}

void PrintWarnings(const spf::FMaterialProfile& Profile)
{
    std::cout << "[";
    for (size_t I = 0; I < Profile.Warnings.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << Quote(Profile.Warnings[I]);
    }
    std::cout << "]";
}

void PrintState(float TemperatureK, spf::EMaterialPhase Phase, float SolidFraction,
    float InternalEnergyJ, float MassKg)
{
    std::cout << "{"
              << "\"temperature_K\":" << Num(TemperatureK) << ","
              << "\"temperature_unit\":\"K\","
              << "\"phase\":" << Quote(spf::PhaseName(Phase)) << ","
              << "\"solid_fraction\":" << Num(SolidFraction) << ","
              << "\"internal_energy_J\":" << Num(InternalEnergyJ) << ","
              << "\"enthalpy_J_per_kg\":" << Num(InternalEnergyJ / std::max(MassKg, spf::SPF_SMALL_NUMBER))
              << "}";
}

void PrintError(const std::string& Code, const std::string& Message)
{
    std::cout << "{\"status\":\"ERROR\",\"error\":{\"code\":" << Quote(Code)
              << ",\"message\":" << Quote(Message) << "}}\n";
}

void PrintProfile(const spf::FMaterialProfile& P)
{
    std::cout << "{"
              << "\"density_kg_m3\":" << Num(P.Density_kgm3) << ","
              << "\"cp_solid_J_per_kgK\":" << Num(P.GetSpecificHeatForPhase(spf::EMaterialPhase::Solid)) << ","
              << "\"cp_liquid_J_per_kgK\":" << Num(P.GetSpecificHeatForPhase(spf::EMaterialPhase::Liquid)) << ","
              << "\"cp_gas_J_per_kgK\":" << Num(P.GetSpecificHeatForPhase(spf::EMaterialPhase::Gas)) << ","
              << "\"t_melt_K\":" << Num(P.MeltingPoint_K) << ","
              << "\"t_boil_K\":" << Num(P.BoilingPoint_K) << ","
              << "\"latent_fusion_J_per_kg\":" << Num(P.LatentHeatFusion_JPerKg) << ","
              << "\"latent_vaporization_J_per_kg\":" << Num(P.LatentHeatVaporization_JPerKg) << ","
              << "\"kth_W_per_mK\":" << Num(P.ThermalConductivity_WmK) << ","
              << "\"decomposes_instead_of_melting\":" << (P.bDecomposesInsteadOfMelting ? "true" : "false")
              << "}";
}

struct Args
{
    std::string Command;
    std::string Material;
    std::string Csv;
    std::string Function;
    std::string Property;
    std::string Unit;
    std::string Functions;
    std::string Snapshot;
    bool bReplay = false;
    std::map<std::string, std::string> State;
    double Mass = 0.0;
    double T0 = 0.0;
    double Heat = 0.0;
    bool HasMass = false;
    bool HasT0 = false;
    bool HasHeat = false;
};

bool ParseFiniteDouble(const char* V, double& Out)
{
    errno = 0;
    char* End = nullptr;
    const double Value = std::strtod(V, &End);
    if (End == V || *End != '\0' || errno == ERANGE || !std::isfinite(Value))
    {
        return false;
    }
    Out = Value;
    return true;
}

bool ParseArgs(int argc, char** argv, Args& Out, std::string& Error)
{
    if (argc < 2) { Error = "missing command"; return false; }
    Out.Command = argv[1];
    for (int I = 2; I < argc; ++I)
    {
        const std::string A = argv[I];
        auto Need = [&](const char* Name) -> const char*
        {
            if (I + 1 >= argc) { Error = std::string("missing value for ") + Name; return nullptr; }
            return argv[++I];
        };
        if (A == "--material") { const char* V = Need("--material"); if (!V) return false; Out.Material = V; }
        else if (A == "--csv") { const char* V = Need("--csv"); if (!V) return false; Out.Csv = V; }
        else if (A == "--mass") { const char* V = Need("--mass"); if (!V) return false; if (!ParseFiniteDouble(V, Out.Mass)) { Error = "invalid numeric value for --mass"; return false; } Out.HasMass = true; }
        else if (A == "--t0") { const char* V = Need("--t0"); if (!V) return false; if (!ParseFiniteDouble(V, Out.T0)) { Error = "invalid numeric value for --t0"; return false; } Out.HasT0 = true; }
        else if (A == "--heat") { const char* V = Need("--heat"); if (!V) return false; if (!ParseFiniteDouble(V, Out.Heat)) { Error = "invalid numeric value for --heat"; return false; } Out.HasHeat = true; }
        else if (A == "--function") { const char* V = Need("--function"); if (!V) return false; Out.Function = V; }
        else if (A == "--property") { const char* V = Need("--property"); if (!V) return false; Out.Property = V; }
        else if (A == "--unit") { const char* V = Need("--unit"); if (!V) return false; Out.Unit = V; }
        else if (A == "--functions") { const char* V = Need("--functions"); if (!V) return false; Out.Functions = V; }
        else if (A == "--snapshot") { const char* V = Need("--snapshot"); if (!V) return false; Out.Snapshot = V; }
        else if (A == "--replay") { Out.bReplay = true; }
        else if (A == "--state")
        {
            const char* V = Need("--state");
            if (!V) return false;
            std::stringstream Ss(V);
            std::string Pair;
            while (std::getline(Ss, Pair, ','))
            {
                const size_t Eq = Pair.find('=');
                if (Eq == std::string::npos || Eq == 0)
                {
                    Error = "invalid --state (expected key=value[,key=value]): " + Pair;
                    return false;
                }
                Out.State[Pair.substr(0, Eq)] = Pair.substr(Eq + 1);
            }
        }
        else { Error = "unknown argument: " + A; return false; }
    }
    if (Out.Csv.empty()) Out.Csv = DefaultCatalogPath();
    if (Out.Functions.empty()) Out.Functions = DefaultFunctionsPath();
    return true;
}

int RunExperiment(const Args& A)
{
    if (A.Material.empty()) { PrintError("INVALID_INPUT", "--material is required"); return 2; }
    if (!A.HasMass || !A.HasT0 || !A.HasHeat)
    {
        PrintError("INVALID_INPUT", "--mass, --t0 and --heat are required");
        return 2;
    }
    if (!std::isfinite(A.Heat))
    {
        PrintError("INVALID_INPUT", "heat_energy_J must be finite");
        return 2;
    }
    if (!std::isfinite(static_cast<float>(A.Heat)))
    {
        PrintError("NUMERIC_OVERFLOW", "input is outside finite float32 solver range");
        return 2;
    }
    spf::FThermalSession Session;
    spf::FThermalOpStatus Status;
    if (!spf::InitializeThermalSession(A.Csv, A.Material, A.Mass, A.T0, Session, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    spf::FThermalStateView Before, After;
    spf::FThermalLedgerView Ledger;
    if (!spf::ApplyThermalEnergy(Session, A.Heat, Before, After, Ledger, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    const bool PhaseChanged = Before.Phase != After.Phase;
    const bool SolidFractionChanged = std::abs(After.SolidFraction - Before.SolidFraction) > 1.0e-6f;

    std::cout << std::setprecision(9);
    std::cout << "{"
              << "\"status\":\"OK\","
              << "\"operation\":\"apply_thermal_energy\","
              << "\"algorithm\":\"adapted_material_profile_enthalpy\","
              << "\"provenance\":{"
              << "\"spf_version\":" << Quote(spf::Version) << ","
              << "\"source_commit\":" << Quote(spf::SourceCommit) << ","
              << "\"source_path\":" << Quote("Game/Source/Game/Materials/MaterialProfile.cpp") << ","
              << "\"catalog_source_path\":" << Quote(spf::SourcePath) << ","
              << "\"catalog_path_used\":" << Quote(A.Csv) << ","
              << "\"catalog_row\":" << Session.Record.SourceLine
              << "},"
              << "\"material\":{"
              << "\"id\":" << Quote(Session.Record.Id) << ","
              << "\"name\":" << Quote(Session.Record.Name) << ","
              << "\"category\":" << Quote(Session.Record.Category) << ","
              << "\"phystype\":" << Quote(Session.Record.PhysicalType) << ","
              << "\"flags\":" << Quote(Session.Record.Flags)
              << "},"
              << "\"profile\":"; PrintProfile(Session.Profile);
    std::cout << ",\"warnings\":"; PrintWarnings(Session.Profile);
    std::cout << ",\"inputs\":{"
              << "\"mass_kg\":" << Num(A.Mass) << ","
              << "\"initial_temperature_K\":" << Num(A.T0) << ","
              << "\"heat_energy_J\":" << Num(A.Heat)
              << "},"
              << "\"state_before\":"; PrintState(Before.TemperatureK, Before.Phase, Before.SolidFraction, Before.InternalEnergyJ, Session.MassKg);
    std::cout << ",\"state_after\":"; PrintState(After.TemperatureK, After.Phase, After.SolidFraction, After.InternalEnergyJ, Session.MassKg);
    std::cout << ",\"electric_charge_C\":0,"
              << "\"energy_balance\":{"
              << "\"internal_energy_before_J\":" << Num(Ledger.InternalEnergyBeforeJ, 15) << ","
              << "\"requested_heat_J\":" << Num(Ledger.RequestedHeatJ, 15) << ","
              << "\"applied_heat_J\":" << Num(Ledger.AppliedHeatJ, 15) << ","
              << "\"internal_energy_after_J\":" << Num(Ledger.InternalEnergyAfterJ, 15) << ","
              << "\"residual_J\":" << Num(Ledger.ResidualJ, 15) << ","
              << "\"applied_residual_J\":" << Num(Ledger.AppliedResidualJ, 15) << ","
              << "\"requested_residual_J\":" << Num(Ledger.RequestedResidualJ, 15) << ","
              << "\"clamped_heat_J\":" << Num(Ledger.ClampedHeatJ, 15) << ","
              << "\"energy_conserved\":" << (Ledger.bEnergyConserved ? "true" : "false") << ","
              << "\"requested_energy_conserved\":" << (Ledger.bRequestedEnergyConserved ? "true" : "false") << ","
              << "\"clamped\":" << (Ledger.bClamped ? "true" : "false") << ","
              << "\"ledger_status\":" << Quote(Ledger.LedgerStatus) << ","
              << "\"signed_energy_input_J\":" << Num(Ledger.SignedEnergyInputJ, 15) << ","
              << "\"unapplied_energy_J\":" << Num(Ledger.UnappliedEnergyJ, 15) << ","
              << "\"rejected_energy_J\":" << Num(Ledger.RejectedEnergyJ, 15) << ","
              << "\"rejection_reason\":" << Quote(Ledger.RejectionReason)
              << "},"
              << "\"transition\":{"
              << "\"phase_changed\":" << (PhaseChanged ? "true" : "false") << ","
              << "\"solid_fraction_changed\":" << (SolidFractionChanged ? "true" : "false") << ","
              << "\"crossed_phase_boundary\":" << ((PhaseChanged || SolidFractionChanged) ? "true" : "false")
              << "},"
              << "\"units\":{"
              << "\"mass\":\"kg\",\"temperature\":\"K\",\"energy\":\"J\","
              << "\"density\":\"kg/m^3\",\"specific_heat\":\"J/(kg*K)\","
              << "\"latent_heat\":\"J/kg\",\"conductivity\":\"W/(m*K)\""
              << "}"
              << "}\n";
    return 0;
}

uint32_t FloatBits(float V)
{
    uint32_t U = 0;
    std::memcpy(&U, &V, sizeof(U));
    return U;
}

std::string Hex32(uint32_t V)
{
    std::ostringstream O;
    O << std::hex << std::setw(8) << std::setfill('0') << V;
    return O.str();
}

std::string Hex64(uint64_t V)
{
    std::ostringstream O;
    O << std::hex << std::setw(16) << std::setfill('0') << V;
    return O.str();
}

uint64_t Fnv1a64(const std::string& Text)
{
    uint64_t Hash = 14695981039346656037ULL;
    for (unsigned char C : Text)
    {
        Hash ^= static_cast<uint64_t>(C);
        Hash *= 1099511628211ULL;
    }
    return Hash;
}

std::string SnapshotCanonical(
    const spf::MaterialRecord& Rec, float Mass, float T0, float RequestedHeat,
    float EnergyBefore, float TBefore, spf::EMaterialPhase PhaseBefore, float SolidBefore,
    float AppliedHeat, float EnergyAfter, float TAfter, spf::EMaterialPhase PhaseAfter, float SolidAfter)
{
    std::ostringstream C;
    C << "spf-thermal-snapshot-v1"
      << ";model=lumped_material_state"
      << ";material=" << Rec.Id
      << ";row=" << Rec.SourceLine
      << ";solver=adapted_material_profile_enthalpy"
      << ";solver_version=" << spf::Version
      << ";source_commit=" << spf::SourceCommit
      << ";mass=" << Hex32(FloatBits(Mass))
      << ";t0=" << Hex32(FloatBits(T0))
      << ";heat=" << Hex32(FloatBits(RequestedHeat))
      << ";t_before=" << Hex32(FloatBits(TBefore))
      << ";e_before=" << Hex32(FloatBits(EnergyBefore))
      << ";phase_before=" << static_cast<int>(PhaseBefore)
      << ";solid_before=" << Hex32(FloatBits(SolidBefore))
      << ";applied=" << Hex32(FloatBits(AppliedHeat))
      << ";t_after=" << Hex32(FloatBits(TAfter))
      << ";e_after=" << Hex32(FloatBits(EnergyAfter))
      << ";phase_after=" << static_cast<int>(PhaseAfter)
      << ";solid_after=" << Hex32(FloatBits(SolidAfter));
    return C.str();
}

int RunSnapshot(const Args& A)
{
    spf::FThermalSnapshotView Snapshot;
    spf::FThermalOpStatus Status;
    if (!spf::BuildThermalSnapshot(A.Csv, A.Material, A.Mass, A.T0, A.Heat, Snapshot, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    std::cout << spf::SerializeThermalSnapshotResponse(Snapshot);
    return 0;
}

int RunSnapshotRestore(const Args& A)
{
    if (A.Snapshot.empty()) { PrintError("INVALID_INPUT", "--snapshot is required"); return 2; }
    std::ifstream In(A.Snapshot, std::ios::binary);
    if (!In) { PrintError("INVALID_INPUT", "cannot open snapshot file: " + A.Snapshot); return 2; }
    std::ostringstream Buf;
    Buf << In.rdbuf();
    spf::FThermalSnapshotView Snapshot;
    spf::FThermalOpStatus Status;
    if (!spf::ParseThermalSnapshotJson(Buf.str(), Snapshot, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    spf::FThermalSession Session;
    if (!spf::RestoreThermalSession(A.Csv, Snapshot, Session, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    spf::FThermalStateView RestoredState;
    if (!spf::ReadThermalState(Session, RestoredState, Status))
    {
        PrintError(Status.ErrorCode, Status.ErrorMessage);
        return 2;
    }
    spf::FThermalSnapshotView Replay;
    bool bReplayOk = false;
    if (A.bReplay)
    {
        if (!spf::ReplayThermalSnapshot(A.Csv, Snapshot, Replay, Status))
        {
            PrintError(Status.ErrorCode, Status.ErrorMessage);
            return 2;
        }
        bReplayOk = true;
    }
    spf::FThermalStateView StepBefore, StepAfter;
    spf::FThermalLedgerView StepLedger;
    bool bApplied = false;
    if (A.HasHeat)
    {
        if (!spf::ApplyThermalEnergy(Session, A.Heat, StepBefore, StepAfter, StepLedger, Status))
        {
            PrintError(Status.ErrorCode, Status.ErrorMessage);
            return 2;
        }
        bApplied = true;
    }
    spf::FThermalStateView FinalState;
    spf::ReadThermalState(Session, FinalState, Status);
    std::cout << std::setprecision(9);
    std::cout << "{"
              << "\"status\":\"OK\","
              << "\"operation\":\"thermal_snapshot_restore\","
              << "\"snapshot_file\":" << Quote(A.Snapshot) << ","
              << "\"checksum_verified\":true,"
              << "\"revision_verified\":true,"
              << "\"material\":" << Quote(Session.Record.Id) << ","
              << "\"material_revision\":{\"catalog_row\":" << Session.Revision.CatalogRow
              << ",\"source_commit\":" << Quote(Session.Revision.SourceCommit)
              << ",\"revision_id\":" << Quote(Session.Revision.RevisionId) << "},"
              << "\"restored_state\":"; PrintState(RestoredState.TemperatureK, RestoredState.Phase, RestoredState.SolidFraction, RestoredState.InternalEnergyJ, Session.MassKg);
    std::cout << ",\"final_state\":"; PrintState(FinalState.TemperatureK, FinalState.Phase, FinalState.SolidFraction, FinalState.InternalEnergyJ, Session.MassKg);
    std::cout << ",\"applied_step\":";
    if (bApplied)
    {
        std::cout << "{\"requested_heat_J\":" << Num(StepLedger.RequestedHeatJ)
                  << ",\"applied_heat_J\":" << Num(StepLedger.AppliedHeatJ)
                  << ",\"unapplied_energy_J\":" << Num(StepLedger.UnappliedEnergyJ)
                  << ",\"rejected_energy_J\":" << Num(StepLedger.RejectedEnergyJ)
                  << ",\"residual_J\":" << Num(StepLedger.ResidualJ)
                  << ",\"applied_residual_J\":" << Num(StepLedger.AppliedResidualJ)
                  << ",\"energy_conserved\":" << (StepLedger.bEnergyConserved ? "true" : "false")
                  << ",\"requested_energy_conserved\":" << (StepLedger.bRequestedEnergyConserved ? "true" : "false")
                  << ",\"clamped\":" << (StepLedger.bClamped ? "true" : "false")
                  << ",\"ledger_status\":" << Quote(StepLedger.LedgerStatus)
                  << ",\"rejection_reason\":" << Quote(StepLedger.RejectionReason)
                  << "}";
    }
    else std::cout << "null";
    std::cout << ",\"replay\":";
    if (bReplayOk)
    {
        std::cout << "{\"verified\":true,\"checksum\":" << Quote(Replay.ChecksumValue)
                  << ",\"state_after\":"; PrintState(Replay.After.TemperatureK, Replay.After.Phase, Replay.After.SolidFraction, Replay.After.InternalEnergyJ, Session.MassKg);
        std::cout << "}";
    }
    else std::cout << "null";
    std::cout << "}\n";
    return 0;
}

int RunProperty(const Args& A)
{
    if (A.Material.empty()) { PrintError("INVALID_INPUT", "--material is required"); return 2; }
    if (A.Function.empty() && A.Property.empty())
    {
        PrintError("INVALID_INPUT", "--function or --property is required");
        return 2;
    }
    spf::FPropertyResult Result;
    std::string Err;
    if (!A.Function.empty())
    {
        spf::PropertyExtension Extension;
        if (!Extension.Load(A.Functions, Err)) { PrintError("INVALID_INPUT", Err); return 2; }
        spf::FPropertyRequest Request;
        Request.MaterialId = A.Material;
        Request.FunctionId = A.Function;
        Request.State = A.State;
        if (!Extension.Evaluate(A.Csv, Request, Result, Err)) { PrintError("INVALID_INPUT", Err); return 2; }
    }
    else
    {
        spf::PropertyExtension Extension;
        if (!Extension.EvaluateImplicitConstant(A.Csv, A.Material, A.Property, A.Unit, A.State, Result, Err))
        {
            PrintError("INVALID_INPUT", Err);
            return 2;
        }
    }
    std::cout << std::setprecision(12);
    std::cout << "{"
              << "\"status\":" << Quote(Result.Status) << ","
              << "\"function_id\":" << Quote(Result.FunctionId) << ","
              << "\"material_id\":" << Quote(Result.MaterialId) << ","
              << "\"property\":" << Quote(Result.Property) << ","
              << "\"kind\":" << Quote(Result.Kind) << ","
              << "\"unit\":" << Quote(Result.Unit) << ","
              << "\"value\":" << (Result.bHasValue ? Num(Result.Value, 12) : "null") << ","
              << "\"has_value\":" << (Result.bHasValue ? "true" : "false") << ","
              << "\"validity\":{"
              << "\"in_range\":" << ((!Result.bOutOfRange) ? "true" : "false") << ","
              << "\"clamped\":" << (Result.bClamped ? "true" : "false") << ","
              << "\"out_of_range\":" << (Result.bOutOfRange ? "true" : "false")
              << "},"
              << "\"extrapolation_policy\":" << Quote(Result.ExtrapolationPolicy) << ","
              << "\"interpolation_policy\":" << Quote(Result.InterpolationPolicy) << ","
              << "\"weighting\":" << Quote(Result.Weighting) << ","
              << "\"uncertainty\":" << Quote(Result.Uncertainty) << ","
              << "\"provenance\":{\"source\":" << Quote(Result.ProvenanceSource) << "},"
              << "\"extension\":{\"schema_version\":" << Quote(Result.SchemaVersion)
              << ",\"extension_version\":" << Quote(Result.ExtensionVersion) << "},"
              << "\"error\":";
    if (Result.ErrorCode.empty())
    {
        std::cout << "null";
    }
    else
    {
        std::cout << "{\"code\":" << Quote(Result.ErrorCode)
                  << ",\"message\":" << Quote(Result.ErrorMessage) << "}";
    }
    std::cout << ",\"warnings\":[";
    for (size_t I = 0; I < Result.Warnings.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << Quote(Result.Warnings[I]);
    }
    std::cout << "],\"input_state\":{";
    bool First = true;
    for (const auto& KV : A.State)
    {
        if (!First) std::cout << ",";
        First = false;
        std::cout << Quote(KV.first) << ":" << Quote(KV.second);
    }
    std::cout << "}}\n";
    return 0;
}

int RunInspect(const Args& A)
{
    if (A.Material.empty()) { PrintError("INVALID_INPUT", "--material is required"); return 2; }
    spf::MaterialRecord Rec;
    std::string Err;
    if (!spf::LoadMaterialById(A.Csv, A.Material, Rec, Err)) { PrintError("MATERIAL_OR_CATALOG_ERROR", Err); return 2; }
    const spf::FMaterialProfile P = spf::BuildProfileFromRecord(Rec);
    std::cout << "{\"status\":\"OK\",\"material\":{\"id\":" << Quote(Rec.Id)
              << ",\"name\":" << Quote(Rec.Name) << ",\"category\":" << Quote(Rec.Category)
              << ",\"phystype\":" << Quote(Rec.PhysicalType) << ",\"flags\":" << Quote(Rec.Flags)
              << ",\"catalog_row\":" << Rec.SourceLine << "},\"profile\":"; PrintProfile(P);
    std::cout << ",\"warnings\":"; PrintWarnings(P);
    std::cout << "}\n";
    return 0;
}

void PrintCells(const std::vector<spf::CellCoord>& Cells)
{
    std::cout << "[";
    for (size_t I = 0; I < Cells.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << "[" << Cells[I].X << "," << Cells[I].Y << "]";
    }
    std::cout << "]";
}

int RunRepresentation(const Args&)
{
    const spf::FPrototypeReport Report = spf::RunRepresentationPrototypeScenarios();
    std::cout << "{\"status\":\"OK\","
              << "\"operation\":\"representation_mapping_prototype\","
              << "\"prototype_status\":\"PROTOTYPED_ISOLATED_CPP\","
              << "\"algorithm\":\"independent_policy_controller_no_ue_chaos_dependency\","
              << "\"provenance\":{\"spf_version\":" << Quote(spf::Version)
              << ",\"source_commit\":" << Quote(spf::SourceCommit) << "},"
              << "\"scope_note\":\"Policy/control prototype only; not a physics solver and not UE/Chaos runtime verification. Chaos collider-swap wake remains engine-level risk.\","
              << "\"passed\":" << (Report.bPassed ? "true" : "false") << ","
              << "\"checks\":[";
    for (size_t I = 0; I < Report.Checks.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << "{\"name\":" << Quote(Report.Checks[I].Name)
                  << ",\"pass\":" << (Report.Checks[I].bPass ? "true" : "false")
                  << ",\"detail\":" << Quote(Report.Checks[I].Detail) << "}";
    }
    std::cout << "],\"metrics\":{"
              << "\"benchmark_residency_us_per_tick\":" << Num(Report.BenchmarkResidencyUsPerTick)
              << ",\"benchmark_residency_ticks\":" << Report.BenchmarkResidencyTicks
              << ",\"benchmark_dirty_work_us_per_call\":" << Num(Report.BenchmarkDirtyWorkUsPerCall)
              << ",\"benchmark_dirty_persistent_cells\":" << Report.BenchmarkDirtyCells
              << ",\"peak_observed_support_chunks\":" << Report.PeakObservedSupportChunks
              << ",\"max_support_limit\":" << Report.MaxSupportLimit
              << ",\"visual_change_collider_mutations\":" << Report.VisualChangeColliderMutations
              << ",\"predictive_preloads_created\":" << Report.PredictivePreloadsCreated
              << ",\"predictive_preloads_used\":" << Report.PredictivePreloadsUsed
              << ",\"persistent_reentry_hash_stable\":" << Report.PersistentReentryHashStable
              << ",\"dirty_cells_recomputed_single_tick\":" << Report.DirtyCellsRecomputedSingleTick
              << ",\"dirty_cells_recomputed_second_tick\":" << Report.DirtyCellsRecomputedSecondTick
              << ",\"over_budget_required_count\":" << Report.OverBudgetRequiredCount
              << "},"
              << "\"example_plan\":{"
              << "\"config\":{"
              << "\"cell_size_cm\":" << Num(Report.ExampleCellSizeCm)
              << ",\"visual_radius_cm\":" << Num(Report.ExampleVisualRadiusCm)
              << ",\"required_radius_cm\":" << Num(Report.ExampleRequiredRadiusCm)
              << ",\"collision_prepare_seconds\":" << Num(Report.ExampleCollisionPrepareSeconds)
              << ",\"safety_margin_cm\":" << Num(Report.ExampleSafetyMarginCm)
              << ",\"focus_cm\":[" << Num(Report.ExampleFocusXcm) << "," << Num(Report.ExampleFocusYcm) << "]"
              << ",\"body_position_cm\":[" << Num(Report.ExampleBodyXcm) << "," << Num(Report.ExampleBodyYcm) << "]"
              << ",\"body_velocity_cm_s\":[" << Num(Report.ExampleBodyVxCmS) << "," << Num(Report.ExampleBodyVyCmS) << "]"
              << ",\"body_radius_cm\":" << Num(Report.ExampleBodyRadiusCm)
              << "},"
              << "\"required\":"; PrintCells(Report.ExampleRequired);
    std::cout << ",\"predictive\":"; PrintCells(Report.ExamplePredictive);
    std::cout << ",\"visual\":"; PrintCells(Report.ExampleVisual);
    std::cout << "},\"notes\":[";
    for (size_t I = 0; I < Report.Notes.size(); ++I)
    {
        if (I) std::cout << ",";
        std::cout << Quote(Report.Notes[I]);
    }
    std::cout << "]}\n";
    return 0;
}

int RunSelftest(const Args& A)
{
    int Passed = 0;
    int Failed = 0;
    auto Check = [&](const char* Name, bool Ok)
    {
        if (Ok) ++Passed; else ++Failed;
        std::cout << "{\"name\":" << Quote(Name) << ",\"pass\":" << (Ok ? "true" : "false") << "}";
    };
    std::cout << "{\"status\":\"";
    std::ostringstream Body;
    auto Saved = std::cout.rdbuf(Body.rdbuf());
    bool First = true;
    auto Emit = [&](const char* Name, bool Ok)
    {
        if (!First) std::cout << ",";
        First = false;
        Check(Name, Ok);
    };

    spf::MaterialRecord Water;
    std::string Err;
    bool LoadOk = spf::LoadMaterialById(A.Csv, "Water", Water, Err);
    bool EnergyOk = false;
    bool PlateauOk = false;
    bool ReversibleOk = false;
    if (LoadOk)
    {
        spf::FMaterialProfile P = spf::BuildProfileFromRecord(Water);
        P.Temperature_K = 300.f;
        P.AddHeatEnergy(0.f, 1.f);
        P.AddHeatEnergy(42170.f, 1.f);
        EnergyOk = std::abs(P.Temperature_K - 310.f) < 0.05f && P.Phase == spf::EMaterialPhase::Liquid && P.InternalEnergy_J > 0.f;

        spf::FMaterialProfile Q = spf::BuildProfileFromRecord(Water);
        Q.Temperature_K = 270.f;
        Q.AddHeatEnergy(0.f, 1.f);
        const float E0 = Q.InternalEnergy_J;
        Q.AddHeatEnergy(10000.f, 1.f);
        PlateauOk = std::abs(Q.Temperature_K - 273.f) < 0.01f && Q.SolidFraction > 0.f && Q.SolidFraction < 1.f && Q.InternalEnergy_J > E0;

        spf::FMaterialProfile R = spf::BuildProfileFromRecord(Water);
        R.Temperature_K = 300.f;
        R.AddHeatEnergy(0.f, 1.f);
        const float R0 = R.InternalEnergy_J;
        const float FreezeOut = 4217.f * (300.f - 273.f) + 350016.f + 2217.f * 10.f;
        R.AddHeatEnergy(-FreezeOut, 1.f);
        const bool Frozen = R.Phase == spf::EMaterialPhase::Solid && std::abs(R.Temperature_K - 263.f) < 0.05f;
        R.AddHeatEnergy(FreezeOut, 1.f);
        ReversibleOk = Frozen && R.Phase == spf::EMaterialPhase::Liquid
            && std::abs(R.Temperature_K - 300.f) < 0.05f
            && std::abs(R.InternalEnergy_J - R0) <= 1.0e-4f * std::max(std::abs(R0), 1.f);
    }
    Emit("catalog_water_loaded", LoadOk);
    Emit("water_single_phase_300K_plus_42170J_to_310K", EnergyOk);
    Emit("water_fusion_plateau_270K_plus_10000J", PlateauOk);
    Emit("water_freeze_melt_reversible", ReversibleOk);
    std::cout.rdbuf(Saved);
    std::cout << (Failed == 0 ? "OK" : "FAIL") << "\",\"passed\":" << Passed
              << ",\"failed\":" << Failed << ",\"tests\":[" << Body.str() << "]}\n";
    return Failed == 0 ? 0 : 1;
}
}

int main(int argc, char** argv)
{
    Args A;
    std::string Err;
    if (!ParseArgs(argc, argv, A, Err))
    {
        PrintError("INVALID_INPUT", Err);
        return 2;
    }
    if (A.Command == "experiment") return RunExperiment(A);
    if (A.Command == "snapshot") return RunSnapshot(A);
    if (A.Command == "snapshot-restore") return RunSnapshotRestore(A);
    if (A.Command == "property") return RunProperty(A);
    if (A.Command == "inspect") return RunInspect(A);
    if (A.Command == "selftest") return RunSelftest(A);
    if (A.Command == "representation") return RunRepresentation(A);
    PrintError("UNKNOWN_COMMAND", "supported commands: experiment, snapshot, snapshot-restore, inspect, selftest, representation, property");
    return 2;
}
