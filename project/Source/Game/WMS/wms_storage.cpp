#include "wms_storage.h"
#include "wms_policy.h"
#include "WMS/WmsOpAudit.h"

#ifdef _WIN32
#if defined(__has_include)
#  if __has_include("Windows/WindowsHWrapper.h")
#    include "Windows/WindowsHWrapper.h"
#    define WMS_UE_WINDOWS_WRAPPER 1
#  endif
#endif
#  ifndef WMS_UE_WINDOWS_WRAPPER
#    ifndef NOMINMAX
#      define NOMINMAX
#    endif
#    include <windows.h>
#  endif
#else
#error "WMS-01B Windows backend requires _WIN32"
#endif

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace wms {
namespace {

const char* const P_BEFORE_TEMP_WRITE = "before_temp_write";
const char* const P_DURING_TEMP_WRITE = "during_temp_write";
const char* const P_AFTER_TEMP_WRITE_BEFORE_FLUSH = "after_temp_write_before_flush";
const char* const P_TEMP_FLUSH_FAILED = "temp_flush_failed";
const char* const P_AFTER_TEMP_FLUSH_BEFORE_VERIFY = "after_temp_flush_before_verify";
const char* const P_TEMP_VERIFY_FAILED = "temp_verify_failed";
const char* const P_AFTER_TEMP_VERIFY_BEFORE_GEN_PUBLISH = "after_temp_verify_before_gen_publish";
const char* const P_GEN_PUBLISH_FAILED = "gen_publish_failed";
const char* const P_AFTER_GEN_PUBLISH_BEFORE_HEAD_STAGE = "after_gen_publish_before_head_stage";
const char* const P_DURING_HEAD_PREV_WRITE = "during_head_prev_write";
const char* const P_AFTER_HEAD_PREV_BEFORE_HEAD_WRITE = "after_head_prev_before_head_write";
const char* const P_DURING_HEAD_TEMP_WRITE = "during_head_temp_write";
const char* const P_AFTER_HEAD_TEMP_WRITE_BEFORE_FLUSH = "after_head_temp_write_before_flush";
const char* const P_HEAD_FLUSH_FAILED = "head_flush_failed";
const char* const P_AFTER_HEAD_TEMP_FLUSH_BEFORE_VERIFY = "after_head_temp_flush_before_verify";
const char* const P_HEAD_VERIFY_FAILED = "head_verify_failed";
const char* const P_BEFORE_HEAD_PUBLISH = "before_head_publish";
const char* const P_AFTER_HEAD_PUBLISH_BEFORE_READBACK = "after_head_publish_before_readback";
const char* const P_READBACK_VERIFY_FAILED = "readback_verify_failed";
const char* const P_AFTER_READBACK_BEFORE_RECEIPT = "after_readback_before_receipt";

std::wstring WRaw(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    if (utf8.find('\0') != std::string::npos) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), &out[0], n);
    return out;
}
std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), &out[0], n, nullptr, nullptr);
    return out;
}
std::wstring NormalizeWideSeparators(std::wstring w) {
    for (wchar_t& ch : w) if (ch == L'/') ch = L'\\';
    return w;
}
std::wstring AddExtendedPrefix(std::wstring w) {
    w = NormalizeWideSeparators(std::move(w));
    if (w.size() >= 4 && w[0] == L'\\' && w[1] == L'\\' && w[2] == L'?' && w[3] == L'\\') return w;
    if (w.size() >= 3 && ((w[0] >= L'A' && w[0] <= L'Z') || (w[0] >= L'a' && w[0] <= L'z')) &&
        w[1] == L':' && w[2] == L'\\') {
        return std::wstring(L"\\\\?\\") + w;
    }
    return w;
}
// All Win32 path operations in the core use extended-length absolute paths (MEDIUM-1).
std::wstring W(const std::string& utf8) { return AddExtendedPrefix(WRaw(utf8)); }

std::string JoinUtf8(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (a.back() == '/' || a.back() == '\\') return a + b;
    return a + "\\" + b;
}
std::string WinErr(uint32_t e) { return "WINDOWS_ERROR_" + std::to_string(e); }

bool IsLocalAbsoluteDrivePath(const std::wstring& w) {
    return w.size() >= 3 && ((w[0] >= L'A' && w[0] <= L'Z') || (w[0] >= L'a' && w[0] <= L'z')) &&
           w[1] == L':' && w[2] == L'\\';
}
bool IsReparseAttributes(DWORD attrs) {
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}
bool IsReparsePath(const std::string& path) {
    return IsReparseAttributes(GetFileAttributesW(W(path).c_str()));
}
// R2: raw bool attribute helpers removed; callers use ValidateDirectoryChain/ReadFileBoundedTyped.

std::string StripExtendedPrefix(std::wstring w) {
    if (w.size() >= 8 && w.compare(0, 8, L"\\\\?\\UNC\\") == 0) {
        w = L"\\\\" + w.substr(8);
    } else if (w.size() >= 4 && w.compare(0, 4, L"\\\\?\\") == 0) {
        w = w.substr(4);
    }
    return WideToUtf8(w);
}
bool GetFinalDirPath(const std::string& dir_utf8, std::string& out_utf8, std::string& code, std::string& detail) {
    HANDLE h = CreateFileW(W(dir_utf8).c_str(), FILE_LIST_DIRECTORY,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        code = "PATH_OPEN_FAILED"; detail = WinErr(e); return false;
    }
    std::vector<wchar_t> buf(32768);
    DWORD n = GetFinalPathNameByHandleW(h, buf.data(), static_cast<DWORD>(buf.size()), FILE_NAME_NORMALIZED);
    DWORD e = n == 0 ? GetLastError() : 0;
    CloseHandle(h);
    if (n == 0 || n >= buf.size()) { code = "PATH_RESOLVE_FAILED"; detail = WinErr(e); return false; }
    out_utf8 = StripExtendedPrefix(std::wstring(buf.data(), n));
    code.clear(); detail.clear();
    return true;
}

// R2: typed read outcome; never conflate open/access/sharing/IO errors with absence.
enum class ReadStatus { Present, Absent, IoError, Oversize };
struct ReadFileResult {
    ReadStatus status = ReadStatus::IoError;
    std::string bytes;
    std::string code;
    std::string detail;
    uint32_t win32_error = 0;
    uint64_t file_size = 0;
};
thread_local const FaultPlan* g_tl_io_fault = nullptr;
struct IoFaultScope {
    const FaultPlan* prev;
    explicit IoFaultScope(const FaultPlan* p) : prev(g_tl_io_fault) { g_tl_io_fault = p; }
    ~IoFaultScope() { g_tl_io_fault = prev; }
};
std::string BaseNameUtf8(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}
std::string ParentDirUtf8(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? std::string() : path.substr(0, p);
}
bool IsIoErrorCode(const std::string& code) {
    return code == "FILE_ACCESS_DENIED" || code == "FILE_SHARING_VIOLATION" || code == "FILE_IO_ERROR" ||
           code == "FILE_PATH_NOT_FOUND" || code == "FILE_READ_FAILED" || code == "SHORT_READ" ||
           code == "PATH_ACCESS_ERROR" || code == "FILE_OPEN_FAILED" || code == "FILE_SIZE_FAILED" ||
           code == "LOCK_OPEN_FAILED" || code == "DIR_ENUMERATION_FAILED" || code == "PATH_OPEN_FAILED" ||
           code == "PATH_RESOLVE_FAILED" || code == "FILE_IS_DIRECTORY" ||
           code == "LOCK_ACCESS_DENIED";
}
std::string IoCause(const std::string& underlying, const std::string& detail) {
    return underlying + ":" + detail;
}
void SetIoFailure(ReadFileResult& r, const std::string& code, const std::string& detail, uint32_t e = 0) {
    r.status = ReadStatus::IoError;
    r.code = code;
    r.detail = detail;
    r.win32_error = e;
    r.bytes.clear();
}
bool ActiveIoFault(const char* role, ReadFileResult& r) {
    const FaultPlan* p = g_tl_io_fault;
    if (!p || p->io_fault_mode.empty() || p->io_fault_target.empty()) return false;
    std::string tgt = p->io_fault_target;
    bool match = (role && tgt == role);
    if (!match && tgt == "GENERATION" && role && (std::string(role) == "CURRENT" || std::string(role) == "BACKUP" || std::string(role) == "GENERATION")) match = true;
    if (!match) return false;
    if (p->io_fault_mode == "ACCESS_DENIED") { SetIoFailure(r, "FILE_ACCESS_DENIED", "INJECTED_ACCESS_DENIED WINDOWS_ERROR_5", 5); return true; }
    if (p->io_fault_mode == "SHARING_VIOLATION") { SetIoFailure(r, "FILE_SHARING_VIOLATION", "INJECTED_SHARING_VIOLATION WINDOWS_ERROR_32", 32); return true; }
    if (p->io_fault_mode == "TRANSIENT") { SetIoFailure(r, "FILE_IO_ERROR", "INJECTED_TRANSIENT WINDOWS_ERROR_1117", 1117); return true; }
    if (p->io_fault_mode == "SHORT_READ") { SetIoFailure(r, "SHORT_READ", "INJECTED_SHORT_READ", 0); return true; }
    SetIoFailure(r, "FILE_IO_ERROR", "INJECTED_UNKNOWN_MODE " + p->io_fault_mode, 0); return true;
}

// Open a read handle with precise typology: FILE_NOT_FOUND is Absent only when
// the parent directory is verified accessible, non-reparse directory; PATH_NOT_FOUND,
// ACCESS_DENIED, SHARING_VIOLATION etc are IO_ERROR with Win32 code preserved.
bool OpenReadFile(const std::string& path_utf8, HANDLE& h, ReadFileResult& r) {
    h = INVALID_HANDLE_VALUE;
    h = CreateFileW(W(path_utf8).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) return true;
    DWORD e = GetLastError();
    if (e == ERROR_FILE_NOT_FOUND) {
        std::string parent = ParentDirUtf8(path_utf8);
        DWORD pa = parent.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(W(parent).c_str());
        if (pa != INVALID_FILE_ATTRIBUTES && (pa & FILE_ATTRIBUTE_DIRECTORY) && !IsReparseAttributes(pa)) {
            r.status = ReadStatus::Absent; r.code = "FILE_MISSING"; r.detail = path_utf8; r.win32_error = e; return false;
        }
        SetIoFailure(r, "FILE_IO_ERROR", "OPEN_FAILED PARENT_UNVERIFIED " + WinErr(e), e); return false;
    }
    if (e == ERROR_PATH_NOT_FOUND) { SetIoFailure(r, "FILE_PATH_NOT_FOUND", "OPEN_FAILED " + WinErr(e), e); return false; }
    if (e == ERROR_ACCESS_DENIED) {
        DWORD attrs = GetFileAttributesW(W(path_utf8).c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES) {
            if (IsReparseAttributes(attrs)) { SetIoFailure(r, "REPARSE_POINT_REJECTED", path_utf8, e); return false; }
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) { SetIoFailure(r, "FILE_IS_DIRECTORY", path_utf8, e); return false; }
        }
        SetIoFailure(r, "FILE_ACCESS_DENIED", "OPEN_FAILED " + WinErr(e), e); return false;
    }
    if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) {
        SetIoFailure(r, "FILE_SHARING_VIOLATION", "OPEN_FAILED " + WinErr(e), e); return false;
    }
    SetIoFailure(r, "FILE_IO_ERROR", "OPEN_FAILED " + WinErr(e), e); return false;
}
ReadFileResult ReadFileBoundedTyped(const std::string& path_utf8, size_t max_bytes, const char* role = nullptr) {
    ReadFileResult r;
    if (ActiveIoFault(role, r)) return r;
    HANDLE h = INVALID_HANDLE_VALUE;
    if (!OpenReadFile(path_utf8, h, r)) return r;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(h, &info)) {
        DWORD e = GetLastError(); CloseHandle(h);
        SetIoFailure(r, "FILE_INFO_FAILED", WinErr(e), e); return r;
    }
    if (IsReparseAttributes(info.dwFileAttributes)) {
        CloseHandle(h); SetIoFailure(r, "REPARSE_POINT_REJECTED", path_utf8, 0); return r;
    }
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        CloseHandle(h); SetIoFailure(r, "FILE_IS_DIRECTORY", path_utf8, 0); return r;
    }
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        DWORD e = GetLastError(); CloseHandle(h);
        SetIoFailure(r, "FILE_SIZE_FAILED", WinErr(e), e); return r;
    }
    r.file_size = static_cast<uint64_t>(sz.QuadPart);
    if (r.file_size > max_bytes) {
        CloseHandle(h);
        r.status = ReadStatus::Oversize; r.code = "FILE_TOO_LARGE";
        r.detail = std::to_string(sz.QuadPart) + " > " + std::to_string(max_bytes);
        return r;
    }
    r.bytes.assign(static_cast<size_t>(sz.QuadPart), '\0');
    size_t off = 0;
    while (off < r.bytes.size()) {
        DWORD to_read = static_cast<DWORD>(std::min<size_t>(r.bytes.size() - off, 1024u * 1024u));
        DWORD got = 0;
        if (!ReadFile(h, &r.bytes[off], to_read, &got, nullptr)) {
            DWORD e = GetLastError(); CloseHandle(h);
            r.bytes.clear(); SetIoFailure(r, "FILE_READ_FAILED", WinErr(e), e); return r;
        }
        if (got == 0) {
            CloseHandle(h); r.bytes.clear();
            SetIoFailure(r, "SHORT_READ", "unexpected EOF before declared file size", 0); return r;
        }
        off += got;
    }
    CloseHandle(h);
    r.status = ReadStatus::Present; r.code.clear(); r.detail.clear(); r.win32_error = 0;
    return r;
}
ReadFileResult ReadPrefixBoundedTyped(const std::string& path_utf8, size_t max_bytes, bool& truncated) {
    truncated = false;
    ReadFileResult r;
    HANDLE h = INVALID_HANDLE_VALUE;
    if (!OpenReadFile(path_utf8, h, r)) return r;
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 0) {
        DWORD e = GetLastError(); CloseHandle(h); SetIoFailure(r, "FILE_SIZE_FAILED", WinErr(e), e); return r;
    }
    r.file_size = static_cast<uint64_t>(sz.QuadPart);
    size_t want = static_cast<size_t>(std::min<uint64_t>(r.file_size, max_bytes));
    truncated = r.file_size > max_bytes;
    r.bytes.assign(want, '\0');
    size_t off = 0;
    while (off < r.bytes.size()) {
        DWORD got = 0, to_read = static_cast<DWORD>(std::min<size_t>(r.bytes.size() - off, 1024u * 1024u));
        if (!ReadFile(h, &r.bytes[off], to_read, &got, nullptr)) {
            DWORD e = GetLastError(); CloseHandle(h); r.bytes.clear(); SetIoFailure(r, "FILE_READ_FAILED", WinErr(e), e); return r;
        }
        if (got == 0) { CloseHandle(h); r.bytes.clear(); SetIoFailure(r, "SHORT_READ", "unexpected EOF in prefix read", 0); return r; }
        off += got;
    }
    CloseHandle(h);
    r.status = ReadStatus::Present; r.code.clear(); r.detail.clear();
    return r;
}

