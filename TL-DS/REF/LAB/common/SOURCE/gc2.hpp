// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/gc2.hpp
//
// Hardened conservation / transaction layer on top of the project headers
// uct.hpp (and only uct.hpp).  It replaces the Opus-1 gc_core.hpp for every
// use: gc_core.hpp is kept unchanged as the "before" artefact.
//
// What changed vs gc_core.hpp (each item has a red/green test in TESTS/):
//   D01 src==dst is refused (was: commit overwrote the same entity).
//   D02 mass transfer carries the source's specific momentum and angular
//       momentum; the kinetic-energy defect is booked to an EXPLICIT channel
//       (Channels::kinetic_J), never into U; gravity work -> Channels::gravity_J.
//   D03 revision / generation / ticket counters never wrap: UINT64_MAX refuses.
//   D04 a ticket is bound to (world, epoch, src gen, dst gen, revisions): a
//       retire/recreate between prepare and commit is refused.
//   D05 one path only: apply() == prepare() + commit(); a direct commit of a
//       forged object is impossible (no public Prepared; tickets only).
//   D06 the caller never owns mutable prepared state: tickets are looked up in
//       the world's own pending table.
//   D07 lifecycle: abort removes the ticket; commit twice -> ticket_used;
//       ticket of another world -> ticket_wrong_world.
//   D08 PE is 0 when use_gravity=false; gravity must be finite; channel
//       arithmetic is overflow-checked.
//   D09 finite operands whose sums overflow (1e308+1e308) are refused.
//   D10 create() validates; retire() refuses a live holder with mass;
//       destroy() is the only way matter leaves the world and it is booked to
//       explicit destroyed_* channels; a full-mass transfer is refused.
//   D11 signed charge, negative U, -0.0 normalisation, NaN/Inf refused before
//       hashing; payload equality is exact on canonical bits (no hash collision
//       can alias two payloads).
//   D12 strong exception guarantee: prepare() allocates; commit() is noexcept
//       (swaps + checked scalar adds only).  Single-threaded by construction:
//       no thread-safety is claimed.
//   D13 bounded idempotency journal (H04): key = (src id, src generation, seq),
//       window W; seq <= hwm-W is refused as too_old (never re-applied); the
//       journal is O(W) per source and can be serialised / restored.
//   D14 external exchange (H-F, closes HD-4): World::exchange() is the only
//       way ENERGY crosses the world boundary; it writes the six boundary
//       channels heat_in / heat_out / radiation / chemical / field / work_ext
//       (before D14 no transaction wrote them).  Signed flow: energy_J > 0
//       enters the world (the holder's U grows), < 0 leaves.  Idempotent in
//       its own journal (key = (entity, generation, seq), same window W),
//       revision-bumped, expect_* checks, no overflow, U may not go negative.
//       work_ext_J keeps the CONSERVATION-CONTRACT §3 sign (work ON the world,
//       + in): outflow() subtracts it.  Mass and charge still leave ONLY
//       through destroy().
//
// Evidence level: CPU_TESTS_PASS (standalone, no UE).
#pragma once

#include "uct.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace gc2 {

using uct::State;
using uct::Vec3;
using uct::SpeciesAmount;

// ------------------------------------------------------------------ result codes

enum class Code : int {
    ok = 0,
    self_transfer,
    negative_mass,
    nonfinite,
    unknown_owner,
    owner_dead,
    stale_revision,
    stale_generation,
    stale_epoch,
    payload_mismatch,
    validation_failed,
    overflow,
    composition_mismatch,
    transfer_exceeds_mass,
    refused_atomic,
    revision_exhausted,
    ticket_invalid,
    ticket_used,
    ticket_wrong_world,
    too_old,
    conflict,
    retired_nonzero_mass,
    insufficient_internal_energy,
    gravity_invalid,
    invalid_state,
    invalid_seq,
    idem_corrupt,
    pending,          // prepared, outcome not yet decided (crash window)
    epoch_exhausted,  // world epoch saturated: structural change cannot be tracked -> fail closed
};

inline const char* code_name(Code c) {
    switch (c) {
        case Code::ok: return "ok";
        case Code::self_transfer: return "self_transfer";
        case Code::negative_mass: return "negative_mass";
        case Code::nonfinite: return "nonfinite";
        case Code::unknown_owner: return "unknown_owner";
        case Code::owner_dead: return "owner_dead";
        case Code::stale_revision: return "stale_revision";
        case Code::stale_generation: return "stale_generation";
        case Code::stale_epoch: return "stale_epoch";
        case Code::payload_mismatch: return "payload_mismatch";
        case Code::validation_failed: return "validation_failed";
        case Code::overflow: return "overflow";
        case Code::composition_mismatch: return "composition_mismatch";
        case Code::transfer_exceeds_mass: return "transfer_exceeds_mass";
        case Code::refused_atomic: return "refused_atomic";
        case Code::revision_exhausted: return "revision_exhausted";
        case Code::ticket_invalid: return "ticket_invalid";
        case Code::ticket_used: return "ticket_used";
        case Code::ticket_wrong_world: return "ticket_wrong_world";
        case Code::too_old: return "too_old";
        case Code::conflict: return "conflict";
        case Code::retired_nonzero_mass: return "retired_nonzero_mass";
        case Code::insufficient_internal_energy: return "insufficient_internal_energy";
        case Code::gravity_invalid: return "gravity_invalid";
        case Code::invalid_state: return "invalid_state";
        case Code::invalid_seq: return "invalid_seq";
        case Code::idem_corrupt: return "idem_corrupt";
        case Code::pending: return "pending";
        case Code::epoch_exhausted: return "epoch_exhausted";
    }
    return "?";
}

// ------------------------------------------------------------------ channels
//
// Closed world:   E_closed = sum(U + KE + PE)
// Invariant:      E_closed + Channels::outflow()  ==  E_closed(0) + outflow(0)
// outflow() > 0 means energy LEFT the closed world through a named channel.
struct Channels {
    double work_ext_J = 0.0;
    double heat_in_J = 0.0;
    double heat_out_J = 0.0;
    double radiation_J = 0.0;
    double chemical_J = 0.0;
    double field_J = 0.0;
    double destruction_J = 0.0;
    double gravity_J = 0.0;     // PE change booked on mass redistribution
    double kinetic_J = 0.0;     // KE defect of a transfer (dissipation / absorption)
    double destroyed_energy_J = 0.0;  // U+KE of destroyed holders (mirrored in destruction_J)
    double destroyed_mass_kg = 0.0;   // matter that left the world through destroy()
    double destroyed_charge_C = 0.0;

    double outflow() const {
        // CONSERVATION-CONTRACT.md §3 sign table: work_ext_J is external work ON
        // the world (+ in), heat_in_J is heat in, heat_out_J is heat out,
        // radiation/chemical/field are signed.  outflow() turns every one of
        // them into "energy that LEFT the world": the inflow-typed channels are
        // subtracted, the outflow-typed ones added.
        return -work_ext_J + heat_out_J - heat_in_J - radiation_J - chemical_J - field_J +
               destruction_J + gravity_J + kinetic_J;
    }
};

// checked scalar accumulation: returns false and leaves x untouched on overflow
inline bool add_checked(double& x, double v) {
    if (!std::isfinite(x) || !std::isfinite(v)) return false;
    const double s = x + v;
    if (!std::isfinite(s)) return false;
    x = s;
    return true;
}

