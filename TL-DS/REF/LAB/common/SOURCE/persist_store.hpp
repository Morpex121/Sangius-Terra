#pragma once
// GRAND-CONVERGENCE-HAIKU-1 · 06_PERSISTENCE · SOURCE/persist_store.hpp
//
// MODEL_ONLY durable store (POSIX-like atomic rename; Windows real WMS
// DurableStore is NOT compiled here).  Phases separated and timed:
//   write generation temp -> fsync -> rename
//   backup CURRENT -> write CURRENT temp -> fsync -> rename CURRENT -> fsync dir
//   optional readback verify
// Checksum, schema/version, crash between phases, truncated/corrupt files,
// stale revisions, delta base conflicts and v1 migration are handled here.
#include "persist_model.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace h6 {

struct CrashPlan {
    std::string point;  // empty = no crash
};

struct CommitOptions {
    CrashPlan crash;
    bool verify_current_file = true;
    bool readback = true;
};

enum class CommitStatus {
    Committed,
    StaleRevision,
    StaleEpoch,
    BaseConflict,
    BaseChecksumMismatch,
    MissingBase,
    InvalidSnapshot,
    CurrentCorrupt,
    IoError,
    CrashInjected
};

inline const char* commit_status_name(CommitStatus s) {
    switch (s) {
        case CommitStatus::Committed: return "COMMITTED";
        case CommitStatus::StaleRevision: return "STALE_REVISION";
        case CommitStatus::StaleEpoch: return "STALE_EPOCH";
        case CommitStatus::BaseConflict: return "BASE_CONFLICT";
        case CommitStatus::BaseChecksumMismatch: return "BASE_CHECKSUM_MISMATCH";
        case CommitStatus::MissingBase: return "MISSING_BASE";
        case CommitStatus::InvalidSnapshot: return "INVALID_SNAPSHOT";
        case CommitStatus::CurrentCorrupt: return "CURRENT_CORRUPT";
        case CommitStatus::IoError: return "IO_ERROR";
        case CommitStatus::CrashInjected: return "CRASH_INJECTED";
    }
    return "?";
}

struct CommitResult {
    CommitStatus status = CommitStatus::IoError;
    std::string code;
    std::string detail;
    int64_t epoch = 0;
    uint64_t revision = 0;
    uint64_t generation = 0;
    std::string file;
    std::string file_sha256;
    std::string payload_sha256;
    std::string crash_point;
    double io_ms = 0.0;
    double publish_ms = 0.0;
    bool ok() const { return status == CommitStatus::Committed; }
};

struct CurrentMeta {
    int64_t epoch = 0;
    uint64_t revision = 0;
    uint64_t generation = 0;
    std::string file;
    std::string file_sha256;
    std::string payload_sha256;
};

enum class LoadStatus { Ok, DegradedPrevious, CorruptFailClosed, Unsupported, NoSnapshot, IoError };

inline const char* load_status_name(LoadStatus s) {
    switch (s) {
        case LoadStatus::Ok: return "OK";
        case LoadStatus::DegradedPrevious: return "DEGRADED_PREVIOUS";
        case LoadStatus::CorruptFailClosed: return "CORRUPT_FAIL_CLOSED";
        case LoadStatus::Unsupported: return "UNSUPPORTED";
        case LoadStatus::NoSnapshot: return "NO_SNAPSHOT";
        case LoadStatus::IoError: return "IO_ERROR";
    }
    return "?";
}

struct LoadResult {
    LoadStatus status = LoadStatus::IoError;
    std::string code;
    std::string detail;
    WorldState state;
    int source_schema = 0;
    bool migrated = false;
    uint64_t revision = 0;
    uint64_t generation = 0;
    int64_t epoch = 0;
    std::string file;
    std::string file_sha256;
    std::string payload_sha256;
    std::vector<std::string> diagnostics;
    bool ok() const { return status == LoadStatus::Ok || status == LoadStatus::DegradedPrevious; }
};