// Validate a directory chain component-by-component using extended-length paths.
// allow_create=false never creates anything and distinguishes PATH_MISSING from
// access/reparse errors; allow_create=true creates only missing components after
// validating all existing ancestors and revalidates newly created components.
bool ValidateDirectoryChain(const std::string& dir_utf8, bool allow_create, std::string& err) {
    std::wstring w = NormalizeWideSeparators(WRaw(dir_utf8));
    if (!IsLocalAbsoluteDrivePath(w)) {
        err = "INVALID_STORAGE_ROOT:root must be an absolute local drive path"; return false;
    }
    std::wstring cur = w.substr(0, 3);
    size_t pos = 3;
    while (pos <= w.size()) {
        size_t next = w.find(L'\\', pos);
        std::wstring comp = w.substr(pos, next == std::wstring::npos ? std::wstring::npos : next - pos);
        if (!comp.empty()) {
            if (cur.size() > 3 && cur.back() != L'\\') cur += L'\\';
            cur += comp;
            std::wstring ext = AddExtendedPrefix(cur);
            DWORD attrs = GetFileAttributesW(ext.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) {
                DWORD e = GetLastError();
                if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) {
                    err = "PATH_ACCESS_ERROR:" + WinErr(e); return false;
                }
                if (!allow_create) { err = "PATH_MISSING:" + WideToUtf8(cur); return false; }
                if (!CreateDirectoryW(ext.c_str(), nullptr)) {
                    DWORD ce = GetLastError();
                    if (ce != ERROR_ALREADY_EXISTS) { err = "CREATE_DIR_FAILED:" + WinErr(ce); return false; }
                }
                attrs = GetFileAttributesW(ext.c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES) {
                    DWORD ve = GetLastError(); err = "PATH_ACCESS_ERROR:" + WinErr(ve); return false;
                }
            }
            if (IsReparseAttributes(attrs)) { err = "REPARSE_POINT_REJECTED:" + WideToUtf8(cur); return false; }
            if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) { err = "CREATE_DIR_FAILED:not_a_directory"; return false; }
        }
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
    return true;
}
// R1 name kept as creation wrapper.
bool EnsureDirectory(const std::string& dir_utf8, std::string& err) {
    return ValidateDirectoryChain(dir_utf8, true, err);
}

bool CheckRegularFileHardlink(const std::string& path_utf8, bool& exists, std::string& code, std::string& detail) {
    exists = false;
    DWORD attrs = GetFileAttributesW(W(path_utf8).c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) return true; // absent under accessible validated parent
        if (e == ERROR_PATH_NOT_FOUND) { code = "FILE_PATH_NOT_FOUND"; detail = WinErr(e); return false; }
        if (e == ERROR_ACCESS_DENIED) { code = "FILE_ACCESS_DENIED"; detail = WinErr(e); return false; }
        code = "FILE_IO_ERROR"; detail = WinErr(e); return false;
    }
    if (IsReparseAttributes(attrs)) { code = "REPARSE_POINT_REJECTED"; detail = path_utf8; return false; }
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) { code = "FILE_IS_DIRECTORY"; detail = "expected regular file: " + path_utf8; return false; }
    HANDLE h = CreateFileW(W(path_utf8).c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) return true;
        if (e == ERROR_PATH_NOT_FOUND) { code = "FILE_PATH_NOT_FOUND"; detail = WinErr(e); return false; }
        if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION) { code = "FILE_SHARING_VIOLATION"; detail = WinErr(e); return false; }
        if (e == ERROR_ACCESS_DENIED) { code = "FILE_ACCESS_DENIED"; detail = WinErr(e); return false; }
        code = "FILE_OPEN_FAILED"; detail = WinErr(e); return false;
    }
    exists = true;
    BY_HANDLE_FILE_INFORMATION info{};
    BOOL ok = GetFileInformationByHandle(h, &info);
    DWORD e = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (!ok) { code = "FILE_INFO_FAILED"; detail = WinErr(e); return false; }
    if (info.nNumberOfLinks > 1) {
        code = "HARDLINK_REJECTED"; detail = "mutable metadata file has multiple hard links: " + path_utf8; return false;
    }
    return true;
}

bool NamespaceMatchesMeta(const GenerationMeta& m, const std::string& expected_world,
                          const std::string& expected_zone, std::string& why) {
    if (m.world_id != expected_world) { why = "world_id=" + m.world_id + " expected=" + expected_world; return false; }
    if (m.zone_id != expected_zone) { why = "zone_id=" + m.zone_id + " expected=" + expected_zone; return false; }
    if (m.identity_namespace != kIdentityNamespace) { why = "identity_namespace=" + m.identity_namespace; return false; }
    return true;
}

struct FaultInjector {
    FaultPlan plan;
    std::map<std::string, int> fail_hits;
    std::string FailAt(const std::string& point) {
        if (plan.fail_point != point) return "";
        int& h = fail_hits[point];
        ++h;
        if (h < plan.occurrence) return "";
        return plan.fail_mode.empty() ? std::string("FAIL") : plan.fail_mode;
    }
    void CrashIf(const std::string& point) const {
#if WITH_DEV_AUTOMATION_TESTS && defined(TL_WMS_CRASH_CHILD)
        if (plan.crash_point == point) {
            TerminateProcess(GetCurrentProcess(), 86);
        }
#endif
    }
#if WITH_DEV_AUTOMATION_TESTS && defined(TL_WMS_CRASH_CHILD)
    bool IsCrash(const std::string& point) const { return plan.crash_point == point; }
#else
    bool IsCrash(const std::string&) const { return false; }
#endif
};

std::string MakeNonce() {
    static std::atomic<uint64_t> counter{0};
    uint64_t c = ++counter;
    uint64_t t = GetTickCount64();
    uint32_t pid = GetCurrentProcessId();
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%08x%016llx%04llx", pid,
                  static_cast<unsigned long long>(t), static_cast<unsigned long long>(c & 0xFFFFu));
    return std::string(buf);
}

bool CreateNewFile(const std::string& path_utf8, HANDLE& h, std::string& code, std::string& detail) {
    h = CreateFileW(W(path_utf8).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        code = "CREATE_FILE_FAILED"; detail = WinErr(e); return false;
    }
    return true;
}

bool WriteBytesAll(HANDLE h, const char* data, size_t len, std::string& code, std::string& detail) {
    size_t off = 0;
    while (off < len) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(len - off, 1024u * 1024u));
        DWORD wrote = 0;
        if (!WriteFile(h, data + off, chunk, &wrote, nullptr)) {
            DWORD e = GetLastError();
            code = "WRITE_FAILED"; detail = WinErr(e); return false;
        }
        if (wrote == 0) { code = "SHORT_WRITE"; detail = "wrote 0 bytes"; return false; }
        off += wrote;
    }
    return true;
}

bool FlushHandle(HANDLE h, std::string& code, std::string& detail) {
    if (!FlushFileBuffers(h)) {
        DWORD e = GetLastError();
        code = "FLUSH_FAILED"; detail = WinErr(e); return false;
    }
    return true;
}

bool FlushDirectoryBestEffort(const std::string& dir_utf8, uint32_t* out_error = nullptr) {
    HANDLE h = CreateFileW(W(dir_utf8).c_str(), FILE_LIST_DIRECTORY,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (out_error) *out_error = GetLastError();
        return false;
    }
    BOOL ok = FlushFileBuffers(h);
    uint32_t e = ok ? 0 : GetLastError();
    CloseHandle(h);
    if (out_error) *out_error = e;
    return ok != 0;
}

