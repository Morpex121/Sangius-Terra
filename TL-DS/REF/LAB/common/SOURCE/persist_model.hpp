#pragma once
// GRAND-CONVERGENCE-HAIKU-1 · 06_PERSISTENCE · SOURCE/persist_model.hpp
//
// MODEL_ONLY portable persistence model (no UE, no Windows API):
//   * immutable snapshot with a consistent revision of five owners
//     (Zone, Forest, Yard, Journal, Systems — same owner split as
//     FTerraWorldFrame in the base tree);
//   * full and delta (CoW-style changed-body) snapshots;
//   * canonical text serialization with exact hex-float doubles, schema
//     versioning and strict parser; v1 -> v2 migration;
//   * capturing while a transaction is open is refused (no serialization of
//     mutable state without protection).
// The file/queue/durability layer lives in persist_store.hpp / persist_queue.hpp.
#include "persist_hash.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace h6 {

constexpr int kSchemaCurrent = 2;
constexpr int kSchemaLegacy = 1;
constexpr int kFileVersion = 2;
constexpr size_t kMaxPayloadBytes = 16u * 1024u * 1024u;
constexpr size_t kMaxFileBytes = kMaxPayloadBytes + 4096u;
constexpr size_t kMaxBodies = 200000u;
constexpr size_t kMaxTombstones = 500000u;
constexpr size_t kMaxIdLen = 128u;
constexpr size_t kMaxComposition = 32u;
constexpr size_t kMaxOwnerPartBytes = 65536u;
constexpr size_t kMaxReplayRecent = 256u;
constexpr int kOwnerCount = 5;

inline const char* owner_name(int i) {
    static const char* names[kOwnerCount] = {"Zone", "Forest", "Yard", "Journal", "Systems"};
    return (i >= 0 && i < kOwnerCount) ? names[i] : "?";
}
inline int owner_index(const std::string& n) {
    for (int i = 0; i < kOwnerCount; ++i) if (n == owner_name(i)) return i;
    return -1;
}
inline const char* residency_name(int i) { return i == 0 ? "active" : (i == 1 ? "remote" : "?"); }

inline bool safe_token(const std::string& s, size_t maxlen = kMaxIdLen) {
    if (s.empty() || s.size() > maxlen) return false;
    for (unsigned char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-' || c == '.' || c == ':' || c == '@';
        if (!ok) return false;
    }
    return true;
}

inline uint64_t dbl_bits(double v) { uint64_t b; std::memcpy(&b, &v, sizeof b); return b; }
inline bool same_double(double a, double b) { return dbl_bits(a) == dbl_bits(b); }

inline std::string fhex(double x) {
    char b[64];
    std::snprintf(b, sizeof b, "%a", x);
    return std::string(b);
}
inline bool parse_fhex(const std::string& s, double& out) {
    if (s.empty() || s.size() > 64) return false;
    char* end = nullptr;
    errno = 0;
    double v = std::strtod(s.c_str(), &end);
    if (!end || *end != 0) return false;
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}
inline bool parse_u64(const std::string& s, uint64_t& out) {
    if (s.empty() || s.size() > 24) return false;
    for (char c : s) if (c < '0' || c > '9') return false;
    errno = 0;
    char* end = nullptr;
    unsigned long long v = std::strtoull(s.c_str(), &end, 10);
    if (errno != 0 || !end || *end != 0) return false;
    out = static_cast<uint64_t>(v);
    return true;
}
inline bool parse_i64(const std::string& s, int64_t& out) {
    if (s.empty() || s.size() > 24) return false;
    errno = 0;
    char* end = nullptr;
    long long v = std::strtoll(s.c_str(), &end, 10);
    if (errno != 0 || !end || *end != 0) return false;
    out = static_cast<int64_t>(v);
    return true;
}

struct Body {
    std::string id;
    int owner = 0;
    int residency = 0;  // 0 active, 1 remote
    uint64_t generation = 0;
    uint64_t revision = 0;
    double mass_kg = 0.0;
    double charge_C = 0.0;
    double internal_energy_J = 0.0;
    double temperature_K = 0.0;
    double solid_fraction = 0.0;
    double fuel_s = 0.0;
    double remaining_fuel_s = 0.0;
    bool burning = false;
    bool destroying = false;
    std::vector<std::pair<std::string, double>> composition;
};

inline bool body_same(const Body& a, const Body& b) {
    if (a.id != b.id || a.owner != b.owner || a.residency != b.residency || a.generation != b.generation ||
        a.revision != b.revision || !same_double(a.mass_kg, b.mass_kg) || !same_double(a.charge_C, b.charge_C) ||
        !same_double(a.internal_energy_J, b.internal_energy_J) || !same_double(a.temperature_K, b.temperature_K) ||
        !same_double(a.solid_fraction, b.solid_fraction) || !same_double(a.fuel_s, b.fuel_s) ||
        !same_double(a.remaining_fuel_s, b.remaining_fuel_s) || a.burning != b.burning ||
        a.destroying != b.destroying || a.composition.size() != b.composition.size()) return false;
    for (size_t i = 0; i < a.composition.size(); ++i) {
        if (a.composition[i].first != b.composition[i].first ||
            !same_double(a.composition[i].second, b.composition[i].second)) return false;
    }
    return true;
}

struct Clocks {
    uint64_t tick = 0;
    double debt_s = 0.0;
    double accumulator_s = 0.0;
    double last_dt_s = 0.0;
};
inline bool clocks_same(const Clocks& a, const Clocks& b) {
    return a.tick == b.tick && same_double(a.debt_s, b.debt_s) && same_double(a.accumulator_s, b.accumulator_s) &&
           same_double(a.last_dt_s, b.last_dt_s);
}

struct WorldState {
    std::string world_id = "terra";
    std::string zone_id = "TT5";
    int64_t epoch = 1;
    uint64_t revision = 0;
    uint64_t generation = 0;
    uint64_t next_body_generation = 1;
    uint64_t replay_watermark = 0;
    Clocks clocks;
    std::array<uint64_t, kOwnerCount> owner_rev{0, 0, 0, 0, 0};
    std::array<std::string, kOwnerCount> owner_parts;
    std::map<std::string, Body> bodies;
    std::map<std::string, uint64_t> tombstones;  // id -> generation at destruction
    std::vector<std::pair<uint64_t, std::string>> replay_recent;  // (seq, cast_id), sorted by seq
};

struct SnapshotData {
    int schema = kSchemaCurrent;
    bool is_delta = false;
    std::string world_id = "terra";
    std::string zone_id = "TT5";
    int64_t epoch = 1;
    uint64_t revision = 0;
    uint64_t generation = 0;
    uint64_t next_body_generation = 1;
    uint64_t replay_watermark = 0;
    uint64_t base_revision = 0;
    uint64_t base_generation = 0;
    std::string base_checksum = "-";
    Clocks clocks;
    std::array<uint64_t, kOwnerCount> owner_rev{0, 0, 0, 0, 0};
    std::array<std::string, kOwnerCount> owner_parts;
    std::map<std::string, uint64_t> tombstones;
    std::vector<std::pair<uint64_t, std::string>> replay_recent;
    std::vector<Body> bodies;     // full: all; delta: changed bodies
    std::vector<std::string> removed;  // delta only
};