namespace store_detail {

inline std::string join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (a.back() == '/') return a + b;
    return a + "/" + b;
}

inline bool read_file_bounded(const std::string& path, size_t max_bytes, std::string& out, bool& exists,
                              std::string& err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto st = fs::status(path, ec);
    if (ec || !fs::exists(st)) { exists = false; return false; }
    if (!fs::is_regular_file(st)) { exists = true; err = "not_regular_file"; return false; }
    const uint64_t sz = fs::file_size(path, ec);
    if (ec) { exists = true; err = "file_size_error"; return false; }
    if (sz > max_bytes) { exists = true; err = "file_too_large"; return false; }
    std::ifstream f(path, std::ios::binary);
    if (!f) { exists = true; err = "open_read_failed"; return false; }
    out.resize(static_cast<size_t>(sz));
    if (sz > 0) f.read(&out[0], static_cast<std::streamsize>(sz));
    if (!f && sz > 0) { exists = true; err = "read_failed"; return false; }
    exists = true;
    return true;
}

inline bool read_file_bounded(const std::string& path, size_t max_bytes, std::string& out, std::string& err) {
    bool exists = false;
    bool ok = read_file_bounded(path, max_bytes, out, exists, err);
    if (!exists) err = "not_found";
    return ok;
}

inline bool fsync_path(const std::string& path) {
#if !defined(_WIN32)
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    int rc = ::fsync(fd);
    ::close(fd);
    return rc == 0;
#else
    (void)path;
    return true;
#endif
}

inline bool write_raw(const std::string& path, const std::string& data, size_t length, bool do_fsync,
                      std::string& err) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) { err = "open_write_failed"; return false; }
    if (length > 0) f.write(data.data(), static_cast<std::streamsize>(std::min(length, data.size())));
    f.flush();
    if (!f) { err = "write_failed"; return false; }
    f.close();
    if (!f) { err = "close_failed"; return false; }
    if (do_fsync && !fsync_path(path)) { err = "fsync_failed"; return false; }
    return true;
}

inline bool safe_file_component(const std::string& s) {
    if (s.empty() || s.size() > 200) return false;
    for (unsigned char c : s) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                  c == '-' || c == '.';
        if (!ok) return false;
    }
    return !s.empty() && s[0] != '.';
}

inline std::string gen_file_name(int64_t epoch, uint64_t revision, uint64_t generation) {
    return "gen_" + std::to_string(epoch) + "_" + std::to_string(revision) + "_" + std::to_string(generation) + ".pst";
}

inline std::string current_bytes(const CurrentMeta& m) {
    std::string s = "H6CURRENT 1\n";
    s += "epoch " + std::to_string(m.epoch) + "\n";
    s += "revision " + std::to_string(m.revision) + "\n";
    s += "generation " + std::to_string(m.generation) + "\n";
    s += "file " + m.file + "\n";
    s += "sha256 " + m.file_sha256 + "\n";
    s += "payload_sha256 " + m.payload_sha256 + "\n";
    s += "END\n";
    return s;
}

enum class CurrentReadStatus { Absent, Ok, Invalid };