// ------------------------------------------------------------------ payload key
//
// Exact canonical payload.  -0.0 is normalised to +0.0; NaN/Inf are refused by
// prepare() before a key is built.  Two payloads are equal iff every canonical
// bit pattern is equal: no hash collision can alias two different payloads.
struct PayloadKey {
    uint64_t mass_bits = 0, charge_bits = 0, u_bits = 0;
    uint64_t dst = 0, exp_rev_src = 0, exp_rev_dst = 0;
    uint64_t exp_gen_src = 0, exp_gen_dst = 0, exp_epoch = 0;
    bool operator==(const PayloadKey& o) const {
        return mass_bits == o.mass_bits && charge_bits == o.charge_bits && u_bits == o.u_bits &&
               dst == o.dst && exp_rev_src == o.exp_rev_src && exp_rev_dst == o.exp_rev_dst &&
               exp_gen_src == o.exp_gen_src && exp_gen_dst == o.exp_gen_dst && exp_epoch == o.exp_epoch;
    }
    bool operator!=(const PayloadKey& o) const { return !(*this == o); }
};

inline uint64_t canon_bits(double x) {
    if (x == 0.0) x = 0.0;               // -0.0 -> +0.0
    uint64_t b;
    std::memcpy(&b, &x, sizeof b);
    return b;
}

inline PayloadKey make_payload(const struct Request& r);

// ------------------------------------------------------------------ request

struct Request {
    uint64_t src = 0;
    uint64_t dst = 0;
    uint64_t seq = 0;                 // idempotency key, unique per (src, src generation); >= 1
    double mass_kg = 0.0;
    double charge_C = 0.0;
    double internal_energy_J = 0.0;
    uint64_t expect_rev_src = 0;      // 0 = no optimistic check
    uint64_t expect_rev_dst = 0;
    uint64_t expect_gen_src = 0;
    uint64_t expect_gen_dst = 0;
    uint64_t expect_epoch = 0;        // world epoch the caller believes it is in; 0 = no check
};

inline PayloadKey make_payload(const Request& r) {
    PayloadKey k;
    k.mass_bits = canon_bits(r.mass_kg);
    k.charge_bits = canon_bits(r.charge_C);
    k.u_bits = canon_bits(r.internal_energy_J);
    k.dst = r.dst;
    k.exp_rev_src = r.expect_rev_src;
    k.exp_rev_dst = r.expect_rev_dst;
    k.exp_gen_src = r.expect_gen_src;
    k.exp_gen_dst = r.expect_gen_dst;
    k.exp_epoch = r.expect_epoch;
    return k;
}

// ------------------------------------------------------------------ entities

struct Entity {
    uct::State state;
    uint64_t revision = 1;
    uint64_t generation = 0;
    uint64_t owner = 0;
    bool alive = true;
};

// ------------------------------------------------------------------ bounded idempotency journal (D13)
//
// Per (src, src generation):
//   hwm  - highest sequence number ever recorded;
//   win  - records for seq in (hwm - window, hwm]  (a gap that was never used is "fresh").
// Lookup:
//   seq > hwm                    -> fresh
//   hwm-window < seq <= hwm      -> in win: equal payload -> replay(stored code);
//                                   different payload -> conflict;
//                                   not in win -> fresh
//   seq <= hwm - window          -> too_old   (the record may have been evicted:
//                                              it is NEVER re-applied)
// Memory: O(window) per source.  Eviction happens only when hwm advances; an
// evicted seq can therefore only ever be refused, not re-applied.
class IdemLog {
public:
    enum class Lookup { fresh, replay, conflict, too_old };

    struct Rec {
        PayloadKey payload;
        Code code = Code::ok;
    };

    explicit IdemLog(uint64_t window = 1024, uint64_t max_sources = 4096,
                     uint64_t floors_cap = 65536)
        : window_(window ? window : 1), max_sources_(max_sources ? max_sources : 1),
          floors_cap_(floors_cap ? floors_cap : 1) {}

    uint64_t window() const { return window_; }
    uint64_t max_sources() const { return max_sources_; }
    uint64_t floors_cap() const { return floors_cap_; }
    // Memory bound: records <= max_sources * window; floor entries <= floors_cap.
    // When the floor map is full, the log fails CLOSED (saturated_ = true): every
    // source that has no live window is refused with too_old instead of being
    // treated as fresh.  Nothing is forgotten: a refused seq is never re-applied.
    bool saturated() const { return saturated_; }

    // Semantics (01_TRANSACTIONS):
    //   * seq <= floor(src, gen)   -> too_old  (watermark of an evicted/tombstoned
    //                                            source; the operation is NEVER re-applied)
    //   * seq > hwm                -> fresh
    //   * hwm-window < seq <= hwm  -> in win: equal payload -> replay(stored code);
    //                                 different payload -> conflict; absent -> fresh (a gap)
    //   * seq <= hwm - window      -> too_old  (the record may have been evicted)
    // Memory bound: at most max_sources_ windowed sources, each with <= window_ records
    // (max_sources_ * window_ records).  When a new source needs room, the least recently
    // used window is dropped but its watermark hwm moves to the compact floor map
    // (one uint64 per evicted source).  A destroyed/retired source loses its floor too:
    // its id is never reused, so a request to it is refused by the entity check first.
    Lookup lookup(uint64_t src, uint64_t gen, uint64_t seq, const PayloadKey& p, Code* stored = nullptr) const {
        const auto key = std::make_pair(src, gen);
        const auto fl = floor_.find(key);
        if (fl != floor_.end() && seq <= fl->second) { ++too_old_; return Lookup::too_old; }
        const auto s = src_.find(key);
        if (s == src_.end()) {
            if (saturated_) { ++too_old_; return Lookup::too_old; }   // fail closed
            return Lookup::fresh;
        }
        const Src& st = s->second;
        if (seq > st.hwm) return Lookup::fresh;
        if (st.hwm >= window_ && seq <= st.hwm - window_) { ++too_old_; return Lookup::too_old; }
        const auto it = st.win.find(seq);
        if (it == st.win.end()) return Lookup::fresh;
        if (it->second.payload == p) { if (stored) *stored = it->second.code; return Lookup::replay; }
        return Lookup::conflict;
    }

    bool record(uint64_t src, uint64_t gen, uint64_t seq, const PayloadKey& p, Code c) {
        const auto key = std::make_pair(src, gen);
        const auto fl = floor_.find(key);
        if (fl != floor_.end() && seq <= fl->second) return false;   // never re-applied
        auto it = src_.find(key);
        if (it == src_.end()) {
            if (saturated_) return false;                            // fail closed: no new windows
            if (src_.size() >= max_sources_) evict_lru();
            if (saturated_) return false;
            it = src_.emplace(key, Src{}).first;
            it->second.hwm = (fl != floor_.end()) ? fl->second : 0;
        }
        Src& st = it->second;
        if (seq > st.hwm) st.hwm = seq;
        st.win[seq] = Rec{p, c};
        st.last = ++clock_;
        const uint64_t lo = (st.hwm > window_) ? st.hwm - window_ : 0;
        while (!st.win.empty() && st.win.begin()->first <= lo) { st.win.erase(st.win.begin()); ++evictions_; }
        return true;
    }

    // can_record(): true if put() for this (src, gen) will actually store a record.
    // False only in the saturated state for a source without a live window (fail
    // closed): the caller must refuse the operation BEFORE mutating any state.
    bool can_record(uint64_t src, uint64_t gen) const {
        const auto key = std::make_pair(src, gen);
        if (src_.count(key)) return true;
        if (saturated_) return false;
        if (src_.size() < max_sources_) return true;
        if (floor_.size() < floors_cap_) return true;
        auto victim = src_.begin();
        for (auto it = src_.begin(); it != src_.end(); ++it)
            if (it->second.last < victim->second.last) victim = it;
        return floor_.count(victim->first) > 0;
    }

    // put(): allocate a record (may throw); returns false if nothing was stored
    // (saturated, no room).  update(): noexcept, no allocation; erase(): noexcept.
    bool put(uint64_t src, uint64_t gen, uint64_t seq, const PayloadKey& p, Code c) {
        return record(src, gen, seq, p, c);
    }
    void update(uint64_t src, uint64_t gen, uint64_t seq, Code c) noexcept {
        auto s = src_.find({src, gen});
        if (s == src_.end()) return;
        auto it = s->second.win.find(seq);
        if (it != s->second.win.end()) it->second.code = c;
    }
    void erase(uint64_t src, uint64_t gen, uint64_t seq) noexcept {
        auto s = src_.find({src, gen});
        if (s == src_.end()) return;
        s->second.win.erase(seq);
    }