struct Snapshot {
    std::shared_ptr<const SnapshotData> d;
    bool valid() const { return static_cast<bool>(d); }
    const SnapshotData& data() const { return *d; }
};

inline std::shared_ptr<const Snapshot> make_snapshot(SnapshotData d) {
    auto p = std::make_shared<const SnapshotData>(std::move(d));
    Snapshot s;
    s.d = p;
    return std::make_shared<const Snapshot>(s);
}

// ---------------------------------------------------------------------------
// validation
// ---------------------------------------------------------------------------
inline bool validate_body(const Body& b, uint64_t max_revision, std::string& err) {
    if (!safe_token(b.id)) { err = "invalid body id"; return false; }
    if (b.owner < 0 || b.owner >= kOwnerCount) { err = "invalid body owner"; return false; }
    if (b.residency != 0 && b.residency != 1) { err = "invalid residency"; return false; }
    if (b.generation == 0) { err = "body generation must be >= 1"; return false; }
    if (b.revision > max_revision) { err = "body revision greater than snapshot revision"; return false; }
    if (!std::isfinite(b.mass_kg) || b.mass_kg < 0.0) { err = "invalid mass"; return false; }
    if (!std::isfinite(b.charge_C)) { err = "invalid charge"; return false; }
    if (!std::isfinite(b.internal_energy_J)) { err = "invalid internal energy"; return false; }
    if (!std::isfinite(b.temperature_K) || b.temperature_K < 0.0) { err = "invalid temperature"; return false; }
    if (!std::isfinite(b.solid_fraction) || b.solid_fraction < 0.0 || b.solid_fraction > 1.0) {
        err = "invalid solid fraction"; return false;
    }
    if (!std::isfinite(b.fuel_s) || b.fuel_s < 0.0 || !std::isfinite(b.remaining_fuel_s) ||
        b.remaining_fuel_s < 0.0) { err = "invalid fuel"; return false; }
    if (b.remaining_fuel_s > b.fuel_s + 1e-9) { err = "remaining fuel greater than total fuel"; return false; }
    if (b.composition.size() > kMaxComposition) { err = "composition too large"; return false; }
    double sum = 0.0;
    std::string prev;
    for (size_t i = 0; i < b.composition.size(); ++i) {
        const auto& nm = b.composition[i].first;
        const double frac = b.composition[i].second;
        if (!safe_token(nm) || !std::isfinite(frac) || frac < 0.0 || frac > 1.0) {
            err = "invalid composition entry"; return false;
        }
        if (i > 0 && !(prev < nm)) { err = "composition not strictly sorted"; return false; }
        prev = nm;
        sum += frac;
    }
    if (!b.composition.empty() && sum > 1.0 + 1e-9) { err = "composition fractions exceed 1"; return false; }
    return true;
}

inline bool validate_clocks(const Clocks& c, std::string& err) {
    if (!std::isfinite(c.debt_s) || !std::isfinite(c.accumulator_s) || !std::isfinite(c.last_dt_s)) {
        err = "non-finite clock"; return false;
    }
    if (c.last_dt_s < 0.0) { err = "negative last dt"; return false; }
    return true;
}

inline bool validate_owners(const std::string& world_id, const std::string& zone_id, int64_t epoch,
                            uint64_t revision, uint64_t generation, uint64_t next_body_generation,
                            const std::array<uint64_t, kOwnerCount>& owner_rev,
                            const std::array<std::string, kOwnerCount>& owner_parts, std::string& err) {
    if (!safe_token(world_id) || !safe_token(zone_id)) { err = "invalid world/zone id"; return false; }
    if (epoch < 1) { err = "epoch must be >= 1"; return false; }
    if (generation > 0 && revision > generation) { err = "revision greater than generation"; return false; }
    if (next_body_generation == 0) { err = "next_body_generation must be >= 1"; return false; }
    for (int i = 0; i < kOwnerCount; ++i) {
        if (owner_rev[i] != revision) { err = "owner revision mismatch"; return false; }
        if (owner_parts[i].size() > kMaxOwnerPartBytes) { err = "owner part too large"; return false; }
    }
    return true;
}

inline bool validate_replay(const std::vector<std::pair<uint64_t, std::string>>& recent,
                            uint64_t watermark, std::string& err) {
    if (recent.size() > kMaxReplayRecent) { err = "replay window too large"; return false; }
    uint64_t prev = 0;
    for (size_t i = 0; i < recent.size(); ++i) {
        if (recent[i].first == 0 || recent[i].first > watermark) { err = "replay seq invalid"; return false; }
        if (i > 0 && !(prev < recent[i].first)) { err = "replay not strictly sorted"; return false; }
        if (!safe_token(recent[i].second)) { err = "replay cast id invalid"; return false; }
        prev = recent[i].first;
    }
    return true;
}

inline bool validate_full_state(const WorldState& s, std::string& err) {
    if (!validate_owners(s.world_id, s.zone_id, s.epoch, s.revision, s.generation, s.next_body_generation,
                         s.owner_rev, s.owner_parts, err)) return false;
    if (!validate_clocks(s.clocks, err)) return false;
    if (s.bodies.size() > kMaxBodies) { err = "too many bodies"; return false; }
    if (s.tombstones.size() > kMaxTombstones) { err = "too many tombstones"; return false; }
    uint64_t max_gen = 0;
    for (const auto& kv : s.bodies) {
        if (kv.first != kv.second.id) { err = "body map key mismatch"; return false; }
        if (!validate_body(kv.second, s.revision, err)) return false;
        if (s.tombstones.count(kv.first)) { err = "body exists in tombstones (resurrection)"; return false; }
        max_gen = std::max(max_gen, kv.second.generation);
    }
    for (const auto& kv : s.tombstones) {
        if (!safe_token(kv.first)) { err = "invalid tombstone id"; return false; }
        if (kv.second == 0) { err = "tombstone generation must be >= 1"; return false; }
        max_gen = std::max(max_gen, kv.second);
    }
    if (s.next_body_generation <= max_gen) { err = "next_body_generation not above existing generations"; return false; }
    if (!validate_replay(s.replay_recent, s.replay_watermark, err)) return false;
    return true;
}