inline CurrentReadStatus parse_current_bytes(const std::string& bytes, CurrentMeta& m, std::string& err) {
    if (bytes.size() > 4096) { err = "current_too_large"; return CurrentReadStatus::Invalid; }
    std::vector<std::string> lines;
    size_t st = 0;
    while (st < bytes.size()) {
        size_t nl = bytes.find('\n', st);
        if (nl == std::string::npos) { err = "current_not_newline_terminated"; return CurrentReadStatus::Invalid; }
        lines.push_back(bytes.substr(st, nl - st));
        st = nl + 1;
    }
    if (lines.size() < 2 || lines[0] != "H6CURRENT 1") { err = "bad_current_magic"; return CurrentReadStatus::Invalid; }
    std::set<std::string> seen;
    bool end = false;
    for (size_t i = 1; i < lines.size(); ++i) {
        auto t = split_ws(lines[i]);
        if (t.empty()) { err = "empty_current_line"; return CurrentReadStatus::Invalid; }
        if (t[0] == "END") {
            if (t.size() != 1 || i + 1 != lines.size()) { err = "bad_current_end"; return CurrentReadStatus::Invalid; }
            end = true;
            break;
        }
        if (t.size() != 2) { err = "bad_current_field"; return CurrentReadStatus::Invalid; }
        if (!seen.insert(t[0]).second) { err = "duplicate_current_field"; return CurrentReadStatus::Invalid; }
        if (t[0] == "epoch") { if (!parse_i64(t[1], m.epoch)) { err = "bad_current_epoch"; return CurrentReadStatus::Invalid; } }
        else if (t[0] == "revision") { if (!parse_u64(t[1], m.revision)) { err = "bad_current_revision"; return CurrentReadStatus::Invalid; } }
        else if (t[0] == "generation") { if (!parse_u64(t[1], m.generation)) { err = "bad_current_generation"; return CurrentReadStatus::Invalid; } }
        else if (t[0] == "file") { m.file = t[1]; }
        else if (t[0] == "sha256") { m.file_sha256 = t[1]; }
        else if (t[0] == "payload_sha256") { m.payload_sha256 = t[1]; }
        else { err = "unknown_current_field_" + t[0]; return CurrentReadStatus::Invalid; }
    }
    if (!end) { err = "missing_current_end"; return CurrentReadStatus::Invalid; }
    for (const char* k : {"epoch", "revision", "generation", "file", "sha256", "payload_sha256"}) {
        if (!seen.count(k)) { err = std::string("missing_current_") + k; return CurrentReadStatus::Invalid; }
    }
    if (!safe_file_component(m.file) || m.file.rfind("gen_", 0) != 0 ||
        m.file.size() < 4 || m.file.substr(m.file.size() - 4) != ".pst") {
        err = "bad_current_file_name";
        return CurrentReadStatus::Invalid;
    }
    if (!is_hex64(m.file_sha256) || !is_hex64(m.payload_sha256)) { err = "bad_current_sha"; return CurrentReadStatus::Invalid; }
    if (m.epoch < 1 || m.revision == 0 || m.generation == 0) { err = "bad_current_identity"; return CurrentReadStatus::Invalid; }
    return CurrentReadStatus::Ok;
}

inline CurrentReadStatus read_current_file(const std::string& path, CurrentMeta& m, std::string& err) {
    std::string bytes;
    bool exists = false;
    std::string e;
    if (!read_file_bounded(path, 4096, bytes, exists, e)) {
        if (!exists) return CurrentReadStatus::Absent;
        err = e;
        return CurrentReadStatus::Invalid;
    }
    return parse_current_bytes(bytes, m, err);
}

