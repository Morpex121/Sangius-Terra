// SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1 Pack 5-7 Gate B native facade.
#pragma once
#include "spf/ThermalSnapshot.h"
#include "spf/Electrostatics.h"
#include <map>
#include <string>
#include <vector>

namespace spf
{
namespace em
{
inline constexpr const char* kStateSchemaVersion = "spf.state.v1";
inline constexpr int kStateMaxJournalEntries = 256;
inline constexpr size_t kStateMaxSnapshotBytes = 65536;
inline constexpr int kStateMaxHistory = 256;
inline constexpr int kStateMaxPlay = 32;

struct StateEnvelope
{
    std::string SchemaVersion = kStateSchemaVersion;
    std::string StateId;
    std::string ModelId;
    long long Revision = 1;
    double SimulationTimeS = 0.0;
    std::string Units = "SI";
    std::string Capability;
    int JournalMaxEntries = kStateMaxJournalEntries;
};
struct TxResult
{
    bool bOk = false;
    std::string StatusCode = "OK";
    std::string Reason;
    bool bIdempotentReplay = false;
    bool bStateChanged = false;
    bool bHasAdmissibleInterval = false;
    double AdmissibleIntervalS = 0.0;
    StateEnvelope Envelope;
    std::string RequestId;
    std::string SnapshotJson;
    std::map<std::string, double> Metrics;
};
struct ThermalSinkView
{
    std::string MaterialId = "Copper";
    double MassKg = 0.2, InitialTemperatureK = 300.0, CumulativeHeatJ = 0.0;
    double ValidMaxK = 1.0e7;
    double TemperatureK = 300.0, InternalEnergyJ = 0.0;
    std::string Phase = "Solid";
};

// ---- Coupled finite discharge-only source + translational reluctance slider ----
struct CoupledE2Protocol
{
    std::string StateId = "coupled";
    double ECapacityJ = 100.0, EAvailableJ = 100.0, VocV = 10.0, RintOhm = 1.0;
    double ImaxA = 10.0, PterminalMaxW = 1000.0;
    double RcoilOhm = 0.0, RloadOhm = 1.0;
    double L0H = 1.0, LqHPerM = 0.1, MassKg = 1.0, Q0 = 0.0, V0 = 0.0, I0 = 0.0;
    double QMin = 0.0, QMax = 1.0, VMax = 100.0;
    double ThermalMassKg = 0.2, ThermalInitialK = 300.0, ThermalValidMaxK = 400.0;
    std::string ThermalCatalogCsv = "Data/Materials/materials.csv";
    int JournalMaxEntries = kStateMaxJournalEntries;
};
struct CoupledJournalEntry { std::string RequestId, PayloadSignature; TxResult Result; };
struct CoupledE2Session
{
    CoupledE2Protocol P;
    StateEnvelope Env;
    double EAvailableJ = 0.0, I = 0.0, V = 0.0, Q = 0.0;
    double WSourceTotalJ = 0.0, QInternalTotalJ = 0.0, QCoilTotalJ = 0.0, QLoadTotalJ = 0.0;
    double ThermalCumulativeHeatJ = 0.0;
    ThermalSinkView Thermal;
    FThermalSession ThermalSession;
    std::vector<CoupledJournalEntry> Journal;
    bool Init(const CoupledE2Protocol& Protocol, EmStatus& St);
    bool Prepare(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision,
        TxResult& OutPrepared, std::string& OutSignature, CoupledE2Session& OutCandidate, bool& OutIsReplay, EmStatus& St) const;
    bool Commit(const std::string& RequestId, const std::string& Signature, CoupledE2Session& Candidate,
        TxResult& OutResult, EmStatus& St);
    bool Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision,
        TxResult& OutResult, EmStatus& St);
    TxResult Pending;
    std::string PendingRequestId, PendingSignature;
    std::string SerializeSnapshot(EmStatus& St) const;
    bool DeserializeSnapshot(const std::string& Json, EmStatus& St);
    bool DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St);
};

// ---- RLC q/i/flux native transaction ----
struct RlcTxProtocol
{
    std::string StateId = "rlc";
    std::string Topology = "rlc";
    double RCoil = 1.0, RLoad = 0.0, LH = 1.0, CF = 1.0, VSource = 1.0, Q0 = 0.0, I0 = 0.0;
    double ThermalMassKg = 0.2, ThermalInitialK = 300.0, ThermalValidMaxK = 400.0;
    std::string ThermalCatalogCsv = "Data/Materials/materials.csv";
    int JournalMaxEntries = kStateMaxJournalEntries;
};
struct RlcTxSession
{
    RlcTxProtocol P; StateEnvelope Env; double T = 0.0, Q = 0.0, I = 0.0;
    double QCoilCumulativeJ = 0.0, WSourceCumulativeJ = 0.0;
    ThermalSinkView Thermal; FThermalSession ThermalSession;
    std::vector<CoupledJournalEntry> Journal;
    bool Init(const RlcTxProtocol& Protocol, EmStatus& St);
    bool Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision, TxResult& OutResult, EmStatus& St);
    std::string SerializeSnapshot(EmStatus& St) const;
    bool DeserializeSnapshot(const std::string& Json, EmStatus& St);
    bool DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St);
};

// ---- Magnetic passive play hysteresis memory native transaction ----
struct MagneticTxProtocol
{
    std::string StateId = "mag";
    double NDemag = 0.0, Chi = 20.0, VolumeM3 = 2e-4;
    std::vector<double> Weights{1.0}, Thresholds{1e3};
    double ThermalMassKg = 0.2, ThermalInitialK = 300.0, ThermalValidMaxK = 400.0;
    std::string ThermalCatalogCsv = "Data/Materials/materials.csv";
    int JournalMaxEntries = kStateMaxJournalEntries;
};
struct MagneticTxSession
{
    MagneticTxProtocol P; StateEnvelope Env; double T = 0.0;
    std::vector<double> History; double HApplied = 0.0;
    double QDissCumulativeJ = 0.0;
    ThermalSinkView Thermal; FThermalSession ThermalSession;
    std::vector<CoupledJournalEntry> Journal;
    bool Init(const MagneticTxProtocol& Protocol, EmStatus& St);
    bool Step(const std::string& RequestId, double HStepAmp, const std::string* ExpectedRevision, TxResult& OutResult, EmStatus& St);
    std::string SerializeSnapshot(EmStatus& St) const;
    bool DeserializeSnapshot(const std::string& Json, EmStatus& St);
    bool DeserializeSnapshot(const std::string& Json, const std::string& CatalogCsvPath, EmStatus& St);
};

// ---- Constant-capacity conduction graph native transaction ----
struct ConductionTxProtocol
{
    std::string StateId = "cond";
    int Cells = 2; std::vector<double> C_JPerK, T0K, TMinK, TMaxK;
    std::vector<std::pair<int,int>> Edges; std::vector<double> G_WPerK;
    int JournalMaxEntries = kStateMaxJournalEntries;
};
struct ConductionTxSession
{
    ConductionTxProtocol P; StateEnvelope Env; double TSim = 0.0;
    std::vector<double> T, U;
    std::vector<CoupledJournalEntry> Journal;
    bool Init(const ConductionTxProtocol& Protocol, EmStatus& St);
    bool Step(const std::string& RequestId, double DurationS, const std::string* ExpectedRevision, TxResult& OutResult, EmStatus& St);
    std::string SerializeSnapshot(EmStatus& St) const;
    bool DeserializeSnapshot(const std::string& Json, EmStatus& St);
};
std::string StateSnapshotChecksum(const std::string& Json);
} // namespace em
} // namespace spf