inline bool validate_snapshot_data(const SnapshotData& d, std::string& err) {
    if (d.schema != kSchemaCurrent) { err = "snapshot schema is not current"; return false; }
    if (!validate_owners(d.world_id, d.zone_id, d.epoch, d.revision, d.generation, d.next_body_generation,
                         d.owner_rev, d.owner_parts, err)) return false;
    if (!validate_clocks(d.clocks, err)) return false;
    if (d.bodies.size() > kMaxBodies) { err = "too many bodies"; return false; }
    if (d.tombstones.size() > kMaxTombstones) { err = "too many tombstones"; return false; }
    if (d.is_delta) {
        if (d.revision == 0 || d.base_revision == 0 || d.base_generation == 0) { err = "delta base missing"; return false; }
        if (d.revision <= d.base_revision) { err = "delta revision not greater than base"; return false; }
        if (!is_hex64(d.base_checksum)) { err = "delta base checksum invalid"; return false; }
        std::set<std::string> removed;
        for (const auto& id : d.removed) {
            if (!safe_token(id)) { err = "invalid removed id"; return false; }
            if (!removed.insert(id).second) { err = "duplicate removed id"; return false; }
        }
    } else {
        if (d.base_revision != 0 || d.base_generation != 0 || d.base_checksum != "-" || !d.removed.empty()) {
            err = "full snapshot carries delta fields"; return false;
        }
    }
    std::set<std::string> ids;
    for (const auto& b : d.bodies) {
        if (!validate_body(b, d.revision, err)) return false;
        if (!ids.insert(b.id).second) { err = "duplicate body id"; return false; }
        if (d.tombstones.count(b.id)) { err = "body exists in tombstones (resurrection)"; return false; }
        if (d.is_delta && std::find(d.removed.begin(), d.removed.end(), b.id) != d.removed.end()) {
            err = "body both changed and removed"; return false;
        }
    }
    uint64_t max_gen = 0;
    for (const auto& kv : d.tombstones) {
        if (!safe_token(kv.first) || kv.second == 0) { err = "invalid tombstone"; return false; }
        max_gen = std::max(max_gen, kv.second);
    }
    for (const auto& b : d.bodies) max_gen = std::max(max_gen, b.generation);
    if (d.next_body_generation <= max_gen) { err = "next_body_generation not above generations"; return false; }
    if (!validate_replay(d.replay_recent, d.replay_watermark, err)) return false;
    return true;
}

// ---------------------------------------------------------------------------
// mutable world with transactions and consistent owner revisions
// ---------------------------------------------------------------------------
enum class CaptureStatus { Ok, TransactionOpen, OwnerRevisionMismatch, ValidationError, BaseInvalid, NotNewer };
struct CaptureResult {
    CaptureStatus status = CaptureStatus::Ok;
    std::shared_ptr<const Snapshot> snapshot;
    std::string error;
    bool ok() const { return status == CaptureStatus::Ok && snapshot; }
};

class MutableWorld {
public:
    MutableWorld(std::string world_id = "terra", std::string zone_id = "TT5", int64_t epoch = 1)
        : world_id_(std::move(world_id)), zone_id_(std::move(zone_id)), epoch_(epoch) {
        live_.world_id = world_id_;
        live_.zone_id = zone_id_;
        live_.epoch = epoch_;
    }
    explicit MutableWorld(const WorldState& state)
        : world_id_(state.world_id), zone_id_(state.zone_id), epoch_(state.epoch), live_(state) {}

