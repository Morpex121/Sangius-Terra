#pragma once
#include "wms_envelope.h"

#include <cstdint>
#include <string>
#include <vector>

namespace wms {
constexpr const char* kMetadataVersion = "1.0";
constexpr const char* kCanonicalProfile = "WMS-CANONICAL-JSON-1.1";
constexpr const char* kDurabilityLevel = "DCP_WIN_PROCESS_CRASH_V1";
constexpr const char* kReceiptKind = "COMMIT_RECEIPT";

struct FaultPlan {
    std::string fail_point;
    std::string fail_mode; // FAIL, SHORT_WRITE, DISK_FULL, FLUSH_FAIL, VERIFY_FAIL, REPLACE_FAIL
    std::string crash_point;
    int occurrence = 1;
    // Test-only read/enumeration fault injection seam (production uses empty fields).
    // target: HEAD, HEAD.prev, CURRENT, BACKUP, GENERATION, DIR_ENUM
    // mode: ACCESS_DENIED, SHARING_VIOLATION, TRANSIENT, SHORT_READ
    std::string io_fault_target;
    std::string io_fault_mode;
};

struct GenerationMeta {
    std::string generation_id;
    std::string generation_file;
    std::string world_id;
    std::string zone_id;
    std::string identity_namespace;
    int64_t epoch = 0;
    int64_t revision = 0;
    std::string transaction_id;
    std::string transaction_kind;
    int64_t base_revision = 0;
    int64_t snapshot_fence = 0;
    std::string provider_type;
    std::string provider_version;
    std::string payload_schema_version;
    std::string checksum_sha256;
    int64_t canonical_bytes = 0;
    std::string durability_level;
    bool repair = false;
    bool lost_head_unknown = false;
    int64_t previous_epoch = -1;
    int64_t previous_revision = -1;
    std::string previous_generation_id;
};

struct Receipt {
    std::string receipt_id;
    std::string kind = kReceiptKind;
    std::string world_id;
    std::string zone_id;
    std::string identity_namespace;
    int64_t epoch = 0;
    std::string provider_type;
    std::string provider_version;
    std::string payload_schema_version;
    std::string transaction_id;
    int64_t base_revision = 0;
    int64_t revision = 0;
    int64_t snapshot_fence = 0;
    std::string checksum_sha256;
    std::string generation_id;
    std::string generation_file;
    int64_t canonical_bytes = 0;
    std::string durability_level;
};

enum class RecoveryKind {
    BOOTSTRAP,
    COMMITTED_OK,
    DEGRADED_BACKUP_CORRUPT,
    REPAIR_REQUIRED,
    ROLLBACK_DETECTED,
    LOCK_BUSY,
    IO_ERROR,
    NAMESPACE_MISMATCH
};

struct OpenResult {
    RecoveryKind kind = RecoveryKind::IO_ERROR;
    std::string code;
    std::string detail;
    bool has_current = false;
    GenerationMeta current;
    bool has_backup = false;
    GenerationMeta backup; // valid backup when available
    bool backup_corrupt = false;
    bool has_rollback_candidate = false;
    GenerationMeta rollback_candidate;
    std::vector<std::string> diagnostics;
    bool repair_required = false;
    bool rollback_detected = false;
};

struct CommitResult {
    // committed=true only for a newly durable DCP commit; idempotent=true for an
    // already-committed exact retry. has_receipt is true only when a receipt was
    // issued and VerifyReceipt would accept it under the same store state.
    // In DEGRADED_BACKUP_CORRUPT an exact retry is idempotent but receipt-ineligible
    // (has_receipt=false, code=RECEIPT_INELIGIBLE_BACKUP_CORRUPT). A new commit that
    // heals the backup reference may issue a receipt after verify.
    bool committed = false;
    bool idempotent = false;
    bool has_receipt = false;
    std::string status; // COMMITTED, UNCHANGED_IDEMPOTENT, CONFLICT_TX_ID, ...
    std::string code;
    std::string detail;
    Receipt receipt;
    bool has_current = false;
    GenerationMeta current;
    std::vector<std::string> diagnostics;
};

struct ReceiptVerifyResult {
    bool ok = false;
    std::string code;
    std::string detail;
    bool has_committed = false;
    GenerationMeta committed;
};

struct PlatformProbeData {
    std::string os_version;
    std::string test_dir;
    std::string volume_path;
    std::string filesystem_name;
    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    bool create_write_flush_ok = false;
    uint32_t flush_error = 0;
    bool dir_flush_ok = false;
    uint32_t dir_flush_error = 0;
    bool same_volume_rename_ok = false;
    uint32_t rename_error = 0;
    bool exclusive_lock_blocks_second_handle = false;
    uint32_t lock_error = 0;
    bool verify_readback_ok = false;
    std::string notes;
};

class DurableStore;

// WMS-01C bounded storage-side handoff lease: owns the exclusive namespace
// lock (lock.wms handle) across verify/read + Game Thread detach/publish. While
// held, any external writer Open/Commit/VerifyReceipt using the same namespace
// fails LOCK_BUSY at the OS lock boundary. Close/release must be performed on
// the worker path; the handle is passed as a plain token.
class HandoffLease {
public:
    HandoffLease() = default;
    HandoffLease(const HandoffLease&) = delete;
    HandoffLease& operator=(const HandoffLease&) = delete;
    HandoffLease(HandoffLease&& o) noexcept;
    HandoffLease& operator=(HandoffLease&& o) noexcept;
    ~HandoffLease();
    bool held() const { return held_; }
    void Close();
private:
    void* handle_ = nullptr;
    std::string zone_dir_;
    bool held_ = false;
    friend class DurableStore;
};

// WMS-01C-R3 active-session ownership: owns an exclusive lifetime handle on
// session.wms, separate from the short handoff/commit lock.wms. Cooperative
// runtime participants acquire it once before any activation spawn/restore and
// hold it until the controller no longer owns live/staging bodies. Lock order is
// session.wms -> lock.wms (never reverse). Raw storage-only writers are not
// physical authorities; R2 CAS detects revision conflicts. Close only on the
// storage worker.
class SessionLease {
public:
    SessionLease() = default;
    SessionLease(const SessionLease&) = delete;
    SessionLease& operator=(const SessionLease&) = delete;
    SessionLease(SessionLease&& o) noexcept;
    SessionLease& operator=(SessionLease&& o) noexcept;
    ~SessionLease();
    bool held() const { return held_; }
    void Close();
private:
    void* handle_ = nullptr;
    std::string zone_dir_;
    bool held_ = false;
    friend class DurableStore;
};

class DurableStore {
public:
    DurableStore(std::string root_utf8, std::string world_id, std::string zone_id,
                 FaultPlan faults = FaultPlan{}, int lock_wait_ms = 0);