bool ReplaceFileUtf8(const std::string& src_utf8, const std::string& dst_utf8, std::string& code, std::string& detail) {
    if (!MoveFileExW(W(src_utf8).c_str(), W(dst_utf8).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        code = "REPLACE_FAILED"; detail = WinErr(e); return false;
    }
    return true;
}
bool PublishNewFileUtf8(const std::string& src_utf8, const std::string& dst_utf8, std::string& code, std::string& detail) {
    if (!MoveFileExW(W(src_utf8).c_str(), W(dst_utf8).c_str(), MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        code = "PUBLISH_FAILED"; detail = WinErr(e); return false;
    }
    return true;
}

class ZoneLock {
public:
    ~ZoneLock() { if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_); }
    HANDLE Take() { HANDLE h = h_; h_ = INVALID_HANDLE_VALUE; return h; }
    bool Acquire(const std::string& zone_dir, int wait_ms, std::string& code, std::string& detail) {
        std::string lock_path = JoinUtf8(zone_dir, "lock.wms");
        uint64_t deadline = GetTickCount64() + static_cast<uint64_t>(wait_ms < 0 ? 0 : wait_ms);
        for (;;) {
            h_ = CreateFileW(W(lock_path).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h_ != INVALID_HANDLE_VALUE) return true;
            DWORD e = GetLastError();
            if (e == ERROR_ACCESS_DENIED) { code = "LOCK_ACCESS_DENIED"; detail = WinErr(e); return false; }
            if (e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) {
                code = "LOCK_OPEN_FAILED"; detail = WinErr(e); return false;
            }
            if (GetTickCount64() >= deadline) {
                code = "LOCK_BUSY"; detail = "exclusive namespace lock held"; return false;
            }
            Sleep(5);
        }
    }
private:
    HANDLE h_ = INVALID_HANDLE_VALUE;
};

// ---- metadata serialization/parsing ----
bool SafeName(const std::string& s, size_t maxlen = 160) {
    return IsSafeFileComponent(s, maxlen);
}
bool Hex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
bool IsIntVal(const JValue& v) { return v.type == JValue::Type::Number && v.number_is_int; }
bool IsStrVal(const JValue& v) { return v.type == JValue::Type::String; }

JValue MetaToJson(const GenerationMeta& m) {
    JValue o = JValue::MakeObject();
    o.Set("generation_id", JValue::MakeString(m.generation_id));
    o.Set("generation_file", JValue::MakeString(m.generation_file));
    o.Set("world_id", JValue::MakeString(m.world_id));
    o.Set("zone_id", JValue::MakeString(m.zone_id));
    o.Set("identity_namespace", JValue::MakeString(m.identity_namespace));
    o.Set("epoch", JValue::MakeInt(m.epoch));
    o.Set("revision", JValue::MakeInt(m.revision));
    o.Set("transaction_id", JValue::MakeString(m.transaction_id));
    o.Set("transaction_kind", JValue::MakeString(m.transaction_kind));
    o.Set("base_revision", JValue::MakeInt(m.base_revision));
    o.Set("snapshot_fence", JValue::MakeInt(m.snapshot_fence));
    o.Set("provider_type", JValue::MakeString(m.provider_type));
    o.Set("provider_version", JValue::MakeString(m.provider_version));
    o.Set("payload_schema_version", JValue::MakeString(m.payload_schema_version));
    o.Set("checksum_sha256", JValue::MakeString(m.checksum_sha256));
    o.Set("canonical_bytes", JValue::MakeInt(m.canonical_bytes));
    o.Set("durability_level", JValue::MakeString(m.durability_level));
    o.Set("repair", JValue::MakeBool(m.repair));
    o.Set("lost_head_unknown", JValue::MakeBool(m.lost_head_unknown));
    o.Set("previous_epoch", m.previous_epoch >= 0 ? JValue::MakeInt(m.previous_epoch) : JValue::MakeNull());
    o.Set("previous_revision", m.previous_revision >= 0 ? JValue::MakeInt(m.previous_revision) : JValue::MakeNull());
    o.Set("previous_generation_id", m.previous_generation_id.empty() ? JValue::MakeNull() : JValue::MakeString(m.previous_generation_id));
    return o;
}

bool CheckMetaKeys(const JValue& o, std::string& detail) {
    if (o.type != JValue::Type::Object) { detail = "metadata object expected"; return false; }
    static const std::set<std::string> req = {
        "generation_id","generation_file","world_id","zone_id","identity_namespace","epoch","revision",
        "transaction_id","transaction_kind","base_revision","snapshot_fence","provider_type","provider_version",
        "payload_schema_version","checksum_sha256","canonical_bytes","durability_level","repair","lost_head_unknown",
        "previous_epoch","previous_revision","previous_generation_id"
    };
    for (const auto& k : req) if (!o.Find(k)) { detail = "missing metadata field " + k; return false; }
    for (const auto& kv : o.obj) if (!req.count(kv.first)) { detail = "unknown metadata field " + kv.first; return false; }
    return true;
}

bool ParseMeta(const JValue& o, GenerationMeta& m, std::string& detail) {
    if (!CheckMetaKeys(o, detail)) return false;
    for (const auto& kv : o.obj) {
        const std::string& k = kv.first; const JValue& v = kv.second;
        if (k == "generation_id") { if (!IsStrVal(v) || !IsSafeFileComponent(v.str, 160)) { detail = "bad generation_id"; return false; } m.generation_id = v.str; }
        else if (k == "generation_file") { if (!IsStrVal(v) || !IsSafeFileComponent(v.str, 200) || v.str.size() <= 4 || v.str.substr(v.str.size()-4) != ".wms") { detail = "bad generation_file"; return false; } m.generation_file = v.str; }
        else if (k == "world_id" || k == "zone_id") { if (!IsStrVal(v) || !IsSafeStorageId(v.str, 64)) { detail = "bad " + k; return false; } if (k == "world_id") m.world_id = v.str; else m.zone_id = v.str; }
        else if (k == "identity_namespace") { if (!IsStrVal(v) || !IsSafeIdentityNamespace(v.str, 96)) { detail = "bad identity_namespace"; return false; } m.identity_namespace = v.str; }
        else if (k == "epoch" || k == "revision" || k == "base_revision" || k == "snapshot_fence" || k == "canonical_bytes") {
            if (!IsIntVal(v) || v.number_int < 0) { detail = "bad integer " + k; return false; }
            if (k == "epoch") { if (v.number_int < 1) { detail = "bad epoch"; return false; } m.epoch = v.number_int; }
            else if (k == "revision") { if (v.number_int < 1) { detail = "bad revision"; return false; } m.revision = v.number_int; }
            else if (k == "base_revision") m.base_revision = v.number_int;
            else if (k == "snapshot_fence") m.snapshot_fence = v.number_int;
            else m.canonical_bytes = v.number_int;
        }
        else if (k == "transaction_id") { if (!IsStrVal(v) || v.str.size() != 39 || v.str.compare(0,3,"tx-") != 0) { detail = "bad transaction_id"; return false; } m.transaction_id = v.str; }
        else if (k == "transaction_kind" || k == "provider_type" || k == "provider_version" || k == "payload_schema_version" || k == "durability_level") {
            if (!IsStrVal(v) || v.str.empty()) { detail = "bad string " + k; return false; }
            if (k == "transaction_kind") m.transaction_kind = v.str;
            else if (k == "provider_type") m.provider_type = v.str;
            else if (k == "provider_version") m.provider_version = v.str;
            else if (k == "payload_schema_version") m.payload_schema_version = v.str;
            else m.durability_level = v.str;
        }
        else if (k == "checksum_sha256") { if (!IsStrVal(v) || !Hex64(v.str)) { detail = "bad checksum_sha256"; return false; } m.checksum_sha256 = v.str; }
        else if (k == "repair" || k == "lost_head_unknown") {
            if (v.type != JValue::Type::Bool) { detail = "bad bool " + k; return false; }
            if (k == "repair") m.repair = v.boolean; else m.lost_head_unknown = v.boolean;
        }
        else if (k == "previous_epoch" || k == "previous_revision") {
            if (v.type == JValue::Type::Null) { if (k == "previous_epoch") m.previous_epoch = -1; else m.previous_revision = -1; }
            else if (IsIntVal(v) && v.number_int >= 0) { if (k == "previous_epoch") m.previous_epoch = v.number_int; else m.previous_revision = v.number_int; }
            else { detail = "bad " + k; return false; }
        }
        else if (k == "previous_generation_id") {
            if (v.type == JValue::Type::Null) m.previous_generation_id.clear();
            else if (IsStrVal(v) && IsSafeFileComponent(v.str, 160)) m.previous_generation_id = v.str;
            else { detail = "bad previous_generation_id"; return false; }
        }
    }
    if (m.world_id.empty() || m.zone_id.empty() || m.transaction_id.empty() || m.generation_id.empty() || m.generation_file.empty()) { detail = "metadata missing core fields"; return false; }
    if (!IsSafeGenerationFileRef(m.generation_file, m.generation_id)) { detail = "generation_file does not match generation_id+.wms"; return false; }
    if (m.provider_type != kProviderType || m.provider_version != kProviderVersion || m.payload_schema_version != kPayloadSchemaVersion) { detail = "metadata provider/schema unsupported"; return false; }
    return true;
}

struct HeadData {
    GenerationMeta current;
    bool has_backup = false;
    GenerationMeta backup;
};

bool SerializeHead(const HeadData& head, std::string& out_bytes) {
    JValue o = JValue::MakeObject();
    o.Set("metadata_version", JValue::MakeString(kMetadataVersion));
    o.Set("current", MetaToJson(head.current));
    o.Set("backup", head.has_backup ? MetaToJson(head.backup) : JValue::MakeNull());
    JValue integ = JValue::MakeObject();
    integ.Set("algorithm", JValue::MakeString("SHA-256"));
    integ.Set("canonicalization", JValue::MakeString(kCanonicalProfile));
    integ.Set("checksum_sha256", JValue::MakeString("0"));
    o.Set("integrity", integ);
    std::string csum = Sha256Hex(CanonicalJsonWithoutTopIntegrity(o));
    JValue* integ_mut = o.FindMut("integrity");
    integ_mut->FindMut("checksum_sha256")->str = csum;
    out_bytes = CanonicalJson(o);
    return true;
}

bool ParseHeadBytes(const std::string& bytes, HeadData& head, std::string& code, std::string& detail) {
    if (bytes.size() > 1024u * 1024u) { code = "HEAD_TOO_LARGE"; detail = "metadata exceeds 1 MiB"; return false; }
    JValue doc;
    if (!ParseJsonStrict(bytes, doc, code, detail)) return false;
    if (doc.type != JValue::Type::Object) { code = "HEAD_INVALID"; detail = "root not object"; return false; }
    static const std::set<std::string> top = {"metadata_version","current","backup","integrity"};
    for (const auto& k : top) if (!doc.Find(k)) { code = "HEAD_INVALID"; detail = "missing " + k; return false; }
    for (const auto& kv : doc.obj) if (!top.count(kv.first)) { code = "HEAD_INVALID"; detail = "unknown field " + kv.first; return false; }
    if (!IsStrVal(*doc.Find("metadata_version")) || doc.Find("metadata_version")->str != kMetadataVersion) { code = "HEAD_VERSION_UNSUPPORTED"; detail = "metadata_version"; return false; }
    const JValue& integ = *doc.Find("integrity");
    if (integ.type != JValue::Type::Object) { code = "HEAD_INVALID"; detail = "integrity not object"; return false; }
    const JValue* alg = integ.Find("algorithm"); const JValue* can = integ.Find("canonicalization"); const JValue* cs = integ.Find("checksum_sha256");
    if (!alg || !can || !cs || !IsStrVal(*alg) || !IsStrVal(*can) || !IsStrVal(*cs) || alg->str != "SHA-256" || can->str != kCanonicalProfile || !Hex64(cs->str)) {
        code = "HEAD_INVALID"; detail = "integrity profile invalid"; return false;
    }
    std::string expected = Sha256Hex(CanonicalJsonWithoutTopIntegrity(doc));
    if (expected != cs->str) { code = "HEAD_CHECKSUM_MISMATCH"; detail = "metadata checksum mismatch"; return false; }
    std::string pdetail;
    if (!ParseMeta(*doc.Find("current"), head.current, pdetail)) { code = "HEAD_CURRENT_INVALID"; detail = pdetail; return false; }
    const JValue& bk = *doc.Find("backup");
    if (bk.type == JValue::Type::Null) { head.has_backup = false; }
    else {
        if (!ParseMeta(bk, head.backup, pdetail)) { code = "HEAD_BACKUP_INVALID"; detail = pdetail; return false; }
        head.has_backup = true;
    }
    return true;
}

void SetErrCode(const std::string& err, std::string& code, std::string& detail) {
    size_t p = err.find(':');
    if (p == std::string::npos) { code = "IO_ERROR"; detail = err; }
    else { code = err.substr(0, p); detail = err.substr(p + 1); }
}

// Validate namespace identifiers and root confinement, create the
// <root>/<world>/<zone> directory chain (inside the trusted WMS root), reject
// reparse/junction/case-alias/8.3 alias/hardlink hazards, and preflight the
// persisted HEAD namespace read-only before any lock/metadata write.
bool PrepareStoreNamespace(const std::string& root_raw, const std::string& world, const std::string& zone,
                           bool allow_create, std::string& out_zone_dir, std::string& code, std::string& detail,
                           bool skip_lock_file_check = false) {
    code.clear(); detail.clear();
    if (!IsSafeStorageId(world, 64)) { code = "INVALID_STORAGE_NAMESPACE"; detail = "invalid world_id storage identifier"; return false; }
    if (!IsSafeStorageId(zone, 64)) { code = "INVALID_STORAGE_NAMESPACE"; detail = "invalid zone_id storage identifier"; return false; }
    if (root_raw.empty() || root_raw.find('\0') != std::string::npos) {
        code = "INVALID_STORAGE_ROOT"; detail = "empty or NUL-containing root"; return false;
    }
    std::wstring raw = NormalizeWideSeparators(WRaw(root_raw));
    if (!IsLocalAbsoluteDrivePath(raw)) {
        code = "INVALID_STORAGE_ROOT"; detail = "root must be an absolute local drive path"; return false;
    }
    DWORD need = GetFullPathNameW(raw.c_str(), 0, nullptr, nullptr);
    if (need == 0) { code = "INVALID_STORAGE_ROOT"; detail = WinErr(GetLastError()); return false; }
    std::wstring full(static_cast<size_t>(need), L'\0');
    DWORD got = GetFullPathNameW(raw.c_str(), need, &full[0], nullptr);
    if (got == 0 || got >= need) { code = "INVALID_STORAGE_ROOT"; detail = "GetFullPathNameW failed"; return false; }
    full.resize(got);
    while (full.size() > 3 && full.back() == L'\\') full.pop_back();
    if (!IsLocalAbsoluteDrivePath(full)) { code = "INVALID_STORAGE_ROOT"; detail = "normalized root is not local drive absolute"; return false; }
    std::string root_utf8 = WideToUtf8(full);
    auto map_dir_err = [&](const std::string& derr) {
        std::string ec, ed; SetErrCode(derr, ec, ed);
        if (ec == "PATH_MISSING") { code = "NO_COMMITTED_STATE"; detail = ed; }
        else if (IsIoErrorCode(ec)) { code = "IO_ERROR"; detail = IoCause(ec, ed); }
        else { code = ec; detail = ed; }
        return false;
    };
    std::string derr;
    // R2 common gate: the same validated chain policy applies for allow_create true/false.
    if (!ValidateDirectoryChain(root_utf8, allow_create, derr)) return map_dir_err(derr);
    std::string root_final;
    if (!GetFinalDirPath(root_utf8, root_final, code, detail)) {
        if (IsIoErrorCode(code)) { detail = IoCause(code, detail); code = "IO_ERROR"; }
        return false;
    }
    std::string world_dir = JoinUtf8(root_final, world);
    if (!ValidateDirectoryChain(world_dir, allow_create, derr)) return map_dir_err(derr);
    std::string world_final;
    if (!GetFinalDirPath(world_dir, world_final, code, detail)) {
        if (IsIoErrorCode(code)) { detail = IoCause(code, detail); code = "IO_ERROR"; }
        return false;
    }
    if (world_final != world_dir) {
        code = "NAMESPACE_MISMATCH";
        detail = "world directory identity mismatch (case/alias/reparse): " + world_final + " != " + world_dir;
        return false;
    }
    std::string zone_dir = JoinUtf8(world_dir, zone);
    if (!ValidateDirectoryChain(zone_dir, allow_create, derr)) return map_dir_err(derr);
    std::string zone_final;
    if (!GetFinalDirPath(zone_dir, zone_final, code, detail)) {
        if (IsIoErrorCode(code)) { detail = IoCause(code, detail); code = "IO_ERROR"; }
        return false;
    }
    if (zone_final != zone_dir) {
        code = "NAMESPACE_MISMATCH";
        detail = "zone directory identity mismatch (case/alias/reparse): " + zone_final + " != " + zone_dir;
        return false;
    }
    // Mutable metadata files must be regular, non-reparse, non-hardlinked files.
    for (const char* name : {"HEAD", "HEAD.prev", "lock.wms"}) {
        if (skip_lock_file_check && std::string(name) == "lock.wms") continue;
        bool exists = false;
        if (!CheckRegularFileHardlink(JoinUtf8(zone_dir, name), exists, code, detail)) {
            if (IsIoErrorCode(code)) { detail = IoCause(code, detail); code = "IO_ERROR"; }
            return false;
        }
    }
    // Read-only namespace preflight before a lock file is created/opened.
    for (const char* name : {"HEAD", "HEAD.prev"}) {
        std::string path = JoinUtf8(zone_dir, name);
        ReadFileResult rr = ReadFileBoundedTyped(path, 1024u * 1024u, name);
        if (rr.status == ReadStatus::IoError) {
            code = "IO_ERROR"; detail = IoCause(rr.code, rr.detail); return false;
        }
        if (rr.status != ReadStatus::Present) continue; // absent/oversize handled under lock with typed outcome
        HeadData hd; std::string hc, hd_detail;
        if (!ParseHeadBytes(rr.bytes, hd, hc, hd_detail)) continue;
        std::string why;
        if (!NamespaceMatchesMeta(hd.current, world, zone, why)) {
            code = "NAMESPACE_MISMATCH";
            detail = std::string("foreign HEAD namespace in ") + name + ": " + why;
            return false;
        }
        if (hd.has_backup && !NamespaceMatchesMeta(hd.backup, world, zone, why)) {
            code = "MIXED_NAMESPACE_HEAD";
            detail = std::string("mixed HEAD backup namespace in ") + name + ": " + why;
            return false;
        }
    }
    out_zone_dir = zone_dir;
    return true;
}

GenerationMeta MetaFromEnvelope(const ParsedEnvelope& env) {
    const EnvelopeMeta& e = env.meta;
    GenerationMeta m;
    m.generation_id = "gen-e" + std::to_string(e.epoch) + "-r" + std::to_string(e.revision) + "-" + e.transaction_id + "-" + MakeNonce();
    m.generation_file = m.generation_id + ".wms";
    m.world_id = e.world_id; m.zone_id = e.zone_id; m.identity_namespace = e.identity_namespace;
    m.epoch = e.epoch; m.revision = e.revision; m.transaction_id = e.transaction_id; m.transaction_kind = e.transaction_kind;
    m.base_revision = e.base_revision; m.snapshot_fence = e.snapshot_fence;
    m.provider_type = e.provider_type; m.provider_version = e.provider_version; m.payload_schema_version = e.payload_schema_version;
    m.checksum_sha256 = e.checksum_sha256; m.canonical_bytes = static_cast<int64_t>(env.canonical_complete.size());
    m.durability_level = kDurabilityLevel;
    return m;
}

Receipt MakeReceipt(const GenerationMeta& m) {
    Receipt r;
    r.receipt_id = "rcpt-" + m.transaction_id;
    r.kind = kReceiptKind;
    r.world_id = m.world_id; r.zone_id = m.zone_id; r.identity_namespace = m.identity_namespace;
    r.epoch = m.epoch; r.provider_type = m.provider_type; r.provider_version = m.provider_version;
    r.payload_schema_version = m.payload_schema_version; r.transaction_id = m.transaction_id;
    r.base_revision = m.base_revision; r.revision = m.revision; r.snapshot_fence = m.snapshot_fence;
    r.checksum_sha256 = m.checksum_sha256; r.generation_id = m.generation_id; r.generation_file = m.generation_file;
    r.canonical_bytes = m.canonical_bytes; r.durability_level = m.durability_level;
    return r;
}

enum class GenStatus { Valid, Missing, IoError, Invalid };
struct GenValidationResult {
    GenStatus status = GenStatus::Invalid;
    ParsedEnvelope env;
    std::string code;
    std::string detail;
};
GenValidationResult ValidateGenerationFile(const std::string& zone_dir, const GenerationMeta& meta, const char* role) {
    GenValidationResult r;
    auto set_invalid = [&](const std::string& c, const std::string& d) { r.status = GenStatus::Invalid; r.code = c; r.detail = d; return r; };
    if (!IsSafeGenerationFileRef(meta.generation_file, meta.generation_id))
        return set_invalid("GENERATION_FILE_REF_INVALID", "generation_file/id policy violation");
    std::string path = JoinUtf8(zone_dir, meta.generation_file);
    bool link_exists = false;
    std::string lc, ld;
    if (!CheckRegularFileHardlink(path, link_exists, lc, ld)) {
        if (lc == "HARDLINK_REJECTED") return set_invalid("GENERATION_HARDLINK_REJECTED", ld);
        if (IsIoErrorCode(lc)) { r.status = GenStatus::IoError; r.code = lc; r.detail = ld; return r; }
        return set_invalid(lc, ld);
    }
    ReadFileResult rr = ReadFileBoundedTyped(path, kReadHardLimitBytes, role);
    if (rr.status == ReadStatus::Absent) { r.status = GenStatus::Missing; r.code = "GENERATION_FILE_MISSING"; r.detail = rr.detail; return r; }
    if (rr.status == ReadStatus::IoError) { r.status = GenStatus::IoError; r.code = rr.code; r.detail = rr.detail; return r; }
    if (rr.status == ReadStatus::Oversize) return set_invalid("FILE_TOO_LARGE", rr.detail);
    const std::string& bytes = rr.bytes;
    if (static_cast<int64_t>(bytes.size()) != meta.canonical_bytes)
        return set_invalid("GENERATION_SIZE_MISMATCH", std::to_string(bytes.size()) + " != " + std::to_string(meta.canonical_bytes));
    ValidationResult vr;
    ParsedEnvelope env;
    if (!ParseStoredEnvelope(bytes, env, vr)) return set_invalid("GENERATION_ENVELOPE_INVALID:" + vr.code, vr.detail);
    if (env.canonical_complete != bytes) return set_invalid("GENERATION_NOT_CANONICAL", "stored bytes differ from canonical envelope");
    const EnvelopeMeta& e = env.meta;
    auto mismatch = [&](const std::string& field) { return set_invalid("GENERATION_META_MISMATCH", field); };
    if (e.world_id != meta.world_id) return mismatch("world_id");
    if (e.zone_id != meta.zone_id) return mismatch("zone_id");
    if (e.identity_namespace != meta.identity_namespace) return mismatch("identity_namespace");
    if (e.epoch != meta.epoch) return mismatch("epoch");
    if (e.revision != meta.revision) return mismatch("revision");
    if (e.transaction_id != meta.transaction_id) return mismatch("transaction_id");
    if (e.transaction_kind != meta.transaction_kind) return mismatch("transaction_kind");
    if (e.base_revision != meta.base_revision) return mismatch("base_revision");
    if (e.snapshot_fence != meta.snapshot_fence) return mismatch("snapshot_fence");
    if (e.provider_type != meta.provider_type || e.provider_version != meta.provider_version) return mismatch("provider");
    if (e.payload_schema_version != meta.payload_schema_version) return mismatch("payload_schema_version");
    if (e.checksum_sha256 != meta.checksum_sha256) return mismatch("checksum_sha256");
    if (meta.durability_level != kDurabilityLevel) return mismatch("durability_level");
    if (meta.world_id.empty() || meta.zone_id.empty()) return mismatch("identity");
    r.status = GenStatus::Valid; r.env = std::move(env); r.code.clear(); r.detail.clear();
    return r;
}

struct Inspected {
    RecoveryKind kind = RecoveryKind::IO_ERROR;
    std::string code;
    std::string detail;
    bool head_exists = false;
    bool head_valid = false;
    HeadData head;
    bool current_valid = false;
    ParsedEnvelope current_env;
    std::string current_error;
    bool backup_valid = false;
    GenerationMeta backup_meta;
    ParsedEnvelope backup_env;
    bool backup_corrupt = false;
    std::string backup_error;
    bool head_prev_valid = false;
    HeadData head_prev;
    bool prev_current_valid = false;
    ParsedEnvelope prev_env;
    std::vector<std::string> diagnostics;
};

bool ScanZoneFilesTyped(const std::string& zone_dir, std::vector<std::string>& names,
                        std::string& code, std::string& detail) {
    names.clear();
    if (g_tl_io_fault && !g_tl_io_fault->io_fault_mode.empty() && g_tl_io_fault->io_fault_target == "DIR_ENUM") {
        code = "DIR_ENUMERATION_FAILED";
        detail = "INJECTED_" + g_tl_io_fault->io_fault_mode + " WINDOWS_ERROR_5";
        return false;
    }
    std::wstring pattern = W(zone_dir);
    if (!pattern.empty() && pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (e == ERROR_FILE_NOT_FOUND) {
            // An empty accessible non-reparse directory returns no matches on some Windows builds.
            DWORD pa = GetFileAttributesW(W(zone_dir).c_str());
            if (pa != INVALID_FILE_ATTRIBUTES && (pa & FILE_ATTRIBUTE_DIRECTORY) && !IsReparseAttributes(pa)) {
                code.clear(); detail.clear(); return true;
            }
            code = "DIR_ENUMERATION_FAILED"; detail = "PARENT_UNVERIFIED " + WinErr(e); return false;
        }
        code = "DIR_ENUMERATION_FAILED"; detail = WinErr(e); return false;
    }
    std::string loop_code, loop_detail;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            std::wstring name(fd.cFileName);
            if (name != L"." && name != L"..") {
                std::string u = WideToUtf8(name);
                if (!u.empty()) names.push_back(u);
            }
        }
    } while (FindNextFileW(h, &fd));
    DWORD e = GetLastError();
    FindClose(h);
    if (e != ERROR_NO_MORE_FILES) {
        code = "DIR_ENUMERATION_FAILED"; detail = "NEXT " + WinErr(e); return false;
    }
    std::sort(names.begin(), names.end());
    code.clear(); detail.clear();
    return true;
}