    bool BeginTransaction(std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (in_tx_) { if (err) *err = "transaction already open"; return false; }
        staged_ = live_;
        in_tx_ = true;
        changed_bodies_.clear();
        return true;
    }
    void Rollback() {
        std::lock_guard<std::mutex> lk(mu_);
        in_tx_ = false;
        staged_ = WorldState{};
        changed_bodies_.clear();
    }
    bool SetOwnerPart(int owner, const std::string& bytes, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        if (owner < 0 || owner >= kOwnerCount) { if (err) *err = "bad owner"; return false; }
        if (bytes.size() > kMaxOwnerPartBytes) { if (err) *err = "owner part too large"; return false; }
        staged_.owner_parts[owner] = bytes;
        return true;
    }
    bool SetClocks(const Clocks& c, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        std::string e;
        if (!validate_clocks(c, e)) { if (err) *err = e; return false; }
        if (c.tick < staged_.clocks.tick) { if (err) *err = "clock went backwards"; return false; }
        staged_.clocks = c;
        return true;
    }
    bool UpsertBody(Body b, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        std::sort(b.composition.begin(), b.composition.end(),
                  [](const auto& a, const auto& c) { return a.first < c.first; });
        if (b.id.empty() || !safe_token(b.id)) { if (err) *err = "invalid body id"; return false; }
        if (staged_.tombstones.count(b.id)) { if (err) *err = "body id is tombstoned"; return false; }
        if (b.generation == 0) {
            b.generation = staged_.next_body_generation++;
        } else if (b.generation >= staged_.next_body_generation) {
            staged_.next_body_generation = b.generation + 1;
        }
        if (b.owner < 0 || b.owner >= kOwnerCount) { if (err) *err = "invalid owner"; return false; }
        if (b.residency != 0 && b.residency != 1) { if (err) *err = "invalid residency"; return false; }
        staged_.bodies[b.id] = b;
        changed_bodies_.insert(b.id);
        return true;
    }
    bool DestroyBody(const std::string& id, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        auto it = staged_.bodies.find(id);
        if (it == staged_.bodies.end()) { if (err) *err = "body not found"; return false; }
        it->second.destroying = true;
        changed_bodies_.insert(id);
        return true;
    }
    bool FinishDestruction(const std::string& id, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        auto it = staged_.bodies.find(id);
        if (it == staged_.bodies.end()) { if (err) *err = "body not found"; return false; }
        if (!it->second.destroying) { if (err) *err = "body is not marked destroying"; return false; }
        const uint64_t gen = it->second.generation;
        staged_.bodies.erase(it);
        staged_.tombstones[id] = gen;
        changed_bodies_.erase(id);
        return true;
    }
    bool SetResidency(const std::string& id, int residency, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        if (residency != 0 && residency != 1) { if (err) *err = "invalid residency"; return false; }
        auto it = staged_.bodies.find(id);
        if (it == staged_.bodies.end()) { if (err) *err = "body not found"; return false; }
        it->second.residency = residency;
        changed_bodies_.insert(id);
        return true;
    }
    bool BurnTick(const std::string& id, double dt, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        if (!std::isfinite(dt) || dt < 0.0) { if (err) *err = "invalid burn dt"; return false; }
        auto it = staged_.bodies.find(id);
        if (it == staged_.bodies.end()) { if (err) *err = "body not found"; return false; }
        Body& b = it->second;
        if (!b.burning) return true;
        const double d = std::min(b.remaining_fuel_s, dt);
        b.remaining_fuel_s -= d;
        b.internal_energy_J += d * 25.0;
        b.temperature_K += d * 0.5;
        if (b.remaining_fuel_s <= 0.0) { b.remaining_fuel_s = 0.0; b.burning = false; }
        changed_bodies_.insert(id);
        return true;
    }
    // Returns true on accepted or duplicate (duplicate=true, no state change).
    bool SetReplay(uint64_t seq, const std::string& cast_id, bool* duplicate = nullptr, std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (duplicate) *duplicate = false;
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        if (seq == 0 || !safe_token(cast_id)) { if (err) *err = "invalid replay event"; return false; }
        bool dup = seq <= staged_.replay_watermark;
        if (!dup) {
            for (const auto& r : staged_.replay_recent) if (r.second == cast_id) { dup = true; break; }
        }
        if (dup) { if (duplicate) *duplicate = true; return true; }
        staged_.replay_recent.push_back({seq, cast_id});
        std::sort(staged_.replay_recent.begin(), staged_.replay_recent.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        if (staged_.replay_recent.size() > kMaxReplayRecent) {
            staged_.replay_recent.erase(staged_.replay_recent.begin(),
                                        staged_.replay_recent.begin() + (staged_.replay_recent.size() - kMaxReplayRecent));
        }
        if (seq > staged_.replay_watermark) staged_.replay_watermark = seq;
        return true;
    }
    bool CommitTransaction(std::string* err = nullptr) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!in_tx_) { if (err) *err = "no transaction"; return false; }
        const uint64_t new_rev = live_.revision + 1;
        staged_.revision = new_rev;
        staged_.generation = live_.generation + 1;
        staged_.owner_rev.fill(new_rev);
        for (const auto& id : changed_bodies_) {
            auto it = staged_.bodies.find(id);
            if (it != staged_.bodies.end()) it->second.revision = new_rev;
        }
        std::string e;
        if (!validate_full_state(staged_, e)) { if (err) *err = e; return false; }
        live_ = staged_;
        in_tx_ = false;
        changed_bodies_.clear();
        return true;
    }
    CaptureResult Capture() const {
        std::lock_guard<std::mutex> lk(mu_);
        CaptureResult r;
        if (in_tx_) { r.status = CaptureStatus::TransactionOpen; r.error = "transaction_open"; return r; }
        for (int i = 0; i < kOwnerCount; ++i) {
            if (live_.owner_rev[i] != live_.revision) {
                r.status = CaptureStatus::OwnerRevisionMismatch;
                r.error = "owner_revision_mismatch";
                return r;
            }
        }
        std::string e;
        if (!validate_full_state(live_, e)) { r.status = CaptureStatus::ValidationError; r.error = e; return r; }
        SnapshotData d;
        d.schema = kSchemaCurrent;
        d.is_delta = false;
        d.world_id = live_.world_id;
        d.zone_id = live_.zone_id;
        d.epoch = live_.epoch;
        d.revision = live_.revision;
        d.generation = live_.generation;
        d.next_body_generation = live_.next_body_generation;
        d.replay_watermark = live_.replay_watermark;
        d.clocks = live_.clocks;
        d.owner_rev = live_.owner_rev;
        d.owner_parts = live_.owner_parts;
        d.tombstones = live_.tombstones;
        d.replay_recent = live_.replay_recent;
        d.bodies.reserve(live_.bodies.size());
        for (const auto& kv : live_.bodies) d.bodies.push_back(kv.second);
        r.snapshot = make_snapshot(std::move(d));
        r.status = CaptureStatus::Ok;
        return r;
    }
    CaptureResult CaptureDelta(const WorldState& base_state, uint64_t base_revision, uint64_t base_generation,
                               const std::string& base_checksum) const {
        std::lock_guard<std::mutex> lk(mu_);
        CaptureResult r;
        if (in_tx_) { r.status = CaptureStatus::TransactionOpen; r.error = "transaction_open"; return r; }
        for (int i = 0; i < kOwnerCount; ++i) {
            if (live_.owner_rev[i] != live_.revision) {
                r.status = CaptureStatus::OwnerRevisionMismatch;
                r.error = "owner_revision_mismatch";
                return r;
            }
        }
        std::string e;
        if (!validate_full_state(live_, e)) { r.status = CaptureStatus::ValidationError; r.error = e; return r; }
        if (!is_hex64(base_checksum) || base_revision == 0 || base_generation == 0 ||
            base_revision != base_state.revision || base_generation != base_state.generation) {
            r.status = CaptureStatus::BaseInvalid; r.error = "delta_base_invalid"; return r;
        }
        if (live_.revision <= base_state.revision) {
            r.status = CaptureStatus::NotNewer; r.error = "state_not_newer_than_base"; return r;
        }
        if (base_state.world_id != live_.world_id || base_state.zone_id != live_.zone_id ||
            base_state.epoch != live_.epoch) {
            r.status = CaptureStatus::BaseInvalid; r.error = "delta_base_identity_mismatch"; return r;
        }
        SnapshotData d;
        d.schema = kSchemaCurrent;
        d.is_delta = true;
        d.world_id = live_.world_id;
        d.zone_id = live_.zone_id;
        d.epoch = live_.epoch;
        d.revision = live_.revision;
        d.generation = live_.generation;
        d.next_body_generation = live_.next_body_generation;
        d.replay_watermark = live_.replay_watermark;
        d.base_revision = base_revision;
        d.base_generation = base_generation;
        d.base_checksum = base_checksum;
        d.clocks = live_.clocks;
        d.owner_rev = live_.owner_rev;
        d.owner_parts = live_.owner_parts;
        d.tombstones = live_.tombstones;
        d.replay_recent = live_.replay_recent;
        for (const auto& kv : live_.bodies) {
            auto it = base_state.bodies.find(kv.first);
            if (it == base_state.bodies.end() || !body_same(it->second, kv.second)) d.bodies.push_back(kv.second);
        }
        for (const auto& kv : base_state.bodies) {
            if (!live_.bodies.count(kv.first)) d.removed.push_back(kv.first);
        }
        std::sort(d.removed.begin(), d.removed.end());
        if (!validate_snapshot_data(d, e)) { r.status = CaptureStatus::ValidationError; r.error = e; return r; }
        r.snapshot = make_snapshot(std::move(d));
        r.status = CaptureStatus::Ok;
        return r;
    }
    WorldState CommittedCopy() const {
        std::lock_guard<std::mutex> lk(mu_);
        return live_;
    }
    // Test-only hook: break the invariant "all owners share the committed revision".
    void TestOnlyBreakOwnerRevision(int owner) {
        std::lock_guard<std::mutex> lk(mu_);
        if (owner >= 0 && owner < kOwnerCount && !in_tx_) live_.owner_rev[owner] = live_.revision + 1;
    }

private:
    mutable std::mutex mu_;
    std::string world_id_;
    std::string zone_id_;
    int64_t epoch_;
    WorldState live_;
    WorldState staged_;
    bool in_tx_ = false;
    std::set<std::string> changed_bodies_;
};

// ---------------------------------------------------------------------------
// serialization
// ---------------------------------------------------------------------------
struct SerializeResult {
    bool ok = false;
    std::string payload;
    std::string payload_sha256;
    std::string error;
};

inline bool serialize_body_line(const Body& b, std::string& out, std::string& err) {
    if (!validate_body(b, b.revision, err)) return false;
    out += "body " + b.id + " " + std::to_string(b.owner) + " " + std::to_string(b.residency) + " " +
           std::to_string(b.generation) + " " + std::to_string(b.revision) + " " + fhex(b.mass_kg) + " " +
           fhex(b.charge_C) + " " + fhex(b.internal_energy_J) + " " + fhex(b.temperature_K) + " " +
           fhex(b.solid_fraction) + " " + fhex(b.fuel_s) + " " + fhex(b.remaining_fuel_s) + " " +
           (b.burning ? "1" : "0") + " " + (b.destroying ? "1" : "0") + " " +
           std::to_string(b.composition.size());
    for (const auto& p : b.composition) out += " " + p.first + " " + fhex(p.second);
    out += "\n";
    return true;
}

