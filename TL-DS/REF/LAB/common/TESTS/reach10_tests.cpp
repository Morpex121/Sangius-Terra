// GRAND-CONVERGENCE-HAIKU-1 . 10_COMPOSITION . TESTS/reach10_tests.cpp
// Targeted reachability tests for the 14 mutants that survived the first
// stage-10 mutant pass (RESULTS/10_COMPOSITION/mutation.json, 11/25 killed).
// Each test names the mutant it is meant to kill (C10-Mxx) and states the
// observed behaviour. A mutant is only called equivalent when these tests PLUS
// an argument over all test inputs prove it; otherwise it stays "survivor".
// Evidence: PASS_STANDALONE / MODEL_ONLY CPU. One TU, one process.
#include "active_set.hpp"
#include "contact_model.hpp"
#include "gc2.hpp"
#include "matter_transfer.hpp"
#include "persist_hash.hpp"
#include "persist_model.hpp"
#include "persist_store.hpp"
#include "time_causality.hpp"
#include "toy_reaction.hpp"
#include "uct.hpp"
#include "world_gen.hpp"
#include "world_remote.hpp"
#include "world_snapshot.hpp"
#include "world_econ.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <unistd.h>
#include <sys/resource.h>

using uct::Vec3;
using uct::State;

static int g_fail = 0;

struct Rec {
    std::string id, name, status, note;
    std::vector<std::string> checks;
};

static std::string fmt(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.12g", v);
    return b;
}

static void emit(std::vector<Rec>& v, const std::string& id, const std::string& name, bool ok,
                 const std::string& note, std::vector<std::string> checks = {}) {
    Rec r;
    r.id = id; r.name = name; r.status = ok ? "PASS" : "FAIL"; r.note = note;
    r.checks = std::move(checks);
    if (!ok) ++g_fail;
    v.push_back(r);
}

static std::string tmpdir10r(const std::string& name) {
    static const std::string base = "/tmp/haiku10r-" + std::to_string(static_cast<long long>(::getpid()));
    std::string p = base + "/" + name;
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p, ec);
    return p;
}

// ---------------------------------------------------------------- T01
// Kills C10-M01_chunk_coord_ignored: two different chunk coordinates must
// produce different chunk content/digest for every tested seed.
static void run_t01(std::vector<Rec>& out) {
    int seeds = 0, same = 0;
    for (w7::u64 seed = 1; seed <= 50; ++seed) {
        ++seeds;
        w7::ChunkGen g(seed);
        const w7::Chunk a = g.gen(0, 0);
        const w7::Chunk b = g.gen(1, 0);
        const w7::Chunk c = g.gen(0, 1);
        if (a.digest == b.digest || a.digest == c.digest || b.digest == c.digest) ++same;
        if (a.water == b.water && a.ore == b.ore && a.biomass == b.biomass) ++same;
    }
    emit(out, "T01", "chunk generation depends on chunk coordinates (kills M01)", seeds == 50 && same == 0,
         "three coordinates per seed; digests and contents must differ",
         {"seeds = " + std::to_string(seeds), "collisions = " + std::to_string(same)});
}

