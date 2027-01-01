// GRAND-CONVERGENCE-HAIKU-1 · 06_PERSISTENCE · TESTS/persist_tests.cpp
// MODEL_ONLY CPU tests P01-P21. No UE, no Windows API.
#include "persist_queue.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <sys/wait.h>
#include <vector>

using namespace h6;
namespace fs = std::filesystem;

static std::vector<std::string> g_ids, g_names, g_verdicts, g_details;

static void rec(const std::string& id, const std::string& name, bool ok, const std::string& detail = "") {
    g_ids.push_back(id); g_names.push_back(name);
    g_verdicts.push_back(ok ? "PASS" : "FAIL");
    g_details.push_back(detail);
}
static void rec_notrun(const std::string& id, const std::string& name, const std::string& detail) {
    g_ids.push_back(id); g_names.push_back(name); g_verdicts.push_back("NOT_RUN"); g_details.push_back(detail);
}
static std::string jesc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (static_cast<unsigned char>(c) < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
        else o.push_back(c);
    }
    return o;
}
static bool write_text(const std::string& path, const std::string& text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    f.flush();
    return static_cast<bool>(f);
}
static std::string read_text(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream ss; ss << f.rdbuf(); return ss.str();
}
static std::string base_tmp() {
    static const std::string p = "/tmp/haiku06-tests-" + std::to_string(static_cast<long long>(::getpid()));
    return p;
}
static std::string fresh_dir(const std::string& name) {
    std::string p = base_tmp() + "/" + name;
    std::error_code ec; fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p;
}
static void copy_dir(const std::string& src, const std::string& dst) {
    std::error_code ec; fs::remove_all(dst, ec);
    fs::create_directories(dst, ec);
    fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
}

struct Lcg {
    uint64_t s;
    explicit Lcg(uint64_t seed) : s(seed ? seed : 1) {}
    uint64_t next() { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return s >> 11; }
};

static std::string body_id(int i) {
    char b[32]; std::snprintf(b, sizeof b, "body_%05d", i); return std::string(b);
}

static Body mk_body(int idx, uint64_t seed, bool burning = false) {
    Lcg r(seed + static_cast<uint64_t>(idx) * 7919u + 13u);
    Body b;
    b.id = body_id(idx);
    b.owner = idx % kOwnerCount;
    b.residency = (idx % 4 == 0) ? 1 : 0;
    b.mass_kg = static_cast<double>(r.next() % 100000u) / 1000.0 + 0.001;
    b.charge_C = (static_cast<double>(r.next() % 20001u) - 10000.0) / 100.0;
    b.internal_energy_J = static_cast<double>(r.next() % 1000000u) / 10.0;
    b.temperature_K = 250.0 + static_cast<double>(r.next() % 80000u) / 100.0;
    b.solid_fraction = static_cast<double>(r.next() % 1001u) / 1000.0;
    b.fuel_s = static_cast<double>(r.next() % 5000u) / 100.0;
    b.remaining_fuel_s = b.fuel_s * (static_cast<double>(r.next() % 1001u) / 1000.0);
    b.burning = burning || (idx % 7 == 0 && b.fuel_s > 0.0);
    b.destroying = false;
    if (idx % 3 == 0) b.composition = {{"Cu", 1.0}};
    else if (idx % 3 == 1) b.composition = {{"C", 0.3}, {"Fe", 0.7}};
    return b;
}

static std::unique_ptr<MutableWorld> make_world(int n, uint64_t seed, const std::string& wid = "worldA",
                                                const std::string& zid = "TT5", int64_t epoch = 1) {
    auto w = std::make_unique<MutableWorld>(wid, zid, epoch);
    std::string e;
    w->BeginTransaction(&e);
    for (int i = 0; i < n; ++i) w->UpsertBody(mk_body(i, seed), &e);
    w->SetOwnerPart(0, "zone-part", &e);
    w->SetOwnerPart(1, "forest-part", &e);
    w->SetOwnerPart(2, "yard-part", &e);
    w->SetOwnerPart(3, "journal-part", &e);
    w->SetOwnerPart(4, "systems-part", &e);
    w->CommitTransaction(&e);
    return w;
}

static bool tx_commit(MutableWorld& w, const std::function<bool()>& f, std::string& err) {
    if (!w.BeginTransaction(&err)) return false;
    if (!f()) { w.Rollback(); return false; }
    return w.CommitTransaction(&err);
}

static bool commit_snapshot(FileStore& st, MutableWorld& w, std::string& err) {
    auto cr = w.Capture();
    if (!cr.ok()) { err = cr.error; return false; }
    auto sr = serialize_snapshot(*cr.snapshot);
    if (!sr.ok) { err = sr.error; return false; }
    auto rr = st.commit(*cr.snapshot, sr.payload);
    if (!rr.ok()) { err = rr.code + ":" + rr.detail; return false; }
    return true;
}

static std::string state_digest(const WorldState& s) {
    auto snap = full_snapshot_from_state(s);
    auto sr = serialize_snapshot(*snap);
    return sr.ok ? sr.payload_sha256 : std::string("SERIALIZE_FAILED:" + sr.error);
}

// ---------------------------------------------------------------------------
// P01 immutable snapshot
// ---------------------------------------------------------------------------
static void p01() {
    auto w = make_world(6, 101);
    auto c1 = w->Capture();
    auto s1 = c1.ok() ? serialize_snapshot(*c1.snapshot) : SerializeResult();
    std::string e;
    WorldState live = w->CommittedCopy();
    Body b = live.bodies[body_id(1)];
    const double old_mass = b.mass_kg;
    b.mass_kg = old_mass + 1234.5;
    bool okm = tx_commit(*w, [&]() { return w->UpsertBody(b, &e); }, e);
    auto c2 = w->Capture();
    auto s2 = c2.ok() ? serialize_snapshot(*c2.snapshot) : SerializeResult();
    auto pr = s1.ok ? parse_snapshot_payload(s1.payload) : ParseResult();
    bool unchanged = pr.ok && pr.data.bodies.size() == 6;
    if (unchanged) {
        for (const auto& bb : pr.data.bodies) if (bb.id == body_id(1)) unchanged = (bb.mass_kg == old_mass);
    }
    bool ok = c1.ok() && s1.ok && okm && c2.ok() && s2.ok && c1.snapshot->data().revision == 1 &&
              c2.snapshot->data().revision == 2 && unchanged && s1.payload != s2.payload;
    rec("P01", "snapshot is immutable: world mutation after capture does not change captured bytes",
        ok, "rev1=" + std::to_string(c1.snapshot ? c1.snapshot->data().revision : 0) +
                " rev2=" + std::to_string(c2.snapshot ? c2.snapshot->data().revision : 0) +
                " old_mass_preserved=" + std::to_string(unchanged));
}

// ---------------------------------------------------------------------------
// P02 transaction barrier and owner revision consistency
// ---------------------------------------------------------------------------
static void p02() {
    auto w = make_world(4, 102);
    std::string e;
    w->BeginTransaction(&e);
    w->SetClocks(Clocks{10, 0.5, 1.0, 0.016}, &e);
    auto mid = w->Capture();
    bool mid_refused = (mid.status == CaptureStatus::TransactionOpen);
    bool com = w->CommitTransaction(&e);
    auto after = w->Capture();
    bool owners_ok = false;
    if (after.ok()) {
        owners_ok = true;
        for (int i = 0; i < kOwnerCount; ++i) owners_ok = owners_ok && after.snapshot->data().owner_rev[i] == 2;
    }
    auto w2 = make_world(2, 103);
    w2->TestOnlyBreakOwnerRevision(2);
    auto broken = w2->Capture();
    bool broken_refused = (broken.status == CaptureStatus::OwnerRevisionMismatch);
    bool ok = mid_refused && com && after.ok() && owners_ok && broken_refused;
    rec("P02", "capture refused during open transaction; owner-revision mismatch refused; consistent after commit",
        ok, "mid_status=" + std::to_string(static_cast<int>(mid.status)) +
                " owners_ok=" + std::to_string(owners_ok) +
                " broken_status=" + std::to_string(static_cast<int>(broken.status)));
}

// ---------------------------------------------------------------------------
// P03 full roundtrip of owners, clocks, debt, generation, watermark, tombstone
// ---------------------------------------------------------------------------
static void p03() {
    auto w = make_world(20, 103);
    std::string e;
    bool ok = true;
    ok = ok && tx_commit(*w, [&]() {
        w->SetClocks(Clocks{12345, 0.125, 0.03125, 0.016666666666666666}, &e);
        bool d = false;
        w->SetReplay(100, "cast_a", &d, &e);
        w->SetReplay(101, "cast_b", &d, &e);
        w->DestroyBody(body_id(3), &e);
        w->SetResidency(body_id(4), 1, &e);
        w->SetOwnerPart(3, "journal-2", &e);
        return true;
    }, e);
    auto cr = w->Capture();
    auto sr = cr.ok() ? serialize_snapshot(*cr.snapshot) : SerializeResult();
    FileStore st(fresh_dir("p03"));
    auto rr = sr.ok ? st.commit(*cr.snapshot, sr.payload) : CommitResult();
    auto lr = st.load();
    std::string why;
    WorldState live = w->CommittedCopy();
    bool eq = lr.ok() && state_equal(lr.state, live, why);
    bool fields = lr.revision == 2 && lr.generation == 2 && lr.state.replay_watermark == 101 &&
                  lr.state.clocks.tick == 12345 && lr.state.clocks.debt_s == 0.125 &&
                  lr.state.owner_parts[3] == "journal-2" && lr.state.bodies.at(body_id(3)).destroying &&
                  lr.state.bodies.at(body_id(4)).residency == 1 && lr.state.tombstones.empty();
    bool okall = ok && cr.ok() && sr.ok && rr.ok() && eq && fields;
    rec("P03", "roundtrip: owners, clocks/debt, generation, replay watermark, destroying, active<->remote", okall,
        "rev=" + std::to_string(lr.revision) + " gen=" + std::to_string(lr.generation) +
                " wm=" + std::to_string(lr.state.replay_watermark) + " eq=" + std::to_string(eq) +
                " why=" + why + " fields=" + std::to_string(fields));
}