void AddGenerationDiagnostics(const std::string& zone_dir, Inspected& out, const std::vector<std::string>& names) {
    std::set<std::string> referenced;
    if (out.head_valid) {
        referenced.insert(out.head.current.generation_file);
        if (out.head.has_backup) referenced.insert(out.head.backup.generation_file);
    }
    if (out.head_prev_valid) {
        referenced.insert(out.head_prev.current.generation_file);
        if (out.head_prev.has_backup) referenced.insert(out.head_prev.backup.generation_file);
    }
    for (const auto& n : names) {
        if (n.find(".tmp") != std::string::npos) out.diagnostics.push_back("ORPHAN_TEMP:" + n);
        else if (n.rfind("gen-", 0) == 0 && n.size() >= 4 && n.substr(n.size() - 4) == ".wms") {
            if (!referenced.count(n)) out.diagnostics.push_back("ORPHAN_GENERATION:" + n);
        }
    }
    (void)zone_dir;
}

void InspectLocked(const std::string& zone_dir, const std::string& expected_world,
                   const std::string& expected_zone, Inspected& out) {
    out = Inspected{};
    std::vector<std::string> names;
    std::string enum_code, enum_detail;
    if (!ScanZoneFilesTyped(zone_dir, names, enum_code, enum_detail)) {
        out.kind = RecoveryKind::IO_ERROR;
        out.code = "IO_ERROR";
        out.detail = IoCause(enum_code, enum_detail);
        out.diagnostics.push_back("IO_ERROR:" + out.detail);
        return;
    }
    const std::string head_path = JoinUtf8(zone_dir, "HEAD");
    const std::string prev_path = JoinUtf8(zone_dir, "HEAD.prev");
    ReadFileResult hr = ReadFileBoundedTyped(head_path, 1024u * 1024u, "HEAD");
    bool head_present = false, head_oversize = false, head_absent = false;
    std::string head_bytes, head_read_code, head_read_detail;
    if (hr.status == ReadStatus::IoError) {
        out.head_exists = true;
        out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
        out.detail = IoCause(hr.code, hr.detail);
        out.diagnostics.push_back("HEAD_IO_ERROR:" + out.detail);
        return;
    } else if (hr.status == ReadStatus::Present) {
        head_present = true; out.head_exists = true; head_bytes = hr.bytes;
    } else if (hr.status == ReadStatus::Oversize) {
        head_present = true; out.head_exists = true; head_oversize = true;
        head_read_code = hr.code; head_read_detail = hr.detail;
    } else {
        head_absent = true; out.head_exists = false;
    }

    // Parse HEAD.prev as candidate evidence if present; foreign namespace prev is never a rollback candidate.
    ReadFileResult pr = ReadFileBoundedTyped(prev_path, 1024u * 1024u, "HEAD.prev");
    bool any_prev = false;
    if (pr.status == ReadStatus::IoError) {
        out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
        out.detail = IoCause(pr.code, pr.detail);
        out.diagnostics.push_back("HEAD_PREV_IO_ERROR:" + out.detail);
        return;
    }
    if (pr.status == ReadStatus::Present) {
        any_prev = true;
        HeadData prev_head; std::string hcode, hdetail;
        if (ParseHeadBytes(pr.bytes, prev_head, hcode, hdetail)) {
            std::string why;
            bool ns_ok = NamespaceMatchesMeta(prev_head.current, expected_world, expected_zone, why);
            if (ns_ok && prev_head.has_backup && !NamespaceMatchesMeta(prev_head.backup, expected_world, expected_zone, why)) ns_ok = false;
            if (!ns_ok) {
                out.diagnostics.push_back("FOREIGN_NAMESPACE_HEAD_PREV:" + why);
            } else {
                out.head_prev = prev_head;
                out.head_prev_valid = true;
                GenValidationResult gv = ValidateGenerationFile(zone_dir, out.head_prev.current, "GENERATION");
                if (gv.status == GenStatus::Valid) {
                    out.prev_current_valid = true; out.prev_env = std::move(gv.env);
                } else if (gv.status == GenStatus::IoError) {
                    out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
                    out.detail = IoCause(gv.code, gv.detail);
                    out.diagnostics.push_back("HEAD_PREV_GENERATION_IO_ERROR:" + out.detail);
                    return;
                }
            }
        } else if (hcode == "HEAD_TOO_LARGE") {
            out.diagnostics.push_back("HEAD_PREV_TOO_LARGE");
        }
    } else if (pr.status == ReadStatus::Oversize) {
        any_prev = true;
        out.diagnostics.push_back("HEAD_PREV_TOO_LARGE");
    }

    if (head_present) {
        std::string hcode, hdetail;
        bool head_parse_ok = false;
        if (!head_oversize) {
            if (ParseHeadBytes(head_bytes, out.head, hcode, hdetail)) head_parse_ok = true;
        } else { hcode = "HEAD_TOO_LARGE"; hdetail = head_read_detail; }
        if (head_parse_ok) {
            std::string ns_why;
            if (!NamespaceMatchesMeta(out.head.current, expected_world, expected_zone, ns_why)) {
                out.kind = RecoveryKind::NAMESPACE_MISMATCH; out.code = "NAMESPACE_MISMATCH";
                out.detail = "committed HEAD namespace differs from store namespace: " + ns_why;
                out.diagnostics.push_back("FOREIGN_NAMESPACE_HEAD:" + ns_why);
                AddGenerationDiagnostics(zone_dir, out, names);
                return;
            }
            if (out.head.has_backup && !NamespaceMatchesMeta(out.head.backup, expected_world, expected_zone, ns_why)) {
                out.kind = RecoveryKind::NAMESPACE_MISMATCH; out.code = "MIXED_NAMESPACE_HEAD";
                out.detail = "committed HEAD backup namespace differs from store namespace: " + ns_why;
                out.diagnostics.push_back("MIXED_NAMESPACE_HEAD:" + ns_why);
                AddGenerationDiagnostics(zone_dir, out, names);
                return;
            }
            out.head_valid = true;
            GenValidationResult cv = ValidateGenerationFile(zone_dir, out.head.current, "CURRENT");
            if (cv.status == GenStatus::Valid) {
                out.current_valid = true; out.current_env = std::move(cv.env);
            } else if (cv.status == GenStatus::IoError) {
                out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
                out.detail = IoCause(cv.code, cv.detail);
                out.diagnostics.push_back("CURRENT_IO_ERROR:" + out.detail);
                return;
            } else {
                out.current_error = cv.code + ":" + cv.detail;
            }
            if (out.head.has_backup) {
                GenValidationResult bv = ValidateGenerationFile(zone_dir, out.head.backup, "BACKUP");
                if (bv.status == GenStatus::Valid) {
                    out.backup_valid = true; out.backup_meta = out.head.backup; out.backup_env = std::move(bv.env);
                } else if (bv.status == GenStatus::IoError) {
                    out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
                    out.detail = IoCause(bv.code, bv.detail);
                    out.diagnostics.push_back("BACKUP_IO_ERROR:" + out.detail);
                    return;
                } else {
                    out.backup_corrupt = true; out.backup_error = bv.code + ":" + bv.detail;
                    out.diagnostics.push_back("BACKUP_CORRUPT:" + out.head.backup.generation_file + ":" + bv.code);
                }
            }
            if (out.current_valid) {
                if (!out.head.has_backup && out.head.current.revision >= 2) {
                    out.kind = RecoveryKind::REPAIR_REQUIRED; out.code = "BACKUP_MISSING_FOR_REVISION";
                    out.detail = "revision >= 2 requires at least one verified LKG backup";
                } else if (out.head.has_backup && !out.backup_valid) {
                    out.kind = RecoveryKind::DEGRADED_BACKUP_CORRUPT; out.code = "COMMITTED_OK_BACKUP_CORRUPT";
                    out.detail = out.backup_error;
                } else {
                    out.kind = RecoveryKind::COMMITTED_OK; out.code = "COMMITTED_OK"; out.detail = "current verified";
                }
            } else {
                out.kind = RecoveryKind::REPAIR_REQUIRED;
                if (out.head.has_backup && out.backup_valid) {
                    out.code = "CURRENT_CORRUPT"; out.detail = out.current_error;
                } else if (out.head.has_backup && out.backup_corrupt) {
                    out.code = "CURRENT_AND_BACKUP_CORRUPT"; out.detail = out.current_error + "; backup=" + out.backup_error;
                } else {
                    out.code = "CURRENT_CORRUPT_NO_BACKUP"; out.detail = out.current_error;
                }
            }
        } else {
            // HEAD exists but is corrupt/unparseable/oversize (present data, not IO absence).
            out.diagnostics.push_back("HEAD_CORRUPT:" + hcode);
            if (out.head_prev_valid && out.prev_current_valid) {
                out.kind = RecoveryKind::ROLLBACK_DETECTED; out.code = "HEAD_CORRUPT_PREV_VALID";
                out.detail = (head_oversize ? std::string("HEAD too large (>1 MiB); ") : std::string("HEAD corrupt; ")) +
                             "previous metadata candidate exists; explicit REPAIR required";
            } else {
                out.kind = RecoveryKind::REPAIR_REQUIRED; out.code = "HEAD_CORRUPT";
                out.detail = (head_oversize ? std::string("HEAD_TOO_LARGE:") + head_read_detail : hcode + ":" + hdetail);
            }
        }
    } else if (head_absent) {
        // HEAD absent in verified accessible namespace: distinguish genuine bootstrap from evidence.
        bool any_gen = false;
        for (const auto& n : names) if (n.rfind("gen-", 0) == 0 && n.size() >= 4 && n.substr(n.size() - 4) == ".wms") any_gen = true;
        if (!any_gen && !any_prev) {
            out.kind = RecoveryKind::BOOTSTRAP; out.code = "BOOTSTRAP"; out.detail = "no committed metadata/generation files";
        } else {
            out.kind = RecoveryKind::REPAIR_REQUIRED;
            if (out.head_prev_valid && out.prev_current_valid) {
                out.code = "METADATA_MISSING_PREV_VALID";
                out.detail = "HEAD missing while generation/metadata evidence exists; explicit repair required";
            } else {
                out.code = "METADATA_MISSING";
                out.detail = "HEAD missing while generation files exist; last acknowledged revision unknown";
            }
        }
    }
    AddGenerationDiagnostics(zone_dir, out, names);
}