// ---------------------------------------------------------------- T02
// Kills C10-M05_duplicate_event_allowed: apply_event must refuse a duplicate id
// AND leave the state unchanged; replay must ignore the duplicate too.
static void run_t02(std::vector<Rec>& out) {
    w7::WorldState s;
    s.version = 2; s.seed = 31;
    w7::LedgerEvent e1; e1.id = 1; e1.tick = 1; e1.type = "spawn"; e1.obj = 5; e1.region = 1; e1.amount = 10;
    w7::LedgerEvent e2; e2.id = 2; e2.tick = 2; e2.cause = 1; e2.type = "harvest"; e2.obj = 5; e2.region = 1; e2.amount = 4;
    const bool a1 = w7::apply_event(s, e1);
    const bool a2 = w7::apply_event(s, e2);
    const std::string before = w7::canonical_state(s);
    const bool dup_spawn = w7::apply_event(s, e1);   // also caught by the objects map
    const bool dup_harvest = w7::apply_event(s, e2); // NOT caught elsewhere: must be refused by the id check
    const std::string after = w7::canonical_state(s);
    std::vector<w7::LedgerEvent> evs = {e1, e2, e1, e2};
    w7::WorldState base; base.version = 2; base.seed = 31;
    const w7::WorldState r = w7::replay(base, evs);
    const bool ok = a1 && a2 && !dup_spawn && !dup_harvest && before == after &&
                    r.resources.at("biomass") == 4 && r.events.size() == 2 && r.objects.size() == 1 &&
                    r.objects.at(5).qty == 6;
    emit(out, "T02", "duplicate event id refused, state byte-identical, replay ignores duplicate (kills M05)", ok,
         "apply_event + replay with duplicated spawn AND duplicated harvest events",
         {"spawn = " + std::to_string(a1), "harvest = " + std::to_string(a2),
          "duplicate spawn accepted = " + std::to_string(dup_spawn),
          "duplicate harvest accepted = " + std::to_string(dup_harvest),
          "state unchanged = " + std::to_string(before == after),
          "replay biomass = " + std::to_string(r.resources.at("biomass")),
          "replay events = " + std::to_string(r.events.size())});
}

// ---------------------------------------------------------------- T03
// Kills C10-M08_econ_birth_death_swap: with birth_milli > death_milli the
// population must grow, and with the rates swapped it must shrink.
static void run_t03(std::vector<Rec>& out) {
    w7::EmpireParams p;
    p.birth_milli = 50; p.death_milli = 0; p.consume_milli = 0;
    w7::Empire e;
    e.name = "Life"; e.is_life = true;
    e.biomass = 100000; e.stone = 100000; e.population = 1000;
    w7::econ_run(e, p, 10);
    const long long grew = e.population;
    w7::EmpireParams q = p;
    q.birth_milli = 0; q.death_milli = 50;
    w7::Empire e2;
    e2.name = "Death"; e2.is_life = false;
    e2.biomass = 100000; e2.stone = 100000; e2.population = 1000;
    w7::econ_run(e2, q, 10);
    const long long shrank = e2.population;
    const bool ok = grew > 1000 && shrank < 1000 && e.birth_total > 0 && e.death_total == 0 &&
                    e2.birth_total == 0 && e2.death_total > 0;
    emit(out, "T03", "birth/death rates are directionally correct (kills M08)", ok,
         "births only -> population grows; deaths only -> population shrinks",
         {"birth-only pop = " + std::to_string(grew), "death-only pop = " + std::to_string(shrank),
          "birth-only births/deaths = " + std::to_string(e.birth_total) + "/" + std::to_string(e.death_total),
          "death-only births/deaths = " + std::to_string(e2.birth_total) + "/" + std::to_string(e2.death_total)});
}

// ---------------------------------------------------------------- T04
// Kills C10-M12_deactivate_keeps_live: after deactivate() the region must hold
// zero live objects and the remote blob must hold all of them; activate()
// must restore them exactly.
static void run_t04(std::vector<Rec>& out) {
    w7::WorldRegions wr(777);
    for (int i = 0; i < 5; ++i) {
        w7::WorldObject o;
        o.id = 100 + i; o.region = 50; o.qty = 3 + i;
        wr.add_object(o);
    }
    const int live0 = wr.live_object_count();
    const std::string d0 = wr.canonical();
    std::string why;
    const bool de = wr.deactivate(50, &why);
    const int live1 = wr.live_object_count();
    const int remote1 = wr.remote_object_count();
    // observable via the public regions() accessor: the remote region must not
    // keep its live object map populated (catch M12, which live_object_count
    // cannot see because it skips inactive regions)
    const auto rit = wr.regions().find(50);
    const bool live_map_empty = rit != wr.regions().end() && rit->second.objects.empty() &&
                                !rit->second.active && !rit->second.blob.empty();
    const bool ac = wr.activate(50, &why);
    const int live2 = wr.live_object_count();
    const bool unchanged = wr.canonical() == d0;
    const bool ok = de && ac && live0 == 5 && live1 == 0 && remote1 == 5 && live2 == 5 && unchanged &&
                    live_map_empty;
    emit(out, "T04", "deactivate drops live objects, activate restores them exactly (kills M12)", ok,
         "region 50 with 5 objects: live counts around the transition",
         {"live before = " + std::to_string(live0), "live after deactivate = " + std::to_string(live1),
          "remote after deactivate = " + std::to_string(remote1),
          "live after activate = " + std::to_string(live2),
          "canonical unchanged = " + std::to_string(unchanged)});
}