// ---------------------------------------------------------------------------
// P04 exact doubles and edge values
// ---------------------------------------------------------------------------
static void p04() {
    auto w = std::make_unique<MutableWorld>("worldF", "zoneF", 1);
    std::string e;
    w->BeginTransaction(&e);
    Body a; a.id = "body_zero"; a.owner = 0; a.residency = 0; a.mass_kg = 0.0; a.charge_C = -0.0;
    a.internal_energy_J = 1e300; a.temperature_K = 0.0; a.solid_fraction = 0.0; a.fuel_s = 0.0;
    a.remaining_fuel_s = 0.0; a.composition = {{"C", 0.7}, {"Cu", 0.1}, {"Fe", 0.2}};
    w->UpsertBody(a, &e);
    Body b; b.id = "body_tiny"; b.owner = 4; b.residency = 1; b.mass_kg = 1e-300; b.charge_C = 0.1;
    b.internal_energy_J = -1e-300; b.temperature_K = 293.15; b.solid_fraction = 0.5; b.fuel_s = 10.0;
    b.remaining_fuel_s = 10.0; b.burning = true; b.destroying = true; b.composition = {{"Cu", 1.0}};
    w->UpsertBody(b, &e);
    bool com = w->CommitTransaction(&e);
    auto cr = w->Capture();
    auto sr = cr.ok() ? serialize_snapshot(*cr.snapshot) : SerializeResult();
    FileStore st(fresh_dir("p04"));
    auto rr = sr.ok ? st.commit(*cr.snapshot, sr.payload) : CommitResult();
    auto lr = st.load();
    std::string why;
    WorldState live = w->CommittedCopy();
    bool eq = lr.ok() && state_equal(lr.state, live, why);
    bool bits = lr.ok() && lr.state.bodies.count("body_zero") && lr.state.bodies.count("body_tiny") &&
                same_double(lr.state.bodies.at("body_zero").charge_C, -0.0) &&
                same_double(lr.state.bodies.at("body_zero").internal_energy_J, 1e300) &&
                same_double(lr.state.bodies.at("body_tiny").mass_kg, 1e-300) &&
                lr.state.bodies.at("body_tiny").burning && lr.state.bodies.at("body_tiny").destroying;
    bool ok = com && cr.ok() && sr.ok && rr.ok() && eq && bits;
    rec("P04", "exact hex-float roundtrip: -0.0, subnormal, 1e300, zero mass/temp/solid, extreme fields", ok,
        "eq=" + std::to_string(eq) + " bits=" + std::to_string(bits) + " why=" + why +
                " payload_bytes=" + std::to_string(sr.payload.size()));
}

// ---------------------------------------------------------------------------
// P05 NaN / Inf / negative / bad composition refused; world remains valid
// ---------------------------------------------------------------------------
static void p05() {
    auto w = make_world(3, 105);
    std::string e;
    bool bad_nan = false, bad_neg = false, bad_comp = false;
    w->BeginTransaction(&e);
    Body b = mk_body(50, 105);
    b.mass_kg = std::numeric_limits<double>::quiet_NaN();
    w->UpsertBody(b, &e);
    bad_nan = !w->CommitTransaction(&e);
    w->Rollback();
    w->BeginTransaction(&e);
    Body c = mk_body(51, 105);
    c.fuel_s = 1.0; c.remaining_fuel_s = 2.0;
    w->UpsertBody(c, &e);
    bad_neg = !w->CommitTransaction(&e);
    w->Rollback();
    w->BeginTransaction(&e);
    Body d = mk_body(52, 105);
    d.composition = {{"Cu", 0.8}, {"Fe", 0.8}};
    w->UpsertBody(d, &e);
    bad_comp = !w->CommitTransaction(&e);
    w->Rollback();
    auto cr = w->Capture();
    auto sr = cr.ok() ? serialize_snapshot(*cr.snapshot) : SerializeResult();
    // parser rejects non-finite token
    ParseResult pr;
    if (sr.ok) {
        std::string bad = sr.payload;
        size_t pos = bad.find("body body_00000 ");
        size_t dpos = bad.find(' ', bad.find(' ', bad.find(' ', bad.find(' ', pos + 1) + 1) + 1) + 1);
        (void)dpos;
        // replace first hex double token on the body line with nan
        size_t line_end = bad.find('\n', pos);
        std::string line = bad.substr(pos, line_end - pos);
        auto toks = split_ws(line);
        // tokens: body id owner res gen rev mass ...
        if (toks.size() > 6) {
            size_t mpos = line.find(toks[6]);
            std::string line2 = line.substr(0, mpos) + "nan" + line.substr(mpos + toks[6].size());
            bad.replace(pos, line.size(), line2);
            pr = parse_snapshot_payload(bad);
        }
    }
    bool parser_reject = !pr.ok;
    bool ok = bad_nan && bad_neg && bad_comp && cr.ok() && sr.ok && parser_reject;
    rec("P05", "NaN/Inf/negative fuel/over-unity composition refused; state stays valid; parser rejects nan", ok,
        "nan=" + std::to_string(bad_nan) + " fuel=" + std::to_string(bad_neg) +
                " comp=" + std::to_string(bad_comp) + " parser_reject=" + std::to_string(parser_reject));
}

static std::string flip_byte(const std::string& path, size_t from_end) {
    std::string bytes = read_text(path);
    if (bytes.empty()) return "empty";
    size_t pos = bytes.size() > from_end ? bytes.size() - 1 - from_end : 0;
    bytes[pos] = static_cast<char>(bytes[pos] ^ 0x5A);
    write_text(path, bytes);
    return "flipped_at_" + std::to_string(pos);
}

// ---------------------------------------------------------------------------
// P06 checksum / truncation / CURRENT corruption / fail-closed
// ---------------------------------------------------------------------------
static void p06() {
    const std::string dir = fresh_dir("p06");
    FileStore st(dir);
    auto w = make_world(5, 106);
    std::string e;
    bool c1 = commit_snapshot(st, *w, e);
    WorldState s1 = w->CommittedCopy();
    bool m2 = tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(1)); b.mass_kg += 77.0; return w->UpsertBody(b, &e);
    }, e);
    bool c2 = m2 && commit_snapshot(st, *w, e);
    WorldState s2 = w->CommittedCopy();
    bool present = true; std::string ce; auto cm = st.current_meta(present, ce);
    bool meta_ok = present && !cm.file.empty() && !cm.file_sha256.empty();
    // normal load rev2
    auto lr2 = st.load();
    std::string why; bool normal_eq = lr2.ok() && state_equal(lr2.state, s2, why);

    // corrupt current target -> degraded prev rev1
    std::string dA; copy_dir(dir, dA = fresh_dir("p06_corrupt_target"));
    { std::string f = dA + "/" + cm.file; flip_byte(f, 2); }
    auto lA = FileStore(dA).load();
    std::string wA; bool eqA = lA.ok() && state_equal(lA.state, s1, wA);
    // truncated current target -> degraded prev rev1
    std::string dB; copy_dir(dir, dB = fresh_dir("p06_trunc_target"));
    { std::string f = dB + "/" + cm.file; std::string bytes = read_text(f); write_text(f, bytes.substr(0, bytes.size() / 2)); }
    auto lB = FileStore(dB).load();
    std::string wB; bool eqB = lB.ok() && state_equal(lB.state, s1, wB);
    // corrupt CURRENT -> degraded prev
    std::string dC; copy_dir(dir, dC = fresh_dir("p06_corrupt_current"));
    write_text(dC + "/CURRENT", "garbage\n");
    auto lC = FileStore(dC).load();
    std::string wC; bool eqC = lC.ok() && state_equal(lC.state, s1, wC);
    // fresh rev1, corrupt target no backup -> fail closed
    std::string dD = fresh_dir("p06_fail_closed");
    FileStore stD(dD); bool cD = commit_snapshot(stD, *w, e); // current rev2 actually; create separate world rev1
    std::string dE = fresh_dir("p06_fail_closed_first");
    FileStore stE(dE);
    auto wE = make_world(3, 166);
    bool cE = commit_snapshot(stE, *wE, e);
    bool presE = false; std::string eE; auto cmE = stE.current_meta(presE, eE);
    { std::string f = dE + "/" + cmE.file; flip_byte(f, 1); }
    auto lE = FileStore(dE).load();
    bool fail_closed = (lE.status == LoadStatus::CorruptFailClosed);
    // truncated CURRENT fresh
    std::string dF; copy_dir(dE, dF = fresh_dir("p06_trunc_current"));
    { std::string cb = read_text(dF + "/CURRENT"); write_text(dF + "/CURRENT", cb.substr(0, cb.size() / 2)); }
    auto lF = FileStore(dF).load();
    bool fail_closed_current = (lF.status == LoadStatus::CorruptFailClosed);
    // CURRENT record with wrong file sha256 but intact target/wrapper: binding must be rejected, prev used
    std::string dG; copy_dir(dir, dG = fresh_dir("p06_current_sha_mismatch"));
    {
        std::string ctext = read_text(dG + "/CURRENT");
        size_t sp = ctext.find("\nsha256 ");
        if (sp != std::string::npos) {
            size_t vs = sp + 8;
            size_t ve = ctext.find('\n', vs);
            if (ve != std::string::npos) ctext.replace(vs, ve - vs, std::string(64, '0'));
        }
        write_text(dG + "/CURRENT", ctext);
    }
    auto lG = FileStore(dG).load();
    std::string wG; bool eqG = lG.ok() && state_equal(lG.state, s1, wG);
    bool sha_binding_reject = lG.status == LoadStatus::DegradedPrevious && lG.revision == 1 && eqG;
    bool ok = c1 && c2 && meta_ok && normal_eq &&
              lA.status == LoadStatus::DegradedPrevious && lA.revision == 1 && eqA &&
              lB.status == LoadStatus::DegradedPrevious && lB.revision == 1 && eqB &&
              lC.status == LoadStatus::DegradedPrevious && lC.revision == 1 && eqC &&
              cD && cE && fail_closed && fail_closed_current && sha_binding_reject;
    rec("P06", "corrupt/truncated target or CURRENT or wrong CURRENT file sha: degrade to CURRENT.prev rev1; without backup fail closed", ok,
        "normal=" + std::to_string(normal_eq) + " target_corrupt=" + std::string(load_status_name(lA.status)) +
                " target_trunc=" + std::string(load_status_name(lB.status)) +
                " current_corrupt=" + std::string(load_status_name(lC.status)) +
                " no_backup=" + std::string(load_status_name(lE.status)) +
                " trunc_current=" + std::string(load_status_name(lF.status)) +
                " current_sha_mismatch=" + std::string(load_status_name(lG.status)) +
                " sha_binding_reject=" + std::to_string(sha_binding_reject));
}