inline bool quick_check_payload_meta(const std::string& payload, const SnapshotData& d, std::string& err) {
    if (payload.size() > kMaxPayloadBytes) { err = "payload_too_large"; return false; }
    if (payload.rfind("H6PAYLOAD\n", 0) != 0) { err = "bad_payload_prefix"; return false; }
    if (payload.size() < 10 || payload.compare(payload.size() - 4, 4, "END\n") != 0) {
        err = "payload_missing_end"; return false;
    }
    std::map<std::string, std::string> meta;
    size_t pos = 10;
    while (pos < payload.size()) {
        size_t nl = payload.find('\n', pos);
        if (nl == std::string::npos) { err = "payload_unterminated"; return false; }
        std::string line = payload.substr(pos, nl - pos);
        auto t = split_ws(line);
        if (t.empty()) { err = "empty_payload_line"; return false; }
        if (t[0] == "body" || t[0] == "removed" || t[0] == "tombstone" || t[0] == "replay" ||
            t[0] == "owner_part" || t[0] == "owner_rev" || t[0] == "clock" || t[0] == "END") {
            break;
        }
        if (t.size() != 2) { err = "bad_header_line"; return false; }
        if (!meta.emplace(t[0], t[1]).second) { err = "duplicate_header_key"; return false; }
        pos = nl + 1;
    }
    const std::string expected_kind = d.is_delta ? "delta" : "full";
    if (meta["schema"] != "2" || meta["kind"] != expected_kind || meta["world"] != d.world_id ||
        meta["zone"] != d.zone_id) { err = "payload_header_mismatch"; return false; }
    uint64_t u = 0;
    int64_t si = 0;
    if (!parse_u64(meta["revision"], u) || u != d.revision) { err = "payload_revision_mismatch"; return false; }
    if (!parse_i64(meta["epoch"], si) || si != d.epoch) { err = "payload_epoch_mismatch"; return false; }
    if (!parse_u64(meta["generation"], u) || u != d.generation) { err = "payload_generation_mismatch"; return false; }
    if (!parse_u64(meta["base_revision"], u) || u != d.base_revision) { err = "payload_base_revision_mismatch"; return false; }
    if (!parse_u64(meta["base_generation"], u) || u != d.base_generation) { err = "payload_base_generation_mismatch"; return false; }
    if (meta["base_checksum"] != d.base_checksum) { err = "payload_base_checksum_mismatch"; return false; }
    return true;
}

struct FileLoadResult {
    bool ok = false;
    bool unsupported = false;
    std::string error;
    int source_schema = 0;
    bool migrated = false;
    WorldState state;
    std::string payload_sha256;
    std::string file_sha256;
};

inline FileLoadResult load_generation_file(const std::string& dir, const std::string& path, int depth) {
    FileLoadResult r;
    if (depth > 32) { r.error = "delta_chain_too_deep"; return r; }
    std::string bytes, err;
    if (!read_file_bounded(path, kMaxFileBytes, bytes, err)) { r.error = "file_read_" + err; return r; }
    r.file_sha256 = sha256_hex(bytes);
    FileUnwrapResult uw = unwrap_file(bytes);
    if (!uw.ok) {
        r.unsupported = uw.unsupported;
        r.error = uw.error;
        return r;
    }
    r.payload_sha256 = uw.payload_sha256;
    ParseResult pr = parse_snapshot_payload(uw.payload);
    if (!pr.ok) {
        if (pr.error.rfind("unsupported_schema", 0) == 0) r.unsupported = true;
        r.error = pr.error;
        return r;
    }
    r.source_schema = pr.source_schema;
    r.migrated = pr.migrated;
    const SnapshotData& d = pr.data;
    if (!d.is_delta) {
        std::string e;
        if (!world_from_full_snapshot(d, r.state, e)) { r.error = "full_state: " + e; return r; }
        r.ok = true;
        return r;
    }
    // delta: resolve deterministic base generation file
    const std::string base_name = gen_file_name(d.epoch, d.base_revision, d.base_generation);
    const std::string base_path = join(dir, base_name);
    FileLoadResult base = load_generation_file(dir, base_path, depth + 1);
    if (!base.ok) {
        r.unsupported = base.unsupported;
        r.error = "delta_base: " + base.error;
        return r;
    }
    if (base.payload_sha256 != d.base_checksum) { r.error = "delta_base_checksum_mismatch"; return r; }
    if (base.state.revision != d.base_revision || base.state.generation != d.base_generation ||
        base.state.epoch != d.epoch || base.state.world_id != d.world_id || base.state.zone_id != d.zone_id) {
        r.error = "delta_base_identity_mismatch"; return r;
    }
    std::string e;
    if (!apply_delta(base.state, d, r.state, e)) { r.error = "delta_apply: " + e; return r; }
    // migrated propagates only from the top file for reporting; base migration is not re-reported.
    r.ok = true;
    return r;
}

}  // namespace store_detail