inline SerializeResult serialize_snapshot(const Snapshot& snap) {
    SerializeResult res;
    if (!snap.valid()) { res.error = "null_snapshot"; return res; }
    const SnapshotData& d = snap.data();
    std::string err;
    if (!validate_snapshot_data(d, err)) { res.error = err; return res; }
    std::string p;
    p.reserve(512 + d.bodies.size() * 192);
    p += "H6PAYLOAD\nschema " + std::to_string(d.schema) + "\n";
    p += std::string("kind ") + (d.is_delta ? "delta" : "full") + "\n";
    p += "world " + d.world_id + "\nzone " + d.zone_id + "\n";
    p += "epoch " + std::to_string(d.epoch) + "\n";
    p += "revision " + std::to_string(d.revision) + "\n";
    p += "generation " + std::to_string(d.generation) + "\n";
    p += "next_body_generation " + std::to_string(d.next_body_generation) + "\n";
    p += "watermark " + std::to_string(d.replay_watermark) + "\n";
    p += "base_revision " + std::to_string(d.base_revision) + "\n";
    p += "base_generation " + std::to_string(d.base_generation) + "\n";
    p += "base_checksum " + d.base_checksum + "\n";
    p += "clock " + std::to_string(d.clocks.tick) + " " + fhex(d.clocks.debt_s) + " " +
         fhex(d.clocks.accumulator_s) + " " + fhex(d.clocks.last_dt_s) + "\n";
    p += "owner_rev";
    for (int i = 0; i < kOwnerCount; ++i) p += " " + std::to_string(d.owner_rev[i]);
    p += "\n";
    for (int i = 0; i < kOwnerCount; ++i) {
        p += "owner_part " + std::to_string(i) + " " +
             (d.owner_parts[i].empty() ? std::string("-") : hex_encode(d.owner_parts[i])) + "\n";
    }
    for (const auto& kv : d.tombstones) p += "tombstone " + kv.first + " " + std::to_string(kv.second) + "\n";
    for (const auto& r : d.replay_recent) p += "replay " + std::to_string(r.first) + " " + r.second + "\n";
    for (const auto& id : d.removed) p += "removed " + id + "\n";
    for (const auto& b : d.bodies) {
        if (!serialize_body_line(b, p, err)) { res.error = err; return res; }
    }
    p += "END\n";
    if (p.size() > kMaxPayloadBytes) { res.error = "payload_too_large"; return res; }
    res.payload = std::move(p);
    res.payload_sha256 = sha256_hex(res.payload);
    res.ok = true;
    return res;
}

// Legacy v1 writer (used to produce migration fixtures; not used for new saves).
inline bool serialize_legacy_v1(const WorldState& s, std::string& payload, std::string& err) {
    if (!safe_token(s.world_id) || !safe_token(s.zone_id)) { err = "bad world/zone"; return false; }
    if (!validate_clocks(s.clocks, err)) return false;
    std::string p = "H6PAYLOAD\nschema 1\n";
    p += "world " + s.world_id + "\nzone " + s.zone_id + "\n";
    p += "epoch " + std::to_string(s.epoch) + "\nrevision " + std::to_string(s.revision) + "\n";
    p += "clock " + std::to_string(s.clocks.tick) + " " + fhex(s.clocks.accumulator_s) + " " +
         fhex(s.clocks.last_dt_s) + "\n";
    p += "owner_rev";
    for (int i = 0; i < kOwnerCount; ++i) p += " " + std::to_string(s.revision);
    p += "\n";
    for (int i = 0; i < kOwnerCount; ++i) {
        p += "owner_part " + std::to_string(i) + " " +
             (s.owner_parts[i].empty() ? std::string("-") : hex_encode(s.owner_parts[i])) + "\n";
    }
    for (const auto& kv : s.bodies) {
        const Body& b = kv.second;
        p += "body_v1 " + b.id + " " + std::to_string(b.owner) + " " + std::to_string(b.generation) + " " +
             std::to_string(b.revision) + " " + fhex(b.mass_kg) + " " + fhex(b.charge_C) + " " +
             fhex(b.internal_energy_J) + " " + fhex(b.temperature_K) + " " + fhex(b.solid_fraction) + " " +
             std::to_string(b.composition.size());
        for (const auto& c : b.composition) p += " " + c.first + " " + fhex(c.second);
        p += "\n";
    }
    p += "END\n";
    if (p.size() > kMaxPayloadBytes) { err = "payload_too_large"; return false; }
    payload = std::move(p);
    return true;
}

inline std::vector<std::string> split_ws(const std::string& line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && line[i] == ' ') ++i;
        if (i >= line.size()) break;
        size_t j = i;
        while (j < line.size() && line[j] != ' ') ++j;
        out.push_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}

struct ParseResult {
    bool ok = false;
    bool migrated = false;
    int source_schema = 0;
    SnapshotData data;
    std::string error;
};

inline bool parse_body_tokens(const std::vector<std::string>& t, size_t off, Body& b, std::string& err) {
    // layout after "body": id owner residency gen rev mass charge energy temp solid fuel remfuel burning destroying ncomp ...
    if (t.size() < off + 15) { err = "body line short"; return false; }
    b.id = t[off];
    uint64_t u = 0;
    if (!parse_u64(t[off + 1], u) || u >= static_cast<uint64_t>(kOwnerCount)) { err = "body owner invalid"; return false; }
    b.owner = static_cast<int>(u);
    if (!parse_u64(t[off + 2], u) || u > 1) { err = "body residency invalid"; return false; }
    b.residency = static_cast<int>(u);
    if (!parse_u64(t[off + 3], b.generation) || !parse_u64(t[off + 4], b.revision)) { err = "body gen/rev invalid"; return false; }
    if (!parse_fhex(t[off + 5], b.mass_kg) || !parse_fhex(t[off + 6], b.charge_C) ||
        !parse_fhex(t[off + 7], b.internal_energy_J) || !parse_fhex(t[off + 8], b.temperature_K) ||
        !parse_fhex(t[off + 9], b.solid_fraction) || !parse_fhex(t[off + 10], b.fuel_s) ||
        !parse_fhex(t[off + 11], b.remaining_fuel_s)) { err = "body double invalid"; return false; }
    if (t[off + 12] != "0" && t[off + 12] != "1") { err = "body burning invalid"; return false; }
    if (t[off + 13] != "0" && t[off + 13] != "1") { err = "body destroying invalid"; return false; }
    b.burning = t[off + 12] == "1";
    b.destroying = t[off + 13] == "1";
    uint64_t ncomp = 0;
    if (!parse_u64(t[off + 14], ncomp) || ncomp > kMaxComposition) { err = "body composition count invalid"; return false; }
    if (t.size() != off + 15 + ncomp * 2) { err = "body token count mismatch"; return false; }
    b.composition.clear();
    for (uint64_t i = 0; i < ncomp; ++i) {
        const std::string& nm = t[off + 15 + i * 2];
        double frac = 0.0;
        if (!safe_token(nm) || !parse_fhex(t[off + 15 + i * 2 + 1], frac)) { err = "body composition entry invalid"; return false; }
        b.composition.push_back({nm, frac});
    }
    return true;
}