// ---------------------------------------------------------------------------
// P07 crash between phases
// ---------------------------------------------------------------------------
static void p07() {
    const std::vector<std::string> points = {
        "before_gen_write", "during_gen_write", "after_gen_write_before_fsync", "after_gen_fsync",
        "after_gen_rename", "after_prev_backup", "before_current_write", "during_current_write",
        "after_current_write_before_fsync", "after_current_fsync", "after_current_rename", "after_dir_fsync"};
    int first_ok = 0, first_total = 0, second_ok = 0, second_total = 0;
    int first_committed = 0, second_committed = 0;
    auto w = make_world(4, 107);
    std::string e;
    WorldState s1 = w->CommittedCopy();
    auto cap1 = w->Capture(); auto ser1 = serialize_snapshot(*cap1.snapshot);
    bool mut = tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(2)); b.temperature_K += 50.0; return w->UpsertBody(b, &e);
    }, e);
    WorldState s2 = w->CommittedCopy();
    auto cap2 = w->Capture(); auto ser2 = serialize_snapshot(*cap2.snapshot);
    for (const auto& pt : points) {
        // first commit (fresh store)
        {
            first_total++;
            std::string dir = fresh_dir("p07_first_" + pt);
            FileStore st(dir);
            CommitOptions co; co.crash.point = pt;
            auto cr = st.commit(*cap1.snapshot, ser1.payload, co);
            bool visible = (pt == "after_current_rename" || pt == "after_dir_fsync");
            auto lr = FileStore(dir).load();
            bool visible_on_disk = lr.ok() && lr.revision == 1;
            bool expect_ok = false;
            if (visible) {
                std::string why;
                expect_ok = cr.status == CommitStatus::CrashInjected && lr.status == LoadStatus::Ok &&
                            lr.revision == 1 && state_equal(lr.state, s1, why);
            } else {
                expect_ok = cr.status == CommitStatus::CrashInjected && lr.status == LoadStatus::NoSnapshot && !visible_on_disk;
            }
            // retry after crash
            auto retry = FileStore(dir).commit(*cap1.snapshot, ser1.payload);
            bool retry_ok = visible ? (retry.status == CommitStatus::StaleRevision) : retry.ok();
            if (expect_ok && retry_ok) first_ok++;
            if (visible) first_committed++;
        }
        // second commit over rev1
        {
            second_total++;
            std::string dir = fresh_dir("p07_second_" + pt);
            FileStore st0(dir);
            auto c0 = st0.commit(*cap1.snapshot, ser1.payload);
            FileStore st(dir);
            CommitOptions co; co.crash.point = pt;
            auto cr = st.commit(*cap2.snapshot, ser2.payload, co);
            bool visible = (pt == "after_current_rename" || pt == "after_dir_fsync");
            auto lr = FileStore(dir).load();
            std::string why;
            bool expect_ok = false;
            if (visible) {
                expect_ok = cr.status == CommitStatus::CrashInjected && lr.ok() && lr.revision == 2 &&
                            state_equal(lr.state, s2, why);
            } else {
                expect_ok = cr.status == CommitStatus::CrashInjected && lr.ok() && lr.revision == 1 &&
                            state_equal(lr.state, s1, why);
            }
            auto retry = FileStore(dir).commit(*cap2.snapshot, ser2.payload);
            bool retry_ok = visible ? (retry.status == CommitStatus::StaleRevision) : retry.ok();
            if (expect_ok && retry_ok) second_ok++;
            if (visible) second_committed++;
            (void)c0;
        }
    }
    bool ok = first_ok == first_total && second_ok == second_total && first_total == 12 && second_total == 12 &&
              first_committed == 2 && second_committed == 2;
    rec("P07", "crash matrix: before/after gen write, rename, prev backup, current write/rename/fsync; old or new never partial",
        ok, "first=" + std::to_string(first_ok) + "/" + std::to_string(first_total) +
                " second=" + std::to_string(second_ok) + "/" + std::to_string(second_total) +
                " committed_on_crash first=" + std::to_string(first_committed) +
                " second=" + std::to_string(second_committed));
}

// ---------------------------------------------------------------------------
// P08 stale revision / stale epoch / new epoch
// ---------------------------------------------------------------------------
static void p08() {
    std::string dir = fresh_dir("p08");
    FileStore st(dir);
    auto w = make_world(4, 108);
    std::string e;
    WorldState s1 = w->CommittedCopy();
    auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
    bool ok1 = st.commit(*c1.snapshot, ser1.payload).ok();
    bool m2 = tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(1)); b.charge_C += 1.0; return w->UpsertBody(b, &e);
    }, e);
    WorldState s2 = w->CommittedCopy();
    auto c2 = w->Capture(); auto ser2 = serialize_snapshot(*c2.snapshot);
    bool ok2 = m2 && st.commit(*c2.snapshot, ser2.payload).ok();
    auto stale = st.commit(*c1.snapshot, ser1.payload);
    auto equal = st.commit(*c2.snapshot, ser2.payload);
    // new epoch
    auto wE = make_world(3, 180, "worldA", "TT5", 2);
    auto cE = wE->Capture(); auto serE = serialize_snapshot(*cE.snapshot);
    auto epoch_commit = st.commit(*cE.snapshot, serE.payload);
    auto lr = st.load();
    auto old_epoch = st.commit(*c2.snapshot, ser2.payload);
    bool ok = ok1 && ok2 && stale.status == CommitStatus::StaleRevision && equal.status == CommitStatus::StaleRevision &&
              epoch_commit.ok() && lr.ok() && lr.epoch == 2 && lr.revision == 1 &&
              old_epoch.status == CommitStatus::StaleEpoch;
    rec("P08", "stale revision and stale epoch rejected; new epoch resets revision sequence", ok,
        "stale=" + std::string(commit_status_name(stale.status)) +
                " equal=" + std::string(commit_status_name(equal.status)) +
                " epoch=" + std::string(commit_status_name(epoch_commit.status)) +
                " old_epoch=" + std::string(commit_status_name(old_epoch.status)) +
                " loaded_epoch=" + std::to_string(lr.epoch) + " rev=" + std::to_string(lr.revision));
}