class FileStore {
public:
    explicit FileStore(std::string dir) : dir_(std::move(dir)) {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
    }

    const std::string& dir() const { return dir_; }
    std::string current_path() const { return store_detail::join(dir_, "CURRENT"); }
    std::string current_prev_path() const { return store_detail::join(dir_, "CURRENT.prev"); }
    std::string path_for(int64_t epoch, uint64_t revision, uint64_t generation) const {
        return store_detail::join(dir_, store_detail::gen_file_name(epoch, revision, generation));
    }

    void set_io_delay_ms(int ms) { io_delay_ms_ = ms < 0 ? 0 : ms; }
    int io_delay_ms() const { return io_delay_ms_; }

    CurrentMeta current_meta(bool& present, std::string& err) const {
        present = false;
        CurrentMeta m;
        auto st = store_detail::read_current_file(current_path(), m, err);
        if (st == store_detail::CurrentReadStatus::Absent) { err = "absent"; return m; }
        if (st == store_detail::CurrentReadStatus::Invalid) return m;
        present = true;
        return m;
    }

    CommitResult commit(const Snapshot& snap, const std::string& payload, const CommitOptions& opts = CommitOptions()) {
        using clk = std::chrono::steady_clock;
        std::lock_guard<std::mutex> lock(commit_mu_);
        CommitResult r;
        if (!snap.valid()) { r.status = CommitStatus::InvalidSnapshot; r.code = "NULL_SNAPSHOT"; return r; }
        const SnapshotData& d = snap.data();
        std::string err;
        if (!validate_snapshot_data(d, err)) {
            r.status = CommitStatus::InvalidSnapshot; r.code = "INVALID_SNAPSHOT"; r.detail = err; return r;
        }
        if (!store_detail::quick_check_payload_meta(payload, d, err)) {
            r.status = CommitStatus::InvalidSnapshot; r.code = "PAYLOAD_META_MISMATCH"; r.detail = err; return r;
        }
        const std::string payload_sha = sha256_hex(payload);
        // --- inspect CURRENT (fail closed if it exists but is invalid) ---
        const auto t_pub0 = clk::now();
        CurrentMeta cur;
        auto cst = store_detail::read_current_file(current_path(), cur, err);
        bool has_cur = false;
        if (cst == store_detail::CurrentReadStatus::Invalid) {
            r.status = CommitStatus::CurrentCorrupt; r.code = "CURRENT_INVALID"; r.detail = err; return r;
        }
        if (cst == store_detail::CurrentReadStatus::Ok) {
            has_cur = true;
            if (opts.verify_current_file) {
                std::string cbytes, e2;
                if (!store_detail::read_file_bounded(store_detail::join(dir_, cur.file), kMaxFileBytes, cbytes, e2)) {
                    r.status = CommitStatus::CurrentCorrupt; r.code = "CURRENT_TARGET_UNREADABLE"; r.detail = e2; return r;
                }
                if (sha256_hex(cbytes) != cur.file_sha256) {
                    r.status = CommitStatus::CurrentCorrupt; r.code = "CURRENT_TARGET_SHA_MISMATCH"; return r;
                }
                FileUnwrapResult cuw = unwrap_file(cbytes);
                if (!cuw.ok || cuw.payload_sha256 != cur.payload_sha256) {
                    r.status = CommitStatus::CurrentCorrupt; r.code = "CURRENT_TARGET_UNWRAP_FAILED";
                    r.detail = cuw.error; return r;
                }
            }
        }
        // --- revision / epoch / delta-base rules ---
        if (d.revision == 0) {
            r.status = CommitStatus::InvalidSnapshot; r.code = "REVISION_ZERO"; return r;
        }
        if (has_cur) {
            if (d.epoch < cur.epoch) { r.status = CommitStatus::StaleEpoch; r.code = "STALE_EPOCH"; return r; }
            if (d.epoch == cur.epoch) {
                if (!d.is_delta) {
                    if (d.revision <= cur.revision) {
                        r.status = CommitStatus::StaleRevision; r.code = "STALE_REVISION";
                        r.detail = std::to_string(d.revision) + "<=" + std::to_string(cur.revision); return r;
                    }
                } else {
                    if (d.base_revision != cur.revision || d.base_generation != cur.generation) {
                        r.status = CommitStatus::BaseConflict; r.code = "DELTA_BASE_CONFLICT";
                        r.detail = "base=" + std::to_string(d.base_revision) + "/" + std::to_string(d.base_generation) +
                                   " current=" + std::to_string(cur.revision) + "/" + std::to_string(cur.generation);
                        return r;
                    }
                    if (d.base_checksum != cur.payload_sha256) {
                        r.status = CommitStatus::BaseChecksumMismatch; r.code = "DELTA_BASE_CHECKSUM_MISMATCH"; return r;
                    }
                    if (d.revision <= cur.revision) {
                        r.status = CommitStatus::StaleRevision; r.code = "STALE_REVISION"; return r;
                    }
                }
            }
        } else if (d.is_delta) {
            r.status = CommitStatus::MissingBase; r.code = "DELTA_WITHOUT_CURRENT"; return r;
        }
        if (d.is_delta && d.base_checksum != payload_sha && false) { /* unreachable; base check above */ }
        // --- generation file ---
        const std::string fname = store_detail::gen_file_name(d.epoch, d.revision, d.generation);
        const std::string final_path = store_detail::join(dir_, fname);
        const std::string temp_path = final_path + ".tmp";
        FileWrapResult fw = wrap_file(payload, kFileVersion);
        if (!fw.ok) { r.status = CommitStatus::InvalidSnapshot; r.code = fw.error; return r; }
        const std::string file_sha = sha256_hex(fw.file);
        auto hit = [&](const char* p) -> bool { return opts.crash.point == p; };
        auto crash = [&](const char* p) -> CommitResult {
            CommitResult c = r;
            c.status = CommitStatus::CrashInjected; c.code = "CRASH_INJECTED"; c.detail = p; c.crash_point = p;
            return c;
        };
        const auto t_io0 = clk::now();
        if (hit("before_gen_write")) return crash("before_gen_write");
        if (hit("during_gen_write")) {
            std::string e;
            store_detail::write_raw(temp_path, fw.file, fw.file.size() / 2, false, e);
            return crash("during_gen_write");
        }
        {
            std::string e;
            if (!store_detail::write_raw(temp_path, fw.file, fw.file.size(), false, e)) {
                r.status = CommitStatus::IoError; r.code = "GEN_WRITE_FAILED"; r.detail = e; return r;
            }
        }
        if (io_delay_ms_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(io_delay_ms_));
        if (hit("after_gen_write_before_fsync")) return crash("after_gen_write_before_fsync");
        if (!store_detail::fsync_path(temp_path)) {
            r.status = CommitStatus::IoError; r.code = "GEN_FSYNC_FAILED"; return r;
        }
        if (hit("after_gen_fsync")) return crash("after_gen_fsync");
        if (std::rename(temp_path.c_str(), final_path.c_str()) != 0) {
            r.status = CommitStatus::IoError; r.code = "GEN_RENAME_FAILED"; return r;
        }
        if (hit("after_gen_rename")) return crash("after_gen_rename");
        if (io_delay_ms_ > 0) std::this_thread::sleep_for(std::chrono::milliseconds(io_delay_ms_));
        auto t_io1 = clk::now();
        r.io_ms = std::chrono::duration<double, std::milli>(t_io1 - t_io0).count();
        // --- publish CURRENT ---
        if (has_cur) {
            std::string old_cur_bytes;
            if (store_detail::read_file_bounded(current_path(), 4096, old_cur_bytes, err)) {
                const std::string prev_tmp = current_prev_path() + ".tmp";
                std::string e;
                if (!store_detail::write_raw(prev_tmp, old_cur_bytes, old_cur_bytes.size(), true, e) ||
                    std::rename(prev_tmp.c_str(), current_prev_path().c_str()) != 0) {
                    r.status = CommitStatus::IoError; r.code = "PREV_BACKUP_FAILED"; r.detail = e; return r;
                }
            }
        }
        if (hit("after_prev_backup")) return crash("after_prev_backup");
        CurrentMeta nm;
        nm.epoch = d.epoch; nm.revision = d.revision; nm.generation = d.generation;
        nm.file = fname; nm.file_sha256 = file_sha; nm.payload_sha256 = payload_sha;
        const std::string cbytes = store_detail::current_bytes(nm);
        const std::string ctmp = current_path() + ".tmp";
        if (hit("before_current_write")) return crash("before_current_write");
        if (hit("during_current_write")) {
            std::string e;
            store_detail::write_raw(ctmp, cbytes, cbytes.size() / 2, false, e);
            return crash("during_current_write");
        }
        {
            std::string e;
            if (!store_detail::write_raw(ctmp, cbytes, cbytes.size(), false, e)) {
                r.status = CommitStatus::IoError; r.code = "CURRENT_WRITE_FAILED"; r.detail = e; return r;
            }
        }
        if (hit("after_current_write_before_fsync")) return crash("after_current_write_before_fsync");
        if (!store_detail::fsync_path(ctmp)) { r.status = CommitStatus::IoError; r.code = "CURRENT_FSYNC_FAILED"; return r; }
        if (hit("after_current_fsync")) return crash("after_current_fsync");
        if (std::rename(ctmp.c_str(), current_path().c_str()) != 0) {
            r.status = CommitStatus::IoError; r.code = "CURRENT_RENAME_FAILED"; return r;
        }
        if (hit("after_current_rename")) return crash("after_current_rename");
        store_detail::fsync_path(dir_);
        if (hit("after_dir_fsync")) return crash("after_dir_fsync");
        if (opts.readback) {
            std::string rb, e;
            if (!store_detail::read_file_bounded(final_path, kMaxFileBytes, rb, e) || sha256_hex(rb) != file_sha) {
                r.status = CommitStatus::IoError; r.code = "READBACK_FAILED"; r.detail = e; return r;
            }
            FileUnwrapResult uw = unwrap_file(rb);
            if (!uw.ok || uw.payload_sha256 != payload_sha) {
                r.status = CommitStatus::IoError; r.code = "READBACK_UNWRAP_FAILED"; r.detail = uw.error; return r;
            }
        }
        auto t_pub1 = clk::now();
        r.publish_ms = std::chrono::duration<double, std::milli>(t_pub1 - t_pub0).count() - r.io_ms;
        if (r.publish_ms < 0) r.publish_ms = 0;
        r.status = CommitStatus::Committed;
        r.code = "COMMITTED";
        r.epoch = d.epoch; r.revision = d.revision; r.generation = d.generation;
        r.file = fname; r.file_sha256 = file_sha; r.payload_sha256 = payload_sha;
        return r;
    }