void FillOpenFromInspected(const Inspected& ins, OpenResult& r) {
    r = OpenResult{};
    r.kind = ins.kind; r.code = ins.code; r.detail = ins.detail;
    r.diagnostics = ins.diagnostics;
    r.repair_required = (ins.kind == RecoveryKind::REPAIR_REQUIRED || ins.kind == RecoveryKind::ROLLBACK_DETECTED);
    r.rollback_detected = (ins.kind == RecoveryKind::ROLLBACK_DETECTED);
    if (ins.current_valid && (ins.kind == RecoveryKind::COMMITTED_OK || ins.kind == RecoveryKind::DEGRADED_BACKUP_CORRUPT)) {
        r.has_current = true; r.current = ins.head.current;
    }
    if (ins.backup_valid) { r.has_backup = true; r.backup = ins.backup_meta; }
    r.backup_corrupt = ins.backup_corrupt;
    if (ins.kind == RecoveryKind::ROLLBACK_DETECTED && ins.head_prev_valid && ins.prev_current_valid) {
        r.has_rollback_candidate = true; r.rollback_candidate = ins.head_prev.current;
    } else if (ins.kind == RecoveryKind::REPAIR_REQUIRED && !ins.current_valid && ins.backup_valid) {
        r.has_rollback_candidate = true; r.rollback_candidate = ins.backup_meta;
    }
}

bool EnvelopeCarriesTombstones(const ParsedEnvelope& new_env, const std::vector<std::string>& prior,
                               std::string& missing_id) {
    const JValue& bodies = *new_env.doc.Find("payload")->Find("bodies");
    for (const std::string& id : prior) {
        bool found = false;
        for (const auto& b : bodies.arr) {
            if (b.Find("body_id")->str == id) {
                found = (b.Find("role")->str == "Tombstone");
                break;
            }
        }
        if (!found) { missing_id = id; return false; }
    }
    return true;
}

HeadData BuildNewHead(const GenerationMeta& current, bool has_backup, const GenerationMeta& backup) {
    HeadData hd; hd.current = current; hd.has_backup = has_backup; if (has_backup) hd.backup = backup; return hd;
}

// Write bytes to a new temp/metadata file with fault points, flush/verify/rename callbacks.
struct StageResult { bool ok = false; std::string code; std::string detail; };

StageResult WriteTempFlushVerify(const std::string& path, const std::string& bytes, FaultInjector& inj,
                                 const char* p_during_write, const char* p_after_write_before_flush,
                                 const char* p_flush_failed, const char* p_after_flush_before_verify,
                                 const char* p_verify_failed) {
    StageResult r;
    HANDLE h = INVALID_HANDLE_VALUE;
    std::string c, d;
    if (!CreateNewFile(path, h, c, d)) { r.code = c; r.detail = d; return r; }
    if (inj.IsCrash(p_during_write)) {
        if (!bytes.empty()) { DWORD w = 0; WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size() / 2), &w, nullptr); }
        TerminateProcess(GetCurrentProcess(), 86);
    }
    std::string m = inj.FailAt(p_during_write);
    if (!m.empty()) {
        if (m == "SHORT_WRITE") {
            DWORD w = 0; WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size() / 2), &w, nullptr); CloseHandle(h);
            r.code = "SHORT_WRITE"; r.detail = "injected short write"; return r;
        }
        if (m == "DISK_FULL") { CloseHandle(h); r.code = "DISK_FULL"; r.detail = "injected disk full"; return r; }
        CloseHandle(h); r.code = "WRITE_FAILED"; r.detail = "injected fail at " + std::string(p_during_write); return r;
    }
    if (!WriteBytesAll(h, bytes.data(), bytes.size(), c, d)) { CloseHandle(h); r.code = c; r.detail = d; return r; }
    if (inj.IsCrash(p_after_write_before_flush)) { TerminateProcess(GetCurrentProcess(), 86); }
    m = inj.FailAt(p_after_write_before_flush);
    if (!m.empty()) { CloseHandle(h); r.code = "WRITE_FAILED"; r.detail = "injected fail at " + std::string(p_after_write_before_flush); return r; }
    m = inj.FailAt(p_flush_failed);
    if (!m.empty() || m == "FLUSH_FAIL") { CloseHandle(h); r.code = "FLUSH_FAILED"; r.detail = "injected flush failure"; return r; }
    if (inj.IsCrash(p_flush_failed)) { TerminateProcess(GetCurrentProcess(), 86); }
    if (!FlushHandle(h, c, d)) { CloseHandle(h); r.code = c; r.detail = d; return r; }
    CloseHandle(h);
    if (inj.IsCrash(p_after_flush_before_verify)) { TerminateProcess(GetCurrentProcess(), 86); }
    m = inj.FailAt(p_after_flush_before_verify);
    if (!m.empty()) { r.code = "WRITE_FAILED"; r.detail = "injected fail at " + std::string(p_after_flush_before_verify); return r; }
    m = inj.FailAt(p_verify_failed);
    if (!m.empty() || m == "VERIFY_FAIL") { r.code = "TEMP_VERIFY_FAILED"; r.detail = "injected verify failure"; return r; }
    if (inj.IsCrash(p_verify_failed)) { TerminateProcess(GetCurrentProcess(), 86); }
    ReadFileResult rr = ReadFileBoundedTyped(path, kReadHardLimitBytes, "READBACK");
    if (rr.status != ReadStatus::Present || rr.bytes != bytes) {
        r.code = "TEMP_VERIFY_FAILED";
        r.detail = (rr.status == ReadStatus::Present) ? "read-back mismatch after flush"
                                                       : ("read-back " + IoCause(rr.code, rr.detail));
        return r;
    }
    r.ok = true; return r;
}

} // namespace

DurableStore::DurableStore(std::string root_utf8, std::string world_id, std::string zone_id,
                           FaultPlan faults, int lock_wait_ms)
    : root_(std::move(root_utf8)), world_id_(std::move(world_id)), zone_id_(std::move(zone_id)),
      faults_(std::move(faults)), lock_wait_ms_(lock_wait_ms) {
    zone_dir_ = JoinUtf8(JoinUtf8(root_, world_id_), zone_id_);
}

static ReceiptVerifyResult VerifyReceiptFromInspected(const std::string& world_id, const std::string& zone_id,
                                                     const Receipt& receipt, int64_t provider_current_fence,
                                                     const Inspected& ins) {
    ReceiptVerifyResult out;
    auto fail = [&](const std::string& code, const std::string& detail) {
        out.ok = false; out.code = code; out.detail = detail; return out;
    };
    if (!IsSafeStorageId(world_id, 64) || !IsSafeStorageId(zone_id, 64))
        return fail("INVALID_STORAGE_NAMESPACE", "storage namespace identifier invalid");
    if (receipt.world_id != world_id || receipt.zone_id != zone_id || receipt.identity_namespace != kIdentityNamespace)
        return fail("RECEIPT_MISMATCH", "receipt namespace does not match store namespace");
    if (ins.kind == RecoveryKind::IO_ERROR) return fail("IO_ERROR", ins.detail.empty() ? ins.code : ins.detail);
    if (ins.kind == RecoveryKind::NAMESPACE_MISMATCH) return fail("NAMESPACE_MISMATCH", ins.detail);
    if (ins.kind != RecoveryKind::COMMITTED_OK)
        return fail("STORAGE_NOT_HEALTHY:" + ins.code, ins.detail);
    const GenerationMeta& cur = ins.head.current;
    out.has_committed = true; out.committed = cur;
    if (receipt.revision < cur.revision)
        return fail("STALE_RECEIPT", "receipt revision older than committed head");
    if (receipt.kind != kReceiptKind || receipt.receipt_id != "rcpt-" + cur.transaction_id)
        return fail("RECEIPT_MISMATCH", "receipt kind/id mismatch");
    auto mismatch = [&](const std::string& field) { return fail("RECEIPT_MISMATCH", "receipt field mismatch: " + field); };
    if (receipt.world_id != cur.world_id) return mismatch("world_id");
    if (receipt.zone_id != cur.zone_id) return mismatch("zone_id");
    if (receipt.identity_namespace != cur.identity_namespace) return mismatch("identity_namespace");
    if (receipt.epoch != cur.epoch) return mismatch("epoch");
    if (receipt.provider_type != cur.provider_type) return mismatch("provider_type");
    if (receipt.provider_version != cur.provider_version) return mismatch("provider_version");
    if (receipt.payload_schema_version != cur.payload_schema_version) return mismatch("payload_schema_version");
    if (receipt.transaction_id != cur.transaction_id) return mismatch("transaction_id");
    if (receipt.base_revision != cur.base_revision) return mismatch("base_revision");
    if (receipt.revision != cur.revision) return mismatch("revision");
    if (receipt.snapshot_fence != cur.snapshot_fence) return mismatch("snapshot_fence");
    if (receipt.checksum_sha256 != cur.checksum_sha256) return mismatch("checksum_sha256");
    if (receipt.generation_id != cur.generation_id) return mismatch("generation_id");
    if (receipt.generation_file != cur.generation_file) return mismatch("generation_file");
    if (receipt.canonical_bytes != cur.canonical_bytes) return mismatch("canonical_bytes");
    if (receipt.durability_level != cur.durability_level) return mismatch("durability_level");
    if (provider_current_fence >= 0 && receipt.snapshot_fence != provider_current_fence)
        return fail("STALE_PROVIDER_FENCE", "provider fence advanced beyond receipt snapshot_fence");
    out.ok = true; out.code = "HANDOFF_PREREQUISITE_OK";
    out.detail = "storage-side receipt verified against committed HEAD/current; NOT eviction permission; 01C must perform atomic authority handoff/detach under one synchronized boundary";
    return out;
}