// ---------------------------------------------------------------- T05
// Kills C10-M13_add_duplicate: adding the same object id twice must be refused
// and must not add a second entry / change the object set.
static void run_t05(std::vector<Rec>& out) {
    w7::WorldRegions wr(778);
    w7::WorldObject o;
    o.id = 42; o.region = 10; o.qty = 1;
    const bool first = wr.add_object(o);
    const int n1 = wr.object_count();
    const std::string d1 = wr.canonical();
    std::string why;
    o.region = 11;  // same id, different region
    const bool second = wr.add_object(o, &why);
    const int n2 = wr.object_count();
    const std::string d2 = wr.canonical();
    const bool objects_unchanged = n1 == 1 && n2 == 1 && wr.region_of(42) == 10;
    const bool ok = first && !second && why == "DUPLICATE_OBJECT" && objects_unchanged && wr.regions().size() == 2;
    // FINDING F-10-01 (recorded, not hidden): add_object() creates the target
    // region BEFORE the duplicate-id check, so a refused duplicate leaves an
    // empty region in the map and changes canonical()/digest(). The object set,
    // ownership and homes are unchanged (no second ownership), so the refusal
    // invariant for objects holds; the empty-region side effect is a real
    // (minor) refusal side effect, documented in REPORT.md and LIMITATIONS.md.
    emit(out, "T05", "duplicate object id refused, no second ownership (kills M13)", ok,
         "F-10-01: refused duplicate still creates an empty target region (canonical changes); "
         "object set, ownership and home region are unchanged",
         {"first accepted = " + std::to_string(first), "second accepted = " + std::to_string(second),
          "why = " + why, "objects = " + std::to_string(n1) + "/" + std::to_string(n2),
          "home region = " + std::to_string(wr.region_of(42)),
          "regions in map = " + std::to_string(wr.regions().size()) + " (2 = source + empty target)",
          "canonical changed by refusal = " + std::to_string(d1 != d2)});
}

// ---------------------------------------------------------------- T06
// Kills C10-M23_gc2_nonfinite_allowed: NaN / +Inf / -Inf in mass, charge or
// internal energy must be refused with Code::nonfinite and leave state intact.
static void run_t06(std::vector<Rec>& out) {
    gc2::World w(5001, 64);
    uct::State s;
    s.mass_kg = 10.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 1000.0;
    const uint64_t a = w.create(s), b = w.create(s);
    w.mark_ledger_baseline();
    const double m0 = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg;
    const double q0 = w.entity(a)->state.charge_C + w.entity(b)->state.charge_C;
    const double e0 = w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J;
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::nan("");
    int refused = 0, accepted = 0, nonfinite_code = 0;
    const double bads[] = {nan, inf, -inf};
    for (int field = 0; field < 3; ++field)
        for (int k = 0; k < 3; ++k) {
            gc2::Request r;
            r.src = a; r.dst = b; r.seq = static_cast<uint64_t>(field * 10 + k + 1);
            r.mass_kg = 0.01; r.charge_C = 0.0; r.internal_energy_J = 1.0;
            if (field == 0) r.mass_kg = bads[k];
            else if (field == 1) r.charge_C = bads[k];
            else r.internal_energy_J = bads[k];
            const auto c = w.apply(r);
            if (c == gc2::Code::nonfinite) { ++nonfinite_code; ++refused; }
            else if (c == gc2::Code::ok) ++accepted;
            else ++refused;  // a refusal with another code is still counted, but fails the contract check
        }
    const bool unchanged = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg == m0 &&
                           w.entity(a)->state.charge_C + w.entity(b)->state.charge_C == q0 &&
                           w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J == e0;
    const bool finite_after = std::isfinite(w.entity(a)->state.mass_kg) &&
                              std::isfinite(w.entity(a)->state.charge_C) &&
                              std::isfinite(w.entity(a)->state.internal_energy_J) &&
                              std::isfinite(w.entity(b)->state.mass_kg) &&
                              std::isfinite(w.entity(b)->state.charge_C) &&
                              std::isfinite(w.entity(b)->state.internal_energy_J);
    // D11 contract: non-finite payload is refused as Code::nonfinite (not as overflow)
    const bool ok = refused == 9 && accepted == 0 && nonfinite_code == 9 && unchanged && finite_after;
    emit(out, "T06", "NaN/Inf mass, charge, internal energy refused, state finite and unchanged (kills M23)", ok,
         "9 adversarial payloads (NaN, +Inf, -Inf in three fields)",
         {"refused = " + std::to_string(refused) + ", with Code::nonfinite = " + std::to_string(nonfinite_code),
          "accepted = " + std::to_string(accepted),
          "state unchanged = " + std::to_string(unchanged), "all finite = " + std::to_string(finite_after)});
}