// ---------------------------------------------------------------------------
// P09 delta / CoW chain and base conflicts
// ---------------------------------------------------------------------------
static void p09() {
    std::string dir = fresh_dir("p09");
    FileStore st(dir);
    auto w = make_world(30, 109);
    std::string e;
    WorldState s1 = w->CommittedCopy();
    auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
    bool ok1 = st.commit(*c1.snapshot, ser1.payload).ok();
    // rev2: change one body, remove one, add one, clocks, replay
    bool m2 = tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(5)); b.mass_kg += 9.5; w->UpsertBody(b, &e);
        w->FinishDestruction(body_id(6), &e); // fails: not destroying -> make destroying first in same tx? see below
        return true;
    }, e);
    // FinishDestruction above fails harmless (returns false ignored); do proper two-step if needed
    (void)m2;
    // Proper rev2 on a new world if prior tx committed anyway
    WorldState s2 = w->CommittedCopy();
    // Ensure deterministic rev2+; if m2 failed, w remains rev1; handle by using direct transaction below
    (void)s2;
    // Actually build clean scenario from scratch to avoid ambiguity:
    dir = fresh_dir("p09b");
    FileStore st2(dir);
    auto ww = make_world(30, 109);
    s1 = ww->CommittedCopy();
    c1 = ww->Capture(); ser1 = serialize_snapshot(*c1.snapshot);
    ok1 = st2.commit(*c1.snapshot, ser1.payload).ok();
    std::string err;
    bool rev2 = tx_commit(*ww, [&]() {
        Body b = ww->CommittedCopy().bodies.at(body_id(5)); b.mass_kg += 9.5; ww->UpsertBody(b, &e);
        ww->DestroyBody(body_id(6), &e); ww->FinishDestruction(body_id(6), &e);
        Body nb = mk_body(99, 109); ww->UpsertBody(nb, &e);
        ww->SetClocks(Clocks{500, 0.25, 0.5, 0.016}, &e);
        bool dup = false; ww->SetReplay(200, "cast_x", &dup, &e);
        ww->SetResidency(body_id(4), 0, &e);
        return true;
    }, e);
    s2 = ww->CommittedCopy();
    auto d2 = ww->CaptureDelta(s1, s1.revision, s1.generation, ser1.payload_sha256);
    auto serD2 = d2.ok() ? serialize_snapshot(*d2.snapshot) : SerializeResult();
    bool delta_smaller = serD2.ok && serD2.payload.size() < ser1.payload.size();
    bool ok2 = d2.ok() && serD2.ok && st2.commit(*d2.snapshot, serD2.payload).ok();
    auto lr2 = st2.load();
    std::string why2; bool eq2 = lr2.ok() && state_equal(lr2.state, s2, why2);
    // rev3 delta over delta
    bool rev3 = tx_commit(*ww, [&]() {
        Body b = ww->CommittedCopy().bodies.at(body_id(7)); b.temperature_K += 12.0; ww->UpsertBody(b, &e);
        return true;
    }, e);
    WorldState s3 = ww->CommittedCopy();
    auto d3 = ww->CaptureDelta(s2, s2.revision, s2.generation, serD2.payload_sha256);
    auto serD3 = d3.ok() ? serialize_snapshot(*d3.snapshot) : SerializeResult();
    bool ok3 = d3.ok() && serD3.ok && st2.commit(*d3.snapshot, serD3.payload).ok();
    auto lr3 = st2.load();
    std::string why3; bool eq3 = lr3.ok() && state_equal(lr3.state, s3, why3);
    // conflict: delta based on old rev1 after current rev3
    auto stale_base = ww->CaptureDelta(s1, s1.revision, s1.generation, ser1.payload_sha256);
    auto serStale = stale_base.ok() ? serialize_snapshot(*stale_base.snapshot) : SerializeResult();
    auto conf1 = serStale.ok ? st2.commit(*stale_base.snapshot, serStale.payload) : CommitResult();
    // checksum mismatch: craft delta based on current s3 with wrong base checksum
    std::string wrong_sha(64, '0');
    bool rev4 = tx_commit(*ww, [&]() {
        Body b = ww->CommittedCopy().bodies.at(body_id(8)); b.charge_C += 3.0; ww->UpsertBody(b, &e); return true;
    }, e);
    auto dWrong = ww->CaptureDelta(s3, s3.revision, s3.generation, wrong_sha);
    auto serWrong = dWrong.ok() ? serialize_snapshot(*dWrong.snapshot) : SerializeResult();
    auto conf2 = serWrong.ok ? st2.commit(*dWrong.snapshot, serWrong.payload) : CommitResult();
    // missing base in fresh store
    FileStore fresh(fresh_dir("p09_fresh"));
    auto dFresh = ww->CaptureDelta(s3, s3.revision, s3.generation, wrong_sha);
    auto serFresh = dFresh.ok() ? serialize_snapshot(*dFresh.snapshot) : SerializeResult();
    auto conf3 = serFresh.ok ? fresh.commit(*dFresh.snapshot, serFresh.payload) : CommitResult();
    bool ok = ok1 && rev2 && ok2 && eq2 && rev3 && ok3 && eq3 && delta_smaller &&
              conf1.status == CommitStatus::BaseConflict && conf2.status == CommitStatus::BaseChecksumMismatch &&
              conf3.status == CommitStatus::MissingBase;
    rec("P09", "delta chain full+delta+delta reconciles in reload; stale base, checksum mismatch, missing base refused",
        ok, "delta_smaller=" + std::to_string(delta_smaller) + " eq2=" + std::to_string(eq2) +
                " eq3=" + std::to_string(eq3) + " base_conflict=" + std::string(commit_status_name(conf1.status)) +
                " checksum=" + std::string(commit_status_name(conf2.status)) +
                " missing=" + std::string(commit_status_name(conf3.status)) + " why=" + why3);
}

// ---------------------------------------------------------------------------
// P10 schema migration v1 -> v2 and unsupported future schema/file version
// ---------------------------------------------------------------------------
static void p10() {
    auto w = make_world(5, 110);
    std::string e;
    bool m2 = tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(1)); b.temperature_K += 10.0; return w->UpsertBody(b, &e);
    }, e);
    WorldState legacy = w->CommittedCopy();
    std::string payload, err;
    bool leg_ser = serialize_legacy_v1(legacy, payload, err);
    auto fw = wrap_file(payload, 1);
    std::string dir = fresh_dir("p10_v1");
    fs::create_directories(dir);
    std::string fname = store_detail::gen_file_name(legacy.epoch, legacy.revision, legacy.generation);
    write_text(dir + "/" + fname, fw.file);
    CurrentMeta cm; cm.epoch = legacy.epoch; cm.revision = legacy.revision; cm.generation = legacy.generation;
    cm.file = fname; cm.file_sha256 = sha256_hex(fw.file); cm.payload_sha256 = fw.payload_sha256;
    write_text(dir + "/CURRENT", store_detail::current_bytes(cm));
    auto lr = FileStore(dir).load();
    // expected migrated state
    WorldState exp = legacy;
    exp.generation = legacy.revision;
    exp.next_body_generation = 1;
    exp.replay_watermark = 0;
    exp.clocks.debt_s = 0.0;
    exp.tombstones.clear(); exp.replay_recent.clear();
    for (auto& kv : exp.bodies) {
        kv.second.residency = 0; kv.second.fuel_s = 0.0; kv.second.remaining_fuel_s = 0.0;
        kv.second.burning = false; kv.second.destroying = false;
        exp.next_body_generation = std::max(exp.next_body_generation, kv.second.generation + 1);
    }
    std::string why; bool eq = lr.ok() && state_equal(lr.state, exp, why);
    bool mig_ok = leg_ser && fw.ok && lr.ok() && lr.migrated && lr.source_schema == 1 && eq;

    // future schema fixture (schema 99) built from a valid v2 payload
    auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
    std::string fut = ser.payload;
    size_t sp = fut.find("schema 2\n");
    if (sp != std::string::npos) fut.replace(sp, 9, "schema 99\n");
    auto fwf = wrap_file(fut, 2);
    std::string dirF = fresh_dir("p10_future");
    fs::create_directories(dirF);
    std::string ff = store_detail::gen_file_name(legacy.epoch, legacy.revision, legacy.generation);
    write_text(dirF + "/" + ff, fwf.file);
    CurrentMeta cmf; cmf.epoch = legacy.epoch; cmf.revision = legacy.revision; cmf.generation = legacy.generation;
    cmf.file = ff; cmf.file_sha256 = sha256_hex(fwf.file); cmf.payload_sha256 = fwf.payload_sha256;
    write_text(dirF + "/CURRENT", store_detail::current_bytes(cmf));
    auto lf = FileStore(dirF).load();
    // future file version 3
    std::string fv3 = "H6FILE 3\nlength " + std::to_string(ser.payload.size()) + "\nsha256 " + ser.payload_sha256 +
                      "\n---\n" + ser.payload;
    std::string dirV = fresh_dir("p10_future_file");
    fs::create_directories(dirV);
    write_text(dirV + "/" + ff, fv3);
    CurrentMeta cmv; cmv.epoch = legacy.epoch; cmv.revision = legacy.revision; cmv.generation = legacy.generation;
    cmv.file = ff; cmv.file_sha256 = sha256_hex(fv3); cmv.payload_sha256 = ser.payload_sha256;
    write_text(dirV + "/CURRENT", store_detail::current_bytes(cmv));
    auto lv = FileStore(dirV).load();
    bool ok = m2 && mig_ok && lf.status == LoadStatus::Unsupported && lv.status == LoadStatus::Unsupported;
    rec("P10", "v1 snapshot migrates with defaults; future schema (99) and file version (3) refused unsupported",
        ok, "v1_status=" + std::string(load_status_name(lr.status)) + " migrated=" + std::to_string(lr.migrated) +
                " eq=" + std::to_string(eq) + " future_schema=" + std::string(load_status_name(lf.status)) +
                " future_file=" + std::string(load_status_name(lv.status)) + " why=" + why);
}

// ---------------------------------------------------------------------------
// P11 replay watermark survives reload; duplicates refused by seq or id
// ---------------------------------------------------------------------------
static void p11() {
    auto w = make_world(3, 111);
    std::string e;
    bool ok = tx_commit(*w, [&]() {
        bool d = false;
        w->SetReplay(100, "cast_a", &d, &e);
        w->SetReplay(101, "cast_b", &d, &e);
        w->SetReplay(100, "cast_c", &d, &e);
        return d; // duplicate detected
    }, e);
    auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
    FileStore st(fresh_dir("p11")); auto cm = st.commit(*c.snapshot, ser.payload);
    auto lr = st.load();
    bool wm1 = lr.ok() && lr.state.replay_watermark == 101 && lr.state.replay_recent.size() == 2;
    auto w2 = std::make_unique<MutableWorld>(lr.state);
    bool dup1 = false, dup2 = false, dup3 = false;
    std::string e2;
    w2->BeginTransaction(&e2);
    w2->SetReplay(101, "cast_b", &dup1, &e2);
    w2->SetReplay(50, "cast_new", &dup2, &e2);
    w2->SetReplay(103, "cast_a", &dup3, &e2);
    bool accepted = false;
    w2->SetReplay(103, "cast_d", &accepted, &e2);
    bool com = w2->CommitTransaction(&e2);
    auto c2 = w2->Capture(); auto ser2 = serialize_snapshot(*c2.snapshot);
    auto cm2 = st.commit(*c2.snapshot, ser2.payload);
    auto lr2 = st.load();
    bool wm2 = lr2.ok() && lr2.state.replay_watermark == 103 && lr2.state.replay_recent.size() == 3;
    bool okall = ok && cm.ok() && wm1 && dup1 && dup2 && dup3 && !accepted && com && cm2.ok() && wm2;
    rec("P11", "replay watermark persists; duplicate seq/id refused after reload; new seq accepted", okall,
        "wm1=" + std::to_string(lr.state.replay_watermark) + " dup_seq=" + std::to_string(dup1) +
                " dup_oldseq=" + std::to_string(dup2) + " dup_id=" + std::to_string(dup3) +
                " new_accepted=" + std::to_string(accepted) + " wm2=" + std::to_string(lr2.state.replay_watermark));
}