OpenResult DurableStore::Open() {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    OpenResult out;
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, true, zone_dir_, pc, pd)) {
        out.kind = (pc == "NAMESPACE_MISMATCH" || pc == "MIXED_NAMESPACE_HEAD") ? RecoveryKind::NAMESPACE_MISMATCH : RecoveryKind::IO_ERROR;
        out.code = pc; out.detail = pd; return out;
    }
    ZoneLock lock;
    std::string lc, ld;
    if (!lock.Acquire(zone_dir_, lock_wait_ms_, lc, ld)) {
        out.kind = (lc == "LOCK_BUSY") ? RecoveryKind::LOCK_BUSY : RecoveryKind::IO_ERROR;
        out.code = (lc == "LOCK_BUSY") ? lc : "IO_ERROR";
        out.detail = (lc == "LOCK_BUSY") ? ld : IoCause(lc, ld);
        return out;
    }
    Inspected ins;
    InspectLocked(zone_dir_, world_id_, zone_id_, ins);
    FillOpenFromInspected(ins, out);
    return out;
}

CommitResult DurableStore::Commit(const std::string& raw_envelope, int64_t provider_current_fence) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    CommitResult cr;
    auto fail = [&](const std::string& status, const std::string& detail, bool has_cur = false, const GenerationMeta& cur = GenerationMeta{}) {
        cr.committed = false; cr.idempotent = false; cr.has_receipt = false;
        cr.status = status; cr.code = status; cr.detail = detail;
        cr.has_current = has_cur; if (has_cur) cr.current = cur;
        return cr;
    };
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64))
        return fail("INVALID_STORAGE_NAMESPACE", "storage namespace identifier invalid");
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw))
            return fail("INVALID_STORAGE_ROOT", "root must be an absolute local drive path");
    }

    ParsedEnvelope env;
    ValidationResult vr;
    EnvelopeValidationContext ctx;
    ctx.provider_current_fence = provider_current_fence;
    ctx.expected_world_id = world_id_;
    ctx.expected_zone_id = zone_id_;
    ctx.expected_namespace = kIdentityNamespace;
    if (!ParseAndValidateEnvelope(raw_envelope, env, vr, ctx))
        return fail(vr.code, vr.detail);

    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, true, zone_dir_, pc, pd))
        return fail(pc, pd);
    ZoneLock lock;
    std::string lc, ld;
    if (!lock.Acquire(zone_dir_, lock_wait_ms_, lc, ld)) {
        if (lc == "LOCK_BUSY") return fail(lc, ld);
        return fail("IO_ERROR", IoCause(lc, ld));
    }
    Inspected ins;
    InspectLocked(zone_dir_, world_id_, zone_id_, ins);
    cr.diagnostics = ins.diagnostics;

    GenerationMeta backup_meta;
    bool has_backup = false;
    bool repair = false;
    bool lost_head_unknown = false;
    int64_t prev_epoch = -1, prev_rev = -1;
    std::string prev_gen;
    bool preserve_head_to_prev = false;
    bool preserve_head_to_evidence = false;

    const EnvelopeMeta& em = env.meta;
    switch (ins.kind) {
        case RecoveryKind::BOOTSTRAP: {
            if (em.transaction_kind != "GENESIS" || em.base_revision != 0 || em.revision != 1)
                return fail("INVALID_BOOTSTRAP_TRANSACTION", "bootstrap requires GENESIS base=0 revision=1");
            break;
        }
        case RecoveryKind::COMMITTED_OK:
        case RecoveryKind::DEGRADED_BACKUP_CORRUPT: {
            const GenerationMeta& cur = ins.head.current;
            const ParsedEnvelope& cenv = ins.current_env;
            if (em.transaction_id == cur.transaction_id) {
                bool same = em.checksum_sha256 == cur.checksum_sha256 && em.revision == cur.revision &&
                            em.base_revision == cur.base_revision && em.epoch == cur.epoch &&
                            em.snapshot_fence == cur.snapshot_fence && em.world_id == cur.world_id &&
                            em.zone_id == cur.zone_id && em.identity_namespace == cur.identity_namespace &&
                            em.provider_type == cur.provider_type && em.provider_version == cur.provider_version &&
                            em.payload_schema_version == cur.payload_schema_version &&
                            env.canonical_complete == cenv.canonical_complete;
                if (!same) return fail("CONFLICT_TX_ID", "same transaction_id with different payload/metadata", true, cur);
                cr.idempotent = true; cr.committed = false;
                cr.has_current = true; cr.current = cur;
                if (ins.kind == RecoveryKind::DEGRADED_BACKUP_CORRUPT) {
                    // LOW-5/R1: exact durable retry is acknowledged as idempotent, but
                    // no receipt is issued while the backup prerequisite is corrupt
                    // (VerifyReceipt refuses this state; issuance and verification agree).
                    cr.has_receipt = false;
                    cr.status = "UNCHANGED_IDEMPOTENT";
                    cr.code = "RECEIPT_INELIGIBLE_BACKUP_CORRUPT";
                    cr.detail = "already committed exact transaction; receipt ineligible while backup is corrupt";
                    return cr;
                }
                cr.has_receipt = true; cr.receipt = MakeReceipt(cur);
                cr.status = "UNCHANGED_IDEMPOTENT"; cr.code = "UNCHANGED_IDEMPOTENT"; cr.detail = "already committed exact transaction";
                return cr;
            }
            if (ins.backup_valid && em.transaction_id == ins.backup_meta.transaction_id)
                return fail("CONFLICT_TX_ID", "transaction_id reuses an older backup transaction", true, cur);
            if (em.epoch < cur.epoch) return fail("EPOCH_REGRESSION", "epoch decreased", true, cur);
            if (em.epoch == cur.epoch) {
                if (em.transaction_kind == "GENESIS") return fail("GENESIS_ALREADY_COMMITTED", "store already committed", true, cur);
                if (em.transaction_kind == "MIGRATION") return fail("INVALID_EPOCH_TRANSITION", "MIGRATION requires new epoch", true, cur);
                if (em.base_revision != cur.revision) {
                    if (em.revision <= cur.revision) return fail("STALE_REVISION", "revision is not newer than committed head", true, cur);
                    return fail("BASE_REVISION_MISMATCH", "base_revision does not match committed head", true, cur);
                }
                if (em.revision != cur.revision + 1) return fail("NON_CONSECUTIVE_REVISION", "revision must be base+1", true, cur);
                std::string missing;
                if (!EnvelopeCarriesTombstones(env, cenv.tombstone_ids, missing))
                    return fail("RESURRECTION_BLOCKED", "committed tombstone missing/non-tombstone in new payload: " + missing, true, cur);
                prev_epoch = cur.epoch; prev_rev = cur.revision; prev_gen = cur.generation_id;
                preserve_head_to_prev = true;
            } else { // em.epoch > cur.epoch
                if (em.transaction_kind != "MIGRATION" && em.transaction_kind != "REPAIR")
                    return fail("INVALID_EPOCH_TRANSITION", "epoch change requires MIGRATION or REPAIR", true, cur);
                if (em.base_revision != 0 || em.revision != 1)
                    return fail("INVALID_EPOCH_TRANSITION", "new epoch requires base_revision=0 revision=1", true, cur);
                std::string missing;
                if (!EnvelopeCarriesTombstones(env, cenv.tombstone_ids, missing))
                    return fail("RESURRECTION_BLOCKED", "tombstone missing/non-tombstone across epoch transition: " + missing, true, cur);
                repair = (em.transaction_kind == "REPAIR");
                prev_epoch = cur.epoch; prev_rev = cur.revision; prev_gen = cur.generation_id;
                preserve_head_to_prev = true;
            }
            backup_meta = cur; has_backup = true;
            break;
        }
        case RecoveryKind::REPAIR_REQUIRED: {
            if (ins.head_valid && !ins.current_valid && ins.backup_valid) {
                if (em.transaction_kind != "REPAIR")
                    return fail("REPAIR_REQUIRED", "store requires explicit REPAIR transaction (" + ins.code + ")", false);
                const GenerationMeta& hcur = ins.head.current;
                if (em.epoch < hcur.epoch) return fail("EPOCH_REGRESSION", "epoch decreased during repair");
                if (em.epoch == hcur.epoch) {
                    if (em.base_revision != hcur.revision || em.revision != hcur.revision + 1)
                        return fail("REPAIR_BASE_REVISION_MISMATCH", "repair requires base=known head revision, revision=base+1");
                } else {
                    if (em.base_revision != 0 || em.revision != 1)
                        return fail("INVALID_EPOCH_TRANSITION", "repair in new epoch requires base=0 revision=1");
                }
                std::string missing;
                if (!EnvelopeCarriesTombstones(env, ins.backup_env.tombstone_ids, missing))
                    return fail("RESURRECTION_BLOCKED", "repair payload missing tombstone: " + missing);
                repair = true; lost_head_unknown = false;
                prev_epoch = hcur.epoch; prev_rev = hcur.revision; prev_gen = hcur.generation_id;
                backup_meta = ins.backup_meta; has_backup = true;
                preserve_head_to_evidence = true;
                break;
            }
            return fail("REPAIR_REQUIRED", "store cannot be repaired safely without a verified reference LKG: " + ins.code + " " + ins.detail, false);
        }
        case RecoveryKind::ROLLBACK_DETECTED: {
            if (em.transaction_kind != "REPAIR")
                return fail("ROLLBACK_DETECTED", "lost/corrupt HEAD requires explicit REPAIR transaction");
            if (!ins.head_prev_valid || !ins.prev_current_valid)
                return fail("REPAIR_REQUIRED", "no valid previous metadata/generation candidate");
            const GenerationMeta& prev_cur = ins.head_prev.current;
            if (em.epoch <= prev_cur.epoch)
                return fail("INVALID_EPOCH_TRANSITION", "repair after lost HEAD requires new epoch > previous epoch");
            if (em.base_revision != 0 || em.revision != 1)
                return fail("INVALID_EPOCH_TRANSITION", "repair after lost HEAD requires base=0 revision=1 in new epoch");
            std::string missing;
            if (!EnvelopeCarriesTombstones(env, ins.prev_env.tombstone_ids, missing))
                return fail("RESURRECTION_BLOCKED", "repair payload missing previous tombstone: " + missing);
            repair = true; lost_head_unknown = true;
            prev_epoch = prev_cur.epoch; prev_rev = prev_cur.revision; prev_gen = prev_cur.generation_id;
            backup_meta = prev_cur; has_backup = true;
            preserve_head_to_evidence = true;
            break;
        }
        case RecoveryKind::NAMESPACE_MISMATCH:
            return fail("NAMESPACE_MISMATCH", ins.detail);
        case RecoveryKind::IO_ERROR:
            return fail("IO_ERROR", ins.detail.empty() ? ins.code : ins.detail);
        case RecoveryKind::LOCK_BUSY:
            return fail("LOCK_BUSY", ins.detail);
        default:
            return fail("REPAIR_REQUIRED", "store state cannot accept commit: " + ins.code + " " + ins.detail);
    }

    GenerationMeta nm = MetaFromEnvelope(env);
    nm.repair = repair; nm.lost_head_unknown = lost_head_unknown;
    nm.previous_epoch = prev_epoch; nm.previous_revision = prev_rev; nm.previous_generation_id = prev_gen;

    HeadData new_head = BuildNewHead(nm, has_backup, backup_meta);
    std::string head_bytes;
    SerializeHead(new_head, head_bytes);
    // Sanity check metadata parses before touching disk.
    {
        HeadData check; std::string hc, hd;
        if (!ParseHeadBytes(head_bytes, check, hc, hd))
            return fail("METADATA_BUILD_FAILED", hc + ":" + hd);
    }

    FaultInjector inj{faults_};
    auto fail_io = [&](const std::string& status, const std::string& detail) {
        CommitResult r;
        r.committed = false; r.idempotent = false; r.has_receipt = false;
        r.status = status; r.code = status; r.detail = detail; r.diagnostics = ins.diagnostics;
        if (ins.current_valid) { r.has_current = true; r.current = ins.head.current; }
        return r;
    };

    inj.CrashIf(P_BEFORE_TEMP_WRITE);
    {
        std::string m = inj.FailAt(P_BEFORE_TEMP_WRITE);
        if (!m.empty()) return fail_io("FAULT_BEFORE_TEMP_WRITE", m);
    }

    std::string nonce = MakeNonce();
    std::string gen_path = JoinUtf8(zone_dir_, nm.generation_file);
    std::string temp_path = JoinUtf8(zone_dir_, nm.generation_file + ".tmp-" + nonce);
    {
        StageResult sr = WriteTempFlushVerify(temp_path, env.canonical_complete, inj,
                                              P_DURING_TEMP_WRITE, P_AFTER_TEMP_WRITE_BEFORE_FLUSH,
                                              P_TEMP_FLUSH_FAILED, P_AFTER_TEMP_FLUSH_BEFORE_VERIFY, P_TEMP_VERIFY_FAILED);
        if (!sr.ok) return fail_io(sr.code == "WRITE_FAILED" && sr.detail.find(P_DURING_TEMP_WRITE) != std::string::npos ? "TEMP_WRITE_FAILED" : sr.code, sr.detail);
    }
    inj.CrashIf(P_AFTER_TEMP_VERIFY_BEFORE_GEN_PUBLISH);
    {
        std::string m = inj.FailAt(P_AFTER_TEMP_VERIFY_BEFORE_GEN_PUBLISH);
        if (!m.empty()) return fail_io("FAULT_AFTER_TEMP_VERIFY_BEFORE_GEN_PUBLISH", m);
    }
    if (inj.IsCrash(P_GEN_PUBLISH_FAILED)) TerminateProcess(GetCurrentProcess(), 86);
    {
        std::string m = inj.FailAt(P_GEN_PUBLISH_FAILED);
        if (!m.empty()) return fail_io("GEN_PUBLISH_FAILED", m);
    }
    std::string rpc, rpd;
    if (!PublishNewFileUtf8(temp_path, gen_path, rpc, rpd))
        return fail_io("GEN_PUBLISH_FAILED", rpc + ":" + rpd);
    FlushDirectoryBestEffort(zone_dir_);
    inj.CrashIf(P_AFTER_GEN_PUBLISH_BEFORE_HEAD_STAGE);
    {
        std::string m = inj.FailAt(P_AFTER_GEN_PUBLISH_BEFORE_HEAD_STAGE);
        if (!m.empty()) return fail_io("FAULT_AFTER_GEN_PUBLISH_BEFORE_HEAD_STAGE", m);
    }

    // Evidence preservation for repair/rollback or normal HEAD.prev staging.
    if (preserve_head_to_evidence) {
        std::string evidence_dir = JoinUtf8(zone_dir_, "evidence");
        std::string de; if (!EnsureDirectory(evidence_dir, de)) return fail_io("EVIDENCE_DIR_FAILED", de);
        std::string head_path = JoinUtf8(zone_dir_, "HEAD");
        bool truncated = false;
        ReadFileResult er = ReadPrefixBoundedTyped(head_path, 1024u * 1024u, truncated);
        if (er.status == ReadStatus::IoError)
            return fail_io("EVIDENCE_READ_FAILED", IoCause(er.code, er.detail));
        if (er.status == ReadStatus::Present) {
            std::string old_bytes = er.bytes;
            if (truncated) {
                // Preserve evidence boundedly for oversized HEAD (MEDIUM-1/LOW-1).
                bool tr2 = false;
                ReadFileResult prefix = ReadPrefixBoundedTyped(head_path, 64u * 1024u, tr2);
                if (prefix.status != ReadStatus::Present)
                    return fail_io("EVIDENCE_READ_FAILED", IoCause(prefix.code, prefix.detail));
                old_bytes = prefix.bytes;
            }
            std::string rc, rd;
            std::string ev_name = std::string(lost_head_unknown ? "HEAD.corrupt-" : "HEAD.before-repair-") + nonce +
                                  (truncated ? ".json.partial" : ".json");
            std::string ev_path = JoinUtf8(evidence_dir, ev_name);
            HANDLE h = INVALID_HANDLE_VALUE;
            if (!CreateNewFile(ev_path, h, rc, rd)) return fail_io("EVIDENCE_WRITE_FAILED", rc + ":" + rd);
            if (inj.IsCrash(P_DURING_HEAD_PREV_WRITE)) { TerminateProcess(GetCurrentProcess(), 86); }
            std::string m = inj.FailAt(P_DURING_HEAD_PREV_WRITE);
            if (!m.empty()) { CloseHandle(h); return fail_io("EVIDENCE_WRITE_FAILED", m); }
            if (!WriteBytesAll(h, old_bytes.data(), old_bytes.size(), rc, rd)) { CloseHandle(h); return fail_io("EVIDENCE_WRITE_FAILED", rc + ":" + rd); }
            if (!FlushHandle(h, rc, rd)) { CloseHandle(h); return fail_io("EVIDENCE_FLUSH_FAILED", rc + ":" + rd); }
            CloseHandle(h);
            cr.diagnostics.push_back("EVIDENCE_PRESERVED:" + ev_name + (truncated ? ":TRUNCATED" : ""));
        }
    }
    if (preserve_head_to_prev) {
        std::string head_path = JoinUtf8(zone_dir_, "HEAD");
        std::string old_bytes, rc, rd;
        ReadFileResult hrp = ReadFileBoundedTyped(head_path, 1024u * 1024u, "HEAD");
        if (hrp.status == ReadStatus::IoError) return fail_io("HEAD_PREV_READ_FAILED", IoCause(hrp.code, hrp.detail));
        if (hrp.status == ReadStatus::Present) {
            old_bytes = hrp.bytes;
            std::string prev_temp = JoinUtf8(zone_dir_, "HEAD.prev.tmp-" + nonce);
            std::string prev_path = JoinUtf8(zone_dir_, "HEAD.prev");
            StageResult sr = WriteTempFlushVerify(prev_temp, old_bytes, inj,
                                                  P_DURING_HEAD_PREV_WRITE, P_DURING_HEAD_PREV_WRITE,
                                                  P_DURING_HEAD_PREV_WRITE, P_DURING_HEAD_PREV_WRITE, P_DURING_HEAD_PREV_WRITE);
            if (!sr.ok) return fail_io("HEAD_PREV_WRITE_FAILED", sr.code + ":" + sr.detail);
            if (!ReplaceFileUtf8(prev_temp, prev_path, pc, pd)) return fail_io("HEAD_PREV_PUBLISH_FAILED", pc + ":" + pd);
            FlushDirectoryBestEffort(zone_dir_);
        }
        inj.CrashIf(P_AFTER_HEAD_PREV_BEFORE_HEAD_WRITE);
        {
            std::string m = inj.FailAt(P_AFTER_HEAD_PREV_BEFORE_HEAD_WRITE);
            if (!m.empty()) return fail_io("FAULT_AFTER_HEAD_PREV_BEFORE_HEAD_WRITE", m);
        }
    }

    std::string head_temp = JoinUtf8(zone_dir_, "HEAD.tmp-" + nonce);
    {
        StageResult sr = WriteTempFlushVerify(head_temp, head_bytes, inj,
                                              P_DURING_HEAD_TEMP_WRITE, P_AFTER_HEAD_TEMP_WRITE_BEFORE_FLUSH,
                                              P_HEAD_FLUSH_FAILED, P_AFTER_HEAD_TEMP_FLUSH_BEFORE_VERIFY, P_HEAD_VERIFY_FAILED);
        if (!sr.ok) return fail_io(sr.code == "WRITE_FAILED" && sr.detail.find(P_DURING_HEAD_TEMP_WRITE) != std::string::npos ? "HEAD_TEMP_WRITE_FAILED" : sr.code, sr.detail);
    }
    inj.CrashIf(P_BEFORE_HEAD_PUBLISH);
    {
        std::string m = inj.FailAt(P_BEFORE_HEAD_PUBLISH);
        if (!m.empty()) return fail_io("HEAD_PUBLISH_FAILED", m);
    }
    std::string head_path = JoinUtf8(zone_dir_, "HEAD");
    if (!ReplaceFileUtf8(head_temp, head_path, pc, pd))
        return fail_io("HEAD_PUBLISH_FAILED", pc + ":" + pd);
    // DCP linearization point: HEAD atomically replaced after all referenced temp/gen files flushed+verified.
    FlushDirectoryBestEffort(zone_dir_);

    inj.CrashIf(P_AFTER_HEAD_PUBLISH_BEFORE_READBACK);
    {
        std::string m = inj.FailAt(P_AFTER_HEAD_PUBLISH_BEFORE_READBACK);
        if (!m.empty()) return fail_io("READBACK_FAILED", "injected fail at " + std::string(P_AFTER_HEAD_PUBLISH_BEFORE_READBACK));
    }
    inj.CrashIf(P_READBACK_VERIFY_FAILED);
    {
        std::string m = inj.FailAt(P_READBACK_VERIFY_FAILED);
        if (!m.empty() || m == "VERIFY_FAIL") return fail_io("READBACK_FAILED", "injected readback verification failure");
    }
    // Read-back verification of published HEAD, current generation and backup.
    ReadFileResult rbr = ReadFileBoundedTyped(head_path, 1024u * 1024u, "READBACK");
    if (rbr.status != ReadStatus::Present)
        return fail_io("READBACK_FAILED", "HEAD unreadable after publish: " + IoCause(rbr.code, rbr.detail));
    const std::string& rb_bytes = rbr.bytes;
    if (rb_bytes != head_bytes) return fail_io("READBACK_FAILED", "HEAD bytes differ after publish");
    {
        HeadData check; std::string hc, hd;
        if (!ParseHeadBytes(rb_bytes, check, hc, hd)) return fail_io("READBACK_FAILED", "HEAD parse failed: " + hc + ":" + hd);
        GenValidationResult cv = ValidateGenerationFile(zone_dir_, check.current, "CURRENT");
        if (cv.status != GenStatus::Valid) return fail_io("READBACK_FAILED", "current gen failed read-back: " + cv.code + ":" + cv.detail);
        if (cv.env.canonical_complete != env.canonical_complete) return fail_io("READBACK_FAILED", "readback envelope differs");
        if (check.has_backup) {
            GenValidationResult bv = ValidateGenerationFile(zone_dir_, check.backup, "BACKUP");
            if (bv.status != GenStatus::Valid) return fail_io("READBACK_FAILED", "backup gen failed read-back: " + bv.code + ":" + bv.detail);
        }
    }
    inj.CrashIf(P_AFTER_READBACK_BEFORE_RECEIPT);
    {
        std::string m = inj.FailAt(P_AFTER_READBACK_BEFORE_RECEIPT);
        if (!m.empty()) return fail_io("RECEIPT_ABORTED", "injected fail at " + std::string(P_AFTER_READBACK_BEFORE_RECEIPT));
    }

    cr.committed = true; cr.idempotent = false; cr.has_receipt = true;
    cr.status = "COMMITTED"; cr.code = "COMMITTED"; cr.detail = "durable commit verified";
    cr.receipt = MakeReceipt(nm);
    cr.has_current = true; cr.current = nm;
    return cr;
}