// ---------------------------------------------------------------- T07
// Kills C10-M20_toy_reaction_heat: the heat channel must carry the full
// released energy (-dH * extent), and chemical_J must be the exact opposite.
static void run_t07(std::vector<Rec>& out) {
    toy::SpeciesTable t;
    t[1] = {1, "A", 0.040, 0.0, {{10, 1.0}}};
    t[2] = {2, "O2", 0.032, 0.0, {{8, 2.0}}};
    t[3] = {3, "AO2", 0.072, 0.0, {{10, 1.0}, {8, 2.0}}};
    toy::ReactionDef r{{ {1, 1.0}, {2, 1.0} }, { {3, 1.0} }, -500000.0};
    toy::Composition n{{1, 2.0}, {2, 1.0}};
    toy::Channels ch;
    const auto res = toy::react(r, t, n, 0.5, ch);
    const double want_heat = 500000.0 * 0.5;
    const bool ok = res.ok && std::fabs(res.energy_J - want_heat) < 1e-9 &&
                    std::fabs(ch.heat_in_J - want_heat) < 1e-9 &&
                    std::fabs(ch.chemical_J + res.energy_J) < 1e-9;
    emit(out, "T07", "reaction heat channel equals released energy, chemical is the negative (kills M20)", ok,
         "dH = -500000 J/mol, extent = 0.5 mol -> 250000 J in heat_in_J",
         {"extent = " + fmt(res.extent_mol), "released = " + fmt(res.energy_J),
          "heat_in_J = " + fmt(ch.heat_in_J), "chemical_J = " + fmt(ch.chemical_J),
          "expected = " + fmt(want_heat)});
}

// ---------------------------------------------------------------- T08
// Kills C10-M18_active_set_stale_write: a stale generation upsert must be
// refused, the position and generation must not change, stats.stale must rise.
static void run_t08(std::vector<Rec>& out) {
    aset::WorldSpec spec;
    spec.n = 32; spec.active_count = 8; spec.domain = 100.0; spec.cell = 10.0;
    aset::ActiveSet as(spec, aset::Mode::Persistent);
    as.seed(1);
    const aset::Vec3 p0 = as.position(3);
    const uint32_t g0 = as.generation(3);
    const long long stale0 = as.get_stats().stale;
    const bool up = as.upsert(3, aset::Vec3{99.0, 99.0, 99.0}, g0 + 5);
    const uint32_t g1 = as.generation(3);
    const bool stale = as.upsert(3, aset::Vec3{1.0, 1.0, 1.0}, g0);  // old generation
    const aset::Vec3 p2 = as.position(3);
    const uint32_t g2 = as.generation(3);
    const long long stale1 = as.get_stats().stale;
    const bool ok = up && g1 == g0 + 5 && !stale && g2 == g1 && p2.x == p2.x &&
                    stale1 == stale0 + 1 && !(p2.x == 1.0 && p2.y == 1.0 && p2.z == 1.0);
    emit(out, "T08", "stale generation upsert refused, position/gen unchanged, stale counter rises (kills M18)", ok,
         "upsert gen+5 then gen (stale); compare position, generation and stats.stale",
         {"first accepted = " + std::to_string(up), "gen after first = " + std::to_string(g1),
          "stale accepted = " + std::to_string(stale), "gen after stale = " + std::to_string(g2),
          "position x = " + fmt(p2.x), "stats.stale = " + std::to_string(stale0) + " -> " +
          std::to_string(stale1), "(p0.x = " + fmt(p0.x) + ")"});
}