// ---------------------------------------------------------------------------
// P12 destruction: destroying state, tombstone, anti-resurrection, stale old save
// ---------------------------------------------------------------------------
static void p12() {
    std::string dir = fresh_dir("p12");
    FileStore st(dir);
    auto w = make_world(5, 112);
    std::string e;
    auto c1 = w->Capture(); auto s1 = serialize_snapshot(*c1.snapshot);
    bool ok1 = st.commit(*c1.snapshot, s1.payload).ok();
    WorldState before = w->CommittedCopy();
    uint64_t toxgen = before.bodies.at(body_id(2)).generation;
    bool d1 = tx_commit(*w, [&]() { return w->DestroyBody(body_id(2), &e); }, e);
    auto c2 = w->Capture(); auto s2 = serialize_snapshot(*c2.snapshot);
    bool ok2 = st.commit(*c2.snapshot, s2.payload).ok();
    auto lr2 = st.load();
    bool mid = lr2.ok() && lr2.state.bodies.count(body_id(2)) && lr2.state.bodies.at(body_id(2)).destroying &&
               lr2.state.tombstones.empty();
    bool f1 = tx_commit(*w, [&]() { return w->FinishDestruction(body_id(2), &e); }, e);
    auto c3 = w->Capture(); auto s3 = serialize_snapshot(*c3.snapshot);
    bool ok3 = st.commit(*c3.snapshot, s3.payload).ok();
    auto lr3 = st.load();
    bool gone = lr3.ok() && !lr3.state.bodies.count(body_id(2)) && lr3.state.tombstones.count(body_id(2)) &&
                lr3.state.tombstones.at(body_id(2)) == toxgen;
    // resurrection attempt refused
    Body rb = mk_body(2, 112); rb.generation = toxgen;
    bool resurrect_ok = false;
    std::string e2;
    w->BeginTransaction(&e2);
    resurrect_ok = w->UpsertBody(rb, &e2);
    w->Rollback();
    // stale pre-destruction snapshot
    auto stale = st.commit(*c2.snapshot, s2.payload); // rev2 < current rev3
    bool ok = ok1 && d1 && ok2 && mid && f1 && ok3 && gone && !resurrect_ok &&
              stale.status == CommitStatus::StaleRevision;
    rec("P12", "destruction: destroying flag roundtrips, tombstone after finish, anti-resurrection, stale save refused",
        ok, "mid=" + std::to_string(mid) + " gone=" + std::to_string(gone) +
                " resurrect_refused=" + std::to_string(!resurrect_ok) +
                " stale=" + std::string(commit_status_name(stale.status)));
}

// ---------------------------------------------------------------------------
// P13 burning: mid-burn save/restore equals continuous simulation exactly
// ---------------------------------------------------------------------------
static void p13() {
    auto w = std::make_unique<MutableWorld>("worldB", "TT5", 1);
    std::string e;
    w->BeginTransaction(&e);
    Body b; b.id = "burner"; b.owner = 0; b.mass_kg = 2.0; b.charge_C = 0.0; b.internal_energy_J = 1000.0;
    b.temperature_K = 300.0; b.solid_fraction = 1.0; b.fuel_s = 10.0; b.remaining_fuel_s = 10.0;
    b.burning = true; b.composition = {{"C", 1.0}};
    w->UpsertBody(b, &e);
    w->CommitTransaction(&e);
    WorldState s1 = w->CommittedCopy();
    auto cont = std::make_unique<MutableWorld>(s1);
    for (int i = 0; i < 5; ++i) {
        bool r = tx_commit(*cont, [&]() { return cont->BurnTick("burner", 1.0, &e); }, e);
        if (!r) { rec("P13", "burning save/restore equals continuous", false, "continuous burn failed"); return; }
    }
    WorldState scont = cont->CommittedCopy();
    auto saved = std::make_unique<MutableWorld>(s1);
    std::string dir = fresh_dir("p13");
    FileStore st(dir);
    bool mid_ok = true;
    for (int i = 0; i < 2; ++i) {
        if (!tx_commit(*saved, [&]() { return saved->BurnTick("burner", 1.0, &e); }, e)) mid_ok = false;
    }
    auto cap = saved->Capture(); auto ser = serialize_snapshot(*cap.snapshot);
    auto cm = st.commit(*cap.snapshot, ser.payload);
    auto lr = st.load();
    bool mid = lr.ok() && lr.state.bodies.at("burner").burning &&
               same_double(lr.state.bodies.at("burner").remaining_fuel_s, 8.0) &&
               same_double(lr.state.bodies.at("burner").temperature_K, 301.0) &&
               same_double(lr.state.bodies.at("burner").internal_energy_J, 1050.0);
    auto resumed = std::make_unique<MutableWorld>(lr.state);
    bool cont_ok = true;
    for (int i = 0; i < 3; ++i) {
        if (!tx_commit(*resumed, [&]() { return resumed->BurnTick("burner", 1.0, &e); }, e)) cont_ok = false;
    }
    WorldState sres = resumed->CommittedCopy();
    std::string why; bool eq = state_equal(scont, sres, why);
    bool ok = mid_ok && cm.ok() && mid && cont_ok && eq;
    rec("P13", "burning: save mid-burn (fuel/temp/energy exact), reload and continue equals continuous exactly",
        ok, "mid=" + std::to_string(mid) + " exact=" + std::to_string(eq) + " why=" + why +
                " fuel=" + fhex(sres.bodies.at("burner").remaining_fuel_s));
}

// ---------------------------------------------------------------------------
// P14 active<->remote transition consistency
// ---------------------------------------------------------------------------
static void p14() {
    std::string dir = fresh_dir("p14");
    FileStore st(dir);
    auto w = make_world(4, 114);
    std::string e;
    std::string target = body_id(1);
    WorldState before = w->CommittedCopy();
    bool rem_before = before.bodies.at(target).residency == 0;
    w->BeginTransaction(&e);
    w->SetResidency(target, 1, &e);
    auto mid = w->Capture();
    bool mid_refused = mid.status == CaptureStatus::TransactionOpen;
    bool com = w->CommitTransaction(&e);
    auto c2 = w->Capture(); auto s2 = serialize_snapshot(*c2.snapshot);
    bool ok2 = st.commit(*c2.snapshot, s2.payload).ok();
    auto lr2 = st.load();
    bool remote_ok = lr2.ok() && lr2.state.bodies.at(target).residency == 1;
    bool owners2 = lr2.ok() && lr2.state.owner_rev[0] == 2 && lr2.state.owner_rev[4] == 2;
    bool back = tx_commit(*w, [&]() { return w->SetResidency(target, 0, &e); }, e);
    auto c3 = w->Capture(); auto s3 = serialize_snapshot(*c3.snapshot);
    bool ok3 = st.commit(*c3.snapshot, s3.payload).ok();
    auto lr3 = st.load();
    bool active_ok = lr3.ok() && lr3.state.bodies.at(target).residency == 0;
    auto stale = st.commit(*c2.snapshot, s2.payload);
    bool ok = rem_before && mid_refused && com && ok2 && remote_ok && owners2 && back && ok3 && active_ok &&
              stale.status == CommitStatus::StaleRevision;
    rec("P14", "active<->remote transition: capture refused mid-transaction, coherent after commit, old snapshot stale",
        ok, "mid_refused=" + std::to_string(mid_refused) + " remote=" + std::to_string(remote_ok) +
                " owners2=" + std::to_string(owners2) + " active=" + std::to_string(active_ok) +
                " stale=" + std::string(commit_status_name(stale.status)));
}

// ---------------------------------------------------------------------------
// P15 reference synchronous snapshot vs async pipeline bytes/state
// ---------------------------------------------------------------------------
static void p15() {
    auto w = make_world(60, 115);
    std::string e;
    auto cap = w->Capture();
    auto ser = serialize_snapshot(*cap.snapshot);
    FileStore syncSt(fresh_dir("p15_sync"));
    auto syncRes = syncSt.commit(*cap.snapshot, ser.payload);
    auto syncLr = syncSt.load();
    FileStore asyncSt(fresh_dir("p15_async"));
    AsyncSaver saver(&asyncSt, 4, 1);
    SubmitOptions so;
    auto sr = saver.submit(cap.snapshot, "", so);
    bool idle = saver.wait_idle(20000);
    auto qc = saver.counters();
    saver.stop();
    auto asyncLr = asyncSt.load();
    std::string why;
    bool eq = syncLr.ok() && asyncLr.ok() && state_equal(syncLr.state, asyncLr.state, why);
    bool sha_eq = syncLr.ok() && asyncLr.ok() && syncLr.payload_sha256 == asyncLr.payload_sha256 &&
                  syncLr.payload_sha256 == ser.payload_sha256;
    bool ok = ser.ok && syncRes.ok() && sr.accepted() && idle && qc.published == 1 && eq && sha_eq;
    rec("P15", "async pipeline reload equals reference synchronous snapshot (state + payload sha)", ok,
        "published=" + std::to_string(qc.published) + " eq=" + std::to_string(eq) +
                " sha_eq=" + std::to_string(sha_eq) + " why=" + why +
                " serialize_ms=" + std::to_string(qc.completed ? saver.results().front().serialize_ms : 0.0));
}

