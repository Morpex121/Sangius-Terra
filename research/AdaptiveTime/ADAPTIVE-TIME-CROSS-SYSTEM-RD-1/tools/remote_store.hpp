// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: offline snapshot / Active-Remote migration
// surrogate inspired by WMS lifecycle + ZoneSaveGame version/checksum rules.
// Not a UE persistence implementation; used for E7 and mutation tests.
#pragma once
#include "grid_stepper.hpp"
#include <map>

namespace AdaptiveTimeRD
{
enum RemoteMutation : uint32_t
{
    RmMutNone = 0,
    RmMutAcceptStaleGeneration = 1u << 0,
    RmMutAliasSnapshot = 1u << 1,
    RmMutAcceptBadVersion = 1u << 2,
    RmMutIgnoreChecksum = 1u << 3,
    RmMutDropPendingOnRestore = 1u << 4
};

struct GridSnapshot
{
    int Id = 0;
    long long Generation = 0;
    int Version = 1;
    int N = 0, Fields = 1;
    double Dx = 1.0, DtBase = 1.0;
    bool bPeriodic = false;
    long long Tick = 0;
    FieldArray U, Pending;
    std::vector<int> Level;
    uint64_t Checksum = 0;

    StateHash HashState() const
    {
        StateHash H;
        H.MixInt(Id); H.MixInt(Generation); H.MixInt(Tick); H.MixInt(N); H.MixInt(Fields);
        H.MixDouble(Dx); H.MixDouble(DtBase);
        H.MixInt(bPeriodic ? 1 : 0);
        for (int F = 0; F < Fields; ++F)
        {
            H.MixVec(U[F]);
            H.MixVec(Pending[F]);
        }
        H.MixVec(std::vector<double>(Level.begin(), Level.end()));
        return H;
    }
    uint64_t ComputeChecksum() const
    {
        StateHash H = HashState();
        H.MixInt(Version);
        return H.H;
    }
    bool Aliased = false; // mutation flag: snapshot vectors point at live state
};

inline GridSnapshot CaptureSnapshot(const GridStepper& S, int Id, long long Gen, uint32_t Mut = RmMutNone)
{
    GridSnapshot Sn;
    Sn.Id = Id; Sn.Generation = Gen; Sn.Version = 1;
    Sn.N = S.N; Sn.Fields = S.Fields; Sn.Dx = S.Dx; Sn.DtBase = S.DtBase;
    Sn.bPeriodic = S.bPeriodic; Sn.Tick = S.Tick; Sn.Level = S.Level;
    if (Mut & RmMutAliasSnapshot)
    {
        // MUTATION: no copy; storing shallow references is modelled by copying
        // once then letting the mutation helper overwrite the snapshot on live
        // change (see MutateAliasAfterCapture).
        Sn.Aliased = true;
    }
    for (int F = 0; F < 4; ++F)
    {
        Sn.U[F] = S.U[F];
        Sn.Pending[F] = S.Pending[F];
    }
    Sn.Checksum = Sn.ComputeChecksum();
    return Sn;
}

inline void SerializeSnapshotLE(const GridSnapshot& Sn, std::vector<uint8_t>& Out)
{
    Out.clear();
    auto Put = [&](const void* P, size_t N) { const uint8_t* B = static_cast<const uint8_t*>(P); Out.insert(Out.end(), B, B + N); };
    auto PutI = [&](int64_t V) { Put(&V, sizeof(V)); };
    auto PutD = [&](double V) { Put(&V, sizeof(V)); };
    const uint32_t Magic = 0x52445441u; // "ATDR"
    Put(&Magic, sizeof(Magic));
    PutI(Sn.Version); PutI(Sn.Id); PutI(Sn.Generation); PutI(Sn.Tick);
    PutI(Sn.N); PutI(Sn.Fields); PutD(Sn.Dx); PutD(Sn.DtBase); PutI(Sn.bPeriodic ? 1 : 0);
    PutI(Sn.Checksum);
    for (int F = 0; F < Sn.Fields; ++F)
    {
        Put(Sn.U[F].data(), sizeof(double) * Sn.U[F].size());
        Put(Sn.Pending[F].data(), sizeof(double) * Sn.Pending[F].size());
    }
    for (int C = 0; C < Sn.N; ++C) PutI(Sn.Level[C]);
}

enum class RemoteStatus { Ok, BadMagic, BadVersion, BadChecksum, StaleGeneration, Corrupt, Missing };

inline RemoteStatus DeserializeSnapshotLE(const std::vector<uint8_t>& In, GridSnapshot& Sn, uint32_t Mut = RmMutNone)
{
    if (In.size() < 44) return RemoteStatus::Corrupt;
    size_t Pos = 0;
    auto Get = [&](void* P, size_t N) { std::memcpy(P, In.data() + Pos, N); Pos += N; };
    auto GetI = [&]() { int64_t V = 0; Get(&V, sizeof(V)); return V; };
    auto GetD = [&]() { double V = 0; Get(&V, sizeof(V)); return V; };
    uint32_t Magic = 0; Get(&Magic, sizeof(Magic));
    if (Magic != 0x52445441u) return RemoteStatus::BadMagic;
    Sn.Version = static_cast<int>(GetI());
    if (Sn.Version != 1 && !(Mut & RmMutAcceptBadVersion)) return RemoteStatus::BadVersion;
    Sn.Id = static_cast<int>(GetI()); Sn.Generation = GetI(); Sn.Tick = GetI();
    Sn.N = static_cast<int>(GetI()); Sn.Fields = static_cast<int>(GetI());
    if (Sn.N < 0 || Sn.N > 1000000 || Sn.Fields < 1 || Sn.Fields > 4) return RemoteStatus::Corrupt;
    Sn.Dx = GetD(); Sn.DtBase = GetD(); Sn.bPeriodic = GetI() != 0;
    Sn.Checksum = static_cast<uint64_t>(GetI());
    const size_t Need = Pos + static_cast<size_t>(Sn.Fields) * 2 * Sn.N * sizeof(double) + Sn.N * sizeof(int64_t);
    if (In.size() < Need) return RemoteStatus::Corrupt;
    for (int F = 0; F < 4; ++F) { Sn.U[F].assign(Sn.N, 0.0); Sn.Pending[F].assign(Sn.N, 0.0); }
    for (int F = 0; F < Sn.Fields; ++F)
    {
        Get(Sn.U[F].data(), sizeof(double) * Sn.N);
        Get(Sn.Pending[F].data(), sizeof(double) * Sn.N);
    }
    Sn.Level.resize(Sn.N);
    for (int C = 0; C < Sn.N; ++C) Sn.Level[C] = static_cast<int>(GetI());
    const uint64_t Calc = Sn.ComputeChecksum();
    if (Calc != Sn.Checksum && !(Mut & RmMutIgnoreChecksum)) return RemoteStatus::BadChecksum;
    return RemoteStatus::Ok;
}

inline void ApplySnapshotToStepper(const GridSnapshot& Sn, GridStepper& S, uint32_t Mut = RmMutNone)
{
    S.N = Sn.N; S.Fields = Sn.Fields; S.Dx = Sn.Dx; S.DtBase = Sn.DtBase; S.bPeriodic = Sn.bPeriodic;
    S.Tick = Sn.Tick; S.Level = Sn.Level;
    for (int F = 0; F < 4; ++F)
    {
        S.U[F] = Sn.U[F];
        S.Pending[F] = (Mut & RmMutDropPendingOnRestore) ? std::vector<double>(Sn.N, 0.0) : Sn.Pending[F];
        S.DNow[F].assign(Sn.N, 0.0);
    }
    S.WakeRequested.assign(Sn.N, 0);
}

struct RemoteRegion
{
    int Id = 0;
    long long Generation = 0;
    std::vector<uint8_t> Bytes;
    bool bValid = false;
    std::vector<double> LiveAlias; // used only to model aliasing mutation
};

class RemoteStore
{
public:
    uint32_t Mut = RmMutNone;
    std::map<int, RemoteRegion> Regions;
    long long SerializeCalls = 0, DeserializeCalls = 0, SerializedBytes = 0;
    long long RejectedStale = 0, RejectedChecksum = 0, RejectedVersion = 0;

    bool Save(int Id, long long Gen, const GridSnapshot& Sn)
    {
        RemoteRegion& R = Regions[Id];
        R.Id = Id; R.Generation = Gen;
        SerializeSnapshotLE(Sn, R.Bytes);
        R.bValid = true;
        ++SerializeCalls; SerializedBytes += static_cast<long long>(R.Bytes.size());
        return true;
    }
    bool Restore(int Id, long long ExpectedGen, GridSnapshot& Out)
    {
        auto It = Regions.find(Id);
        if (It == Regions.end() || !It->second.bValid) return false;
        RemoteRegion& R = It->second;
        if (ExpectedGen != R.Generation && !(Mut & RmMutAcceptStaleGeneration))
        {
            ++RejectedStale; return false;
        }
        ++DeserializeCalls;
        const RemoteStatus St = DeserializeSnapshotLE(R.Bytes, Out, Mut);
        if (St == RemoteStatus::BadChecksum) { ++RejectedChecksum; return false; }
        if (St == RemoteStatus::BadVersion) { ++RejectedVersion; return false; }
        return St == RemoteStatus::Ok;
    }
};
}