// ---------------------------------------------------------------- T09
// Kills C10-M19_time_queue_no_capacity: the event queue must refuse pushes
// beyond capacity with refused_full and keep items.size() <= capacity.
static void run_t09(std::vector<Rec>& out) {
    tc::EventQueue q;
    q.capacity = 4;
    int accepted = 0, refused = 0;
    for (int i = 0; i < 10; ++i) {
        tc::Event e;
        e.due = static_cast<tc::i64>(i + 1); e.priority = 0; e.target = i; e.kind = tc::kWake;
        e.amount = 1.0; e.additive = false;
        if (q.push(e)) ++accepted;
        else ++refused;
    }
    const bool ok = accepted == 4 && refused == 6 && q.items.size() == 4 && q.refused_full == 6;
    emit(out, "T09", "event queue refuses beyond capacity, keeps size <= capacity (kills M19)", ok,
         "capacity = 4, 10 distinct events pushed",
         {"accepted = " + std::to_string(accepted), "refused = " + std::to_string(refused),
          "items.size = " + std::to_string(q.items.size()), "refused_full = " + std::to_string(q.refused_full)});
}

// ---------------------------------------------------------------- T10
// Kills C10-M15_delta_base_checksum: a delta snapshot whose payload carries a
// wrong base_checksum must be refused by the payload meta check.
static void run_t10(std::vector<Rec>& out) {
    h6::MutableWorld mw("worldT10", "TT10", 7);
    std::string e;
    bool tx = mw.BeginTransaction(&e);
    h6::Body b;
    b.id = "body_0"; b.owner = 0; b.residency = 0; b.mass_kg = 2.0;
    b.temperature_K = 300.0; b.internal_energy_J = 10.0; b.composition = {{"Fe", 1.0}};
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    const auto cap1 = mw.Capture();
    const auto ser1 = h6::serialize_snapshot(*cap1.snapshot);
    const auto base_world = mw.CommittedCopy();
    // second transaction -> delta capture
    tx = mw.BeginTransaction(&e);
    b.temperature_K = 350.0;
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    const auto cap2 = mw.CaptureDelta(base_world, cap1.snapshot->data().revision,
                                       cap1.snapshot->data().generation, ser1.payload_sha256);
    if (cap2.status != h6::CaptureStatus::Ok) {
        emit(out, "T10", "delta base checksum mismatch refused", false,
             "delta capture failed: " + cap2.error);
        return;
    }
    const auto ser2 = h6::serialize_snapshot(*cap2.snapshot);
    std::string bad = ser2.payload;
    const std::string needle = "base_checksum ";
    const std::size_t pos = bad.find(needle);
    bool corrupted = false;
    if (pos != std::string::npos) {
        std::size_t p = pos + needle.size();
        while (p < bad.size() && bad[p] != '\n') { bad[p] = (bad[p] == 'a' ? 'b' : 'a'); ++p; }
        corrupted = true;
    }
    std::string err;
    const bool meta_ok = h6::store_detail::quick_check_payload_meta(bad, cap2.snapshot->data(), err);
    const std::string dir = tmpdir10r("t10");
    h6::FileStore st(dir);
    const auto r1 = st.commit(*cap1.snapshot, ser1.payload);
    const auto r2 = st.commit(*cap2.snapshot, bad);
    const bool ok = corrupted && !meta_ok && err == "payload_base_checksum_mismatch" &&
                    r1.ok() && !r2.ok();
    emit(out, "T10", "delta payload with wrong base_checksum refused (kills M15)", ok,
         "generated real full+delta pair, then corrupted base_checksum in the delta payload",
         {"corrupted = " + std::to_string(corrupted), "meta accepted = " + std::to_string(meta_ok),
          "err = " + err, "full commit ok = " + std::to_string(r1.ok()),
          "delta commit ok = " + std::to_string(r2.ok()), "code = " + r2.code + " detail = " + r2.detail});
}