inline ParseResult parse_snapshot_payload(const std::string& payload) {
    ParseResult r;
    if (payload.size() > kMaxPayloadBytes) { r.error = "payload_too_large"; return r; }
    if (payload.find('\r') != std::string::npos) { r.error = "carriage_return_not_canonical"; return r; }
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < payload.size()) {
        size_t nl = payload.find('\n', start);
        if (nl == std::string::npos) { r.error = "payload_not_newline_terminated"; return r; }
        lines.push_back(payload.substr(start, nl - start));
        start = nl + 1;
    }
    if (lines.size() < 2 || lines[0] != "H6PAYLOAD") { r.error = "bad_payload_magic"; return r; }
    auto sv = split_ws(lines[1]);
    if (sv.size() != 2 || sv[0] != "schema") { r.error = "missing_schema_line"; return r; }
    uint64_t schema = 0;
    if (!parse_u64(sv[1], schema)) { r.error = "bad_schema_number"; return r; }
    r.source_schema = static_cast<int>(schema);
    if (schema != kSchemaLegacy && schema != kSchemaCurrent) {
        r.error = "unsupported_schema_version_" + std::to_string(schema);
        return r;
    }
    SnapshotData d;
    d.schema = static_cast<int>(schema);
    std::set<std::string> seen_scalar;
    std::array<bool, kOwnerCount> seen_owner{};
    bool seen_end = false;
    for (size_t li = 2; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        if (line.empty()) { r.error = "empty_line"; return r; }
        auto t = split_ws(line);
        const std::string& k = t[0];
        if (k == "END") {
            if (t.size() != 1) { r.error = "bad_END"; return r; }
            seen_end = true;
            if (li + 1 != lines.size()) { r.error = "trailing_data_after_END"; return r; }
            break;
        }
        if (schema == kSchemaLegacy) {
            if (k == "world" && t.size() == 2) { d.world_id = t[1]; }
            else if (k == "zone" && t.size() == 2) { d.zone_id = t[1]; }
            else if (k == "epoch" && t.size() == 2) { if (!parse_i64(t[1], d.epoch)) { r.error = "bad_epoch"; return r; } }
            else if (k == "revision" && t.size() == 2) { if (!parse_u64(t[1], d.revision)) { r.error = "bad_revision"; return r; } }
            else if (k == "clock" && t.size() == 4) {
                if (!parse_u64(t[1], d.clocks.tick) || !parse_fhex(t[2], d.clocks.accumulator_s) ||
                    !parse_fhex(t[3], d.clocks.last_dt_s)) { r.error = "bad_clock"; return r; }
            } else if (k == "owner_rev" && t.size() == 1 + kOwnerCount) {
                for (int i = 0; i < kOwnerCount; ++i) {
                    if (!parse_u64(t[1 + i], d.owner_rev[i])) { r.error = "bad_owner_rev"; return r; }
                }
            } else if (k == "owner_part" && t.size() == 3) {
                uint64_t idx = 0;
                if (!parse_u64(t[1], idx) || idx >= static_cast<uint64_t>(kOwnerCount)) { r.error = "bad_owner_part_idx"; return r; }
                if (seen_owner[idx]) { r.error = "duplicate_owner_part"; return r; }
                seen_owner[idx] = true;
                if (t[2] != "-") {
                    if (!hex_decode(t[2], d.owner_parts[idx])) { r.error = "bad_owner_part_hex"; return r; }
                }
            } else if (k == "body_v1") {
                if (t.size() < 11) { r.error = "body_v1_short"; return r; }
                Body b;
                b.id = t[1];
                uint64_t u = 0;
                if (!parse_u64(t[2], u) || u >= static_cast<uint64_t>(kOwnerCount)) { r.error = "body_v1_owner"; return r; }
                b.owner = static_cast<int>(u);
                if (!parse_u64(t[3], b.generation) || !parse_u64(t[4], b.revision) || !parse_fhex(t[5], b.mass_kg) ||
                    !parse_fhex(t[6], b.charge_C) || !parse_fhex(t[7], b.internal_energy_J) ||
                    !parse_fhex(t[8], b.temperature_K) || !parse_fhex(t[9], b.solid_fraction)) {
                    r.error = "body_v1_fields"; return r;
                }
                uint64_t ncomp = 0;
                if (!parse_u64(t[10], ncomp) || ncomp > kMaxComposition) { r.error = "body_v1_ncomp"; return r; }
                if (t.size() != 11 + ncomp * 2) { r.error = "body_v1_token_count"; return r; }
                for (uint64_t i = 0; i < ncomp; ++i) {
                    double frac = 0.0;
                    if (!safe_token(t[11 + i * 2]) || !parse_fhex(t[12 + i * 2], frac)) { r.error = "body_v1_comp"; return r; }
                    b.composition.push_back({t[11 + i * 2], frac});
                }
                b.residency = 0;
                b.fuel_s = 0.0;
                b.remaining_fuel_s = 0.0;
                b.burning = false;
                b.destroying = false;
                if (d.bodies.size() >= kMaxBodies) { r.error = "too_many_bodies"; return r; }
                d.bodies.push_back(std::move(b));
            } else {
                r.error = "unknown_legacy_key_" + k; return r;
            }
            continue;
        }
        // schema 2
        auto once = [&](const std::string& key) -> bool {
            if (!seen_scalar.insert(key).second) { r.error = "duplicate_" + key; return false; }
            return true;
        };
        if (k == "kind" && t.size() == 2) {
            if (!once("kind")) return r;
            if (t[1] == "full") d.is_delta = false;
            else if (t[1] == "delta") d.is_delta = true;
            else { r.error = "bad_kind"; return r; }
        } else if (k == "world" && t.size() == 2) { if (!once("world")) return r; d.world_id = t[1]; }
        else if (k == "zone" && t.size() == 2) { if (!once("zone")) return r; d.zone_id = t[1]; }
        else if (k == "epoch" && t.size() == 2) { if (!once("epoch")) return r; if (!parse_i64(t[1], d.epoch)) { r.error = "bad_epoch"; return r; } }
        else if (k == "revision" && t.size() == 2) { if (!once("revision")) return r; if (!parse_u64(t[1], d.revision)) { r.error = "bad_revision"; return r; } }
        else if (k == "generation" && t.size() == 2) { if (!once("generation")) return r; if (!parse_u64(t[1], d.generation)) { r.error = "bad_generation"; return r; } }
        else if (k == "next_body_generation" && t.size() == 2) { if (!once("next_body_generation")) return r; if (!parse_u64(t[1], d.next_body_generation)) { r.error = "bad_next_body_generation"; return r; } }
        else if (k == "watermark" && t.size() == 2) { if (!once("watermark")) return r; if (!parse_u64(t[1], d.replay_watermark)) { r.error = "bad_watermark"; return r; } }
        else if (k == "base_revision" && t.size() == 2) { if (!once("base_revision")) return r; if (!parse_u64(t[1], d.base_revision)) { r.error = "bad_base_revision"; return r; } }
        else if (k == "base_generation" && t.size() == 2) { if (!once("base_generation")) return r; if (!parse_u64(t[1], d.base_generation)) { r.error = "bad_base_generation"; return r; } }
        else if (k == "base_checksum" && t.size() == 2) { if (!once("base_checksum")) return r; d.base_checksum = t[1]; }
        else if (k == "clock" && t.size() == 5) {
            if (!once("clock")) return r;
            if (!parse_u64(t[1], d.clocks.tick) || !parse_fhex(t[2], d.clocks.debt_s) ||
                !parse_fhex(t[3], d.clocks.accumulator_s) || !parse_fhex(t[4], d.clocks.last_dt_s)) { r.error = "bad_clock"; return r; }
        } else if (k == "owner_rev" && t.size() == 1 + kOwnerCount) {
            if (!once("owner_rev")) return r;
            for (int i = 0; i < kOwnerCount; ++i) if (!parse_u64(t[1 + i], d.owner_rev[i])) { r.error = "bad_owner_rev"; return r; }
        } else if (k == "owner_part" && t.size() == 3) {
            uint64_t idx = 0;
            if (!parse_u64(t[1], idx) || idx >= static_cast<uint64_t>(kOwnerCount)) { r.error = "bad_owner_part_idx"; return r; }
            if (seen_owner[idx]) { r.error = "duplicate_owner_part"; return r; }
            seen_owner[idx] = true;
            if (t[2] != "-") { if (!hex_decode(t[2], d.owner_parts[idx])) { r.error = "bad_owner_part_hex"; return r; } }
        } else if (k == "tombstone" && t.size() == 3) {
            uint64_t gen = 0;
            if (!safe_token(t[1]) || !parse_u64(t[2], gen) || gen == 0) { r.error = "bad_tombstone"; return r; }
            if (!d.tombstones.emplace(t[1], gen).second) { r.error = "duplicate_tombstone"; return r; }
            if (d.tombstones.size() > kMaxTombstones) { r.error = "too_many_tombstones"; return r; }
        } else if (k == "replay" && t.size() == 3) {
            uint64_t seq = 0;
            if (!parse_u64(t[1], seq) || seq == 0 || !safe_token(t[2])) { r.error = "bad_replay"; return r; }
            d.replay_recent.push_back({seq, t[2]});
            if (d.replay_recent.size() > kMaxReplayRecent) { r.error = "replay_window_too_large"; return r; }
        } else if (k == "removed" && t.size() == 2) {
            if (!safe_token(t[1])) { r.error = "bad_removed"; return r; }
            d.removed.push_back(t[1]);
        } else if (k == "body") {
            Body b;
            if (!parse_body_tokens(t, 1, b, r.error)) return r;
            if (d.bodies.size() >= kMaxBodies) { r.error = "too_many_bodies"; return r; }
            d.bodies.push_back(std::move(b));
        } else {
            r.error = "unknown_key_" + k; return r;
        }
    }
    if (!seen_end) { r.error = "missing_END"; return r; }
    if (schema == kSchemaCurrent) {
        for (const char* key : {"kind", "world", "zone", "epoch", "revision", "generation", "next_body_generation",
                                "watermark", "base_revision", "base_generation", "base_checksum", "clock", "owner_rev"}) {
            if (!seen_scalar.count(key)) { r.error = std::string("missing_") + key; return r; }
        }
        for (int i = 0; i < kOwnerCount; ++i) if (!seen_owner[i]) { r.error = "missing_owner_part"; return r; }
        std::sort(d.bodies.begin(), d.bodies.end(), [](const Body& a, const Body& b) { return a.id < b.id; });
        for (auto& b : d.bodies) {
            std::sort(b.composition.begin(), b.composition.end(),
                      [](const auto& a, const auto& c) { return a.first < c.first; });
        }
        std::sort(d.replay_recent.begin(), d.replay_recent.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        std::sort(d.removed.begin(), d.removed.end());
        std::string err;
        if (!validate_snapshot_data(d, err)) { r.error = "validation: " + err; return r; }
        r.data = std::move(d);
        r.ok = true;
        r.migrated = false;
        return r;
    }
    // legacy v1: required fields and migration
    for (const char* key : {"world", "zone", "epoch", "revision", "clock", "owner_rev"}) {
        bool found = false;
        for (size_t li = 2; li < lines.size(); ++li) {
            auto t = split_ws(lines[li]);
            if (!t.empty() && t[0] == key) { found = true; break; }
        }
        if (!found) { r.error = std::string("missing_legacy_") + key; return r; }
    }
    for (int i = 0; i < kOwnerCount; ++i) if (!seen_owner[i]) { r.error = "missing_legacy_owner_part"; return r; }
    if (d.world_id.empty() || d.zone_id.empty()) { r.error = "missing_legacy_ids"; return r; }
    // migrate v1 -> v2 defaults
    d.schema = kSchemaCurrent;
    d.is_delta = false;
    d.generation = d.revision;
    d.next_body_generation = 1;
    d.replay_watermark = 0;
    d.base_revision = 0;
    d.base_generation = 0;
    d.base_checksum = "-";
    d.clocks.debt_s = 0.0;
    d.tombstones.clear();
    d.replay_recent.clear();
    for (auto& b : d.bodies) {
        b.residency = 0;
        b.fuel_s = 0.0;
        b.remaining_fuel_s = 0.0;
        b.burning = false;
        b.destroying = false;
        d.next_body_generation = std::max(d.next_body_generation, b.generation + 1);
        std::sort(b.composition.begin(), b.composition.end(),
                  [](const auto& a, const auto& c) { return a.first < c.first; });
    }
    std::sort(d.bodies.begin(), d.bodies.end(), [](const Body& a, const Body& b) { return a.id < b.id; });
    for (int i = 0; i < kOwnerCount; ++i) d.owner_rev[i] = d.revision;
    std::string err;
    if (!validate_snapshot_data(d, err)) { r.error = "migration_validation: " + err; return r; }
    r.data = std::move(d);
    r.ok = true;
    r.migrated = true;
    return r;
}