    // Tombstone: drop the window and keep the watermark in the floor map.
    // `dead` means the source id is gone forever (its entity was destroyed; ids are
    // never reused) -> the floor is not needed and is removed.
    void tombstone(uint64_t src, uint64_t gen, bool dead = false) noexcept {
        const auto key = std::make_pair(src, gen);
        uint64_t h = 0;
        auto s = src_.find(key);
        if (s != src_.end()) { h = s->second.hwm; src_.erase(s); }
        auto fl = floor_.find(key);
        if (fl != floor_.end()) { h = std::max(h, fl->second); }
        if (dead) { floor_.erase(key); ++dead_sources_; }
        else if (h > 0) {
            if (floor_.find(key) == floor_.end() && floor_.size() >= floors_cap_) {
                saturated_ = true; floor_.clear();
            } else if (floor_.find(key) == floor_.end() || floor_[key] < h) {
                floor_[key] = h;
            }
        }
        ++tombstones_;
    }

    size_t entries() const { size_t n = 0; for (const auto& kv : src_) n += kv.second.win.size(); return n; }
    size_t sources() const { return src_.size(); }
    size_t floors() const { return floor_.size(); }
    size_t tombstones() const { return tombstones_; }
    size_t dead_sources() const { return dead_sources_; }
    size_t floor_entries() const { return floor_.size(); }
    uint64_t evictions() const { return evictions_; }
    uint64_t too_old_hits() const { return too_old_; }
    void reset_counters() { evictions_ = 0; too_old_ = 0; tombstones_ = 0; dead_sources_ = 0; }

    // --- persistence (canonical text + FNV-1a checksum over the body) ---------
    // V2 (01_TRANSACTIONS): window, max_sources, clock; per source hwm, n, last;
    // entries; floor map.  V1 (00_RECOVERY) is still accepted by deserialize().
    std::string serialize() const {
        std::string body = "GC2IDEM3\n";
        body += std::to_string(window_) + " " + std::to_string(max_sources_) + " " +
                std::to_string(clock_) + " " + std::to_string(floors_cap_) + " " +
                (saturated_ ? "1" : "0") + "\n";
        body += std::to_string(src_.size()) + "\n";
        char buf[512];
        for (const auto& kv : src_) {
            body += std::to_string(kv.first.first) + " " + std::to_string(kv.first.second) + " " +
                    std::to_string(kv.second.hwm) + " " + std::to_string(kv.second.win.size()) + " " +
                    std::to_string(kv.second.last) + "\n";
            for (const auto& e : kv.second.win) {
                const PayloadKey& k = e.second.payload;
                std::snprintf(buf, sizeof buf, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %d\n",
                              (unsigned long long)e.first, (unsigned long long)k.mass_bits,
                              (unsigned long long)k.charge_bits, (unsigned long long)k.u_bits,
                              (unsigned long long)k.dst, (unsigned long long)k.exp_rev_src,
                              (unsigned long long)k.exp_rev_dst, (unsigned long long)k.exp_gen_src,
                              (unsigned long long)k.exp_gen_dst, (unsigned long long)k.exp_epoch,
                              (int)e.second.code);
                body += buf;
            }
        }
        body += std::to_string(floor_.size()) + "\n";
        for (const auto& kv : floor_) {
            body += std::to_string(kv.first.first) + " " + std::to_string(kv.first.second) + " " +
                    std::to_string(kv.second) + "\n";
        }
        char tail[64];
        std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)fnv(body));
        return body + tail;
    }

    bool deserialize(const std::string& text, std::string& err) {
        if (text.empty() || text.back() != '\n') { err = "trailing_data"; return false; }
        const size_t nl = text.rfind('\n');
        if (nl == std::string::npos || nl == 0) { err = "no_checksum"; return false; }
        const size_t nl2 = text.rfind('\n', nl - 1);
        if (nl2 == std::string::npos) { err = "no_checksum"; return false; }
        const std::string body = text.substr(0, nl2 + 1);
        const std::string sum = text.substr(nl2 + 1, nl - nl2 - 1);
        char want[64];
        std::snprintf(want, sizeof want, "%016llx", (unsigned long long)fnv(body));
        if (sum != want) { err = "checksum"; return false; }
        std::istringstream in(body);
        std::string magic; in >> magic;
        const bool v3 = (magic == "GC2IDEM3");
        const bool v2 = (magic == "GC2IDEM2");
        if (!v3 && !v2 && magic != "GC2IDEM1") { err = "magic"; return false; }
        uint64_t w = 0, ms = max_sources_, clk = 0, fcap = floors_cap_, sat = 0, ns = 0;
        if (v3) { if (!(in >> w >> ms >> clk >> fcap >> sat >> ns)) { err = "header"; return false; } }
        else if (v2) { if (!(in >> w >> ms >> clk >> ns)) { err = "header"; return false; } }
        else { if (!(in >> w >> ns)) { err = "header"; return false; } }
        if (w == 0 || ms == 0 || fcap == 0) { err = "window"; return false; }
        std::map<std::pair<uint64_t, uint64_t>, Src> fresh;
        for (uint64_t i = 0; i < ns; ++i) {
            uint64_t src = 0, gen = 0, hwm = 0, n = 0, last = 0;
            if (v2 || v3) { if (!(in >> src >> gen >> hwm >> n >> last)) { err = "source_header"; return false; } }
            else { if (!(in >> src >> gen >> hwm >> n)) { err = "source_header"; return false; } }
            Src& st = fresh[{src, gen}];
            st.hwm = hwm; st.last = last;
            for (uint64_t j = 0; j < n; ++j) {
                uint64_t seq = 0, c = 0;
                PayloadKey k;
                if (!(in >> seq >> k.mass_bits >> k.charge_bits >> k.u_bits >> k.dst >> k.exp_rev_src >>
                      k.exp_rev_dst >> k.exp_gen_src >> k.exp_gen_dst >> k.exp_epoch >> c)) {
                    err = "entry"; return false;
                }
                if (seq > hwm) { err = "seq_above_hwm"; return false; }
                if (hwm >= w && seq <= hwm - w) { err = "entry_outside_window"; return false; }
                st.win[seq] = Rec{k, static_cast<Code>(c)};
            }
            if (st.win.size() > w) { err = "window_exceeded"; return false; }
        }
        if (fresh.size() > ms) { err = "too_many_sources"; return false; }
        std::map<std::pair<uint64_t, uint64_t>, uint64_t> ffloor;
        if (v2 || v3) {
            uint64_t nf = 0;
            if (!(in >> nf)) { err = "floors"; return false; }
            if (nf > 100000000ULL) { err = "floors"; return false; }
            if (nf > fcap) { err = "floors_above_cap"; return false; }
            for (uint64_t i = 0; i < nf; ++i) {
                uint64_t src = 0, gen = 0, f = 0;
                if (!(in >> src >> gen >> f)) { err = "floor_entry"; return false; }
                ffloor[{src, gen}] = f;
            }
            for (const auto& kv : fresh) {
                auto it = ffloor.find(kv.first);
                if (it != ffloor.end() && it->second > kv.second.hwm) {
                    err = "floor_above_hwm"; return false;
                }
            }
            // an entry must not sit at or below its floor
            for (const auto& kv : fresh) {
                auto it = ffloor.find(kv.first);
                if (it == ffloor.end()) continue;
                for (const auto& e : kv.second.win)
                    if (e.first <= it->second) { err = "entry_below_floor"; return false; }
            }
        }
        window_ = w;
        max_sources_ = ms;
        clock_ = clk;
        floors_cap_ = fcap;
        saturated_ = (sat != 0);
        src_.swap(fresh);
        floor_.swap(ffloor);
        return true;
    }

    static uint64_t fnv(const std::string& s) {
        uint64_t h = 1469598103934665603ULL;
        for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
        return h;
    }