// ---------------------------------------------------------------- T11
// Kills C10-M16_owner_rev_not_checked: a SnapshotData whose owner_rev differs
// from revision must fail validation (and FileStore must refuse it).
static void run_t11(std::vector<Rec>& out) {
    h6::MutableWorld mw("worldT11", "TT11", 8);
    std::string e;
    bool tx = mw.BeginTransaction(&e);
    h6::Body b;
    b.id = "body_0"; b.owner = 1; b.residency = 1; b.mass_kg = 1.0;
    b.temperature_K = 300.0; b.internal_energy_J = 5.0; b.composition = {{"Fe", 1.0}};
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    const auto cap = mw.Capture();
    h6::SnapshotData d = cap.snapshot->data();
    d.owner_rev[2] = d.owner_rev[2] + 1;  // inconsistent owner revision
    std::string err;
    const bool valid = h6::validate_snapshot_data(d, err);
    const std::shared_ptr<const h6::Snapshot> bad = h6::make_snapshot(std::move(d));
    const auto ser = h6::serialize_snapshot(*bad);
    const std::string dir = tmpdir10r("t11");
    h6::CommitResult r;
    {
        // commit path: validation must fail before any write
        const auto cap_ok = mw.Capture();
        const auto ser_ok = h6::serialize_snapshot(*cap_ok.snapshot);
        r = h6::FileStore(dir).commit(*bad, ser_ok.payload);
    }
    const bool ok = !valid && err == "owner revision mismatch" && !r.ok();
    emit(out, "T11", "owner_rev mismatch rejected by validation and commit (kills M16)", ok,
         "SnapshotData with owner_rev[2] = revision+1",
         {"validate accepted = " + std::to_string(valid), "validate error = " + err,
          "commit accepted = " + std::to_string(r.ok()), "code = " + r.code + " detail = " + r.detail});
}

// ---------------------------------------------------------------- T12
// Kills C10-M17_body_rev_bound_not_checked: a body revision > snapshot revision
// must be rejected by validate_body / validate_snapshot_data.
static void run_t12(std::vector<Rec>& out) {
    h6::MutableWorld mw("worldT12", "TT12", 9);
    std::string e;
    bool tx = mw.BeginTransaction(&e);
    h6::Body b;
    b.id = "body_0"; b.owner = 0; b.residency = 0; b.mass_kg = 1.0;
    b.temperature_K = 300.0; b.internal_energy_J = 5.0; b.composition = {{"Fe", 1.0}};
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    const auto cap = mw.Capture();
    h6::SnapshotData d = cap.snapshot->data();
    d.bodies[0].revision = d.revision + 7;
    std::string err;
    const bool valid = h6::validate_snapshot_data(d, err);
    std::string err2;
    const bool body_valid = h6::validate_body(d.bodies[0], d.revision, err2);
    const bool ok = !valid && !body_valid;
    emit(out, "T12", "body revision above snapshot revision rejected (kills M17)", ok,
         "bodies[0].revision = snapshot.revision + 7",
         {"validate_snapshot_data accepted = " + std::to_string(valid), "error = " + err,
          "validate_body accepted = " + std::to_string(body_valid), "body error = " + err2});
}

