// SPF-INTEGRATION-READINESS-1 public API/version/ABI policy header.
// Public headers are source-compatible C++17 contracts. No cross-toolchain
// binary compatibility is promised for the static library; build and consume
// with a compatible compiler/CRT (verified MSVC C++17 Release and Debug).
#pragma once

namespace spf
{
namespace integration
{
inline constexpr const char* kCoreVersion = "0.1.0";
inline constexpr const char* kPublicApiVersion = "1.0.0";
inline constexpr const char* kStateSchemaVersion = "spf.state.v1";
inline constexpr const char* kAbiPolicy = "SOURCE_OR_SAME_TOOLCHAIN_STATIC_LIBRARY_ONLY_NO_CROSS_TOOLCHAIN_BINARY_COMPATIBILITY";
inline constexpr int kSnapshotMaxBytes = 65536;
inline constexpr int kJournalMaxEntries = 256;
inline constexpr const char* kPersistenceOwner = "WMS_OWNS_DURABLE_PERSISTENCE_SPF_OWNS_SUPPORTED_PHYSICAL_STATE";
inline constexpr const char* kCrossSystemCommitOwner = "INTEGRATION_COORDINATOR_PROPOSED_NOT_RATIFIED";
inline constexpr const char* kSpatialThermalMaxCells = "10000_CELLS_SUPPORTED_NATIVE_TRANSACTION_BOUND";
} // namespace integration
} // namespace spf