private:
    struct Src {
        uint64_t hwm = 0;
        std::map<uint64_t, Rec> win;
        uint64_t last = 0;       // LRU clock for max_sources_ eviction
    };
    void evict_lru() {
        if (src_.empty()) return;
        auto victim = src_.begin();
        for (auto it = src_.begin(); it != src_.end(); ++it)
            if (it->second.last < victim->second.last) victim = it;
        const uint64_t h = victim->second.hwm;
        const auto key = victim->first;
        src_.erase(victim);
        if (h > 0) {
            auto fl = floor_.find(key);
            if (fl == floor_.end() && floor_.size() >= floors_cap_) {
                saturated_ = true;                 // fail closed: no room for the watermark
                floor_.clear();                    // saturated_ alone refuses every non-window source
            } else if (fl == floor_.end() || fl->second < h) {
                floor_[key] = h;
            }
        }
        ++tombstones_;
    }
    uint64_t window_ = 1024;
    uint64_t max_sources_ = 4096;
    uint64_t floors_cap_ = 65536;
    bool saturated_ = false;
    std::map<std::pair<uint64_t, uint64_t>, Src> src_;
    std::map<std::pair<uint64_t, uint64_t>, uint64_t> floor_;   // compact watermarks
    mutable uint64_t too_old_ = 0;
    uint64_t evictions_ = 0;
    uint64_t tombstones_ = 0;
    uint64_t dead_sources_ = 0;
    uint64_t clock_ = 0;
};

// ------------------------------------------------------------------ ticket

struct Ticket {
    uint64_t id = 0;
    uint64_t world = 0;
    uint64_t epoch = 0;
    bool valid() const { return id != 0; }
};

// ------------------------------------------------------------------ external exchange (D14)

enum class ExchangeChannel : int { heat_in = 0, heat_out = 1, radiation = 2, chemical = 3, field = 4, work_ext = 5 };

struct Exchange {
    uint64_t entity = 0;
    uint64_t seq = 0;                         // idempotency key per (entity, generation); >= 1
    double energy_J = 0.0;                    // > 0 enters the world, < 0 leaves; 0 is refused
    ExchangeChannel channel = ExchangeChannel::heat_in;
    uint64_t expect_revision = 0;             // 0 = no check
    uint64_t expect_generation = 0;
    uint64_t expect_epoch = 0;
};

// ------------------------------------------------------------------ world

class World {
public:
    explicit World(uint64_t world_id = 0, uint64_t window = 1024, uint64_t max_sources = 4096,
                   uint64_t floors_cap = 65536)
        : world_id_(world_id ? world_id : next_world_id_()), idem_(window, max_sources, floors_cap),
          ex_idem_(window, max_sources, floors_cap) {}

    // --- configuration (validated) -------------------------------------------
    bool set_gravity(bool on, double gz) {
        if (!std::isfinite(gz)) { gravity_error_ = true; return false; }
        use_gravity_ = on; gravity_z_ = gz; gravity_error_ = false;
        return true;
    }
    bool use_gravity() const { return use_gravity_; }
    double gravity_z() const { return gravity_z_; }
    bool gravity_error() const { return gravity_error_; }

    uint64_t world_id() const { return world_id_; }
    uint64_t epoch() const { return epoch_; }
    bool epoch_exhausted() const { return epoch_exhausted_; }
    const Channels& channels() const { return channels_; }
    const IdemLog& idem() const { return idem_; }
    IdemLog& idem_mut() { return idem_; }

    // --- energy ---------------------------------------------------------------
    double internal_energy() const {
        double s = 0.0;
        for (const auto& kv : entities_) if (kv.second.alive) s += kv.second.state.internal_energy_J;
        return s;
    }
    double kinetic_energy() const {
        double s = 0.0;
        for (const auto& kv : entities_) {
            if (!kv.second.alive) continue;
            uct::Derived d; std::string e;
            if (uct::derive(kv.second.state, d, e)) s += d.kinetic_J;
        }
        return s;
    }
    double potential_energy() const {
        if (!use_gravity_) return 0.0;
        double s = 0.0;
        for (const auto& kv : entities_) {
            if (!kv.second.alive) continue;
            s += kv.second.state.mass_kg * gravity_z_ * kv.second.state.com_m.z;
        }
        return s;
    }
    double closed_energy() const { return internal_energy() + kinetic_energy() + potential_energy(); }
    void mark_ledger_baseline() { ledger_base_ = closed_energy() + channels_.outflow(); }
    double ledger_residual() const { return (closed_energy() + channels_.outflow()) - ledger_base_; }

    // --- lifetime -------------------------------------------------------------
    // create() validates the state first; an invalid state is refused (0).
    uint64_t create(const uct::State& s, Code* code = nullptr, uint64_t owner_id = 0) {
        const std::string e = uct::validate(s, 1e-9);
        if (!e.empty()) { if (code) *code = Code::invalid_state; return 0; }
        if (generation_counter_ == std::numeric_limits<uint64_t>::max() ||
            next_id_ == std::numeric_limits<uint64_t>::max()) {
            if (code) *code = Code::overflow;
            return 0;
        }
        const uint64_t id = next_id_++;
        Entity ent;
        ent.state = s; ent.owner = owner_id;
        ent.generation = ++generation_counter_;
        entities_[id] = std::move(ent);
        bump_epoch();
        if (code) *code = Code::ok;
        return id;
    }

    // retire() only accepts a holder that no longer carries matter (i.e. already
    // destroyed).  A live holder with mass is refused: matter never disappears
    // silently.  Use destroy() for that, and the mass is booked to a channel.
    Code retire(uint64_t id) {
        auto it = entities_.find(id);
        if (it == entities_.end()) return Code::unknown_owner;
        if (!it->second.alive) return Code::ok;
        if (!(it->second.state.mass_kg > 0.0)) {
            idem_.tombstone(id, it->second.generation, true);
            ex_idem_.tombstone(id, it->second.generation, true);
            it->second.alive = false; bump_epoch(); return Code::ok;
        }
        return Code::retired_nonzero_mass;
    }

    // destroy(): the only way matter leaves the world.  Books mass, charge and
    // energy (U + KE + PE) to explicit channels.
    Code destroy(uint64_t id) {
        auto it = entities_.find(id);
        if (it == entities_.end()) return Code::unknown_owner;
        Entity& e = it->second;
        if (!e.alive) return Code::owner_dead;
        uct::Derived d; std::string derr;
        if (!uct::derive(e.state, d, derr)) return Code::validation_failed;
        double m = channels_.destroyed_mass_kg, q = channels_.destroyed_charge_C;
        double de = channels_.destroyed_energy_J, dest = channels_.destruction_J, grav = channels_.gravity_J;
        const double pe = use_gravity_ ? e.state.mass_kg * gravity_z_ * e.state.com_m.z : 0.0;
        const double e_total = e.state.internal_energy_J + d.kinetic_J + pe;
        if (!add_checked(m, e.state.mass_kg)) return Code::overflow;
        if (!add_checked(q, e.state.charge_C)) return Code::overflow;
        if (!add_checked(de, e_total)) return Code::overflow;
        if (!add_checked(dest, e.state.internal_energy_J + d.kinetic_J)) return Code::overflow;
        if (!add_checked(grav, pe)) return Code::overflow;
        channels_.destroyed_mass_kg = m; channels_.destroyed_charge_C = q;
        channels_.destroyed_energy_J = de; channels_.destruction_J = dest; channels_.gravity_J = grav;
        idem_.tombstone(id, e.generation, true);
        ex_idem_.tombstone(id, e.generation, true);
        e.alive = false;
        bump_epoch();
        return Code::ok;
    }