    LoadResult load() const {
        auto try_record = [&](const std::string& cur_path, const std::string& label, LoadResult& out,
                              bool& unsupported) -> bool {
            CurrentMeta m;
            std::string err;
            auto st = store_detail::read_current_file(cur_path, m, err);
            if (st != store_detail::CurrentReadStatus::Ok) { out.detail = err; return false; }
            const std::string fpath = store_detail::join(dir_, m.file);
            std::string bytes;
            if (!store_detail::read_file_bounded(fpath, kMaxFileBytes, bytes, err)) {
                out.detail = "target_" + err; return false;
            }
            if (sha256_hex(bytes) != m.file_sha256) { out.detail = "file_sha_mismatch"; return false; }
            auto fl = store_detail::load_generation_file(dir_, fpath, 0);
            if (!fl.ok) {
                unsupported = fl.unsupported;
                out.detail = fl.error;
                return false;
            }
            if (fl.state.epoch != m.epoch || fl.state.revision != m.revision || fl.state.generation != m.generation) {
                out.detail = "current_meta_state_mismatch"; return false;
            }
            if (fl.payload_sha256 != m.payload_sha256) { out.detail = "payload_sha_mismatch"; return false; }
            out.status = (label == "CURRENT") ? LoadStatus::Ok : LoadStatus::DegradedPrevious;
            out.state = std::move(fl.state);
            out.source_schema = fl.source_schema;
            out.migrated = fl.migrated;
            out.revision = m.revision; out.generation = m.generation; out.epoch = m.epoch;
            out.file = m.file; out.file_sha256 = m.file_sha256; out.payload_sha256 = m.payload_sha256;
            return true;
        };

        LoadResult r;
        CurrentMeta m;
        std::string err;
        auto st = store_detail::read_current_file(current_path(), m, err);
        if (st == store_detail::CurrentReadStatus::Ok) {
            bool unsupported = false;
            LoadResult cur;
            if (try_record(current_path(), "CURRENT", cur, unsupported)) return cur;
            if (unsupported) {
                LoadResult u;
                u.status = LoadStatus::Unsupported; u.code = "UNSUPPORTED_CURRENT";
                u.detail = cur.detail;
                return u;
            }
            // corrupt current target -> fall back to CURRENT.prev if valid
            LoadResult prev;
            bool prev_unsupported = false;
            if (try_record(current_prev_path(), "PREV", prev, prev_unsupported)) {
                prev.status = LoadStatus::DegradedPrevious;
                prev.code = "CURRENT_TARGET_INVALID_RECOVERED_PREV";
                prev.detail = cur.detail;
                prev.diagnostics.push_back("current_failed:" + cur.detail);
                prev.diagnostics.push_back("recovered_from:CURRENT.prev");
                return prev;
            }
            r.status = LoadStatus::CorruptFailClosed;
            r.code = "CURRENT_TARGET_INVALID_NO_BACKUP";
            r.detail = cur.detail + "; prev=" + prev.detail;
            return r;
        }
        if (st == store_detail::CurrentReadStatus::Invalid) {
            LoadResult prev;
            bool prev_unsupported = false;
            if (try_record(current_prev_path(), "PREV", prev, prev_unsupported)) {
                prev.status = LoadStatus::DegradedPrevious;
                prev.code = "CURRENT_INVALID_RECOVERED_PREV";
                prev.detail = err;
                prev.diagnostics.push_back("current_invalid:" + err);
                prev.diagnostics.push_back("recovered_from:CURRENT.prev");
                return prev;
            }
            r.status = LoadStatus::CorruptFailClosed;
            r.code = "CURRENT_INVALID_NO_BACKUP";
            r.detail = err + "; prev=" + prev.detail;
            return r;
        }
        // CURRENT absent: normally a fresh store. If a previous pointer exists, recover it honestly.
        {
            LoadResult prev;
            bool prev_unsupported = false;
            if (try_record(current_prev_path(), "PREV", prev, prev_unsupported)) {
                prev.status = LoadStatus::DegradedPrevious;
                prev.code = "CURRENT_ABSENT_RECOVERED_PREV";
                prev.detail = "CURRENT missing";
                prev.diagnostics.push_back("recovered_from:CURRENT.prev");
                return prev;
            }
        }
        r.status = LoadStatus::NoSnapshot;
        r.code = "NO_CURRENT";
        r.detail = "CURRENT absent";
        return r;
    }

private:
    std::string dir_;
    std::mutex commit_mu_;
    int io_delay_ms_ = 0;
};

}  // namespace h6