    OpenResult Open();
    CommitResult Commit(const std::string& raw_envelope, int64_t provider_current_fence = -1);
    ReceiptVerifyResult VerifyReceipt(const Receipt& receipt, int64_t provider_current_fence = -1);

    // WMS-01C lease extension (bounded, preserves R2 namespace/typed-IO policy):
    bool AcquireHandoffLease(int wait_ms, HandoffLease& lease, std::string& code, std::string& detail);
    ReceiptVerifyResult VerifyReceiptUnderLease(HandoffLease& lease, const Receipt& receipt, int64_t provider_current_fence = -1);
    OpenResult OpenAndReadUnderLease(HandoffLease& lease, std::string& raw_envelope);

    // WMS-01C-R3 session ownership extension:
    bool AcquireSessionLease(int wait_ms, SessionLease& lease, std::string& code, std::string& detail);

    const std::string& root() const { return root_; }
    const std::string& zone_dir() const { return zone_dir_; }

private:
    std::string root_;
    std::string world_id_;
    std::string zone_id_;
    std::string zone_dir_;
    FaultPlan faults_;
    int lock_wait_ms_ = 0;
};

PlatformProbeData RunPlatformProbe(const std::string& probe_dir_utf8);
std::string PlatformProbeToJson(const PlatformProbeData& d);
std::string ReceiptToJson(const Receipt& r);
std::string GenerationMetaToJson(const GenerationMeta& m);

// Test-only probe seam: holds the real inter-process namespace lock for hold_ms.
// Not used by production runtime; used by subprocess lock-contention tests.
bool TestHoldNamespaceLockForMs(const std::string& root_utf8, const std::string& world_id,
                                const std::string& zone_id, int hold_ms,
                                const std::string& ready_file_utf8 = std::string());
} // namespace wms