    // --- external exchange (D14, H-F) ----------------------------------------
    // Energy crosses the world boundary ONLY here (and in destroy(), which is
    // the only way MATTER leaves).  Signed flow: energy_J > 0 means the energy
    // ENTERS the world (the holder's U grows), energy_J < 0 means it LEAVES.
    // Every channel is booked in the sign it has in Channels::outflow(), so
    // outflow() changes by -energy_J and closed_energy() by +energy_J for any
    // of the six:  closed_energy() + channels().outflow() stays constant.
    //   heat_in   heat_in_J  += e      (energy into the world)
    //   heat_out  heat_out_J -= e      (e < 0 raises heat_out_J)
    //   radiation radiation_J += e     (signed exchange with the environment)
    //   chemical  chemical_J  += e     (signed stored chemical energy)
    //   field     field_J     += e     (signed field energy)
    //   work_ext  work_ext_J  += e     (work ON the world, contract §3, + in)
    // Idempotency: own journal ex_idem_, key = (entity, generation, seq); a
    // replay returns the stored code, a different payload is payload_mismatch,
    // seq <= hwm - W is too_old.  A refusal on a fresh seq is stored too (as in
    // begin()), so use a new seq after the state changes.
    static PayloadKey exchange_payload(const Exchange& ex) {
        PayloadKey k;
        k.mass_bits = canon_bits(ex.energy_J);
        k.charge_bits = static_cast<uint64_t>(static_cast<int>(ex.channel));
        k.dst = 0;
        k.exp_rev_src = ex.expect_revision;
        k.exp_rev_dst = ex.expect_generation;
        k.exp_gen_src = ex.expect_epoch;
        return k;
    }

    Code exchange(const Exchange& ex) {
        if (ex.seq == 0) return Code::invalid_seq;
        if (!std::isfinite(ex.energy_J)) return Code::nonfinite;
        if (ex.energy_J == 0.0) return Code::refused_atomic;
        const int ch_i = static_cast<int>(ex.channel);
        if (ch_i < 0 || ch_i > 5) return Code::validation_failed;
        auto it = entities_.find(ex.entity);
        if (it == entities_.end()) return Code::unknown_owner;
        Entity& e = it->second;
        if (!e.alive) return Code::owner_dead;
        if (epoch_exhausted_) return Code::epoch_exhausted;

        const PayloadKey pk = exchange_payload(ex);
        Code stored = Code::ok;
        switch (ex_idem_.lookup(ex.entity, e.generation, ex.seq, pk, &stored)) {
            case IdemLog::Lookup::replay: return stored;
            case IdemLog::Lookup::conflict: return Code::payload_mismatch;
            case IdemLog::Lookup::too_old: return Code::too_old;
            case IdemLog::Lookup::fresh: break;
        }
        if (!ex_idem_.can_record(ex.entity, e.generation)) return Code::too_old;
        auto refuse = [&](Code c) { ex_idem_.put(ex.entity, e.generation, ex.seq, pk, c); return c; };

        if (ex.expect_epoch != 0 && ex.expect_epoch != epoch_) return refuse(Code::stale_epoch);
        if (ex.expect_revision != 0 && ex.expect_revision != e.revision) return refuse(Code::stale_revision);
        if (ex.expect_generation != 0 && ex.expect_generation != e.generation) return refuse(Code::stale_generation);
        if (e.revision == std::numeric_limits<uint64_t>::max()) return refuse(Code::revision_exhausted);

        uct::State s = e.state;
        const double u_new = s.internal_energy_J + ex.energy_J;
        if (!std::isfinite(u_new)) return refuse(Code::overflow);
        if (u_new < 0.0) return refuse(Code::insufficient_internal_energy);
        s.internal_energy_J = u_new;
        if (!uct::validate(s, 1e-9).empty()) return refuse(Code::validation_failed);

        Channels ch = channels_;
        double* sink = nullptr;
        double delta = ex.energy_J;
        switch (ex.channel) {
            case ExchangeChannel::heat_in:   sink = &ch.heat_in_J;   break;
            case ExchangeChannel::heat_out:  sink = &ch.heat_out_J;  delta = -ex.energy_J; break;
            case ExchangeChannel::radiation: sink = &ch.radiation_J; break;
            case ExchangeChannel::chemical:  sink = &ch.chemical_J;  break;
            case ExchangeChannel::field:     sink = &ch.field_J;     break;
            case ExchangeChannel::work_ext:  sink = &ch.work_ext_J;  break;
            default: return refuse(Code::validation_failed);
        }
        if (!add_checked(*sink, delta)) return refuse(Code::overflow);

        e.state = s;
        e.revision += 1;
        channels_ = ch;
        ex_idem_.put(ex.entity, e.generation, ex.seq, pk, Code::ok);
        return Code::ok;
    }

    const IdemLog& exchange_idem() const { return ex_idem_; }
    IdemLog& exchange_idem_mut() { return ex_idem_; }