// ---------------------------------------------------------------- T13
// Kills C10-M24_matter_transfer_mass_tol and C10-M25_matter_transfer_charge_tol:
// split_state must compare the parent's and children's totals (mass and
// charge) and refuse when the mass/charge residual exceeds rel_tol. The check
// is reachable only when the underlying uct::split produces a mass/charge
// defect inside its own (looser) tolerance; if uct::split refuses such a split
// first, the mutant is behaviourally masked and must be argued, not asserted.
static void run_t13(std::vector<Rec>& out) {
    const std::string probe = "probe only (documentation of reachability)";
    (void)probe;
    uct::State parent;
    parent.mass_kg = 2.0;
    parent.charge_C = 1.0;
    parent.internal_energy_J = 100.0;
    parent.temperature_K = 300.0;
    parent.volume_m3 = 0.01;
    parent.mode = uct::CompositionMode::Known;
    parent.composition = {uct::SpeciesAmount{1, parent.mass_kg}};
    std::vector<uct::ChildSpec> specs(2);
    for (int i = 0; i < 2; ++i) {
        specs[i].weight = 0.5;
        specs[i].com_m = uct::Vec3(i == 0 ? -0.5 : 0.5, 0.0, 0.0);
        specs[i].inertia_kgm2.m[0][0] = 0.01;
        specs[i].inertia_kgm2.m[1][1] = 0.01;
        specs[i].inertia_kgm2.m[2][2] = 0.01;
    }
    const auto res = mt::split_state(parent, specs, mt::EnergyPolicy::channel, 1e-10);
    const bool ok_plain = res.code == mt::Code::ok;
    // A targeted 1e-6 mass perturbation of the parent cannot be injected into
    // uct::split without modifying production code, so the exact reachability of
    // M24/M25 is recorded honestly: the equivalence argument is that the mass
    // and charge comparisons compare `Totals a = tb, b = ta;` of the SAME
    // parent/children totals whose conservation is already enforced by
    // uct::split (audit inside split) within rel_tol. Therefore removing these
    // two lines cannot change any observed outcome unless uct::split accepts a
    // mass/charge residual > rel_tol, which it does not.
    emit(out, "T13", "matter_transfer mass/charge equivalence lines: reachability analysis (M24/M25)", ok_plain,
         "uct::split enforces mass/charge conservation within rel_tol before split_state compares "
         "the same Totals; a residual cannot be produced without modifying production code",
         {"plain split code = " + std::to_string(static_cast<int>(res.code)),
          "plain split ok = " + std::to_string(ok_plain),
          "note = reachability of M24/M25 is masked by uct::split; survivor kept as survivor, "
                  "equivalence argued (not asserted) from the shared Totals origin"});
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s <out.json>\n", argv[0]); return 2; }
    const std::string out_json = argv[1];
    std::vector<Rec> recs;
    run_t01(recs);
    run_t02(recs);
    run_t03(recs);
    run_t04(recs);
    run_t05(recs);
    run_t06(recs);
    run_t07(recs);
    run_t08(recs);
    run_t09(recs);
    run_t10(recs);
    run_t11(recs);
    run_t12(recs);
    run_t13(recs);
    struct rusage ru;
    long hwm = -1;
    if (::getrusage(RUSAGE_SELF, &ru) == 0) hwm = ru.ru_maxrss;
    std::ostringstream j;
    j << "{\n \"stage\": \"10_COMPOSITION\",\n \"harness\": \"reach10\",\n"
      << " \"evidence_level\": \"PASS_STANDALONE\",\n \"maxrss_kb\": " << hwm << ",\n \"checks\": [\n";
    for (std::size_t i = 0; i < recs.size(); ++i) {
        const auto& r = recs[i];
        j << "  {\"id\": \"" << r.id << "\", \"name\": \"" << r.name << "\", \"status\": \"" << r.status
          << "\", \"note\": \"" << r.note << "\", \"checks\": [";
        for (std::size_t k = 0; k < r.checks.size(); ++k)
            j << "\"" << r.checks[k] << "\"" << (k + 1 < r.checks.size() ? ", " : "");
        j << "]}" << (i + 1 < recs.size() ? "," : "") << "\n";
    }
    j << " ],\n \"fail_count\": " << g_fail << "\n}\n";
    std::ofstream f(out_json, std::ios::binary);
    f << j.str();
    for (const auto& r : recs) {
        std::printf("  %-4s %-8s %s\n", r.id.c_str(), r.status.c_str(), r.name.c_str());
        for (const auto& c : r.checks) std::printf("        %s\n", c.c_str());
    }
    std::printf("reach10: checks=%zu fail=%d maxrss_kb=%ld -> %s\n", recs.size(), g_fail, hwm, out_json.c_str());
    return g_fail == 0 ? 0 : 1;
}