HandoffLease::HandoffLease(HandoffLease&& o) noexcept
    : handle_(o.handle_), zone_dir_(std::move(o.zone_dir_)), held_(o.held_) {
    o.handle_ = nullptr; o.held_ = false; o.zone_dir_.clear();
}
HandoffLease& HandoffLease::operator=(HandoffLease&& o) noexcept {
    if (this != &o) {
        Close();
        handle_ = o.handle_; zone_dir_ = std::move(o.zone_dir_); held_ = o.held_;
        o.handle_ = nullptr; o.held_ = false; o.zone_dir_.clear();
    }
    return *this;
}
HandoffLease::~HandoffLease() { Close(); }
void HandoffLease::Close() {
    if (handle_) WmsOpAudit::Record();
    if (handle_) { CloseHandle(static_cast<HANDLE>(handle_)); handle_ = nullptr; }
    held_ = false; zone_dir_.clear();
}

SessionLease::SessionLease(SessionLease&& o) noexcept
    : handle_(o.handle_), zone_dir_(std::move(o.zone_dir_)), held_(o.held_) {
    o.handle_ = nullptr; o.held_ = false; o.zone_dir_.clear();
}
SessionLease& SessionLease::operator=(SessionLease&& o) noexcept {
    if (this != &o) {
        Close();
        handle_ = o.handle_; zone_dir_ = std::move(o.zone_dir_); held_ = o.held_;
        o.handle_ = nullptr; o.held_ = false; o.zone_dir_.clear();
    }
    return *this;
}
SessionLease::~SessionLease() { Close(); }
void SessionLease::Close() {
    if (handle_) WmsOpAudit::Record();
    if (handle_) { CloseHandle(static_cast<HANDLE>(handle_)); handle_ = nullptr; }
    held_ = false; zone_dir_.clear();
}

bool DurableStore::AcquireSessionLease(int wait_ms, SessionLease& lease, std::string& code, std::string& detail) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    code.clear(); detail.clear();
    lease.Close();
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64)) {
        code = "INVALID_STORAGE_NAMESPACE"; detail = "storage namespace identifier invalid"; return false;
    }
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw)) {
            code = "INVALID_STORAGE_ROOT"; detail = "root must be an absolute local drive path"; return false;
        }
    }
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, true, zone_dir_, pc, pd, false)) {
        code = pc; detail = pd; return false;
    }
    const std::string session_path = JoinUtf8(zone_dir_, "session.wms");
    bool exists = false;
    if (!CheckRegularFileHardlink(session_path, exists, pc, pd)) {
        code = "IO_ERROR"; detail = IoCause(pc, pd); return false;
    }
    uint64_t deadline = GetTickCount64() + static_cast<uint64_t>(wait_ms < 0 ? 0 : wait_ms);
    for (;;) {
        HANDLE h = CreateFileW(W(session_path).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                               OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            lease.handle_ = static_cast<void*>(h); lease.zone_dir_ = zone_dir_; lease.held_ = true; return true;
        }
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED) { code = "SESSION_LOCK_ACCESS_DENIED"; detail = WinErr(e); return false; }
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION) {
            code = "SESSION_LOCK_OPEN_FAILED"; detail = WinErr(e); return false;
        }
        if (GetTickCount64() >= deadline) {
            code = "SESSION_LOCK_BUSY"; detail = "exclusive active session lock held"; return false;
        }
        Sleep(5);
    }
}

ReceiptVerifyResult DurableStore::VerifyReceipt(const Receipt& receipt, int64_t provider_current_fence) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64)) {
        ReceiptVerifyResult out; out.ok = false; out.code = "INVALID_STORAGE_NAMESPACE";
        out.detail = "storage namespace identifier invalid"; return out;
    }
    if (receipt.world_id != world_id_ || receipt.zone_id != zone_id_ || receipt.identity_namespace != kIdentityNamespace) {
        ReceiptVerifyResult out; out.ok = false; out.code = "RECEIPT_MISMATCH";
        out.detail = "receipt namespace does not match store namespace"; return out;
    }
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw)) {
            ReceiptVerifyResult out; out.ok = false; out.code = "INVALID_STORAGE_ROOT";
            out.detail = "root must be an absolute local drive path"; return out;
        }
    }
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, false, zone_dir_, pc, pd)) {
        ReceiptVerifyResult out; out.ok = false;
        if (pc == "NO_COMMITTED_STATE") out.code = "NO_COMMITTED_STATE";
        else out.code = pc;
        out.detail = pd; return out;
    }
    ZoneLock lock;
    std::string lc, ld;
    if (!lock.Acquire(zone_dir_, lock_wait_ms_, lc, ld)) {
        ReceiptVerifyResult out; out.ok = false;
        if (lc == "LOCK_BUSY") { out.code = lc; out.detail = ld; }
        else { out.code = "IO_ERROR"; out.detail = IoCause(lc, ld); }
        return out;
    }
    Inspected ins;
    InspectLocked(zone_dir_, world_id_, zone_id_, ins);
    return VerifyReceiptFromInspected(world_id_, zone_id_, receipt, provider_current_fence, ins);
}