    // --- crash/restart snapshot (01_TRANSACTIONS) -----------------------------
    // Everything needed to continue: entities (id, generation, revision, owner,
    // alive, full state), counters, epoch, channels, ledger baseline, the used-
    // ticket ring and BOTH journals with their watermarks.  In-flight pending
    // tickets are NOT serialised: after a crash they are gone (commit ->
    // ticket_invalid) and their journal record stays `pending`, so the seq is
    // refused (Code::pending) and never re-applied.
    static std::string hx(double x) {
        uint64_t b = 0; std::memcpy(&b, &x, sizeof b);
        char buf[32]; std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)b);
        return buf;
    }
    static bool unhx(const std::string& t, double& out) {
        if (t.empty() || t.size() > 16) return false;
        for (char c : t) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        char* e = nullptr;
        const unsigned long long b = std::strtoull(t.c_str(), &e, 16);
        if (!e || *e) return false;
        const uint64_t u = (uint64_t)b;
        std::memcpy(&out, &u, sizeof out);
        return true;
    }
    static void write_state(std::ostream& o, const uct::State& s) {
        o << hx(s.mass_kg) << ' ' << s.composition.size();
        for (const auto& sp : s.composition) o << ' ' << sp.species << ' ' << hx(sp.mass_kg);
        o << ' ' << hx(s.com_m.x) << ' ' << hx(s.com_m.y) << ' ' << hx(s.com_m.z);
        o << ' ' << hx(s.momentum_kgms.x) << ' ' << hx(s.momentum_kgms.y) << ' ' << hx(s.momentum_kgms.z);
        o << ' ' << hx(s.angular_momentum_kgm2s.x) << ' ' << hx(s.angular_momentum_kgm2s.y) << ' '
          << hx(s.angular_momentum_kgm2s.z);
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) o << ' ' << hx(s.inertia_kgm2.m[i][j]);
        o << ' ' << hx(s.internal_energy_J) << ' ' << hx(s.charge_C) << ' ' << hx(s.temperature_K) << ' '
          << hx(s.volume_m3) << ' ' << s.owner_id << ' ' << s.state_id << ' ' << (int)s.mode;
    }
    static bool read_state(std::istream& in, uct::State& s) {
        std::string t; size_t n = 0;
        if (!(in >> t) || !unhx(t, s.mass_kg)) return false;
        if (!(in >> n) || n > 1000000) return false;
        s.composition.clear();
        for (size_t i = 0; i < n; ++i) {
            uct::SpeciesAmount sp;
            if (!(in >> sp.species)) return false;
            if (!(in >> t) || !unhx(t, sp.mass_kg)) return false;
            s.composition.push_back(sp);
        }
        if (!(in >> t) || !unhx(t, s.com_m.x)) return false;
        if (!(in >> t) || !unhx(t, s.com_m.y)) return false;
        if (!(in >> t) || !unhx(t, s.com_m.z)) return false;
        if (!(in >> t) || !unhx(t, s.momentum_kgms.x)) return false;
        if (!(in >> t) || !unhx(t, s.momentum_kgms.y)) return false;
        if (!(in >> t) || !unhx(t, s.momentum_kgms.z)) return false;
        if (!(in >> t) || !unhx(t, s.angular_momentum_kgm2s.x)) return false;
        if (!(in >> t) || !unhx(t, s.angular_momentum_kgm2s.y)) return false;
        if (!(in >> t) || !unhx(t, s.angular_momentum_kgm2s.z)) return false;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j)
            if (!(in >> t) || !unhx(t, s.inertia_kgm2.m[i][j])) return false;
        if (!(in >> t) || !unhx(t, s.internal_energy_J)) return false;
        if (!(in >> t) || !unhx(t, s.charge_C)) return false;
        if (!(in >> t) || !unhx(t, s.temperature_K)) return false;
        if (!(in >> t) || !unhx(t, s.volume_m3)) return false;
        unsigned long long oid = 0, sid = 0; int mode = 0;
        if (!(in >> oid >> sid >> mode)) return false;
        s.owner_id = oid; s.state_id = sid; s.mode = (uct::CompositionMode)mode;
        return true;
    }
    static std::string hex_encode(const std::string& s) {
        static const char* h = "0123456789abcdef";
        std::string r; r.reserve(s.size() * 2);
        for (unsigned char c : s) { r.push_back(h[c >> 4]); r.push_back(h[c & 15]); }
        return r;
    }
    static bool hex_decode(const std::string& s, std::string& out) {
        if (s.size() % 2) return false;
        out.clear(); out.reserve(s.size() / 2);
        auto v = [](char c) -> int { if (c >= '0' && c <= '9') return c - '0';
                                     if (c >= 'a' && c <= 'f') return c - 'a' + 10; return -1; };
        for (size_t i = 0; i < s.size(); i += 2) {
            const int a = v(s[i]), b = v(s[i + 1]);
            if (a < 0 || b < 0) return false;
            out.push_back((char)((a << 4) | b));
        }
        return true;
    }
    std::string snapshot() const {
        std::ostringstream o;
        o << "GC2SNAP1\n";
        o << world_id_ << ' ' << epoch_ << ' ' << (epoch_exhausted_ ? 1 : 0) << ' '
          << (use_gravity_ ? 1 : 0) << ' ' << hx(gravity_z_) << ' ' << (gravity_error_ ? 1 : 0) << ' '
          << hx(ledger_base_) << '\n';
        o << next_id_ << ' ' << generation_counter_ << ' ' << next_ticket_ << '\n';
        o << used_count_;
        for (size_t i = 0; i < used_count_; ++i) o << ' ' << used_ring_[i];
        o << '\n';
        o << hx(channels_.work_ext_J) << ' ' << hx(channels_.heat_in_J) << ' ' << hx(channels_.heat_out_J) << ' '
          << hx(channels_.radiation_J) << ' ' << hx(channels_.chemical_J) << ' ' << hx(channels_.field_J) << ' '
          << hx(channels_.destruction_J) << ' ' << hx(channels_.gravity_J) << ' ' << hx(channels_.kinetic_J) << ' '
          << hx(channels_.destroyed_energy_J) << ' ' << hx(channels_.destroyed_mass_kg) << ' '
          << hx(channels_.destroyed_charge_C) << '\n';
        o << entities_.size() << '\n';
        for (const auto& kv : entities_) {
            const Entity& e = kv.second;
            o << kv.first << ' ' << e.generation << ' ' << e.revision << ' ' << e.owner << ' '
              << (e.alive ? 1 : 0) << ' ';
            write_state(o, e.state);
            o << '\n';
        }
        o << hex_encode(idem_.serialize()) << '\n' << hex_encode(ex_idem_.serialize()) << '\n';
        const std::string body = o.str();
        char tail[32];
        std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)IdemLog::fnv(body));
        return body + tail;
    }
    bool restore(const std::string& text, std::string& err) {
        if (text.empty() || text.back() != '\n') { err = "trailing_data"; return false; }
        const size_t nl = text.rfind('\n');
        if (nl == std::string::npos || nl == 0) { err = "no_checksum"; return false; }
        const size_t nl2 = text.rfind('\n', nl - 1);
        if (nl2 == std::string::npos) { err = "no_checksum"; return false; }
        const std::string body = text.substr(0, nl2 + 1);
        const std::string sum = text.substr(nl2 + 1, nl - nl2 - 1);
        char want[32];
        std::snprintf(want, sizeof want, "%016llx", (unsigned long long)IdemLog::fnv(body));
        if (sum != want) { err = "checksum"; return false; }
        std::istringstream in(body);
        std::string magic; in >> magic;
        if (magic != "GC2SNAP1") { err = "magic"; return false; }
        uint64_t wid = 0, ep = 0; int epx = 0, ug = 0, ge = 0; std::string t;
        if (!(in >> wid >> ep >> epx >> ug >> t >> ge)) { err = "header"; return false; }
        double gz = 0.0, lb = 0.0;
        if (!unhx(t, gz)) { err = "gravity"; return false; }
        if (!(in >> t) || !unhx(t, lb)) { err = "ledger"; return false; }
        uint64_t nid = 0, genc = 0, ntk = 0;
        if (!(in >> nid >> genc >> ntk)) { err = "counters"; return false; }
        size_t uc = 0;
        if (!(in >> uc) || uc > kUsedRing) { err = "used"; return false; }
        std::array<uint64_t, kUsedRing> ring{};
        for (size_t i = 0; i < uc; ++i) if (!(in >> ring[i])) { err = "used"; return false; }
        Channels ch;
        double* chf[12] = {&ch.work_ext_J, &ch.heat_in_J, &ch.heat_out_J, &ch.radiation_J,
                           &ch.chemical_J, &ch.field_J, &ch.destruction_J, &ch.gravity_J,
                           &ch.kinetic_J, &ch.destroyed_energy_J, &ch.destroyed_mass_kg,
                           &ch.destroyed_charge_C};
        for (int i = 0; i < 12; ++i) { if (!(in >> t) || !unhx(t, *chf[i])) { err = "channels"; return false; } }
        size_t ne = 0;
        if (!(in >> ne) || ne > 10000000) { err = "entities"; return false; }
        std::map<uint64_t, Entity> ents;
        for (size_t i = 0; i < ne; ++i) {
            uint64_t id = 0, gen = 0, rev = 0, own = 0; int alive = 0;
            if (!(in >> id >> gen >> rev >> own >> alive)) { err = "entity"; return false; }
            Entity e; e.generation = gen; e.revision = rev; e.owner = own; e.alive = (alive != 0);
            if (!read_state(in, e.state)) { err = "state"; return false; }
            ents[id] = std::move(e);
        }
        std::string idem_hex, ex_hex, idem_txt, ex_txt;
        if (!(in >> idem_hex >> ex_hex)) { err = "journals"; return false; }
        if (!hex_decode(idem_hex, idem_txt) || !hex_decode(ex_hex, ex_txt)) { err = "journal_hex"; return false; }
        IdemLog idem_new, ex_new;
        std::string e2;
        if (!idem_new.deserialize(idem_txt, e2)) { err = "idem:" + e2; return false; }
        if (!ex_new.deserialize(ex_txt, e2)) { err = "ex_idem:" + e2; return false; }
        world_id_ = wid; epoch_ = ep; epoch_exhausted_ = (epx != 0); use_gravity_ = (ug != 0);
        gravity_z_ = gz; gravity_error_ = (ge != 0); ledger_base_ = lb;
        next_id_ = nid; generation_counter_ = genc; next_ticket_ = ntk;
        used_ring_ = ring; used_count_ = uc; used_head_ = (uc >= kUsedRing) ? 0 : uc;
        channels_ = ch; entities_.swap(ents); idem_ = std::move(idem_new); ex_idem_ = std::move(ex_new);
        return true;
    }

    // --- begin / commit / abort ----------------------------------------------
    struct BeginResult { Ticket ticket; Code code = Code::ok; bool replay = false; };

    // begin(): idempotency lookup + plan + a journal record in state "pending".
    BeginResult begin(const Request& r) {
        BeginResult out;
        if (r.seq == 0) { out.code = Code::invalid_seq; return out; }
        auto is = entities_.find(r.src);
        if (is == entities_.end()) { out.code = Code::unknown_owner; return out; }
        if (!is->second.alive) { out.code = Code::owner_dead; return out; }
        const uint64_t gen = is->second.generation;
        const PayloadKey pk = make_payload(r);
        Code stored = Code::ok;
        switch (idem_.lookup(r.src, gen, r.seq, pk, &stored)) {
            case IdemLog::Lookup::replay: out.code = stored; out.replay = true; return out;
            case IdemLog::Lookup::conflict: out.code = Code::payload_mismatch; return out;
            case IdemLog::Lookup::too_old: out.code = Code::too_old; return out;
            case IdemLog::Lookup::fresh: break;
        }
        if (!idem_.can_record(r.src, gen)) { out.code = Code::too_old; return out; }
        Prepared p;
        p.code = plan(r, p);
        if (p.code != Code::ok) { idem_.put(r.src, gen, r.seq, pk, p.code); out.code = p.code; return out; }
        if (next_ticket_ == std::numeric_limits<uint64_t>::max()) { out.code = Code::overflow; return out; }
        const uint64_t id = ++next_ticket_;
        p.ticket = Ticket{id, world_id_, epoch_};
        p.key_src = r.src; p.key_gen = gen; p.key_seq = r.seq; p.key_payload = pk;
        pending_[id] = std::move(p);
        idem_.put(r.src, gen, r.seq, pk, Code::pending);
        out.ticket = Ticket{id, world_id_, epoch_};
        out.code = Code::ok;
        return out;
    }

    // abort(): no side effects were taken by begin(); the journal record is removed
    // so that the same seq can be used again.
    void abort(const Ticket& t) {
        if (t.world != world_id_) return;
        auto ip = pending_.find(t.id);
        if (ip == pending_.end()) return;
        const Prepared& p = ip->second;
        idem_.erase(p.key_src, p.key_gen, p.key_seq);
        pending_.erase(ip);
    }

    // commit(): noexcept - finds, scalar checked adds, ring-buffer writes,
    // std::swap of uct::State (vector swap is noexcept) and a journal update that
    // never allocates.  The journal record (allocated in begin()) gets the outcome.
    Code commit(const Ticket& t) noexcept {
        if (!t.valid()) return Code::ticket_invalid;
        if (t.world != world_id_) return Code::ticket_wrong_world;
        auto ip = pending_.find(t.id);
        if (ip == pending_.end()) return was_used(t.id) ? Code::ticket_used : Code::ticket_invalid;
        Prepared p = std::move(ip->second);
        pending_.erase(ip);
        mark_used(t.id);
        Code c = commit_locked(p, t);
        idem_.update(p.key_src, p.key_gen, p.key_seq, c);
        return c;
    }

    // apply(): the single transactional entry point = begin() + commit().
    Code apply(const Request& r) {
        BeginResult b = begin(r);
        if (b.replay || b.code != Code::ok) return b.code;
        return commit(b.ticket);
    }

    // --- inspection -----------------------------------------------------------
    const Entity* entity(uint64_t id) const {
        auto it = entities_.find(id);
        return it == entities_.end() ? nullptr : &it->second;
    }
    size_t entity_count() const { return entities_.size(); }
    size_t pending_count() const { return pending_.size(); }
    size_t used_ticket_count() const { return used_count_; }

    // test hooks (not used by the production path)
    Channels& channels_for_test() { return channels_; }
    bool force_generation_for_test(uint64_t id, uint64_t gen) {
        auto it = entities_.find(id);
        if (it == entities_.end()) return false;
        it->second.generation = gen;
        return true;
    }
    bool force_revision_for_test(uint64_t id, uint64_t rev) {
        auto it = entities_.find(id);
        if (it == entities_.end()) return false;
        it->second.revision = rev;
        return true;
    }
    bool force_epoch_for_test(uint64_t e) { epoch_ = e; epoch_exhausted_ = false; return true; }
    std::vector<uint64_t> entity_ids() const {
        std::vector<uint64_t> v; v.reserve(entities_.size());
        for (const auto& kv : entities_) v.push_back(kv.first);
        return v;
    }