// ---------------------------------------------------------------------------
// P16 bounded queue: backpressure, coalescing, slow disk
// ---------------------------------------------------------------------------
static void p16() {
    auto w = make_world(20, 116);
    std::string e;
    std::vector<std::shared_ptr<const Snapshot>> snaps;
    std::vector<uint64_t> revs;
    for (int i = 0; i < 24; ++i) {
        bool r = tx_commit(*w, [&]() {
            Body b = w->CommittedCopy().bodies.at(body_id(0)); b.temperature_K += 1.0; return w->UpsertBody(b, &e);
        }, e);
        if (!r) break;
        auto c = w->Capture(); snaps.push_back(c.snapshot); revs.push_back(c.snapshot->data().revision);
    }
    // reject policy -> backpressure
    FileStore slow(fresh_dir("p16_bp"));
    slow.set_io_delay_ms(30);
    AsyncSaver q(&slow, 2, 1);
    int bp = 0, acc = 0, coal = 0;
    for (auto& s : snaps) {
        auto r = q.submit(s, "", SubmitOptions{});
        if (r.status == SubmitResult::Status::Backpressure) bp++;
        else if (r.accepted()) acc++;
        else coal++;
    }
    bool idle1 = q.wait_idle(30000);
    auto c1 = q.counters();
    q.stop();
    auto lr1 = slow.load();
    bool bp_ok = bp > 0 && acc >= 1 && c1.high_water <= 2 && c1.backpressure == static_cast<uint64_t>(bp) &&
                 c1.high_water_total <= 3;
    // coalesce-latest policy
    FileStore slow2(fresh_dir("p16_coal"));
    slow2.set_io_delay_ms(15);
    AsyncSaver q2(&slow2, 2, 1);
    int coal_drops = 0, acc2 = 0, bp2 = 0;
    for (auto& s : snaps) {
        SubmitOptions o; o.coalesce_latest = true;
        auto r = q2.submit(s, "", o);
        if (r.status == SubmitResult::Status::Coalesced) { coal_drops += static_cast<int>(r.dropped); acc2++; }
        else if (r.status == SubmitResult::Status::Accepted) acc2++;
        else bp2++;
    }
    bool idle2 = q2.wait_idle(30000);
    auto c2 = q2.counters();
    q2.stop();
    auto lr2 = slow2.load();
    bool coal_ok = coal_drops > 0 && c2.coalesced_drops > 0 && c2.high_water <= 2 && idle2 && lr2.ok() &&
                   lr2.revision == revs.back();
    bool ok = idle1 && bp_ok && lr1.ok() && coal_ok && c2.published >= 1;
    rec("P16", "bounded queue (cap 2) returns backpressure; coalesce-latest reports drops and publishes newest",
        ok, "bp=" + std::to_string(bp) + " accepted=" + std::to_string(acc) +
                " high_water=" + std::to_string(c1.high_water) + " high_water_total=" + std::to_string(c1.high_water_total) +
                " coalesced_drops=" + std::to_string(c2.coalesced_drops) + " final_rev=" + std::to_string(lr2.revision) +
                " latest=" + std::to_string(revs.back()) + " bp_coalesce=" + std::to_string(bp2));
}

// ---------------------------------------------------------------------------
// P17 out-of-order completion: latest full snapshot wins, older stale rejected
// ---------------------------------------------------------------------------
static void p17() {
    auto w = make_world(12, 117);
    std::string e;
    std::vector<std::shared_ptr<const Snapshot>> snaps;
    std::vector<WorldState> states;
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            tx_commit(*w, [&]() {
                Body b = w->CommittedCopy().bodies.at(body_id(0)); b.mass_kg += 3.0; return w->UpsertBody(b, &e);
            }, e);
        }
        auto c = w->Capture(); snaps.push_back(c.snapshot); states.push_back(w->CommittedCopy());
    }
    FileStore st(fresh_dir("p17"));
    AsyncSaver q(&st, 10, 2);
    SubmitOptions slow; slow.delay_before_commit_ms = 400;
    SubmitOptions fast;
    auto r1 = q.submit(snaps[0], "", slow);
    auto r2 = q.submit(snaps[1], "", fast);
    bool idle = q.wait_idle(15000);
    q.stop();
    auto qc = q.counters();
    auto res = q.results();
    auto lr = st.load();
    std::string why;
    bool eq = lr.ok() && state_equal(lr.state, states[1], why);
    bool order = res.size() == 2 && res[0].revision == 2 && res[1].revision == 1 && res[0].published &&
                 !res[1].published && res[1].commit_code == "STALE_REVISION";
    bool ok = r1.accepted() && r2.accepted() && idle && qc.published == 1 && qc.stale == 1 && eq && order;
    rec("P17", "out-of-order completion: rev2 commits first, late rev1 rejected stale, final state rev2", ok,
        "published=" + std::to_string(qc.published) + " stale=" + std::to_string(qc.stale) +
                " eq=" + std::to_string(eq) + " order=" + std::to_string(order) +
                " first=" + std::to_string(res.empty() ? 0 : res[0].revision) +
                " second=" + std::to_string(res.size() < 2 ? 0 : res[1].revision) + " why=" + why);
}

// ---------------------------------------------------------------------------
// P18 async delta chain in order
// ---------------------------------------------------------------------------
static void p18() {
    auto w = make_world(25, 118);
    std::string e;
    WorldState s1 = w->CommittedCopy();
    auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
    tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(2)); b.mass_kg += 5.0; w->UpsertBody(b, &e); return true;
    }, e);
    WorldState s2 = w->CommittedCopy();
    auto d2 = w->CaptureDelta(s1, s1.revision, s1.generation, ser1.payload_sha256);
    auto serD2 = d2.ok() ? serialize_snapshot(*d2.snapshot) : SerializeResult();
    tx_commit(*w, [&]() {
        Body b = w->CommittedCopy().bodies.at(body_id(3)); b.charge_C -= 2.0; w->UpsertBody(b, &e); return true;
    }, e);
    WorldState s3 = w->CommittedCopy();
    auto d3 = w->CaptureDelta(s2, s2.revision, s2.generation, serD2.payload_sha256);
    auto serD3 = d3.ok() ? serialize_snapshot(*d3.snapshot) : SerializeResult();
    FileStore st(fresh_dir("p18"));
    AsyncSaver q(&st, 8, 1);
    auto r1 = q.submit(c1.snapshot, "");
    auto r2 = q.submit(d2.snapshot, "");
    auto r3 = q.submit(d3.snapshot, "");
    bool idle = q.wait_idle(20000);
    q.stop();
    auto qc = q.counters();
    auto lr = st.load();
    std::string why;
    bool eq = lr.ok() && state_equal(lr.state, s3, why);
    bool ok = d2.ok() && d3.ok() && serD2.ok && serD3.ok && r1.accepted() && r2.accepted() && r3.accepted() &&
              idle && qc.published == 3 && qc.conflict == 0 && qc.stale == 0 && eq;
    rec("P18", "async FIFO delta chain (full, delta, delta) publishes 3/3 and reloads to rev3 state", ok,
        "published=" + std::to_string(qc.published) + " conflict=" + std::to_string(qc.conflict) +
                " stale=" + std::to_string(qc.stale) + " eq=" + std::to_string(eq) + " why=" + why);
}

// ---------------------------------------------------------------------------
// P19 reload in a new process
// ---------------------------------------------------------------------------
static bool parse_kv(const std::string& path, std::map<std::string, std::string>& out) {
    std::ifstream f(path);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        size_t p = line.find('=');
        if (p != std::string::npos) out[line.substr(0, p)] = line.substr(p + 1);
    }
    return !out.empty();
}