// ---------------------------------------------------------------------------
// delta application
// ---------------------------------------------------------------------------
inline bool apply_delta(const WorldState& base, const SnapshotData& delta, WorldState& out, std::string& err) {
    if (!delta.is_delta) { err = "not_a_delta"; return false; }
    if (base.world_id != delta.world_id || base.zone_id != delta.zone_id || base.epoch != delta.epoch) {
        err = "delta_identity_mismatch"; return false;
    }
    if (base.revision != delta.base_revision || base.generation != delta.base_generation) {
        err = "delta_base_revision_mismatch"; return false;
    }
    if (delta.revision <= base.revision) { err = "delta_not_newer"; return false; }
    WorldState s = base;
    for (const auto& id : delta.removed) {
        if (!s.bodies.erase(id)) { err = "delta_removed_missing_" + id; return false; }
    }
    for (const auto& b : delta.bodies) s.bodies[b.id] = b;
    s.revision = delta.revision;
    s.generation = delta.generation;
    s.next_body_generation = delta.next_body_generation;
    s.replay_watermark = delta.replay_watermark;
    s.clocks = delta.clocks;
    s.owner_rev = delta.owner_rev;
    s.owner_parts = delta.owner_parts;
    s.tombstones = delta.tombstones;
    s.replay_recent = delta.replay_recent;
    std::string e;
    if (!validate_full_state(s, e)) { err = "delta_validation: " + e; return false; }
    out = std::move(s);
    return true;
}