private:
    struct Prepared {
        Code code = Code::ok;
        Ticket ticket;
        uint64_t src = 0, dst = 0, seq = 0;
        uct::State a, b;
        uint64_t rev_a = 0, rev_b = 0;
        uint64_t gen_src = 0, gen_dst = 0;
        double dke = 0.0, dpe = 0.0;
        uint64_t key_src = 0, key_gen = 0, key_seq = 0;
        PayloadKey key_payload;
    };

    static uint64_t next_world_id_() {
        static uint64_t n = 0;
        return ++n;
    }

    void bump_epoch() {
        if (epoch_ == std::numeric_limits<uint64_t>::max()) { epoch_exhausted_ = true; return; }
        ++epoch_;
    }

    Code commit_locked(Prepared& p, const Ticket& t) noexcept {
        if (p.code != Code::ok) return p.code;
        if (epoch_exhausted_) return Code::epoch_exhausted;
        if (t.epoch != epoch_) return Code::stale_epoch;
        auto is = entities_.find(p.src), id = entities_.find(p.dst);
        if (is == entities_.end() || id == entities_.end()) return Code::unknown_owner;
        if (!is->second.alive || !id->second.alive) return Code::owner_dead;
        if (is->second.generation != p.gen_src || id->second.generation != p.gen_dst)
            return Code::stale_generation;
        if (is->second.revision + 1 != p.rev_a || id->second.revision + 1 != p.rev_b)
            return Code::stale_revision;
        Channels ch = channels_;
        if (!add_checked(ch.kinetic_J, p.dke) || !add_checked(ch.gravity_J, p.dpe)) return Code::overflow;
        channels_ = ch;
        std::swap(is->second.state, p.a);
        std::swap(id->second.state, p.b);
        is->second.revision = p.rev_a;
        id->second.revision = p.rev_b;
        return Code::ok;
    }

    Code plan(const Request& r, Prepared& p) const {
        p.src = r.src; p.dst = r.dst; p.seq = r.seq;
        if (r.seq == 0) return Code::invalid_seq;
        if (epoch_exhausted_) return Code::epoch_exhausted;
        if (r.src == r.dst) return Code::self_transfer;
        if (!std::isfinite(r.mass_kg) || !std::isfinite(r.charge_C) || !std::isfinite(r.internal_energy_J))
            return Code::nonfinite;
        if (r.mass_kg < 0.0) return Code::negative_mass;

        auto is = entities_.find(r.src), id = entities_.find(r.dst);
        if (is == entities_.end() || id == entities_.end()) return Code::unknown_owner;
        if (!is->second.alive || !id->second.alive) return Code::owner_dead;
        const Entity& S = is->second;
        const Entity& D = id->second;

        if (r.expect_epoch != 0 && r.expect_epoch != epoch_) return Code::stale_epoch;
        if (r.expect_rev_src != 0 && r.expect_rev_src != S.revision) return Code::stale_revision;
        if (r.expect_rev_dst != 0 && r.expect_rev_dst != D.revision) return Code::stale_revision;
        if (r.expect_gen_src != 0 && r.expect_gen_src != S.generation) return Code::stale_generation;
        if (r.expect_gen_dst != 0 && r.expect_gen_dst != D.generation) return Code::stale_generation;
        if (S.revision == std::numeric_limits<uint64_t>::max() ||
            D.revision == std::numeric_limits<uint64_t>::max()) return Code::revision_exhausted;

        if (r.mass_kg >= S.state.mass_kg) return Code::transfer_exceeds_mass;   // no zero-mass holder

        const auto ts = S.state.tracking(), td = D.state.tracking();
        if (r.mass_kg > 0.0 && ts != td) return Code::composition_mismatch;

        uct::Derived ds, dd, da, db;
        std::string e;
        if (!uct::derive(S.state, ds, e) || !uct::derive(D.state, dd, e)) return Code::validation_failed;

        const double f = r.mass_kg / S.state.mass_kg;   // 0 <= f < 1

        uct::State a = S.state, b = D.state;
        a.mass_kg -= r.mass_kg;
        b.mass_kg += r.mass_kg;
        a.charge_C -= r.charge_C;
        b.charge_C += r.charge_C;
        a.internal_energy_J -= r.internal_energy_J;
        b.internal_energy_J += r.internal_energy_J;

        // momentum: the parcel carries the source's specific momentum f*P_src
        a.momentum_kgms = S.state.momentum_kgms * (1.0 - f);
        b.momentum_kgms = D.state.momentum_kgms + S.state.momentum_kgms * f;
        // angular momentum about the world origin: same specific share
        a.angular_momentum_kgm2s = S.state.angular_momentum_kgm2s * (1.0 - f);
        b.angular_momentum_kgm2s = D.state.angular_momentum_kgm2s + S.state.angular_momentum_kgm2s * f;

        // inertia: src keeps its COM (uniform removal) and its I scales by (1-f);
        // dst: I_dst + f*I_src + parallel-axis of the reduced mass at the COM separation.
        a.inertia_kgm2 = S.state.inertia_kgm2 * (1.0 - f);
        const double Md = D.state.mass_kg, m = r.mass_kg;
        const Vec3 cs = S.state.com_m, cd = D.state.com_m;
        const Vec3 cd_new = (cd * Md + cs * m) / (Md + m);
        const double mu = (m * Md) / (Md + m);
        b.inertia_kgm2 = D.state.inertia_kgm2 + S.state.inertia_kgm2 * f + uct::parallel_axis(mu, cs - cd_new);
        b.com_m = cd_new;
        // src COM unchanged

        // species: extensive, same tracking mode
        if (ts == uct::CompositionMode::Known) {
            for (auto& sp : a.composition) sp.mass_kg *= (1.0 - f);
            for (const auto& sp : S.state.composition) {
                const double add = sp.mass_kg * f;
                auto it = std::lower_bound(b.composition.begin(), b.composition.end(), sp.species,
                                           [](const SpeciesAmount& x, uint32_t s) { return x.species < s; });
                if (it != b.composition.end() && it->species == sp.species) it->mass_kg += add;
                else b.composition.insert(it, SpeciesAmount{sp.species, add});
            }
        }

        if (!std::isfinite(a.mass_kg) || !std::isfinite(b.mass_kg) ||
            !std::isfinite(a.charge_C) || !std::isfinite(b.charge_C) ||
            !std::isfinite(a.internal_energy_J) || !std::isfinite(b.internal_energy_J) ||
            !a.momentum_kgms.finite() || !b.momentum_kgms.finite() ||
            !a.angular_momentum_kgm2s.finite() || !b.angular_momentum_kgm2s.finite() ||
            !a.inertia_kgm2.finite() || !b.inertia_kgm2.finite() || !b.com_m.finite()) return Code::overflow;

        const std::string ea = uct::validate(a, 1e-9), eb = uct::validate(b, 1e-9);
        if (!ea.empty() || !eb.empty()) return Code::validation_failed;

        if (!uct::derive(a, da, e) || !uct::derive(b, db, e)) return Code::validation_failed;

        // kinetic-energy defect: KE_before - KE_after (explicit channel, never U)
        const double ke0 = ds.kinetic_J + dd.kinetic_J;
        const double ke1 = da.kinetic_J + db.kinetic_J;
        const double dke = ke0 - ke1;
        // gravity: PE_before - PE_after
        double dpe = 0.0;
        if (use_gravity_) {
            const double pe0 = gravity_z_ * (S.state.mass_kg * cs.z + D.state.mass_kg * cd.z);
            const double pe1 = gravity_z_ * (a.mass_kg * a.com_m.z + b.mass_kg * b.com_m.z);
            dpe = pe0 - pe1;
        }
        if (!std::isfinite(dke) || !std::isfinite(dpe)) return Code::overflow;

        // whole-pair ledger check: E_closed_before == E_closed_after + dke + dpe
        const double e0 = S.state.internal_energy_J + D.state.internal_energy_J + ke0 +
                          (use_gravity_ ? gravity_z_ * (S.state.mass_kg * cs.z + D.state.mass_kg * cd.z) : 0.0);
        const double e1 = a.internal_energy_J + b.internal_energy_J + ke1 +
                          (use_gravity_ ? gravity_z_ * (a.mass_kg * a.com_m.z + b.mass_kg * b.com_m.z) : 0.0);
        const double scale = std::max({1.0, std::abs(e0), std::abs(e1)});
        if (std::abs((e1 + dke + dpe) - e0) > 1e-11 * scale) return Code::refused_atomic;

        // mass / charge / momentum / angular-momentum conservation of the pair
        const double ms = std::max({1.0, S.state.mass_kg + D.state.mass_kg});
        if (std::abs((a.mass_kg + b.mass_kg) - (S.state.mass_kg + D.state.mass_kg)) > 1e-12 * ms)
            return Code::refused_atomic;
        const double qs = std::max({1.0, std::abs(S.state.charge_C) + std::abs(D.state.charge_C)});
        if (std::abs((a.charge_C + b.charge_C) - (S.state.charge_C + D.state.charge_C)) > 1e-12 * qs)
            return Code::refused_atomic;
        const double ps = std::max({1.0, S.state.momentum_kgms.norm() + D.state.momentum_kgms.norm()});
        if ((a.momentum_kgms + b.momentum_kgms - S.state.momentum_kgms - D.state.momentum_kgms).norm() > 1e-12 * ps)
            return Code::refused_atomic;
        const double ls = std::max({1.0, S.state.angular_momentum_kgm2s.norm() + D.state.angular_momentum_kgm2s.norm()});
        if ((a.angular_momentum_kgm2s + b.angular_momentum_kgm2s -
             S.state.angular_momentum_kgm2s - D.state.angular_momentum_kgm2s).norm() > 1e-12 * ls)
            return Code::refused_atomic;

        p.a = std::move(a); p.b = std::move(b);
        p.rev_a = S.revision + 1; p.rev_b = D.revision + 1;
        p.gen_src = S.generation; p.gen_dst = D.generation;
        p.dke = dke; p.dpe = dpe;
        p.code = Code::ok;
        return Code::ok;
    }

    uint64_t world_id_ = 0;
    uint64_t epoch_ = 1;
    bool epoch_exhausted_ = false;
    bool use_gravity_ = false;
    bool gravity_error_ = false;
    double gravity_z_ = 9.80665;
    double ledger_base_ = 0.0;
    std::map<uint64_t, Entity> entities_;
    std::map<uint64_t, Prepared> pending_;
    static constexpr size_t kUsedRing = 4096;
    std::array<uint64_t, kUsedRing> used_ring_{};
    size_t used_head_ = 0;
    size_t used_count_ = 0;
    void mark_used(uint64_t id) noexcept {
        used_ring_[used_head_] = id;
        used_head_ = (used_head_ + 1) % kUsedRing;
        if (used_count_ < kUsedRing) ++used_count_;
    }
    bool was_used(uint64_t id) const noexcept {
        for (size_t i = 0; i < used_count_; ++i) if (used_ring_[i] == id) return true;
        return false;
    }
    Channels channels_;
    IdemLog idem_;
    IdemLog ex_idem_;
    uint64_t next_id_ = 1;
    uint64_t generation_counter_ = 0;
    uint64_t next_ticket_ = 0;
};

}  // namespace gc2