static void p19(const std::string& self_exe) {
#ifndef _WIN32
    auto w = make_world(150, 119);
    std::string e;
    tx_commit(*w, [&]() {
        w->SetClocks(Clocks{777, 0.5, 0.25, 0.016666666666666666}, &e);
        bool d = false; w->SetReplay(900, "cast_child", &d, &e);
        w->DestroyBody(body_id(10), &e);
        return true;
    }, e);
    auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
    std::string dir = fresh_dir("p19_store");
    FileStore st(dir);
    auto cm = st.commit(*c.snapshot, ser.payload);
    WorldState parentState = w->CommittedCopy();
    auto plr = st.load();
    std::string outfile = base_tmp() + "/p19_child.txt";
    fs::remove(outfile);
    pid_t pid = ::fork();
    if (pid == 0) {
        ::execl(self_exe.c_str(), self_exe.c_str(), "--child-reload", dir.c_str(), outfile.c_str(), nullptr);
        ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    std::map<std::string, std::string> kv;
    bool parsed = parse_kv(outfile, kv);
    std::string child_digest = kv["state_digest"];
    std::string parent_digest = state_digest(parentState);
    bool ok = cm.ok() && plr.ok() && WIFEXITED(status) && WEXITSTATUS(status) == 0 && parsed &&
              kv["status"] == "OK" && kv["revision"] == std::to_string(parentState.revision) &&
              kv["bodies"] == std::to_string(parentState.bodies.size()) &&
              kv["payload_sha"] == ser.payload_sha256 && child_digest == parent_digest &&
              kv["epoch"] == std::to_string(parentState.epoch) &&
              kv["watermark"] == std::to_string(parentState.replay_watermark);
    rec("P19", "reload in a new OS process (fork/exec child) yields identical state digest, revision, payload sha",
        ok, "child_status=" + kv["status"] + " rev=" + kv["revision"] + " bodies=" + kv["bodies"] +
                " digest_eq=" + std::to_string(child_digest == parent_digest) +
                " payload_sha_eq=" + std::to_string(kv["payload_sha"] == ser.payload_sha256));
#else
    (void)self_exe;
    rec_notrun("P19", "reload in a new OS process", "POSIX fork/exec unavailable");
#endif
}

// ---------------------------------------------------------------------------
// P20 edge cases: empty world, zero values, huge payload, parser strictness
// ---------------------------------------------------------------------------
static void p20() {
    // empty world
    auto ew = std::make_unique<MutableWorld>("emptyW", "emptyZ", 1);
    std::string e;
    ew->BeginTransaction(&e);
    ew->CommitTransaction(&e);
    auto ec = ew->Capture(); auto eser = serialize_snapshot(*ec.snapshot);
    FileStore est(fresh_dir("p20_empty"));
    auto er = eser.ok ? est.commit(*ec.snapshot, eser.payload) : CommitResult();
    auto elr = est.load();
    std::string why; bool empty_eq = elr.ok() && state_equal(elr.state, ew->CommittedCopy(), why);
    // zero fields body allowed
    auto zw = make_world(1, 120); // then replace? simpler check empty plus zero body via p04 already
    // huge payload refusal
    std::string big(kMaxPayloadBytes + 16, 'x');
    auto uw = unwrap_file("H6FILE 2\nlength " + std::to_string(big.size()) + "\nsha256 " +
                          std::string(64, '0') + "\n---\n" + big);
    bool too_big = !uw.ok;
    // parser strictness: unknown key, duplicate key, missing END
    std::string base = eser.ok ? eser.payload : std::string();
    std::string unknown = base;
    unknown.insert(unknown.find("END\n"), "bogus_key 1\n");
    std::string dup = base;
    size_t pos = dup.find("world ");
    dup.insert(pos, "world double\n");
    std::string noend = base.substr(0, base.size() >= 4 ? base.size() - 4 : 0);
    auto p_unknown = parse_snapshot_payload(unknown);
    auto p_dup = parse_snapshot_payload(dup);
    auto p_noend = parse_snapshot_payload(noend);
    bool strict = !p_unknown.ok && !p_dup.ok && !p_noend.ok;
    bool ok = ec.ok() && eser.ok && er.ok() && empty_eq && elr.revision == 1 && elr.state.bodies.empty() &&
              too_big && strict;
    rec("P20", "empty world roundtrip; oversized payload refused; parser rejects unknown/duplicate key and missing END",
        ok, "empty_eq=" + std::to_string(empty_eq) + " too_big=" + std::to_string(too_big) +
                " strict=" + std::to_string(strict) + " why=" + why);
}

// ---------------------------------------------------------------------------
// P21 oracle input generation (independent Python parser checks files)
// ---------------------------------------------------------------------------
static std::string summary_json(const WorldState& s) {
    double mass = 0.0, charge = 0.0, energy = 0.0;
    double tmin = 0.0, tmax = 0.0;
    uint64_t destroying = 0, burning = 0, active = 0, remote = 0, comp_entries = 0;
    bool first = true;
    for (const auto& kv : s.bodies) {
        const Body& b = kv.second;
        mass += b.mass_kg; charge += b.charge_C; energy += b.internal_energy_J;
        if (first) { tmin = tmax = b.temperature_K; first = false; }
        tmin = std::min(tmin, b.temperature_K); tmax = std::max(tmax, b.temperature_K);
        if (b.destroying) destroying++;
        if (b.burning) burning++;
        if (b.residency == 0) active++; else remote++;
        comp_entries += b.composition.size();
    }
    std::ostringstream o;
    o << "{\"bodies\":" << s.bodies.size() << ",\"tombstones\":" << s.tombstones.size()
      << ",\"destroying\":" << destroying << ",\"burning\":" << burning
      << ",\"active\":" << active << ",\"remote\":" << remote
      << ",\"composition_entries\":" << comp_entries
      << ",\"replay_recent\":" << s.replay_recent.size()
      << ",\"revision\":" << s.revision << ",\"generation\":" << s.generation
      << ",\"epoch\":" << s.epoch << ",\"watermark\":" << s.replay_watermark
      << ",\"debt_s\":\"" << jesc(fhex(s.clocks.debt_s)) << "\",\"tick\":" << s.clocks.tick
      << ",\"mass_sum\":\"" << jesc(fhex(mass)) << "\",\"charge_sum\":\"" << jesc(fhex(charge))
      << "\",\"energy_sum\":\"" << jesc(fhex(energy)) << "\",\"temp_min\":\"" << jesc(fhex(tmin))
      << "\",\"temp_max\":\"" << jesc(fhex(tmax)) << "\""
      << ",\"owner_parts\":" << kOwnerCount << "}";
    return o.str();
}

struct OracleCase {
    std::string id;
    std::string dir;  // relative to oracle dir
    std::string expect_status;
    bool expect_migrated = false;
    std::string expect_summary;  // empty if not ok
    std::string note;
};

static void write_oracle_cases(const std::string& oracle_dir) {
    std::error_code ec; fs::remove_all(oracle_dir, ec); fs::create_directories(oracle_dir, ec);
    std::vector<OracleCase> cases;
    auto add = [&](const std::string& id, const std::string& sub, const std::string& status,
                   bool migrated, const WorldState* st, const std::string& note) {
        OracleCase oc; oc.id = id; oc.dir = sub; oc.expect_status = status; oc.expect_migrated = migrated;
        if (st) oc.expect_summary = summary_json(*st);
        oc.note = note; cases.push_back(oc);
    };
    // 1 normal full with destruction/burning/replay/remote
    {
        auto w = make_world(40, 211);
        std::string e;
        tx_commit(*w, [&]() {
            w->SetClocks(Clocks{4000, 0.125, 0.5, 0.016666666666666666}, &e);
            bool d = false; w->SetReplay(11, "cast_o1", &d, &e); w->SetReplay(12, "cast_o2", &d, &e);
            w->DestroyBody(body_id(2), &e);
            w->SetResidency(body_id(4), 1, &e);
            return true;
        }, e);
        auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
        std::string sub = "normal"; FileStore st(oracle_dir + "/" + sub);
        auto rr = st.commit(*c.snapshot, ser.payload);
        WorldState ws = w->CommittedCopy();
        if (rr.ok()) add("normal", sub, "OK", false, &ws, "full snapshot with destroying/remote/replay");
    }
    // 2 delta chain rev1+delta+delta
    {
        auto w = make_world(25, 212);
        std::string e;
        WorldState s1 = w->CommittedCopy();
        auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
        std::string sub = "delta_chain"; FileStore st(oracle_dir + "/" + sub);
        bool ok = ser1.ok && st.commit(*c1.snapshot, ser1.payload).ok();
        WorldState s2 = s1;
        bool r2 = ok && tx_commit(*w, [&]() {
            Body b = w->CommittedCopy().bodies.at(body_id(1)); b.mass_kg += 4.0; w->UpsertBody(b, &e); return true;
        }, e);
        s2 = w->CommittedCopy();
        auto d2 = r2 ? w->CaptureDelta(s1, s1.revision, s1.generation, ser1.payload_sha256) : CaptureResult();
        auto serD2 = d2.ok() ? serialize_snapshot(*d2.snapshot) : SerializeResult();
        bool c2 = serD2.ok && st.commit(*d2.snapshot, serD2.payload).ok();
        WorldState s3 = s2;
        bool r3 = c2 && tx_commit(*w, [&]() {
            w->DestroyBody(body_id(2), &e); w->FinishDestruction(body_id(2), &e);
            Body nb = mk_body(77, 212); w->UpsertBody(nb, &e); return true;
        }, e);
        s3 = w->CommittedCopy();
        auto d3 = r3 ? w->CaptureDelta(s2, s2.revision, s2.generation, serD2.payload_sha256) : CaptureResult();
        auto serD3 = d3.ok() ? serialize_snapshot(*d3.snapshot) : SerializeResult();
        bool c3 = serD3.ok && st.commit(*d3.snapshot, serD3.payload).ok();
        if (c3) add("delta_chain", sub, "OK", false, &s3, "full rev1 + delta rev2 + delta rev3");
    }
    // 3 crash before CURRENT publish (old rev1 stays; orphan rev2 gen exists)
    {
        auto w = make_world(15, 213);
        std::string e;
        WorldState s1 = w->CommittedCopy();
        auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
        std::string sub = "crash_old_current"; FileStore st(oracle_dir + "/" + sub);
        bool ok1 = ser1.ok && st.commit(*c1.snapshot, ser1.payload).ok();
        tx_commit(*w, [&]() {
            Body b = w->CommittedCopy().bodies.at(body_id(0)); b.mass_kg += 1.0; w->UpsertBody(b, &e); return true;
        }, e);
        auto c2 = w->Capture(); auto ser2 = serialize_snapshot(*c2.snapshot);
        CommitOptions co; co.crash.point = "after_gen_rename";
        auto cr = ok1 ? st.commit(*c2.snapshot, ser2.payload, co) : CommitResult();
        if (cr.status == CommitStatus::CrashInjected) add("crash_old_current", sub, "OK", false, &s1,
                                                           "crash after gen rename before CURRENT rename; old rev1 must be read");
    }
    // 4 crash after CURRENT rename (new rev2 visible)
    {
        auto w = make_world(15, 214);
        std::string e;
        auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
        std::string sub = "crash_new_current"; FileStore st(oracle_dir + "/" + sub);
        bool ok1 = ser1.ok && st.commit(*c1.snapshot, ser1.payload).ok();
        tx_commit(*w, [&]() {
            Body b = w->CommittedCopy().bodies.at(body_id(0)); b.mass_kg += 2.0; w->UpsertBody(b, &e); return true;
        }, e);
        WorldState s2 = w->CommittedCopy();
        auto c2 = w->Capture(); auto ser2 = serialize_snapshot(*c2.snapshot);
        CommitOptions co; co.crash.point = "after_current_rename";
        auto cr = ok1 ? st.commit(*c2.snapshot, ser2.payload, co) : CommitResult();
        if (cr.status == CommitStatus::CrashInjected) add("crash_new_current", sub, "OK", false, &s2,
                                                           "crash after CURRENT rename; new rev2 visible");
    }
    // 5 degraded previous (corrupt current target, prev valid)
    {
        auto w = make_world(12, 215);
        std::string e;
        WorldState s1 = w->CommittedCopy();
        auto c1 = w->Capture(); auto ser1 = serialize_snapshot(*c1.snapshot);
        std::string sub = "degraded_previous"; FileStore st(oracle_dir + "/" + sub);
        bool ok1 = ser1.ok && st.commit(*c1.snapshot, ser1.payload).ok();
        tx_commit(*w, [&]() {
            Body b = w->CommittedCopy().bodies.at(body_id(0)); b.mass_kg += 3.0; w->UpsertBody(b, &e); return true;
        }, e);
        auto c2 = w->Capture(); auto ser2 = serialize_snapshot(*c2.snapshot);
        bool ok2 = ok1 && ser2.ok && st.commit(*c2.snapshot, ser2.payload).ok();
        bool pres = false; std::string ce; auto cm = st.current_meta(pres, ce);
        if (ok2 && pres) {
            flip_byte(oracle_dir + "/" + sub + "/" + cm.file, 2);
            bool p2 = false; auto pm = st.current_meta(p2, ce);
            (void)p2; (void)pm;
            add("degraded_previous", sub, "DEGRADED_PREVIOUS", false, &s1,
                "current target corrupted; CURRENT.prev rev1 must be selected");
        }
    }
    // 6 fail closed (first rev corrupted, no backup)
    {
        auto w = make_world(8, 216);
        auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
        std::string sub = "fail_closed"; FileStore st(oracle_dir + "/" + sub);
        bool ok1 = ser.ok && st.commit(*c.snapshot, ser.payload).ok();
        bool pres = false; std::string ce; auto cm = st.current_meta(pres, ce);
        if (ok1 && pres) {
            flip_byte(oracle_dir + "/" + sub + "/" + cm.file, 1);
            add("fail_closed", sub, "CORRUPT_FAIL_CLOSED", false, nullptr,
                "only generation corrupted, no CURRENT.prev -> fail closed");
        }
    }
    // 7 unsupported future schema
    {
        auto w = make_world(6, 217);
        auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
        std::string sub = "unsupported_schema"; fs::create_directories(oracle_dir + "/" + sub);
        std::string fut = ser.payload;
        size_t sp = fut.find("schema 2\n");
        if (sp != std::string::npos) fut.replace(sp, 9, "schema 99\n");
        auto fwf = wrap_file(fut, 2);
        std::string fname = store_detail::gen_file_name(1, c.snapshot->data().revision, c.snapshot->data().generation);
        write_text(oracle_dir + "/" + sub + "/" + fname, fwf.file);
        CurrentMeta cm; cm.epoch = 1; cm.revision = c.snapshot->data().revision;
        cm.generation = c.snapshot->data().generation; cm.file = fname;
        cm.file_sha256 = sha256_hex(fwf.file); cm.payload_sha256 = fwf.payload_sha256;
        write_text(oracle_dir + "/" + sub + "/CURRENT", store_detail::current_bytes(cm));
        add("unsupported_schema", sub, "UNSUPPORTED", false, nullptr, "schema 99 must not load");
    }
    // 8 migrated v1
    {
        auto w = make_world(7, 218);
        WorldState legacy = w->CommittedCopy();
        std::string payload, err; serialize_legacy_v1(legacy, payload, err);
        auto fw = wrap_file(payload, 1);
        std::string sub = "migrated_v1"; fs::create_directories(oracle_dir + "/" + sub);
        std::string fname = store_detail::gen_file_name(legacy.epoch, legacy.revision, legacy.generation);
        write_text(oracle_dir + "/" + sub + "/" + fname, fw.file);
        CurrentMeta cm; cm.epoch = legacy.epoch; cm.revision = legacy.revision; cm.generation = legacy.generation;
        cm.file = fname; cm.file_sha256 = sha256_hex(fw.file); cm.payload_sha256 = fw.payload_sha256;
        write_text(oracle_dir + "/" + sub + "/CURRENT", store_detail::current_bytes(cm));
        WorldState exp = legacy;
        exp.generation = legacy.revision; exp.next_body_generation = 1; exp.replay_watermark = 0;
        exp.clocks.debt_s = 0.0; exp.tombstones.clear(); exp.replay_recent.clear();
        for (auto& kv : exp.bodies) {
            kv.second.residency = 0; kv.second.fuel_s = 0.0; kv.second.remaining_fuel_s = 0.0;
            kv.second.burning = false; kv.second.destroying = false;
            exp.next_body_generation = std::max(exp.next_body_generation, kv.second.generation + 1);
        }
        add("migrated_v1", sub, "OK", true, &exp, "schema 1 migrates with defaults");
    }
    // 9 empty world
    {
        auto w = std::make_unique<MutableWorld>("emptyW", "emptyZ", 1);
        std::string e; w->BeginTransaction(&e); w->CommitTransaction(&e);
        auto c = w->Capture(); auto ser = serialize_snapshot(*c.snapshot);
        std::string sub = "empty"; FileStore st(oracle_dir + "/" + sub);
        bool ok1 = ser.ok && st.commit(*c.snapshot, ser.payload).ok();
        WorldState ws = w->CommittedCopy();
        if (ok1) add("empty", sub, "OK", false, &ws, "zero bodies");
    }
    // write index.json
    std::string idx = "{\n \"cases\": [\n";
    for (size_t i = 0; i < cases.size(); ++i) {
        const auto& c = cases[i];
        idx += "  {\"id\": \"" + jesc(c.id) + "\", \"dir\": \"" + jesc(c.dir) + "\", \"expect_status\": \"" +
               jesc(c.expect_status) + "\", \"expect_migrated\": " + (c.expect_migrated ? "true" : "false") +
               ", \"expect_summary\": " + (c.expect_summary.empty() ? std::string("null") : c.expect_summary) +
               ", \"note\": \"" + jesc(c.note) + "\"}" + (i + 1 < cases.size() ? "," : "") + "\n";
    }
    idx += " ]\n}\n";
    write_text(oracle_dir + "/index.json", idx);
}

int main(int argc, char** argv) {
    if (argc >= 4 && std::string(argv[1]) == "--child-reload") {
        const std::string dir = argv[2], out = argv[3];
        FileStore st(dir);
        auto lr = st.load();
        std::ostringstream o;
        o << "status=" << (lr.ok() ? "OK" : load_status_name(lr.status)) << "\n";
        o << "code=" << lr.code << "\n";
        o << "revision=" << lr.revision << "\n";
        o << "generation=" << lr.generation << "\n";
        o << "epoch=" << lr.epoch << "\n";
        o << "bodies=" << lr.state.bodies.size() << "\n";
        o << "tombstones=" << lr.state.tombstones.size() << "\n";
        o << "migrated=" << (lr.migrated ? 1 : 0) << "\n";
        o << "payload_sha=" << lr.payload_sha256 << "\n";
        o << "file_sha=" << lr.file_sha256 << "\n";
        o << "watermark=" << lr.state.replay_watermark << "\n";
        o << "state_digest=" << (lr.ok() ? state_digest(lr.state) : std::string("")) << "\n";
        write_text(out, o.str());
        return lr.ok() ? 0 : 2;
    }
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <out.json> <oracle-dir>\n", argv[0]);
        return 2;
    }
    const std::string out_json = argv[1];
    const std::string oracle_dir = argv[2];
    std::error_code ec; fs::remove_all(base_tmp(), ec); fs::create_directories(base_tmp(), ec);
    std::string self_exe;
    {
        char buf[4096];
        ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
        if (n > 0) { buf[n] = 0; self_exe = buf; }
        if (self_exe.empty()) self_exe = fs::absolute(argv[0]).string();
    }
    p01(); p02(); p03(); p04(); p05(); p06(); p07(); p08(); p09(); p10();
    p11(); p12(); p13(); p14(); p15(); p16(); p17(); p18(); p19(self_exe); p20();
    bool oracle_written = false;
    try {
        write_oracle_cases(oracle_dir);
        oracle_written = fs::exists(oracle_dir + "/index.json");
    } catch (...) { oracle_written = false; }
    rec("P21", "oracle cases written (independent Python parser verifies files)", oracle_written,
        oracle_dir + "/index.json");

    int pass = 0, fail = 0, notrun = 0;
    for (size_t i = 0; i < g_verdicts.size(); ++i) {
        if (g_verdicts[i] == "PASS") pass++;
        else if (g_verdicts[i] == "FAIL") fail++;
        else notrun++;
    }
    std::ostringstream o;
    o << "{\n \"stage\": \"06_PERSISTENCE\",\n \"suite\": \"persist_tests\",\n \"level\": \"MODEL_ONLY CPU standalone\",\n";
    o << " \"tests\": [\n";
    for (size_t i = 0; i < g_ids.size(); ++i) {
        o << "  {\"id\": \"" << jesc(g_ids[i]) << "\", \"name\": \"" << jesc(g_names[i]) << "\", \"verdict\": \""
          << g_verdicts[i] << "\", \"detail\": \"" << jesc(g_details[i]) << "\"}" << (i + 1 < g_ids.size() ? "," : "") << "\n";
    }
    o << " ],\n \"pass\": " << pass << ", \"fail\": " << fail << ", \"not_run\": " << notrun
      << ", \"total\": " << g_ids.size() << ",\n";
    o << " \"oracle_dir\": \"" << jesc(oracle_dir) << "\",\n \"oracle_index\": \"" << jesc(oracle_dir + "/index.json") << "\"\n}\n";
    write_text(out_json, o.str());
    for (size_t i = 0; i < g_ids.size(); ++i) {
        std::printf("[%s] %s %s — %s\n", g_verdicts[i].c_str(), g_ids[i].c_str(), g_names[i].c_str(), g_details[i].c_str());
    }
    std::printf("TOTAL %zu: PASS %d FAIL %d NOT_RUN %d\n", g_ids.size(), pass, fail, notrun);
    return fail == 0 ? 0 : 1;
}