inline bool state_equal(const WorldState& a, const WorldState& b, std::string& why) {
    if (a.world_id != b.world_id || a.zone_id != b.zone_id || a.epoch != b.epoch || a.revision != b.revision ||
        a.generation != b.generation || a.next_body_generation != b.next_body_generation ||
        a.replay_watermark != b.replay_watermark) { why = "header_mismatch"; return false; }
    if (!clocks_same(a.clocks, b.clocks)) { why = "clock_mismatch"; return false; }
    if (a.owner_rev != b.owner_rev || a.owner_parts != b.owner_parts) { why = "owner_mismatch"; return false; }
    if (a.tombstones != b.tombstones) { why = "tombstone_mismatch"; return false; }
    if (a.replay_recent != b.replay_recent) { why = "replay_mismatch"; return false; }
    if (a.bodies.size() != b.bodies.size()) { why = "body_count_mismatch"; return false; }
    auto ia = a.bodies.begin(), ib = b.bodies.begin();
    for (; ia != a.bodies.end(); ++ia, ++ib) {
        if (ia->first != ib->first || !body_same(ia->second, ib->second)) { why = "body_mismatch_" + ia->first; return false; }
    }
    why.clear();
    return true;
}

inline bool world_from_full_snapshot(const SnapshotData& d, WorldState& out, std::string& err) {
    if (d.is_delta) { err = "not_full"; return false; }
    WorldState s;
    s.world_id = d.world_id; s.zone_id = d.zone_id; s.epoch = d.epoch; s.revision = d.revision;
    s.generation = d.generation; s.next_body_generation = d.next_body_generation;
    s.replay_watermark = d.replay_watermark; s.clocks = d.clocks; s.owner_rev = d.owner_rev;
    s.owner_parts = d.owner_parts; s.tombstones = d.tombstones; s.replay_recent = d.replay_recent;
    for (const auto& b : d.bodies) s.bodies[b.id] = b;
    std::string e;
    if (!validate_full_state(s, e)) { err = e; return false; }
    out = std::move(s);
    return true;
}

inline std::shared_ptr<const Snapshot> full_snapshot_from_state(const WorldState& s) {
    SnapshotData d;
    d.schema = kSchemaCurrent;
    d.is_delta = false;
    d.world_id = s.world_id; d.zone_id = s.zone_id; d.epoch = s.epoch; d.revision = s.revision;
    d.generation = s.generation; d.next_body_generation = s.next_body_generation;
    d.replay_watermark = s.replay_watermark; d.clocks = s.clocks; d.owner_rev = s.owner_rev;
    d.owner_parts = s.owner_parts; d.tombstones = s.tombstones; d.replay_recent = s.replay_recent;
    d.bodies.reserve(s.bodies.size());
    for (const auto& kv : s.bodies) d.bodies.push_back(kv.second);
    return make_snapshot(std::move(d));
}

// ---------------------------------------------------------------------------
// file wrapper (header + payload checksum) and legacy file version
// ---------------------------------------------------------------------------
struct FileWrapResult {
    bool ok = false;
    std::string file;
    std::string payload_sha256;
    std::string error;
};

inline FileWrapResult wrap_file(const std::string& payload, int file_version = kFileVersion) {
    FileWrapResult r;
    if (payload.size() > kMaxPayloadBytes) { r.error = "payload_too_large"; return r; }
    if (file_version < 1 || file_version > kFileVersion) { r.error = "bad_file_version"; return r; }
    r.payload_sha256 = sha256_hex(payload);
    r.file = "H6FILE " + std::to_string(file_version) + "\n";
    r.file += "length " + std::to_string(payload.size()) + "\n";
    r.file += "sha256 " + r.payload_sha256 + "\n---\n";
    r.file += payload;
    r.ok = true;
    return r;
}

struct FileUnwrapResult {
    bool ok = false;
    bool unsupported = false;
    int file_version = 0;
    std::string payload;
    std::string payload_sha256;
    std::string error;
};

inline FileUnwrapResult unwrap_file(const std::string& bytes) {
    FileUnwrapResult r;
    if (bytes.size() > kMaxFileBytes) { r.error = "file_too_large"; return r; }
    size_t p1 = bytes.find('\n');
    if (p1 == std::string::npos) { r.error = "truncated_header"; return r; }
    auto first = split_ws(bytes.substr(0, p1));
    if (first.size() != 2 || first[0] != "H6FILE") { r.error = "bad_file_magic"; return r; }
    uint64_t fv = 0;
    if (!parse_u64(first[1], fv)) { r.error = "bad_file_version_number"; return r; }
    if (fv < 1 || fv > static_cast<uint64_t>(kFileVersion)) {
        r.unsupported = true; r.error = "unsupported_file_version_" + std::to_string(fv); return r;
    }
    r.file_version = static_cast<int>(fv);
    size_t p2 = bytes.find('\n', p1 + 1);
    if (p2 == std::string::npos) { r.error = "truncated_length_line"; return r; }
    auto l2 = split_ws(bytes.substr(p1 + 1, p2 - p1 - 1));
    uint64_t length = 0;
    if (l2.size() != 2 || l2[0] != "length" || !parse_u64(l2[1], length)) { r.error = "bad_length_line"; return r; }
    if (length > kMaxPayloadBytes) { r.error = "payload_too_large"; return r; }
    size_t p3 = bytes.find('\n', p2 + 1);
    if (p3 == std::string::npos) { r.error = "truncated_sha_line"; return r; }
    auto l3 = split_ws(bytes.substr(p2 + 1, p3 - p2 - 2 + 1));
    if (l3.size() != 2 || l3[0] != "sha256" || !is_hex64(l3[1])) { r.error = "bad_sha_line"; return r; }
    const std::string expected = l3[1];
    size_t p4 = bytes.find('\n', p3 + 1);
    if (p4 == std::string::npos) { r.error = "truncated_separator"; return r; }
    if (bytes.substr(p3 + 1, p4 - p3 - 1) != "---") { r.error = "bad_separator"; return r; }
    size_t off = p4 + 1;
    if (bytes.size() - off < length) { r.error = "truncated_payload"; return r; }
    if (bytes.size() - off != length) { r.error = "length_mismatch"; return r; }
    r.payload = bytes.substr(off, length);
    r.payload_sha256 = sha256_hex(r.payload);
    if (r.payload_sha256 != expected) {
        // separate error code only for checksum; callers map to corrupt
        r.error = "checksum_mismatch"; return r;
    }
    r.ok = true;
    return r;
}

}  // namespace h6
