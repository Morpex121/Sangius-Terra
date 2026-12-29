// SPARSE-FIELD-FINAL-RD-1: versioned/checksummed sparse-field snapshot with
// time remainder, pending flux and optional event tail. Missing mandatory parts
// are explicitly rejected (UnsupportedSnapshot), never silently accepted.
#pragma once
#include "sparse2d.hpp"
#include "event_queue.hpp"

namespace SparseRD
{
using AdaptiveTimeRD::EventQueue;
using AdaptiveTimeRD::SimEvent;

struct BlockState { int Id=0; bool Present=false; int Level=1; int Generation=1; std::vector<double> U0,U1,P0,P1; };
struct SparseSnapshot
{
    int Version = 1;
    int Id = 0;
    long long Generation = 0;
    long long Tick = 0;
    double Remainder = 0.0;
    double ExternalJ = 0.0, ChemHeatJ = 0.0, RemovedJ = 0.0;
    bool bHasPending = true;
    bool bHasEventTail = true;
    bool bHasRemainder = true;
    std::vector<BlockState> Blocks;
    std::vector<SimEvent> Events;
    long long NextSeq = 1;
    uint64_t Checksum = 0;

    StateHash HashState() const
    {
        StateHash H;
        H.MixInt(Version); H.MixInt(Id); H.MixInt(Generation); H.MixInt(Tick);
        H.MixDouble(Remainder); H.MixDouble(ExternalJ); H.MixDouble(ChemHeatJ); H.MixDouble(RemovedJ);
        H.MixInt(bHasPending ? 1 : 0); H.MixInt(bHasEventTail ? 1 : 0); H.MixInt(bHasRemainder ? 1 : 0);
        H.MixVec(std::vector<double>({static_cast<double>(Blocks.size()), static_cast<double>(Events.size()), static_cast<double>(NextSeq)}));
        for (const BlockState& B : Blocks)
        {
            H.MixInt(B.Id); H.MixInt(B.Present ? 1 : 0); H.MixInt(B.Level); H.MixInt(B.Generation);
            if (!B.Present) continue;
            H.MixVec(B.U0); H.MixVec(B.U1); H.MixVec(B.P0); H.MixVec(B.P1);
        }
        for (const SimEvent& E : Events)
        {
            H.MixInt(E.Seq); H.MixInt(E.DueTick); H.MixInt(E.EnqueuedTick); H.MixInt(E.Target);
            H.MixInt(E.Kind); H.MixInt(E.Priority); H.MixDouble(E.Payload); H.MixInt(E.Generation);
            H.MixInt(E.bAdditive ? 1 : 0);
        }
        return H;
    }
    uint64_t ComputeChecksum() const { StateHash H = HashState(); H.MixInt(Version); return H.H; }
};

enum class SnapshotStatus { Ok, BadMagic, BadVersion, BadChecksum, StaleGeneration, MissingPending, MissingEventTail, MissingRemainder, Corrupt };

inline SparseSnapshot CaptureSnapshot(const SparseField2D& F, int Id, long long Gen, const EventQueue* Q, double Remainder)
{
    SparseSnapshot S;
    S.Id = Id; S.Generation = Gen; S.Tick = F.Tick; S.Remainder = Remainder;
    S.ExternalJ = F.ExternalJ; S.ChemHeatJ = F.ChemHeatJ; S.RemovedJ = F.RemovedJ;
    for (const auto& Bl : F.Blocks)
    {
        if (!Bl.Present) continue;
        BlockState B; B.Id = Bl.Id; B.Present = true; B.Level = Bl.Level; B.Generation = Bl.Generation;
        B.U0 = Bl.U0; B.U1 = Bl.U1; B.P0 = Bl.P0; B.P1 = Bl.P1;
        S.Blocks.push_back(std::move(B));
    }
    if (Q)
    {
        S.Events = Q->Items; S.NextSeq = Q->NextSeq;
    }
    S.Checksum = S.ComputeChecksum();
    return S;
}

inline void SerializeSnapshotLE(const SparseSnapshot& S, std::vector<uint8_t>& Out)
{
    Out.clear();
    auto Put = [&](const void* P, size_t N) { const uint8_t* B = static_cast<const uint8_t*>(P); Out.insert(Out.end(), B, B + N); };
    auto PutI = [&](int64_t V) { Put(&V, sizeof(V)); };
    auto PutD = [&](double V) { Put(&V, sizeof(V)); };
    auto PutV = [&](const std::vector<double>& V) { PutI(static_cast<int64_t>(V.size())); if (!V.empty()) Put(V.data(), sizeof(double) * V.size()); };
    const uint32_t Magic = 0x464E5553u; // "SUNF"
    Put(&Magic, sizeof(Magic));
    PutI(S.Version); PutI(S.Id); PutI(S.Generation); PutI(S.Tick); PutD(S.Remainder);
    PutD(S.ExternalJ); PutD(S.ChemHeatJ); PutD(S.RemovedJ);
    PutI(S.bHasPending); PutI(S.bHasEventTail); PutI(S.bHasRemainder);
    PutI(static_cast<int64_t>(S.Blocks.size()));
    for (const BlockState& B : S.Blocks)
    {
        PutI(B.Id); PutI(B.Present ? 1 : 0); PutI(B.Level); PutI(B.Generation);
        PutV(B.U0); PutV(B.U1); PutV(B.P0); PutV(B.P1);
    }
    PutI(static_cast<int64_t>(S.Events.size())); PutI(S.NextSeq);
    for (const SimEvent& E : S.Events)
    {
        PutI(E.Seq); PutI(E.DueTick); PutI(E.EnqueuedTick); PutI(E.Target); PutI(E.Kind);
        PutI(E.Priority); PutD(E.Payload); PutI(static_cast<int64_t>(E.Generation)); PutI(E.bAdditive ? 1 : 0);
    }
    PutI(static_cast<int64_t>(S.Checksum));
}

inline SnapshotStatus DeserializeSnapshotLE(const std::vector<uint8_t>& In, SparseSnapshot& S)
{
    if (In.size() < 64) return SnapshotStatus::Corrupt;
    size_t Pos = 0;
    auto Get = [&](void* P, size_t N) { std::memcpy(P, In.data() + Pos, N); Pos += N; };
    auto GetI = [&]() { int64_t V = 0; Get(&V, sizeof(V)); return V; };
    auto GetD = [&]() { double V = 0; Get(&V, sizeof(V)); return V; };
    auto GetV = [&]() { int64_t N = GetI(); std::vector<double> V; if (N < 0 || N > 100000000) return V; V.resize(static_cast<size_t>(N)); if (N) Get(V.data(), sizeof(double) * N); return V; };
    uint32_t Magic = 0; Get(&Magic, sizeof(Magic));
    if (Magic != 0x464E5553u) return SnapshotStatus::BadMagic;
    S.Version = static_cast<int>(GetI());
    if (S.Version != 1) return SnapshotStatus::BadVersion;
    S.Id = static_cast<int>(GetI()); S.Generation = GetI(); S.Tick = GetI(); S.Remainder = GetD();
    S.ExternalJ = GetD(); S.ChemHeatJ = GetD(); S.RemovedJ = GetD();
    S.bHasPending = GetI() != 0; S.bHasEventTail = GetI() != 0; S.bHasRemainder = GetI() != 0;
    if (!S.bHasPending) return SnapshotStatus::MissingPending;
    if (!S.bHasEventTail) return SnapshotStatus::MissingEventTail;
    if (!S.bHasRemainder) return SnapshotStatus::MissingRemainder;
    const int64_t BlockCount = GetI();
    if (BlockCount < 0 || BlockCount > 1000000) return SnapshotStatus::Corrupt;
    S.Blocks.clear();
    for (int64_t I = 0; I < BlockCount; ++I)
    {
        BlockState B; B.Id = static_cast<int>(GetI()); B.Present = GetI() != 0; B.Level = static_cast<int>(GetI()); B.Generation = static_cast<int>(GetI());
        B.U0 = GetV(); B.U1 = GetV(); B.P0 = GetV(); B.P1 = GetV();
        S.Blocks.push_back(std::move(B));
    }
    const int64_t EventCount = GetI(); S.NextSeq = GetI();
    if (EventCount < 0 || EventCount > 1000000) return SnapshotStatus::Corrupt;
    S.Events.clear();
    for (int64_t I = 0; I < EventCount; ++I)
    {
        SimEvent E; E.Seq = GetI(); E.DueTick = GetI(); E.EnqueuedTick = GetI(); E.Target = static_cast<int>(GetI());
        E.Kind = static_cast<int>(GetI()); E.Priority = static_cast<int>(GetI()); E.Payload = GetD();
        E.Generation = static_cast<uint64_t>(GetI()); E.bAdditive = GetI() != 0;
        S.Events.push_back(E);
    }
    const uint64_t StoredChecksum = static_cast<uint64_t>(GetI());
    if (Pos != In.size()) return SnapshotStatus::Corrupt;
    if (S.ComputeChecksum() != StoredChecksum) return SnapshotStatus::BadChecksum;
    return SnapshotStatus::Ok;
}

inline SnapshotStatus ApplySnapshot(SparseSnapshot& S, SparseField2D& F, EventQueue* Q, double& Remainder,
    long long ExpectedGeneration, bool bMutAcceptStale = false, bool bMutAlias = false)
{
    if (S.Generation != ExpectedGeneration && !bMutAcceptStale) return SnapshotStatus::StaleGeneration;
    if (!S.bHasPending) return SnapshotStatus::MissingPending;
    if (!S.bHasEventTail) return SnapshotStatus::MissingEventTail;
    if (!S.bHasRemainder) return SnapshotStatus::MissingRemainder;
    F.Tick = S.Tick; F.ExternalJ = S.ExternalJ; F.ChemHeatJ = S.ChemHeatJ; F.RemovedJ = S.RemovedJ;
    F.ExternalEvents = 0; F.WakeEvents = 0;
    for (auto& Bl : F.Blocks)
    {
        if (Bl.Present) { Bl.U0.clear(); Bl.U1.clear(); Bl.P0.clear(); Bl.P1.clear(); Bl.Present = false; }
    }
    for (const BlockState& B : S.Blocks)
    {
        if (B.Id < 0 || B.Id >= static_cast<int>(F.Blocks.size())) continue;
        auto& Bl = F.Blocks[B.Id];
        Bl.Present = B.Present; Bl.Level = B.Level; Bl.Generation = B.Generation;
        Bl.U0 = B.U0; Bl.U1 = B.U1; Bl.P0 = B.P0; Bl.P1 = B.P1;
        Bl.D0.assign(F.B * F.B, 0.0); Bl.D1.assign(F.B * F.B, 0.0);
    }
    if (Q)
    {
        if (!bMutAlias)
        {
            Q->Items = S.Events; Q->NextSeq = S.NextSeq;
        }
        else
        {
            // MUTATION: keep live queue contents instead of snapshot tail
            Q->NextSeq = S.NextSeq;
        }
    }
    Remainder = S.Remainder;
    return SnapshotStatus::Ok;
}
}