bool DurableStore::AcquireHandoffLease(int wait_ms, HandoffLease& lease, std::string& code, std::string& detail) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    code.clear(); detail.clear();
    lease.Close();
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64)) {
        code = "INVALID_STORAGE_NAMESPACE"; detail = "storage namespace identifier invalid"; return false;
    }
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw)) {
            code = "INVALID_STORAGE_ROOT"; detail = "root must be an absolute local drive path"; return false;
        }
    }
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, false, zone_dir_, pc, pd, false)) {
        code = pc; detail = pd; return false;
    }
    ZoneLock lock;
    std::string lc, ld;
    if (!lock.Acquire(zone_dir_, wait_ms < 0 ? lock_wait_ms_ : wait_ms, lc, ld)) {
        if (lc == "LOCK_BUSY") { code = lc; detail = ld; }
        else { code = "IO_ERROR"; detail = IoCause(lc, ld); }
        return false;
    }
    lease.handle_ = static_cast<void*>(lock.Take());
    lease.zone_dir_ = zone_dir_;
    lease.held_ = true;
    return true;
}

ReceiptVerifyResult DurableStore::VerifyReceiptUnderLease(HandoffLease& lease, const Receipt& receipt, int64_t provider_current_fence) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    ReceiptVerifyResult out;
    out.ok = false;
    if (!lease.held_ || lease.handle_ == nullptr) { out.code = "LEASE_NOT_HELD"; out.detail = "lease not held"; return out; }
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64)) {
        out.code = "INVALID_STORAGE_NAMESPACE"; out.detail = "storage namespace identifier invalid"; return out;
    }
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw)) {
            out.code = "INVALID_STORAGE_ROOT"; out.detail = "root must be an absolute local drive path"; return out;
        }
    }
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, false, zone_dir_, pc, pd, true)) {
        out.code = pc; out.detail = pd; return out;
    }
    if (lease.zone_dir_ != zone_dir_) {
        out.code = "LEASE_NAMESPACE_MISMATCH"; out.detail = "lease namespace does not match store"; return out;
    }
    Inspected ins;
    InspectLocked(zone_dir_, world_id_, zone_id_, ins);
    return VerifyReceiptFromInspected(world_id_, zone_id_, receipt, provider_current_fence, ins);
}

OpenResult DurableStore::OpenAndReadUnderLease(HandoffLease& lease, std::string& raw_envelope) {
    WmsOpAudit::Record();
    IoFaultScope io_fault_scope(&faults_);
    raw_envelope.clear();
    OpenResult out;
    if (!lease.held_ || lease.handle_ == nullptr) {
        out.kind = RecoveryKind::IO_ERROR; out.code = "LEASE_NOT_HELD"; out.detail = "lease not held"; return out;
    }
    if (!IsSafeStorageId(world_id_, 64) || !IsSafeStorageId(zone_id_, 64)) {
        out.kind = RecoveryKind::IO_ERROR; out.code = "INVALID_STORAGE_NAMESPACE"; out.detail = "storage namespace identifier invalid"; return out;
    }
    {
        std::wstring rw = NormalizeWideSeparators(WRaw(root_));
        if (root_.empty() || root_.find('\0') != std::string::npos || !IsLocalAbsoluteDrivePath(rw)) {
            out.kind = RecoveryKind::IO_ERROR; out.code = "INVALID_STORAGE_ROOT"; out.detail = "root must be an absolute local drive path"; return out;
        }
    }
    std::string pc, pd;
    if (!PrepareStoreNamespace(root_, world_id_, zone_id_, false, zone_dir_, pc, pd, true)) {
        out.kind = (pc == "NAMESPACE_MISMATCH" || pc == "MIXED_NAMESPACE_HEAD") ? RecoveryKind::NAMESPACE_MISMATCH : RecoveryKind::IO_ERROR;
        out.code = pc; out.detail = pd; return out;
    }
    if (lease.zone_dir_ != zone_dir_) {
        out.kind = RecoveryKind::IO_ERROR; out.code = "LEASE_NAMESPACE_MISMATCH"; out.detail = "lease namespace does not match store"; return out;
    }
    Inspected ins;
    InspectLocked(zone_dir_, world_id_, zone_id_, ins);
    FillOpenFromInspected(ins, out);
    if (out.kind != RecoveryKind::COMMITTED_OK) return out;
    std::string path = JoinUtf8(zone_dir_, out.current.generation_file);
    ReadFileResult rr = ReadFileBoundedTyped(path, kReadHardLimitBytes, "CURRENT");
    if (rr.status != ReadStatus::Present) {
        out.kind = RecoveryKind::IO_ERROR; out.code = "IO_ERROR";
        out.detail = (rr.status == ReadStatus::IoError) ? IoCause(rr.code, rr.detail) : ("CURRENT_" + rr.code);
        out.has_current = false; out.has_backup = false; return out;
    }
    raw_envelope = rr.bytes;
    return out;
}

std::string ReceiptToJson(const Receipt& r) {
    JValue o = JValue::MakeObject();
    o.Set("receipt_id", JValue::MakeString(r.receipt_id));
    o.Set("kind", JValue::MakeString(r.kind));
    o.Set("world_id", JValue::MakeString(r.world_id));
    o.Set("zone_id", JValue::MakeString(r.zone_id));
    o.Set("identity_namespace", JValue::MakeString(r.identity_namespace));
    o.Set("epoch", JValue::MakeInt(r.epoch));
    o.Set("provider_type", JValue::MakeString(r.provider_type));
    o.Set("provider_version", JValue::MakeString(r.provider_version));
    o.Set("payload_schema_version", JValue::MakeString(r.payload_schema_version));
    o.Set("transaction_id", JValue::MakeString(r.transaction_id));
    o.Set("base_revision", JValue::MakeInt(r.base_revision));
    o.Set("revision", JValue::MakeInt(r.revision));
    o.Set("snapshot_fence", JValue::MakeInt(r.snapshot_fence));
    o.Set("checksum_sha256", JValue::MakeString(r.checksum_sha256));
    o.Set("generation_id", JValue::MakeString(r.generation_id));
    o.Set("generation_file", JValue::MakeString(r.generation_file));
    o.Set("canonical_bytes", JValue::MakeInt(r.canonical_bytes));
    o.Set("durability_level", JValue::MakeString(r.durability_level));
    return CanonicalJson(o);
}

std::string GenerationMetaToJson(const GenerationMeta& m) { return CanonicalJson(MetaToJson(m)); }

bool TestHoldNamespaceLockForMs(const std::string& root_utf8, const std::string& world_id,
                                const std::string& zone_id, int hold_ms,
                                const std::string& ready_file_utf8) {
    if (!IsSafeStorageId(world_id, 64) || !IsSafeStorageId(zone_id, 64) || root_utf8.empty()) return false;
    std::string zone_dir = JoinUtf8(JoinUtf8(root_utf8, world_id), zone_id);
    std::string de;
    if (!EnsureDirectory(zone_dir, de)) return false;
    ZoneLock lock;
    std::string lc, ld;
    if (!lock.Acquire(zone_dir, 0, lc, ld)) return false;
    if (!ready_file_utf8.empty()) {
        HANDLE h = CreateFileW(W(ready_file_utf8).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(h, "READY", 5, &w, nullptr); FlushFileBuffers(h); CloseHandle(h); }
    }
    if (hold_ms > 0) Sleep(static_cast<DWORD>(hold_ms));
    return true;
}

PlatformProbeData RunPlatformProbe(const std::string& probe_dir_utf8) {
    PlatformProbeData d;
    d.test_dir = probe_dir_utf8;
    std::string derr;
    EnsureDirectory(probe_dir_utf8, derr);
    OSVERSIONINFOW vi{};
    vi.dwOSVersionInfoSize = sizeof(vi);
    if (GetVersionExW(&vi)) d.os_version = std::to_string(vi.dwMajorVersion) + "." + std::to_string(vi.dwMinorVersion) + "." + std::to_string(vi.dwBuildNumber);
    else d.os_version = "UNKNOWN";
    wchar_t vol[MAX_PATH] = {};
    if (GetVolumePathNameW(W(probe_dir_utf8).c_str(), vol, MAX_PATH)) {
        int n = WideCharToMultiByte(CP_UTF8, 0, vol, -1, nullptr, 0, nullptr, nullptr);
        std::string v(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, vol, -1, &v[0], n, nullptr, nullptr);
        d.volume_path = v;
    }
    wchar_t fsname[MAX_PATH] = {};
    DWORD fsflags = 0, maxcomp = 0, flags = 0;
    if (!d.volume_path.empty() && GetVolumeInformationW(W(d.volume_path).c_str(), nullptr, 0, nullptr, &maxcomp, &fsflags, fsname, MAX_PATH)) {
        int n = WideCharToMultiByte(CP_UTF8, 0, fsname, -1, nullptr, 0, nullptr, nullptr);
        if (n > 1) { d.filesystem_name.resize(static_cast<size_t>(n - 1)); WideCharToMultiByte(CP_UTF8, 0, fsname, -1, &d.filesystem_name[0], n, nullptr, nullptr); }
    }
    ULARGE_INTEGER avail{}, total{}, freeTotal{};
    if (GetDiskFreeSpaceExW(W(probe_dir_utf8).c_str(), &avail, &total, &freeTotal)) {
        d.total_bytes = total.QuadPart; d.free_bytes = avail.QuadPart;
    }
    // write/flush/readback/rename probe
    std::string f1 = JoinUtf8(probe_dir_utf8, "probe-1.bin");
    std::string f2 = JoinUtf8(probe_dir_utf8, "probe-2.bin");
    HANDLE h = INVALID_HANDLE_VALUE;
    std::string c, det;
    const std::string payload = "wms-01b-platform-probe-0123456789";
    if (CreateNewFile(f1, h, c, det)) {
        bool wok = WriteBytesAll(h, payload.data(), payload.size(), c, det);
        DWORD flushErr = 0;
        if (wok && !FlushFileBuffers(h)) flushErr = GetLastError();
        CloseHandle(h);
        d.flush_error = flushErr;
        d.create_write_flush_ok = wok && flushErr == 0;
    }
    std::string rb, rc, rd; bool ex = false;
    {
        ReadFileResult rr = ReadFileBoundedTyped(f1, 1024, "PROBE");
        if (rr.status == ReadStatus::Present && rr.bytes == payload) d.verify_readback_ok = true;
    }
    if (MoveFileExW(W(f1).c_str(), W(f2).c_str(), MOVEFILE_WRITE_THROUGH)) d.same_volume_rename_ok = true;
    else d.rename_error = GetLastError();
    if (FlushDirectoryBestEffort(probe_dir_utf8, &d.dir_flush_error)) d.dir_flush_ok = true;
    // exclusive lock probe
    std::string lk = JoinUtf8(probe_dir_utf8, "probe.lock");
    HANDLE h1 = CreateFileW(W(lk).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h1 != INVALID_HANDLE_VALUE) {
        HANDLE h2 = CreateFileW(W(lk).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h2 == INVALID_HANDLE_VALUE) { d.lock_error = GetLastError(); d.exclusive_lock_blocks_second_handle = (d.lock_error == ERROR_SHARING_VIOLATION); }
        else CloseHandle(h2);
        CloseHandle(h1);
    }
    // cleanup only probe files created here (no user data)
    DeleteFileW(W(f2).c_str());
    DeleteFileW(W(lk).c_str());
    d.notes = "Process-crash durability tested by subprocess TerminateProcess experiments; OS crash and power-loss durability are NOT tested and remain UNKNOWN. Directory flush result recorded separately.";
    return d;
}

std::string PlatformProbeToJson(const PlatformProbeData& d) {
    JValue o = JValue::MakeObject();
    o.Set("os_version", JValue::MakeString(d.os_version));
    o.Set("test_dir", JValue::MakeString(d.test_dir));
    o.Set("volume_path", JValue::MakeString(d.volume_path));
    o.Set("filesystem_name", JValue::MakeString(d.filesystem_name));
    o.Set("total_bytes", JValue::MakeInt(static_cast<int64_t>(d.total_bytes)));
    o.Set("free_bytes", JValue::MakeInt(static_cast<int64_t>(d.free_bytes)));
    o.Set("create_write_flush_ok", JValue::MakeBool(d.create_write_flush_ok));
    o.Set("flush_error", JValue::MakeInt(static_cast<int64_t>(d.flush_error)));
    o.Set("dir_flush_ok", JValue::MakeBool(d.dir_flush_ok));
    o.Set("dir_flush_error", JValue::MakeInt(static_cast<int64_t>(d.dir_flush_error)));
    o.Set("same_volume_rename_ok", JValue::MakeBool(d.same_volume_rename_ok));
    o.Set("rename_error", JValue::MakeInt(static_cast<int64_t>(d.rename_error)));
    o.Set("exclusive_lock_blocks_second_handle", JValue::MakeBool(d.exclusive_lock_blocks_second_handle));
    o.Set("lock_error", JValue::MakeInt(static_cast<int64_t>(d.lock_error)));
    o.Set("verify_readback_ok", JValue::MakeBool(d.verify_readback_ok));
    o.Set("notes", JValue::MakeString(d.notes));
    return CanonicalJson(o);
}

} // namespace wms
