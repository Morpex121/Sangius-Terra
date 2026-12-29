#include "RuneRoomVoxelSource.h"
#include "HAL/PlatformTLS.h"
#include "Misc/ScopeExit.h"
#include "Math/UnrealMathUtility.h"
#include <limits>
#include <new>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace RuneRoomVoxelSource
{
namespace
{
constexpr int32 ContactSlots = 660;
uint64 Mix(uint64 H, uint64 V) { H ^= V + 0x9e3779b97f4a7c15ull + (H << 6) + (H >> 2); return H; }
uint32 Bits(float V) { uint32 B = 0; FMemory::Memcpy(&B, &V, sizeof(B)); return B; }

}

bool FSourceIdentity::operator==(const FSourceIdentity& O) const
{
    return MeshHash == O.MeshHash && SourceHash == O.SourceHash && LOD == O.LOD &&
        SettingsVersion == O.SettingsVersion && TransformHash == O.TransformHash && MaterialHash == O.MaterialHash;
}
FVector3d FSupportSums::CenterOfMass() const { return Volume > 0.0 ? FirstMoment / Volume : FVector3d::ZeroVector; }

struct FIntersectionDiagnosticHandle::FStorage
{
    uint8* Slab = nullptr; // Interior wire address; never heap-freed.
    void* VmBase = nullptr;
    uint64 VmExtent = 0;
    RuneRoomSparseVoxel::FReservation VmCharge;
    uint64 AttemptGeneration = 0;
    uint32 Thread = 0, Cursor = 0, ExportTokens = 0, SealTokens = 0, TeardownTokens = 0;
    bool bFailReleaseForTest = false;
    EIntersectionDiagnosticStatus State = EIntersectionDiagnosticStatus::Admitting;
};
uint32 FIntersectionDiagnosticHandle::NativeStorageBytes()
{
    static_assert(sizeof(FStorage) <= 256, "diagnostic VM owner tail bound");
    static_assert(alignof(FStorage) <= 64, "diagnostic VM owner alignment bound");
    return sizeof(FStorage);
}
#if WITH_DEV_AUTOMATION_TESTS
namespace { thread_local FDiagnosticVmEvidence* VmEvidenceSink = nullptr; }
FDiagnosticVmEvidenceScope::FDiagnosticVmEvidenceScope(FDiagnosticVmEvidence& Evidence)
    : Previous(VmEvidenceSink), Thread(FPlatformTLS::GetCurrentThreadId())
{ VmEvidenceSink = &Evidence; }
FDiagnosticVmEvidenceScope::~FDiagnosticVmEvidenceScope()
{
    if (Thread != FPlatformTLS::GetCurrentThreadId())
    { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_EVIDENCE_SCOPE_WRONG_THREAD")); }
    VmEvidenceSink = Previous;
}
#define G1_VM_EVIDENCE(Statement) do { if (VmEvidenceSink) { Statement; } } while (false)
#else
#define G1_VM_EVIDENCE(Statement) do {} while (false)
#endif
void FIntersectionDiagnosticHandle::TeardownVmForTest(FStorage* Placed, void* PendingBase,
    uint64 PendingExtent, RuneRoomSparseVoxel::FReservation* PendingCharge, uint32& SourceTokens,
    uint32 Thread, uint64 Generation, bool FailRelease, FIntersectionDiagnosticHandle& Target)
{
    // T1: debit and extract the credit ownership BEFORE any placement destruction.
    if (Thread != FPlatformTLS::GetCurrentThreadId() || SourceTokens != 12)
    { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_TEARDOWN_CONTRACT thread or credits")); }
    --SourceTokens; uint32 LocalTokens = SourceTokens; SourceTokens = 0;
    G1_VM_EVIDENCE(++VmEvidenceSink->TeardownSpent);
    auto Spend = [&LocalTokens]()
    {
        if (!LocalTokens) { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_TEARDOWN_UNDERFUNDED")); }
        --LocalTokens; G1_VM_EVIDENCE(++VmEvidenceSink->TeardownSpent);
    };
    Spend(); Target.EmptyGeneration = Generation; Target.EmptyStatus = EIntersectionDiagnosticStatus::Abandoned; // T2
    Spend(); void* LocalBase = Placed ? Placed->VmBase : PendingBase;
    uint64 LocalExtent = Placed ? Placed->VmExtent : PendingExtent; // T3
    Spend(); if (Placed) { Placed->VmBase = nullptr; Placed->VmExtent = 0; } // T4
    Spend(); RuneRoomSparseVoxel::FReservation LocalCharge =
        MoveTemp(Placed ? Placed->VmCharge : *PendingCharge); // T5
    Spend(); Target.Storage = nullptr; // T6
    Spend(); if (Placed) { Placed->~FStorage(); } // T7: no Placed/SourceTokens reads after this point
    Spend(); // T8
    if (LocalBase)
    {
        G1_VM_EVIDENCE(++VmEvidenceSink->FreeCalls);
        G1_VM_EVIDENCE(VmEvidenceSink->ReleasedBase = reinterpret_cast<UPTRINT>(LocalBase));
        G1_VM_EVIDENCE(VmEvidenceSink->ReleasedExtent = LocalExtent);
        bool Success = false;
#if PLATFORM_WINDOWS
        Success = !FailRelease && ::VirtualFree(LocalBase,0,MEM_RELEASE) != 0;
#endif
        if (!Success) { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_RELEASE_FAILURE charge=%llu"),LocalCharge.GetBytes()); }
        G1_VM_EVIDENCE(VmEvidenceSink->bFreeBeforeChargeRelease = LocalCharge.GetBytes() == 393216);
    }
    Spend(); LocalBase = nullptr; LocalExtent = 0; // T9
    Spend(); LocalCharge.Reset(); // T10
    Spend(); PendingBase = nullptr; PendingExtent = 0; // T11: only surviving stack values
    Spend(); Target.EmptyStatus = EIntersectionDiagnosticStatus::Abandoned; // T12
}
bool FDiagnosticVmAdmission::Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget, uint64 Generation)
{
    if (bActive || !Owner.IsEmpty() || !Generation) { return false; }
    Budget = InBudget; Attempt = Generation; Thread = FPlatformTLS::GetCurrentThreadId();
    Paid = LastPump = Credits = 0; bRefused = bReady = false; bActive = true; return true;
}
FDiagnosticVmAdmission::~FDiagnosticVmAdmission() { Cancel(); }
uint32 FDiagnosticVmAdmission::TeardownCredits() const
{ return Placed ? Placed->TeardownTokens : Owner.Storage ? Owner.Storage->TeardownTokens : Credits; }
#if WITH_DEV_AUTOMATION_TESTS
uint64 FDiagnosticVmAdmission::BaseForTest() const
{ return reinterpret_cast<UPTRINT>(Placed ? Placed->VmBase : Owner.Storage ? Owner.Storage->VmBase : Base); }
bool FDiagnosticVmAdmission::InspectCommittedLayoutForTest() const
{
#if PLATFORM_WINDOWS
    const uint64 Address = BaseForTest();
    if (!Address) { return false; }
    MEMORY_BASIC_INFORMATION Region = {};
    if (::VirtualQuery(reinterpret_cast<void*>(UPTRINT(Address)), &Region, sizeof(Region)) != sizeof(Region)) { return false; }
    const auto* S = Placed ? Placed : Owner.Storage;
    return Region.AllocationBase == reinterpret_cast<void*>(UPTRINT(Address)) &&
        Region.BaseAddress == Region.AllocationBase && Region.RegionSize == 393216 &&
        Region.State == MEM_COMMIT && Region.Protect == PAGE_READWRITE &&
        (!S || (reinterpret_cast<UPTRINT>(S) == Address + 328832 &&
            S->Slab == reinterpret_cast<uint8*>(UPTRINT(Address)) && S->VmCharge.GetBytes() == 393216));
#else
    return false;
#endif
}
#endif
void FDiagnosticVmAdmission::Cancel()
{
    if (!bActive) { return; }
    if (Thread != FPlatformTLS::GetCurrentThreadId()) { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_EXPERIMENT_WRONG_THREAD")); }
    if (!Owner.IsEmpty()) { Owner.Discard(); }
    else if (Placed || Charge.GetBytes() || Base)
    {
        uint32& Tokens = Placed ? Placed->TeardownTokens : Credits;
        FIntersectionDiagnosticHandle::TeardownVmForTest(Placed,Base,Extent,&Charge,Tokens,Thread,Attempt,bFailRelease,Owner);
    }
    // Pre-resource partial prepayment burns credits without underfunded teardown.
    // Inline terminal identity is valid even when no placement storage ever existed.
    Owner.EmptyGeneration = Attempt; Owner.EmptyStatus = EIntersectionDiagnosticStatus::Abandoned;
    Credits = 0; Base = CommitResult = Placement = nullptr; Placed = nullptr;
    bActive = bReady = false; bRefused = true; Budget.Reset();
}
bool FDiagnosticVmAdmission::Take(FIntersectionDiagnosticHandle& EmptyOut)
{
    if (Thread != FPlatformTLS::GetCurrentThreadId() || !bReady || !EmptyOut.IsEmpty()) { return false; }
    EmptyOut = MoveTemp(Owner); bActive = bReady = false; Budget.Reset(); return true;
}
#if WITH_DEV_AUTOMATION_TESTS
bool FDiagnosticVmAdmission::Pump(int32 MaxRecords, int64 FaultBeforeRecord)
{
    LastPump = 0;
    if (!bActive || bReady || MaxRecords <= 0) { return bReady; }
    if (Thread != FPlatformTLS::GetCurrentThreadId()) { return false; }
    while (LastPump < uint32(MaxRecords) && Paid < 370349)
    {
        if (FaultBeforeRecord >= 0 && Paid == uint64(FaultBeforeRecord)) { Cancel(); return false; }
        const uint32 Record = Paid; ++Paid; ++LastPump; // DEBIT FIRST, before Execute mutation
        if (!Execute(Record)) { Cancel(); return false; }
    }
    if (Paid == 370349) { Owner.Storage->State = EIntersectionDiagnosticStatus::Detached; bReady = true; }
    return bReady;
}
#endif
bool FDiagnosticVmAdmission::Execute(uint32 Record)
{
#if !PLATFORM_WINDOWS
    return false;
#else
    static_assert(sizeof(SYSTEM_INFO) <= sizeof(SystemInfoBytes), "system profile fixed storage");
    static_assert(alignof(SYSTEM_INFO) <= 8, "system profile alignment");
    auto* Info = reinterpret_cast<SYSTEM_INFO*>(SystemInfoBytes);
    // K1..K10, then T prepayments, reservation, then K11..K16.
    if (Record == 0) { new (Info) SYSTEM_INFO(); }
    else if (Record == 1) { ::GetSystemInfo(Info); }
    else if (Record == 2) { G = Info->dwAllocationGranularity; P = Info->dwPageSize; return !bUnsupportedProfile && G == 65536 && P == 4096; }
    else if (Record == 3) { if (uint64(FIntersectionDiagnosticHandle::WireBytes) > MAX_uint64-63) { return false; } Rounded = FIntersectionDiagnosticHandle::WireBytes+63; }
    else if (Record == 4) { Offset = Rounded & ~uint64(63); return Offset == 328832; }
    else if (Record == 5) { if (Offset > MAX_uint64-256) { return false; } End = Offset+256; }
    else if (Record == 6) { if (End > MAX_uint64-(G-1)) { return false; } Rounded = End+G-1; }
    else if (Record == 7) { Extent = Rounded & ~(G-1); return Extent == 393216 && Extent%P == 0; }
    else if (Record == 8)
    { return sizeof(FIntersectionDiagnosticHandle::FStorage) <= 256 && alignof(FIntersectionDiagnosticHandle::FStorage) <= 64 &&
        Offset + sizeof(FIntersectionDiagnosticHandle::FStorage) <= Extent && Extent <= TNumericLimits<SIZE_T>::Max() && Extent <= TNumericLimits<UPTRINT>::Max(); }
    else if (Record == 9) { Base = CommitResult = Placement = nullptr; Placed = nullptr; }
    else if (Record < 22) { ++Credits; }
    else if (Record == 22) { return Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,Extent,Charge) == RuneRoomSparseVoxel::EResult::Ok; }
    else if (Record == 23) { G1_VM_EVIDENCE(++VmEvidenceSink->ReserveCalls); Base = bFailReserve ? nullptr : ::VirtualAlloc(nullptr,SIZE_T(Extent),MEM_RESERVE,PAGE_NOACCESS); return Base != nullptr; }
    else if (Record == 24)
    { const UPTRINT B = reinterpret_cast<UPTRINT>(Base); if (!B || B%G || B > TNumericLimits<UPTRINT>::Max()-Extent) { return false; }
        Placement = reinterpret_cast<void*>(B+Offset); }
    else if (Record == 25) { G1_VM_EVIDENCE(++VmEvidenceSink->CommitCalls); CommitResult = bFailCommit ? nullptr : ::VirtualAlloc(Base,SIZE_T(Extent),MEM_COMMIT,PAGE_READWRITE); }
    else if (Record == 26) { if (CommitResult && CommitResult != Base) { UE_LOG(LogTemp,Fatal,TEXT("G1_VM_COMMIT_DIFFERENT_BASE")); } return CommitResult == Base; }
    else if (Record == 27)
    {
        auto* S = new (Placement) FIntersectionDiagnosticHandle::FStorage();
        S->VmBase = Base; S->VmExtent = Extent; S->Slab = static_cast<uint8*>(Base);
        S->VmCharge = MoveTemp(Charge); S->Thread = Thread; S->AttemptGeneration = Attempt;
        S->TeardownTokens = Credits; S->bFailReleaseForTest = bFailRelease;
        Placed = S; Base = nullptr; Credits = 0; // Sole-owner placed phase BEFORE record return
    }
    else if (Record == 28) { Owner.Storage = Placed; Placed = nullptr; Placement = CommitResult = nullptr; }
    else if (Record < 41133)
    { const uint32 OffsetInWire = (Record-29)*8; for (uint32 B = 0; B < 8; ++B) { Owner.Storage->Slab[OffsetInWire+B] = 0; } }
    else if (Record < 369965) { ++Owner.Storage->ExportTokens; }
    else if (Record < 370221) { ++Owner.Storage->SealTokens; }
    else { const uint32 Word = Record-370221; for (uint32 B = 0; B < 8; ++B) { Owner.Storage->Slab[Word*8+B] = 0; } }
    return true;
#endif
}
#undef G1_VM_EVIDENCE
#if WITH_DEV_AUTOMATION_TESTS
bool FIntersectionDiagnosticHandle::CreateDetachedForTest(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    uint64 Generation, FIntersectionDiagnosticHandle& EmptyOut)
{
    FDiagnosticVmAdmission Experiment;
    if (!Experiment.Begin(Budget,Generation)) { return false; }
    while (!Experiment.IsReady() && !Experiment.IsRefused()) { Experiment.Pump(8192); }
    return Experiment.Take(EmptyOut);
}
uint32 FIntersectionDiagnosticHandle::CursorForTest() const
{ return Storage && Storage->Thread == FPlatformTLS::GetCurrentThreadId() ? Storage->Cursor : 0; }
uint32 FIntersectionDiagnosticHandle::TokensForTest() const
{ return Storage && Storage->Thread == FPlatformTLS::GetCurrentThreadId() ? Storage->ExportTokens : 0; }
uint64 FIntersectionDiagnosticHandle::SlabAllocationForTest() const
{ return Storage && Storage->Thread == FPlatformTLS::GetCurrentThreadId() ? Storage->VmExtent : 0; }
uint64 FIntersectionDiagnosticHandle::OwnerAllocationForTest() const
{ return Storage && Storage->Thread == FPlatformTLS::GetCurrentThreadId() ? sizeof(FStorage) : 0; }
#endif
FIntersectionDiagnosticHandle::~FIntersectionDiagnosticHandle()
{
    // Contract violation is fatal in every configuration, not a check-only assertion.
    // Never free a reservation off-thread or silently lose the only owning pointer.
    if (Storage && Storage->Thread != FPlatformTLS::GetCurrentThreadId())
    {
        UE_LOG(LogTemp, Fatal, TEXT("G1 diagnostic owner destroyed on non-owner thread"));
    }
    Discard();
}
FIntersectionDiagnosticHandle::FIntersectionDiagnosticHandle(FIntersectionDiagnosticHandle&& Other)
{
    if (Other.Storage && Other.Storage->Thread != FPlatformTLS::GetCurrentThreadId())
    { EmptyStatus = EIntersectionDiagnosticStatus::WrongThread; return; }
    Storage = Other.Storage;
    EmptyStatus = Other.EmptyStatus;
    EmptyGeneration = Other.EmptyGeneration;
    Other.Storage = nullptr;
    Other.EmptyGeneration = 0;
    Other.EmptyStatus = EIntersectionDiagnosticStatus::NoArtifact;
}
FIntersectionDiagnosticHandle& FIntersectionDiagnosticHandle::operator=(FIntersectionDiagnosticHandle&& Other)
{
    if (this != &Other)
    {
        if (Storage || (Other.Storage && Other.Storage->Thread != FPlatformTLS::GetCurrentThreadId()))
        { return *this; }
        Storage = Other.Storage;
        EmptyStatus = Other.EmptyStatus;
        EmptyGeneration = Other.EmptyGeneration;
        Other.Storage = nullptr;
        Other.EmptyGeneration = 0;
        Other.EmptyStatus = EIntersectionDiagnosticStatus::NoArtifact;
    }
    return *this;
}
EIntersectionDiagnosticStatus FIntersectionDiagnosticHandle::Status() const
{
    if (Storage && Storage->Thread != FPlatformTLS::GetCurrentThreadId())
    { return EIntersectionDiagnosticStatus::WrongThread; }
    return Storage ? Storage->State : EmptyStatus;
}
uint64 FIntersectionDiagnosticHandle::Generation() const
{
    if (!Storage) { return EmptyGeneration; }
    return Storage->Thread == FPlatformTLS::GetCurrentThreadId() ? Storage->AttemptGeneration : 0;
}
bool FIntersectionDiagnosticHandle::DetachSealed(uint64 ExpectedGeneration)
{
    if (!Storage || Storage->Thread != FPlatformTLS::GetCurrentThreadId() ||
        Storage->State != EIntersectionDiagnosticStatus::Sealed ||
        Storage->AttemptGeneration != ExpectedGeneration) { return false; }
    Storage->State=EIntersectionDiagnosticStatus::Detached; return true;
}
EIntersectionDiagnosticStatus FIntersectionDiagnosticHandle::Discard()
{
    if (!Storage) { return EmptyStatus; }
    if (Storage->Thread != FPlatformTLS::GetCurrentThreadId())
    { return EIntersectionDiagnosticStatus::WrongThread; }
    TeardownVmForTest(Storage,nullptr,0,nullptr,Storage->TeardownTokens,Storage->Thread,
        Storage->AttemptGeneration,Storage->bFailReleaseForTest,*this);
    return EmptyStatus;
}
EIntersectionDiagnosticStatus FIntersectionDiagnosticHandle::Drain(uint8* CallerBytes, uint32 Capacity, uint32& Written)
{
    Written = 0;
    if (!Storage) { return EmptyStatus; }
    if (Storage->Thread != FPlatformTLS::GetCurrentThreadId())
    { return EIntersectionDiagnosticStatus::WrongThread; }
    if (Storage->State != EIntersectionDiagnosticStatus::Detached)
    { return EIntersectionDiagnosticStatus::Busy; }
    const UPTRINT Begin = reinterpret_cast<UPTRINT>(CallerBytes);
    const UPTRINT Slab = reinterpret_cast<UPTRINT>(Storage->Slab);
    const UPTRINT Owner = reinterpret_cast<UPTRINT>(Storage);
    if (!CallerBytes || !Storage->Slab || !Capacity || Capacity > 4096 ||
        Begin > TNumericLimits<UPTRINT>::Max() - Capacity ||
        (Begin < Slab + WireBytes && Begin + Capacity > Slab) ||
        (Begin < Owner + sizeof(FStorage) && Begin + Capacity > Owner) || Storage->Cursor > WireBytes)
    { return EIntersectionDiagnosticStatus::InvalidArgument; }
    const uint32 Count = FMath::Min(Capacity, WireBytes - Storage->Cursor);
    if (Storage->ExportTokens < Count) { return EIntersectionDiagnosticStatus::InvalidArgument; }
    while (Written < Count)
    {
        --Storage->ExportTokens;
        CallerBytes[Written] = Storage->Slab[Storage->Cursor];
        ++Written;
        ++Storage->Cursor;
    }
    if (Storage->Cursor == WireBytes)
    {
        Discard();
        EmptyStatus = EIntersectionDiagnosticStatus::Done;
        return EmptyStatus;
    }
    return EIntersectionDiagnosticStatus::Detached;
}

#if WITH_DEV_AUTOMATION_TESTS
bool FSourceJob::DiagnosticCommittedLayout() const
{
#if PLATFORM_WINDOWS
    const auto* S = DiagnosticOwner.Storage;
    if (!S) { return DiagnosticVm.InspectCommittedLayoutForTest(); }
    MEMORY_BASIC_INFORMATION Region = {};
    return ::VirtualQuery(S->VmBase,&Region,sizeof(Region)) == sizeof(Region) &&
        Region.AllocationBase == S->VmBase && Region.BaseAddress == S->VmBase &&
        Region.RegionSize == 393216 && Region.State == MEM_COMMIT && Region.Protect == PAGE_READWRITE &&
        reinterpret_cast<UPTRINT>(S) == reinterpret_cast<UPTRINT>(S->VmBase)+328832 && S->VmCharge.GetBytes() == 393216;
#else
    return false;
#endif
}
#endif
FNativeObjectGuard::FNativeObjectGuard(FNativeObjectGuard&& Other) { *this = MoveTemp(Other); }
FNativeObjectGuard& FNativeObjectGuard::operator=(FNativeObjectGuard&& Other)
{
    if (this != &Other)
    {
        Reset(); Charge = MoveTemp(Other.Charge); Identity = Other.Identity; NativeBytes = Other.NativeBytes; BoundObject=Other.BoundObject;
        Other.Identity = nullptr; Other.NativeBytes = 0; Other.BoundObject=nullptr;
        if (Other.Epoch != MAX_uint64) { ++Other.Epoch; }
    }
    return *this;
}
bool FNativeObjectGuard::Reserve(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes)
{
    if (Epoch == MAX_uint64 || Charge.GetBytes() || !ObjectBytes || ObjectBytes > MAX_uint64-RuneRoomSparseVoxel::AllocationAllowance) { return false; }
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,ObjectBytes+RuneRoomSparseVoxel::AllocationAllowance,Charge)
        != RuneRoomSparseVoxel::EResult::Ok) { return false; }
    Identity = &Budget.Get(); NativeBytes = ObjectBytes;
#if WITH_DEV_AUTOMATION_TESTS
    FNativeLifetimeScope::Record(ENativeLifetimeEvent::Reserve,Charge.GetBytes(),Identity->Used(RuneRoomSparseVoxel::EPool::Voxel),nullptr);
#endif
    return true;
}
bool FNativeObjectGuard::Matches(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes) const
{ return Identity == &Budget.Get() && NativeBytes == ObjectBytes && Charge.GetBytes() == ObjectBytes+RuneRoomSparseVoxel::AllocationAllowance; }
bool FNativeObjectGuard::Bind(const void* Object, uint64 ObjectBytes)
{
    if (Epoch >= MAX_uint64-1 || !Object || BoundObject || NativeBytes!=ObjectBytes || !Charge.GetBytes()) { return false; }
    ++Epoch; BoundObject=Object; return true;
}
bool FNativeObjectGuard::MatchesObject(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, uint64 ObjectBytes, const void* Object) const
{ return BoundObject==Object && Matches(Budget,ObjectBytes); }
void FNativeObjectGuard::Reset()
{
#if WITH_DEV_AUTOMATION_TESTS
    if (Identity && Charge.GetBytes()) FNativeLifetimeScope::Record(ENativeLifetimeEvent::Release,Charge.GetBytes(),Identity->Used(RuneRoomSparseVoxel::EPool::Voxel),BoundObject);
#endif
    if (Epoch != MAX_uint64) { ++Epoch; }
    Charge.Reset(); Identity = nullptr; NativeBytes = 0; BoundObject=nullptr;
}
#if WITH_DEV_AUTOMATION_TESTS
namespace { thread_local FNativeLifetimeEvidence* NativeLifetimeSink=nullptr; }
FNativeLifetimeScope::FNativeLifetimeScope(FNativeLifetimeEvidence& Evidence)
    : Previous(NativeLifetimeSink), Thread(FPlatformTLS::GetCurrentThreadId()) { NativeLifetimeSink=&Evidence; }
FNativeLifetimeScope::~FNativeLifetimeScope()
{
    if (Thread!=FPlatformTLS::GetCurrentThreadId()) { UE_LOG(LogTemp,Fatal,TEXT("G1_NATIVE_TRACE_WRONG_THREAD")); }
    NativeLifetimeSink=Previous;
}
void FNativeLifetimeScope::Record(ENativeLifetimeEvent Event, uint64 Bytes, uint64 Used, const void* Object)
{
    if (!NativeLifetimeSink) return;
    if (NativeLifetimeSink->Count>=UE_ARRAY_COUNT(NativeLifetimeSink->Records)) { UE_LOG(LogTemp,Fatal,TEXT("G1_NATIVE_TRACE_CAPACITY")); }
    NativeLifetimeSink->Records[NativeLifetimeSink->Count++]={Event,Bytes,Used,Object};
}
#endif
uint32 FSourceJob::DiagnosticPendingBytes() { return sizeof(FDiagnosticVmAdmission); }
bool FSourceJob::HasIntersectionDiagnostic() const { return !DiagnosticOwner.IsEmpty(); }
uint64 FSourceJob::DiagnosticRetainedBytes() const
{ return DiagnosticOwner.Storage ? DiagnosticOwner.Storage->VmExtent : DiagnosticVm.Charge.GetBytes() + (DiagnosticVm.Placed ? DiagnosticVm.Placed->VmCharge.GetBytes() : DiagnosticVm.Owner.Storage ? DiagnosticVm.Owner.Storage->VmCharge.GetBytes() : 0); }
bool FSourceJob::DiagnosticReplacementBlocked() const
{ return (OwnerThread && OwnerThread != FPlatformTLS::GetCurrentThreadId()) || HasIntersectionDiagnostic() || DiagnosticAdmissionState == EDiagnosticAdmission::Admitting || (bDiagnosticRequestBound && DiagnosticRequest.Generation != 0); }
void FSourceJob::ObserveDiagnosticCounter(uint64& Counter)
{
    if (DiagnosticOwner.IsEmpty() || DiagnosticProducer.bSignMismatch) { return; }
    if (Counter == ~uint64(0)) { DiagnosticProducer.bOverflow = true; return; }
    ++Counter;
}
void FSourceJob::CaptureDiagnosticPairState(EError Error)
{
    if (DiagnosticOwner.IsEmpty() || DiagnosticProducer.bFailureContext) { return; }
    DiagnosticProducer.SavedContactState = int32(ContactState);
    DiagnosticProducer.SavedContactPC = ContactPC;
    DiagnosticProducer.SavedExactPhase = IntersectionCursor ? int32(IntersectionCursor->State()) : -1;
    DiagnosticProducer.SavedSharedCount = SharedCount;
    DiagnosticProducer.SavedSharedScan = SharedScan;
    DiagnosticProducer.SavedFilterStep = PairFilterStep;
    DiagnosticProducer.SavedFilterPC = PairFilterPC;
    DiagnosticProducer.SavedError = Error;
    DiagnosticProducer.bFailureContext = Error != EError::None;
}
uint64 FSourceJob::ReadDiagnosticWord(uint32 Word) const
{
    uint64 Value = 0;
    for (uint32 B=0; B<8; ++B) { Value |= uint64(DiagnosticOwner.Storage->Slab[Word*8+B]) << (B*8); }
    return Value;
}
void FSourceJob::WriteDiagnosticWord(uint32 Word, uint64 Value)
{
    for (uint32 B=0; B<8; ++B) { DiagnosticOwner.Storage->Slab[Word*8+B] = uint8(Value >> (B*8)); }
}
uint64 FSourceJob::AddDiagnosticValue(uint64 A, uint64 B)
{
    if (B > ~uint64(0)-A) { DiagnosticProducer.bOverflow = true; return ~uint64(0); }
    return A+B;
}
void FSourceJob::ObserveDiagnosticPairTerminal(EError Error)
{
    auto& D = DiagnosticProducer;
    if (DiagnosticOwner.IsEmpty() || D.bSignMismatch || !D.bActivePair || D.bPairTerminal) { return; }
    if (D.Continuation) { D.bTerminalDeferred = true; D.TerminalError = Error; return; }
    D.bTerminalDeferred = false;
    ObserveDiagnosticCounter(D.PairTerminalsCommitted);
    D.bPairTerminal = true; D.bActivePair = false;
    CaptureDiagnosticPairState(Error);
    D.TerminalError = Error;
    D.Field = 0; D.CommitState = 0; D.Continuation = 8;
}
bool FSourceJob::PumpDiagnosticPairRecord()
{
    auto& D = DiagnosticProducer;
    if (!D.Continuation) { return true; }
    if (!DiagnosticDebit()) { return false; }
    // Exactly one bounded row read/write or summary action per ledger debit.
    const uint32 Base = 128 + D.RowIndex*10;
    switch (D.Continuation)
    {
    case 10: // One original opposite local per paid identity record.
    {
        const uint32 K = D.Field++;
        const uint32 Side = K < 3 ? 1 : 0, Local = K%3;
        const auto& T = WorkTriangles[Side ? D.Pair.OtherTriangle : D.Pair.Triangle];
        const uint32 Id = Local == 0 ? T.A : Local == 1 ? T.B : T.C;
        const auto& A = WorkTriangles[D.Pair.Triangle];
        const uint32 Shared = D.SharedLocal[0] == 0 ? A.A : D.SharedLocal[0] == 1 ? A.B : A.C;
        if (Id == Shared) { D.SharedLocal[Side] = uint8(Local); }
        else
        {
            const uint32 BaseLocal = Side ? 0 : 2;
            const uint32 Digit = D.NonsharedLocal[BaseLocal] == 255 ? BaseLocal : BaseLocal+1;
            D.NonsharedLocal[Digit] = uint8(Local); D.NonsharedId[Digit] = Id;
        }
        if (D.Field == 6) { D.bIdentityReady = true; D.Field = 0; D.Continuation = 0; }
        break;
    }
    case 11:
    {
        const uint32 BaseDigit = uint32(D.ObservationPlane)*2;
        const uint32 Digit = BaseDigit + (D.NonsharedLocal[BaseDigit] == D.ObservationLocal ? 0 : 1);
        static const uint16 Powers[4] = {1,5,25,125};
        const uint16 Power = Powers[Digit];
        D.IntervalSignature = uint16(D.IntervalSignature - ((D.IntervalSignature/Power)%5)*Power + D.ObservationDigit*Power);
        ObserveDiagnosticCounter(D.IntervalCount); D.Continuation = 0;
        break;
    }
    case 12: PumpDiagnosticExactProbe(); break;
    case 13:
    {
        const uint32 BaseDigit = uint32(D.ObservationPlane)*2;
        const uint32 Digit = BaseDigit + (D.NonsharedLocal[BaseDigit] == D.ObservationLocal ? 0 : 1);
        const uint32 Shift = Digit*2;
        const uint8 Old = (D.ExactSignature >> Shift)&3;
        const uint8 Value = D.ObservationSign > 0 ? 1 : D.ObservationSign < 0 ? 2 : 3;
        if (Old)
        {
            ObserveDiagnosticCounter(D.ExactRepeatCount); ObserveDiagnosticCounter(D.PairRepeatCount);
            if (Old != Value)
            {
                CaptureDiagnosticPairState(EError::None);
                D.bFailureContext = true;
                D.MismatchSignature = D.ExactSignature; D.bSignMismatch = true;
            } // sticky: reporting stops, geometry does not.
        }
        else
        {
            D.ExactSignature |= uint8(Value << Shift);
            ObserveDiagnosticCounter(D.ExactFirstCount);
        }
        if (!D.bSignMismatch) { D.Continuation = 0; }
        else { D.bEligible = false; D.Continuation = 0; }
        break;
    }
    case 9:
        // Capture was installed by the successful semantic opcode. Debit precedes
        // committing the observation, so faults/ceilings retain the pending identity.
        D.NormalSuccessMask |= uint8(1u << D.PendingNormalAxis);
        ObserveDiagnosticCounter(D.NormalSuccessCount);
        D.PendingNormalAxis = D.PendingNormalPC = INDEX_NONE;
        D.Continuation = 0;
        break;
    case 8:
        switch (D.Field++)
        {
        case 0: D.PairFilter = uint64(CountersValue.PairFilterWork)-D.FilterStart; break;
        case 1: D.PairVM = uint64(CountersValue.PairVMWork)-D.VMStart; break;
        case 2: D.PairExact = uint64(CountersValue.PairVMExactWork)-D.ExactStart; break;
        case 3:
            D.Outcome = D.TerminalError == EError::None ? 0 : D.TerminalError == EError::SelfIntersection ? 1 :
                D.TerminalError == EError::Degenerate ? (NormalAxis[0] == INDEX_NONE || NormalAxis[1] == INDEX_NONE ? 2 : 3) : 4;
            break;
        case 4:
            D.TerminalPC = PairFilterPC != -2 || ContactPC < 0 ? 65535 : uint64(ContactPC);
            break;
        default:
        {
            const uint64 Relation = TriangleShell[D.Pair.Triangle] == TriangleShell[D.Pair.OtherTriangle] ? 0 : 1;
            const uint64 Origin = D.bShared1Nonfinite ? 2 : bForcePairVM ? 1 : 0;
            if (!D.bEligible || !D.bIdentityReady || D.bSignMismatch)
            { D.Continuation = 0; break; } // Shared0/2 and inconsistent diagnostics: summaries only.
            D.Key = uint64(D.IntervalSignature) | (uint64(D.ExactSignature) << 10) | (uint64(D.NormalSuccessMask) << 18) | (Origin << 20) | (D.Outcome << 22) | (D.TerminalPC << 26) |
                (Relation << 42) | (uint64(SharedCount) << 44);
            D.ProbeStart = uint32((D.Key ^ (D.Key >> 32)) & 4095);
            D.RowIndex = D.ProbeStart; D.Probes = D.Field = 0; D.Continuation = 1;
            break;
        }
        }
        break;
    case 1:
        D.bNewRow = ReadDiagnosticWord(Base+1) == 0;
        ++D.Probes; D.Continuation = 2; break;
    case 2:
        if (D.bNewRow || ReadDiagnosticWord(Base) == D.Key)
        { D.Field = 0; D.Continuation = 3; D.CommitState = 1; }
        else if (D.Probes == 4096) { D.Field = 0; D.Continuation = 7; D.RowIndex = 4096; }
        else { D.RowIndex = (D.RowIndex+1)&4095; D.Continuation = 1; }
        break;
    case 3:
    {
        const uint32 F = D.Field;
        const uint64 Old = ReadDiagnosticWord(Base+F);
        // Admission reset makes even empty rows safe to read; count alone owns occupancy.
        const uint64 V = D.bNewRow ? 0 : Old;
        switch (F)
        {
        case 0: D.Row[F] = D.Key; break;
        case 1: D.Row[F] = AddDiagnosticValue(V,1); break;
        case 2: D.Row[F] = AddDiagnosticValue(V,D.PairFilter); break;
        case 3: D.Row[F] = AddDiagnosticValue(V,D.PairVM); break;
        case 4: D.Row[F] = AddDiagnosticValue(V,D.PairExact); break;
        case 5:
            // 4 remaining row reads + 10 staging stores + 10 publication stores
            // + 1 summary record. Until all are paid this row remains pending.
            D.PairDiagnostic = AddDiagnosticValue(uint64(DiagnosticWork)-D.DiagnosticStart,25);
            D.Row[F] = AddDiagnosticValue(V,D.PairDiagnostic); break;
        case 6: D.Row[F] = FMath::Max(V,D.PairVM); break;
        case 7: D.Row[F] = FMath::Max(V,AddDiagnosticValue(D.PairFilter,D.PairVM)); break;
        case 8: D.Row[F] = AddDiagnosticValue(V,D.PairRepeatCount); break;
        default: D.Row[F] = 0; break;
        }
        if (++D.Field == 10) { D.Field = 0; D.Continuation = 4; }
        break;
    }
    case 4:
        WriteDiagnosticWord(41088+D.Field,D.Row[D.Field]);
        if (++D.Field == 10) { D.Field = 0; D.CommitState = 2; D.Continuation = 5; }
        break;
    case 5:
    {
        D.CommitState = 3;
        const uint32 F = D.Field == 9 ? 1 : D.Field == 0 ? 0 : D.Field+1;
        WriteDiagnosticWord(Base+F,D.Row[F]);
        if (++D.Field == 10) { D.Field = 0; D.CommitState = 4; D.Continuation = 6; }
        break;
    }
    case 6:
        if (D.bNewRow) { ObserveDiagnosticCounter(D.OccupiedRows); }
        D.Continuation = 0; D.CommitState = 0; D.RowIndex = 4096; break;
    case 7:
        switch (D.Field++)
        {
        case 0: ObserveDiagnosticCounter(D.OverflowPairs); break;
        case 1: D.OverflowFilter = AddDiagnosticValue(D.OverflowFilter,D.PairFilter); break;
        case 2: D.OverflowVM = AddDiagnosticValue(D.OverflowVM,D.PairVM); break;
        default:
            D.PairDiagnostic = uint64(DiagnosticWork)-D.DiagnosticStart;
            D.OverflowDiagnostic = AddDiagnosticValue(D.OverflowDiagnostic,D.PairDiagnostic);
            D.Continuation = 0; break;
        }
        break;
    default: return false;
    }
    return true;
}
void FSourceJob::ObserveDiagnosticShared1Nonfinite()
{
    if (DiagnosticOwner.IsEmpty() || SharedCount != 1 || !DiagnosticProducer.bActivePair ||
        DiagnosticProducer.bShared1Nonfinite) { return; }
    ObserveDiagnosticCounter(DiagnosticProducer.Shared1NonfiniteEntries);
    DiagnosticProducer.bShared1Nonfinite = true;
}
FIntersectionDiagnosticBinding::FIntersectionDiagnosticBinding(uint64 InMagic, uint32 InVersion,
    uint32 InWireBytes, const uint8 (&InProducerSha256)[32], const uint8 (&InEnumManifestSha256)[32],
    const uint8 (&InEnumManifestProducerSha256)[32])
    : Magic(InMagic), Version(InVersion), WireByteCount(InWireBytes), bSupplied(true)
{
    for (uint32 I=0; I<32; ++I)
    {
        ProducerSha256[I] = InProducerSha256[I];
        EnumManifestSha256[I] = InEnumManifestSha256[I];
        EnumManifestProducerSha256[I] = InEnumManifestProducerSha256[I];
    }
}
#if WITH_DEV_AUTOMATION_TESTS
FString FSourceJob::FrozenRunEnumMappingForTest()
{
    FString Mapping;
#define I08_ENUM(Type, Name) Mapping += FString::Printf(TEXT(#Type "." #Name "=%u\n"), uint32(Type::Name));
    I08_ENUM(EError,None) I08_ENUM(EError,WeldAmbiguity) I08_ENUM(EError,CollisionPressure)
    I08_ENUM(EError,WorkLimit) I08_ENUM(EError,ZeroVolume) I08_ENUM(EError,GeometryPending)
    I08_ENUM(EError,MaterialAmbiguity) I08_ENUM(EError,Accuracy) I08_ENUM(EError,InvalidState)
    I08_ENUM(EError,NonFinite) I08_ENUM(EError,Degenerate) I08_ENUM(EError,Oversize)
    I08_ENUM(EError,InvalidIndex) I08_ENUM(EError,InvalidUnits) I08_ENUM(EError,InvalidTransform)
    I08_ENUM(EError,OpenShell) I08_ENUM(EError,NonManifold) I08_ENUM(EError,ReversedEdge)
    I08_ENUM(EError,SelfIntersection) I08_ENUM(EError,AmbiguousParity) I08_ENUM(EError,Capacity)
    I08_ENUM(EError,Cancelled) I08_ENUM(EError,Budget) I08_ENUM(EError,Fault)
    I08_ENUM(EStage,Empty) I08_ENUM(EStage,PreparingVertices) I08_ENUM(EStage,PreparingTriangles)
    I08_ENUM(EStage,PreparingSettingsHash) I08_ENUM(EStage,InitializingTopology) I08_ENUM(EStage,Welding)
    I08_ENUM(EStage,PreparingWeldedTriangles) I08_ENUM(EStage,InsertingEdges) I08_ENUM(EStage,AuditingEdges)
    I08_ENUM(EStage,DiscoveringShells) I08_ENUM(EStage,AuditingShells) I08_ENUM(EStage,TopologyReady)
    I08_ENUM(EStage,BvhReady) I08_ENUM(EStage,CertifyingIntersections) I08_ENUM(EStage,IntersectionCertified)
    I08_ENUM(EStage,CertifyingContainment) I08_ENUM(EStage,ContainmentCertified) I08_ENUM(EStage,MarkingSurface)
    I08_ENUM(EStage,SurfaceMarked) I08_ENUM(EStage,SurfaceFailed) I08_ENUM(EStage,ClassifyingCenters)
    I08_ENUM(EStage,MembershipCertified) I08_ENUM(EStage,MembershipFailed) I08_ENUM(EStage,MembershipCancelled)
    I08_ENUM(EStage,ClassifyingEmptyComponents) I08_ENUM(EStage,FloodCertified) I08_ENUM(EStage,FloodFailed)
    I08_ENUM(EStage,FloodCancelled) I08_ENUM(EStage,PublishingCertified) I08_ENUM(EStage,CopyingClassified)
    I08_ENUM(EStage,Validating) I08_ENUM(EStage,BuildingBvh) I08_ENUM(EStage,Rasterizing)
    I08_ENUM(EStage,Flooding) I08_ENUM(EStage,Summarizing) I08_ENUM(EStage,Ready)
    I08_ENUM(EStage,Failed) I08_ENUM(EStage,Cancelled) I08_ENUM(EStage,SelectingCanonicalLattice)
    I08_ENUM(EExactPhase,Empty) I08_ENUM(EExactPhase,Initialize) I08_ENUM(EExactPhase,Idle)
    I08_ENUM(EExactPhase,Setup) I08_ENUM(EExactPhase,Clear) I08_ENUM(EExactPhase,Decode)
    I08_ENUM(EExactPhase,Copy) I08_ENUM(EExactPhase,Compare) I08_ENUM(EExactPhase,Add)
    I08_ENUM(EExactPhase,Subtract) I08_ENUM(EExactPhase,Multiply) I08_ENUM(EExactPhase,RowCarry)
    I08_ENUM(EExactPhase,Normalize) I08_ENUM(EExactPhase,LowScan) I08_ENUM(EExactPhase,LowBits)
    I08_ENUM(EExactPhase,Compact) I08_ENUM(EExactPhase,CompactTop) I08_ENUM(EExactPhase,Publish)
    I08_ENUM(EExactPhase,Complete) I08_ENUM(EExactPhase,Failed)
    I08_ENUM(EContactState,Pending) I08_ENUM(EContactState,Filtering)
    I08_ENUM(EContactState,Refining) I08_ENUM(EContactState,Completed)
#undef I08_ENUM
    return Mapping;
}
#endif
bool FIntersectionDiagnosticBinding::IsFrozenFixtureValidated() const
{
#if WITH_DEV_AUTOMATION_TESTS
    return bFrozenFixtureValidated && FrozenFixtureThread == FPlatformTLS::GetCurrentThreadId() &&
        Status() == EDiagnosticBindingStatus::SuppliedUnverified;
#else
    return false;
#endif
}
EDiagnosticBindingStatus FIntersectionDiagnosticBinding::Status() const
{
    if (!bSupplied) { return EDiagnosticBindingStatus::Unresolved; }
    if (Magic != 0x3258443148525352ull || Version != 3 ||
        WireByteCount != FIntersectionDiagnosticHandle::WireBytes)
    { return EDiagnosticBindingStatus::InvalidWireIdentity; }
    uint8 ProducerBits = 0, ManifestBits = 0, ProducerDifference = 0;
    for (uint32 I=0; I<32; ++I)
    {
        ProducerBits |= ProducerSha256[I];
        ManifestBits |= EnumManifestSha256[I];
        ProducerDifference |= ProducerSha256[I] ^ EnumManifestProducerSha256[I];
    }
    if (!ProducerBits) { return EDiagnosticBindingStatus::MissingProducerDigest; }
    if (!ManifestBits) { return EDiagnosticBindingStatus::MissingEnumManifest; }
    if (ProducerDifference) { return EDiagnosticBindingStatus::EnumManifestProducerMismatch; }
    return EDiagnosticBindingStatus::SuppliedUnverified;
}
const TCHAR* FIntersectionDiagnosticBinding::StatusReason(EDiagnosticBindingStatus Status)
{
    switch (Status)
    {
    case EDiagnosticBindingStatus::Unresolved: return TEXT("producer freeze binding unresolved");
    case EDiagnosticBindingStatus::InvalidWireIdentity: return TEXT("binding requires v3 magic/version/wire bytes");
    case EDiagnosticBindingStatus::MissingProducerDigest: return TEXT("producer SHA256 missing");
    case EDiagnosticBindingStatus::MissingEnumManifest: return TEXT("source-bound enum manifest identity missing");
    case EDiagnosticBindingStatus::EnumManifestProducerMismatch: return TEXT("enum manifest producer identity mismatch");
    case EDiagnosticBindingStatus::SuppliedUnverified: return TEXT("binding supplied; trusted freeze and full enum mapping unverified; export blocked");
    default: return TEXT("invalid binding status; export blocked");
    }
}
void FSourceJob::ResetDiagnosticAttempt()
{
    DiagnosticProducer = {};
    DiagnosticRequest = {}; CapturedDiagnosticBinding = {};
    DiagnosticAdmissionState = EDiagnosticAdmission::None;
    DiagnosticWork = DiagnosticPreparationWork = 0; DiagnosticSemanticSetup = 0;
    bDiagnosticRequestBound = bDiagnosticWrapperAllowance = bDiagnosticSealed = false;
}
bool FSourceJob::RequestIntersectionDiagnostic(const FIntersectionDiagnosticRequest& Request)
{
    if (!bNativeBound || !NativeGuard || !NativeGuard->Bytes() || !Request.Generation || Request.Generation <= DiagnosticLastGeneration || Request.Ledger == EDiagnosticLedger::None ||
        Request.Binding.Status() != EDiagnosticBindingStatus::SuppliedUnverified ||
        DiagnosticReplacementBlocked() || DiagnosticRequest.Generation ||
        (Stage != EStage::Empty && (CountersValue.TotalUnits != 0 || IsFailed() || IsDone())) ||
        (OwnerThread && OwnerThread != FPlatformTLS::GetCurrentThreadId())) { return false; }
    DiagnosticRequest = Request; CapturedDiagnosticBinding = Request.Binding;
    DiagnosticLastGeneration = Request.Generation;
    bDiagnosticRequestBound = Stage != EStage::Empty; return true;
}
bool FSourceJob::GrantDiagnosticWrapperAllowance(int64 AlreadyPaidPreparationWork, const TCHAR** Refusal)
{
    if (Refusal) { *Refusal = nullptr; }
    const TCHAR* Reason = nullptr;
    if (DiagnosticRequest.Ledger != EDiagnosticLedger::Wrapper) { Reason = TEXT("ledger is not Wrapper"); }
    else if (bDiagnosticWrapperAllowance) { Reason = TEXT("previous one-use allowance still pending"); }
    else if (AlreadyPaidPreparationWork <= DiagnosticPreparationWork) { Reason = TEXT("paid preparation mirror is not increasing"); }
    else if (OwnerThread != FPlatformTLS::GetCurrentThreadId()) { Reason = TEXT("owner thread mismatch"); }
    if (Reason) { if (Refusal) { *Refusal = Reason; } return false; }
    DiagnosticPreparationWork = AlreadyPaidPreparationWork; bDiagnosticWrapperAllowance = true; return true;
}
bool FSourceJob::DiagnosticDebit()
{
    if (CountersValue.PumpUnits >= ActivePumpLimit) { return false; }
    if (CountersValue.IntersectionWork >= IntersectionLimit)
    { Fail(EError::WorkLimit,TEXT("diagnostic intersection ceiling")); return false; }
    if (IntersectionFaultAfter == 0) { Fail(EError::Fault,TEXT("diagnostic counted record fault")); return false; }
    if (DiagnosticRequest.Ledger == EDiagnosticLedger::Direct)
    {
        if (CountersValue.TotalUnits >= DeclaredSettings.MaxPreparationUnits)
        { Fail(EError::WorkLimit,TEXT("diagnostic direct preparation ceiling")); return false; }
    }
    else if (DiagnosticRequest.Ledger != EDiagnosticLedger::Wrapper || !bDiagnosticWrapperAllowance)
    { Fail(EError::InvalidState,TEXT("diagnostic missing one-use wrapper allowance")); return false; }
    bDiagnosticWrapperAllowance = false;
    if (!Consume(1)) { return false; }
    ++CountersValue.IntersectionWork; ++DiagnosticWork;
    if (IntersectionFaultAfter > 0) { --IntersectionFaultAfter; }
    return true;
}
FResult FSourceJob::PumpDiagnosticAdmission()
{
    while (CountersValue.PumpUnits < ActivePumpLimit && DiagnosticAdmissionState == EDiagnosticAdmission::Admitting)
    {
        if (DiagnosticVm.Records() < FIntersectionDiagnosticHandle::AdmissionUnits)
        {
            if (!DiagnosticDebit()) { return Failure; }
            // No fixture Pump: production ledger owns debit, persistent raw state owns one action.
            const uint32 Record = DiagnosticVm.Paid++;
            if (!DiagnosticVm.Execute(Record))
            {
                DiagnosticVm.Cancel(); DiagnosticAdmissionState = EDiagnosticAdmission::Refused;
                return Fail(EError::Budget,TEXT("diagnostic admission refused"));
            }
            if (DiagnosticVm.Paid == FIntersectionDiagnosticHandle::AdmissionUnits)
            {
                DiagnosticVm.bReady = true;
                if (!DiagnosticVm.Take(DiagnosticOwner)) { return Fail(EError::InvalidState,TEXT("diagnostic owner transfer")); }
                DiagnosticOwner.Storage->State = EIntersectionDiagnosticStatus::Running;
            }
        }
        else
        {
            // Separately paid semantic initialization, never erases the admission ledger.
            if (!DiagnosticDebit()) { return Failure; }
            --DiagnosticWork; // Semantic setup is intersection work, not diagnostic work.
            if (DiagnosticSemanticSetup == 0)
            {
                if (!ReserveArray(sizeof(FExactCursor),IntersectionCharge)) { return Fail(EError::Budget,TEXT("intersection cursor reservation")); }
                IntersectionCursor = MakeUnique<FExactCursor>();
                const FResult ArenaResult = IntersectionCursor->Begin(Budget.ToSharedRef(),ContactSlots);
                if (ArenaResult.Error != EError::None) { return Fail(ArenaResult.Error,TEXT("intersection owned arena")); }
            }
            else if (DiagnosticSemanticSetup == 1)
            {
                const FResult QueryResult = BeginNodePairQuery(DiagnosticRequestedQueryLimit);
                if (QueryResult.Error != EError::None) { return Fail(QueryResult.Error,TEXT("intersection query begin failed")); }
            }
            else
            {
                IntersectionPair = {}; bIntersectionCandidatePending = false;
                ContactState = EContactState::Completed; ContactPC = SharedCount = SharedScan = ContactAxis = 0;
                SharedBase[0] = SharedBase[1] = 0; NormalAxis[0] = NormalAxis[1] = INDEX_NONE;
                bContactArithmeticActive = bContactInside = bForcePairVM = false;
                IntersectionSetupRemaining = 3;
                Stage = EStage::CertifyingIntersections; DiagnosticAdmissionState = EDiagnosticAdmission::Ready;
            }
            ++DiagnosticSemanticSetup;
        }
    }
    return Failure;
}
bool FSourceJob::TakeIntersectionDiagnostic(FIntersectionDiagnosticHandle& EmptyOut)
{
    if (!CapturedDiagnosticBinding.IsFrozenFixtureValidated() || !EmptyOut.IsEmpty() || DiagnosticOwner.IsEmpty() || !bDiagnosticSealed ||
        OwnerThread != FPlatformTLS::GetCurrentThreadId()) { return false; }
    DiagnosticOwner.Storage->State = EIntersectionDiagnosticStatus::Detached;
    EmptyOut = MoveTemp(DiagnosticOwner); return true;
}
bool FSourceJob::DiscardIntersectionDiagnostic()
{
    if (OwnerThread && OwnerThread != FPlatformTLS::GetCurrentThreadId()) { return false; }
    DiagnosticVm.Cancel(); DiagnosticOwner.Discard();
    DiagnosticRequest = {}; CapturedDiagnosticBinding = {};
    bDiagnosticRequestBound = false; return true;
}
uint64 FSourceJob::DiagnosticMetadataWord(uint32 Word, uint64 Outcome, uint64 Origin) const
{
    // Only observed digits are populated; no derived completion or export-valid claim.
    // Active and pending metadata freeze under the existing prepaid seal tariff.
    const auto& D = DiagnosticProducer;
    const bool HasCandidate = D.CandidateOrdinal != 0;
    const bool HasTriangles = HasCandidate && WorkTriangles.IsValidIndex(D.Pair.Triangle) && WorkTriangles.IsValidIndex(D.Pair.OtherTriangle);
    if (Word >= 64 && Word < 96)
    {
        const uint32 F = Word-64;
        if (F == 0)
        {
            uint64 Mask = 1;
            if (HasCandidate) { Mask |= 0xc000000eull; }
            if (HasTriangles) { Mask |= 0x00000ff0ull; }
            if (D.bActivePair || D.bPairTerminal) { Mask |= 0x07fff000ull; }
            if (D.bEligible && D.bIdentityReady && !D.bSignMismatch) { Mask |= 0x38000000ull; }
            return Mask;
        }
        if (F == 30) { return !HasCandidate ? 3 : D.bShared1Nonfinite ? 2 : bForcePairVM ? 1 : 0; }
        if (F == 31) { return 17; }
        if (F == 27) { return D.IntervalSignature; }
        if (F == 28) { return D.bSignMismatch ? D.MismatchSignature : D.ExactSignature; }
        if (!HasCandidate) { return ~uint64(0); }
        if (F == 1) { return D.CandidateOrdinal; }
        if (F == 2) { return uint64(int64(D.Pair.Triangle)); }
        if (F == 3) { return uint64(int64(D.Pair.OtherTriangle)); }
        if (F >= 4 && F <= 9 && HasTriangles)
        {
            const auto& T = WorkTriangles[F < 7 ? D.Pair.Triangle : D.Pair.OtherTriangle];
            const uint32 Local = (F-4)%3;
            return Local == 0 ? T.A : Local == 1 ? T.B : T.C;
        }
        if (F == 10 || F == 11)
        {
            const int32 T = F == 10 ? D.Pair.Triangle : D.Pair.OtherTriangle;
            return TriangleShell.IsValidIndex(T) ? uint64(int64(TriangleShell[T])) : ~uint64(0);
        }
        switch (F)
        {
        case 12: return D.bFailureContext ? D.SavedSharedCount : SharedCount;
        case 13: return D.bFailureContext ? D.SavedSharedScan : SharedScan;
        case 14: return SharedBase[0];
        case 15: return SharedBase[1];
        case 16: return D.bFailureContext ? D.SavedContactState : uint64(ContactState);
        case 17: return uint64(int64(D.bFailureContext ? D.SavedContactPC : ContactPC));
        case 18: return uint64(int64(D.bFailureContext ? D.SavedExactPhase : IntersectionCursor ? int32(IntersectionCursor->State()) : -1));
        case 19: return bContactArithmeticActive ? 1 : 0;
        case 20: return D.bFailureContext ? D.SavedFilterStep : PairFilterStep;
        case 21: return uint64(int64(D.bFailureContext ? D.SavedFilterPC : PairFilterPC));
        case 22: return PairFilterPlane;
        case 23: return PairFilterVertex;
        case 24: return uint64(int64(PairFilterExponent));
        case 25: return uint64(int64(PairFilterSign));
        case 26: return uint64(PairSeparatedMask) | (uint64(PairNonzeroMask)<<2);
        case 27: case 28: return 0;
        case 29: return D.NormalSuccessMask;
        default: return ~uint64(0);
        }
    }
    if (Word >= 96 && Word < 128)
    {
        switch (Word-96)
        {
        case 0: return D.Continuation == 10 ? 4 : D.Continuation == 11 ? 5 : D.Continuation >= 12 ? 6 : D.Continuation == 9 ? 7 : !D.Continuation ? 0 : D.Continuation <= 2 ? 9 : D.Continuation <= 4 ? 10 : D.Continuation == 5 ? 11 : 12;
        case 1: return !D.Continuation ? 4 : D.Continuation >= 9 || D.Continuation <= 3 ? 0 : 2;
        case 2: return D.Continuation == 12 ? D.ExactProbeStep : D.Continuation == 9 ? 0 : D.Field;
        case 3: return uint64(int64(D.bSignMismatch ? D.ObservationPC : D.Continuation == 9 ? D.PendingNormalPC : D.Continuation == 12 ? D.ExactProbePC : D.Continuation >= 11 ? D.ObservationPC : INDEX_NONE));
        case 4: return uint64(int64(D.bSignMismatch ? D.ObservationPlane : D.Continuation == 9 ? D.PendingNormalAxis : D.Continuation >= 11 ? D.ObservationPlane : INDEX_NONE));
        case 5: return D.bSignMismatch || D.Continuation >= 11 ? uint64(int64(D.ObservationLocal)) : ~uint64(0);
        case 6: return D.bSignMismatch || D.Continuation == 13 ? uint64(int64(D.ObservationSlot)) : ~uint64(0);
        case 7: return D.bSignMismatch || D.Continuation == 11 || D.Continuation == 13 ? uint64(int64(D.ObservationSign)) : 0;
        case 8: return D.Continuation == 11 ? D.ObservationDigit : 0;
        case 9: return D.Key;
        case 10: return D.ProbeStart;
        case 11: return D.RowIndex;
        case 12: return D.Probes;
        case 13: return D.RowIndex;
        case 14: return D.Continuation == 4 ? D.Field : D.Continuation == 5 || D.Continuation == 6 ? 10 : 0;
        case 15: return D.Continuation == 5 ? D.Field : D.CommitState == 4 ? 10 : 0;
        case 16: return D.CommitState;
        case 17: return D.bPairTerminal ? D.PairFilter : uint64(CountersValue.PairFilterWork)-D.FilterStart;
        case 18: return D.bPairTerminal ? D.PairVM : uint64(CountersValue.PairVMWork)-D.VMStart;
        case 19: return D.bPairTerminal ? D.PairExact : uint64(CountersValue.PairVMExactWork)-D.ExactStart;
        case 20: return HasCandidate ? uint64(DiagnosticWork)-D.DiagnosticStart : 0;
        case 21: return D.PairRepeatCount;
        case 22: return D.Outcome;
        case 23: return D.TerminalPC;
        case 24: return uint64(D.TerminalError);
        case 25: return D.Disposition;
        case 26: return uint64(D.SharedLocal[0]) | (uint64(D.SharedLocal[1]) << 8);
        case 27: return uint64(D.NonsharedLocal[0]) | (uint64(D.NonsharedLocal[1]) << 8) |
            (uint64(D.NonsharedLocal[2]) << 16) | (uint64(D.NonsharedLocal[3]) << 24);
        case 28: return D.Continuation ? 1 : 0;
        case 29: return D.bFailureContext ? 3 : 0;
        case 30: return Origin;
        default: return 0;
        }
    }
    switch (Word)
    {
    case 0: return 0x3258443148525352ull;
    case 1: return 3;
    case 2: return FIntersectionDiagnosticHandle::WireBytes;
    case 3: return DiagnosticOwner.Generation();
    case 4: return 2ull | (DiagnosticAdmissionState == EDiagnosticAdmission::Ready ? 1ull : 0ull) |
        (D.Continuation ? 8ull : 0ull) | (D.bOverflow ? 16ull : 0ull) | (D.bSignMismatch ? 32ull : 0ull) | (D.CommitState == 3 ? 128ull : 0ull);
    case 5: case 6: case 7: case 8:
    {
        uint64 DigestWord = 0;
        for (uint32 B=0; B<8; ++B)
        { DigestWord |= uint64(CapturedDiagnosticBinding.ProducerDigestByte((Word-5)*8+B)) << (B*8); }
        return DigestWord;
    }
    case 9: return IdentityValue.MeshHash;
    case 10: return IdentityValue.SourceHash;
    case 11: return IdentityValue.TransformHash;
    case 12: return IdentityValue.MaterialHash;
    case 13: return IdentityValue.LOD;
    case 14: return IdentityValue.SettingsVersion;
    case 15: return Outcome;
    case 16: return uint64(Failure.Error);
    case 17: return uint64(Stage);
    case 18: return uint64(int64(ContactPC));
    case 19: return IntersectionLimit;
    case 20: return DiagnosticRequestedQueryLimit;
    case 21: return CountersValue.IntersectionWork;
    case 22: return CountersValue.PairFilterWork;
    case 23: return CountersValue.PairVMWork;
    case 24: return CountersValue.PairVMExactWork;
    case 25: return CountersValue.IntersectionWork-DiagnosticWork-CountersValue.PairFilterWork-CountersValue.PairVMWork;
    case 26: return DiagnosticWork;
    case 27: return DiagnosticRequest.Ledger == EDiagnosticLedger::Wrapper ? DiagnosticPreparationWork : CountersValue.TotalUnits;
    case 28: return DiagnosticProducer.CandidateEntries;
    case 29: return DiagnosticProducer.AabbRejected;
    case 30: return DiagnosticProducer.bScanPending ? 1 : 0;
    case 31: return DiagnosticProducer.Shared[0];
    case 32: return DiagnosticProducer.Shared[1];
    case 33: return DiagnosticProducer.Shared[2];
    case 34: return DiagnosticProducer.DuplicateRejects;
    case 35: return DiagnosticProducer.InvalidIndexRejects;
    case 36: return DiagnosticProducer.Shared1NaturalEntries;
    case 37: return DiagnosticProducer.Shared1ForcedEntries;
    case 38: return DiagnosticProducer.Shared1NonfiniteEntries;
    case 39: return DiagnosticProducer.PairTerminalsCommitted;
    case 40: return DiagnosticProducer.bActivePair ? 1 : 0;
    case 41: return D.OccupiedRows;
    case 42: return D.OverflowPairs;
    case 43: return D.OverflowFilter;
    case 44: return D.OverflowVM;
    case 45: return D.OverflowDiagnostic;
    case 46: return D.IntervalCount;
    case 47: return D.ExactFirstCount;
    case 48: return D.ExactRepeatCount;
    case 49: return D.NormalSuccessCount;
    case 50: return DiagnosticProducer.bOverflow ? 1 : 0;
    case 51: return D.bSignMismatch ? 1 : 0;
    case 52: return FIntersectionDiagnosticHandle::WireBytes;
    case 53: return 256;
    case 54: return 393216;
    case 56: return 41104;
    case 57: return 328832;
    case 58: return 256;
    case 59: return uint64(IntersectionFaultAfter);
    case 62: return 1;
    case 127: return Origin;
    default: return 0;
    }
}
void FSourceJob::SealIntersectionDiagnostic(uint64 Outcome, uint64 Origin)
{
    if (bDiagnosticSealed || DiagnosticOwner.IsEmpty()) { return; }
    if (OwnerThread != FPlatformTLS::GetCurrentThreadId()) { UE_LOG(LogTemp,Fatal,TEXT("diagnostic seal wrong thread")); }
    auto* S = DiagnosticOwner.Storage;
    if (S->SealTokens != 256) { UE_LOG(LogTemp,Fatal,TEXT("diagnostic seal underfunded")); }
    uint64 Snapshot[128];
    for (uint32 I=0; I<128; ++I) { --S->SealTokens; Snapshot[I] = DiagnosticMetadataWord(I,Outcome,Origin); }
    for (uint32 I=0; I<128; ++I)
    {
        --S->SealTokens; const uint64 Value = Snapshot[I];
        for (uint32 B=0; B<8; ++B) { S->Slab[I*8+B] = uint8(Value >> (B*8)); }
    }
    S->State = EIntersectionDiagnosticStatus::Sealed; bDiagnosticSealed = true;
}

TUniquePtr<FSourceJob> FSourceJob::CreateGuarded(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    FNativeObjectGuard& Guard)
{
    if (!Guard.CanAdmit(Budget,sizeof(FSourceJob))) { return nullptr; }
    return TUniquePtr<FSourceJob>(new FSourceJob(Guard));
}
FSourceJob::FSourceJob(FNativeObjectGuard& Guard) : bNativeBound(Guard.Bind(this,sizeof(FSourceJob))),
    NativeAdmission(Guard.AdmissionIdentity()), NativeGuard(&Guard)
{
#if WITH_DEV_AUTOMATION_TESTS
    FNativeLifetimeScope::Record(ENativeLifetimeEvent::ConstructJob,Guard.Bytes(),0,this);
#endif
}
FSourceJob::~FSourceJob()
{
    Cancel(); ReleaseWorkspace();
#if WITH_DEV_AUTOMATION_TESTS
    FNativeLifetimeScope::Record(ENativeLifetimeEvent::DestroyJob,NativeGuardBytes(),0,this);
#endif
}
uint64 FSourceJob::HashInput(const FMeshInput& Input)
{
    uint64 H = Mix(Mix(1469598103934665603ull,uint64(Input.Vertices.Num())),uint64(Input.Triangles.Num()));
    H = Mix(H,Input.Units == TEXT("cm") ? 0x636dull : 0x6dull);
    for (const FSourceVertex& V : Input.Vertices) { H = Mix(H,Bits(V.Position.X)); H = Mix(H,Bits(V.Position.Y)); H = Mix(H,Bits(V.Position.Z)); }
    for (const FSourceTriangle& T : Input.Triangles) { H = Mix(H,T.A); H = Mix(H,T.B); H = Mix(H,T.C); H = Mix(H,T.Material); }
    return H;
}
uint64 FSourceJob::HashSettings(const FVoxelSettings& S, const FTransform3f& T, uint32 LOD)
{
    FSourceJob Helper; Helper.DeclaredSettings = S; Helper.IdentityValue.LOD = LOD; Helper.InputMatrix = T.ToMatrixWithScale();
    uint64 H = 1469598103934665603ull;
    for (int32 I = 0; I < DeclaredSettingsWordCount; ++I) { H = Mix(H,Helper.SettingsWord(I)); }
    return Mix(Mix(H,DeclaredGeometryCacheDomain),CanonicalLatticeVersion);
}
bool FSourceJob::ReserveArray(uint64 Bytes, RuneRoomSparseVoxel::FReservation& Charge)
{
    return Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
        Bytes + RuneRoomSparseVoxel::AllocationAllowance, Charge) == RuneRoomSparseVoxel::EResult::Ok;
}
void FSourceJob::ReleaseWorkspace()
{
    Canonical.Reset(); // Invalidate staging before reservations/strong budget ownership release.
    ReleasePublication();
    ReleaseEmptyFlood();
    ReleaseMembership();
    ReleaseSurface();
    ContainmentCursor.Reset();
    VertexIncidence.Empty(); VertexSeed.Empty(); ContainmentShells.Empty(); ContainmentValue = {};
    ContainmentScratchCharge.Reset(); ContainmentCharge.Reset();
    ContainmentFaultAfter = -1;
    IntersectionCursor.Reset(); IntersectionCharge.Reset(); bIntersectionCandidatePending = false;
    ContactState = EContactState::Completed; bContactArithmeticActive = bContactInside = false;
    bForcePairVM = false; PairFilterPC = -1; PairFilterStep = PairSeparatedMask = PairNonzeroMask = 0;
    ContactPC = SharedCount = SharedScan = IntersectionSetupRemaining = 0; IntersectionFaultAfter = -1; CancelQuery(); PrimitiveBounds.Empty(); SortTemp.Empty(); BvhTempCharge.Reset(); BvhSortCharge.Reset(); TaskCount = 0;
    CertificateCursor = 0;
#if WITH_DEV_AUTOMATION_TESTS
    bForceOldBvhForTest = false; BvhFaultAfterForTest = -1;
#endif
    Builder.Cancel();
    WorldVertices.Empty(); WorkTriangles.Empty(); TriangleOrder.Empty(); Nodes.Empty();
    BorrowedInput = nullptr; BorrowedClassified = nullptr;
    WeldSlots.Empty(); VertexWeld.Empty(); Neighbors.Empty(); TriangleShell.Empty(); ShellStack.Empty(); ShellAudits.Empty();
    TopologyCharge.Reset(); WeldCharge.Reset(); AdjacencyCharge.Reset(); ShellStackCharge.Reset();
    EdgeCapacity = WeldCapacity = 0;
    Surface.Empty(); Inside.Empty(); FloodVisited.Empty(); FloodQueue.Empty(); Edges.Empty(); Classified.Empty();
    WorkingCharge.Reset(); InputCharge.Reset(); QueueCharge.Reset(); OrderCharge.Reset();
    NodesCharge.Reset(); EdgesCharge.Reset(); ClassifiedCharge.Reset(); VisitedCharge.Reset();
}
void FSourceJob::InvalidateCanonicalLattice()
{
    bCanonicalPublished = false; CanonicalValue = {}; ClassifiedIdentityCursor = 0;
}
uint64 FSourceJob::CanonicalIdentityWord(int32 Index)
{
    if (Index == 0) { CanonicalValue.DimensionsValue = Voxel.Dimensions; return CanonicalIdentityDomain; }
    if (Index == 1) { return CanonicalLatticeVersion; }
    if (Index < 5)
    {
        const int32 Axis = Index - 2;
        CanonicalValue.OriginWords[Axis] = Bits(Voxel.Origin[Axis]);
        return CanonicalValue.OriginWords[Axis];
    }
    const int32 Axis = Index - 5;
    CanonicalValue.SizeWords[Axis] = Bits(Voxel.CellSize[Axis]);
    return CanonicalValue.SizeWords[Axis];
}
FResult FSourceJob::Fail(EError Error, const TCHAR* Message)
{
    InvalidateCanonicalLattice();
    if (Stage == EStage::CertifyingIntersections)
    {
        UE_LOG(LogTemp, Display, TEXT("SOURCE_INTERSECTION_TERMINAL error=%d reason=%s snapshot={%s}"),
            int32(Error),Message,*ProgressDiagnostic());
    }
    if (Stage == EStage::CertifyingIntersections && DiagnosticProducer.CandidateOrdinal != 0)
    { CaptureDiagnosticPairState(Error); }
    Failure = {Error, Message};
    SealIntersectionDiagnostic(Error == EError::WorkLimit ? 5 : Error == EError::Fault ? 7 : 10,2);
    if (DiagnosticAdmissionState == EDiagnosticAdmission::Admitting) { DiagnosticVm.Cancel(); DiagnosticAdmissionState = EDiagnosticAdmission::Refused; }
    TopologyValue.bGeometryIntersectionVerified = false; Stage = EStage::Failed;
    ReleaseWorkspace(); Budget.Reset(); return Failure;
}
FString FSourceJob::ProgressDiagnostic() const
{
    const FString Base = FString::Printf(TEXT("cert-stage=%d total=%lld pump=%lld intersection=%lld/%lld candidates=%lld filters=%lld fallbacks=%lld filter-work=%lld vm-work=%lld contact=%d pc=%d exact=%d containment=%lld/%lld shell=%d target=%d surface=%lld/%lld triangle=%d/%d axis=%d boundary=%d phase=%d sat=%d pc=%d exact=%d surface-candidates=%lld marks=%lld zero-skips=%lld coordinate-skips=%lld membership=%lld/%lld cell=%d phase=%d node-visits=%lld leaf-attempts=%lld tests=%lld flood=%lld/%lld visits=%lld failure=%d detail=%s"),
        int32(Stage),CountersValue.TotalUnits,CountersValue.PumpUnits,CountersValue.IntersectionWork,IntersectionLimit,
        CountersValue.IntersectionCandidates,CountersValue.CertifiedPairFilters,CountersValue.PairFilterFallbacks,
        CountersValue.PairFilterWork,CountersValue.PairVMWork,
        int32(ContactState),ContactPC,IntersectionCursor?int32(IntersectionCursor->State()):-1,
        CountersValue.ContainmentWork,ContainmentLimit,ContainmentShell,ContainmentTarget,
        CountersValue.SurfaceWork,SurfaceLimit,SurfaceTriangle,WorkTriangles.Num(),SurfaceAxis,SurfaceBoundary,int32(SurfacePhase),SurfaceSatAxis,SurfaceSatPC,
        SurfaceCursor?int32(SurfaceCursor->State()):-1,CountersValue.SurfaceCandidates,CountersValue.SurfaceMarks,
        CountersValue.SurfaceZeroAxisSkips,CountersValue.SurfaceCoordinateAxisSkips,CountersValue.MembershipWork,MembershipLimit,MembershipCellIndex,int32(MembershipPhase),
        CountersValue.MembershipNodeVisits,CountersValue.MembershipLeafAttempts,CountersValue.MembershipTriangleTests,
        CountersValue.FloodWork,EmptyFloodLimit,CountersValue.FloodVisits,int32(Failure.Error),*Failure.Detail);
    return Base + FString::Printf(TEXT(" vm-exact-work=%lld shared1-pairs=%lld shared1-accept=%lld shared1-fallback=%lld shared1-aggregation-elisions=%lld shared1-filter-work=%lld shared1-vm-work=%lld intersection-other-work=%lld"),
        CountersValue.PairVMExactWork,CountersValue.Shared1Pairs,CountersValue.Shared1Accepts,
        CountersValue.Shared1Fallbacks,CountersValue.Shared1AggregationElisions,
        CountersValue.Shared1FilterWork,CountersValue.Shared1VMWork,
        CountersValue.IntersectionWork-CountersValue.PairFilterWork-CountersValue.PairVMWork);
}
bool FSourceJob::Consume(int32 Units)
{
    if (Units < 0 || CountersValue.PumpUnits + Units > ActivePumpLimit) { return false; }
    CountersValue.PumpUnits += Units; CountersValue.TotalUnits += Units; return true;
}
bool FSourceJob::TableCapacity(int32 Entries, int32& Capacity)
{
    Capacity = 0;
    if (Entries <= 0 || uint64(Entries) > uint64(MaxTopologyCapacity) / 2) { return false; }
    const uint64 Required = uint64(Entries) * 2;
    uint64 Power = 2;
    while (Power < Required) { Power <<= 1; }
    if (Power > uint64(MaxTopologyCapacity)) { return false; }
    Capacity = int32(Power); return true;
}
FResult FSourceJob::AllocateTopology(int32 V, int32 T)
{
    if (V <= 0 || V > MaxVertices || T <= 0 || T > MaxTriangles ||
        !TableCapacity(V,WeldCapacity) || !TableCapacity(T * 3,EdgeCapacity))
    { return Fail(EError::Capacity,TEXT("input-sized topology capacity")); }
    if ((!NativeGuard && !ReserveArray(sizeof(FSourceJob), WorkingCharge)) ||
        !ReserveArray(uint64(V) * sizeof(FVector3f) + uint64(T) * sizeof(FSourceTriangle) + RuneRoomSparseVoxel::AllocationAllowance, InputCharge) ||
        !ReserveArray(uint64(T) * sizeof(int32), OrderCharge) ||
        !ReserveArray(uint64(EdgeCapacity) * sizeof(FEdgeSlot), EdgesCharge) ||
        !ReserveArray(uint64(WeldCapacity) * sizeof(FWeldSlot), WeldCharge) ||
        !ReserveArray(uint64(T) * 3 * sizeof(int32), AdjacencyCharge) ||
        !ReserveArray(uint64(T) * sizeof(int32), ShellStackCharge) ||
        !ReserveArray(uint64(V) * sizeof(int32) + uint64(T) * (sizeof(int32) + sizeof(FShellAudit)) +
            2 * RuneRoomSparseVoxel::AllocationAllowance, TopologyCharge))
    { return Fail(EError::Budget, TEXT("topology reservation")); }
    WorldVertices.SetNumUninitialized(V); WorkTriangles.SetNumUninitialized(T); TriangleOrder.SetNumUninitialized(T);
    Edges.SetNumUninitialized(EdgeCapacity); WeldSlots.SetNumUninitialized(WeldCapacity); VertexWeld.SetNumUninitialized(V);
    Neighbors.SetNumUninitialized(T * 3); TriangleShell.SetNumUninitialized(T); ShellStack.SetNumUninitialized(T);
    ShellAudits.Reserve(T);
    if (WorldVertices.GetAllocatedSize() + WorkTriangles.GetAllocatedSize() > InputCharge.GetBytes() ||
        TriangleOrder.GetAllocatedSize() > OrderCharge.GetBytes() || Edges.GetAllocatedSize() > EdgesCharge.GetBytes() ||
        WeldSlots.GetAllocatedSize() > WeldCharge.GetBytes() ||
        Neighbors.GetAllocatedSize() > AdjacencyCharge.GetBytes() || ShellStack.GetAllocatedSize() > ShellStackCharge.GetBytes() ||
        VertexWeld.GetAllocatedSize() + TriangleShell.GetAllocatedSize() + ShellAudits.GetAllocatedSize() > TopologyCharge.GetBytes())
    { return Fail(EError::Budget, TEXT("topology allocator capacity")); }
    return {};
}
FResult FSourceJob::Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget, const FMeshInput& Input,
    const FVoxelSettings& Settings, uint32 LOD, FSourceJob*& OutOwner)
{
    OutOwner = nullptr;
    InvalidateCanonicalLattice();
    if ((NativeGuard && !HasNativeGuard(InBudget)) || (DiagnosticRequest.Generation && !HasNativeGuard(InBudget)))
    { return {EError::Budget,TEXT("native Job lifetime guard required/mismatched")}; }
    if (DiagnosticReplacementBlocked()) { return {EError::InvalidState,TEXT("diagnostic generation still owned")}; }
    const FIntersectionDiagnosticRequest Queued = DiagnosticRequest;
    RuneRoomSparseVoxel::FSource Previous = Output; Cancel(); ReleaseWorkspace(); Output = MoveTemp(Previous);
    ResetDiagnosticAttempt(); DiagnosticRequest = Queued; CapturedDiagnosticBinding = Queued.Binding;
    bDiagnosticRequestBound = Queued.Generation != 0;
    OwnerThread = FPlatformTLS::GetCurrentThreadId();
    CountersValue = {}; SupportValue = {}; AccuracyValue = {}; IdentityValue = {}; TopologyValue = {}; Failure = {};
    Cursor = SubCursor = FloodCursor = NeighborCursor = ProbeCount = EdgeSide = StackCount = SeedCursor = 0;
    ActiveTriangle = ActiveShell = RootNode = WeldCandidate = INDEX_NONE;
    bProbeActive = bClassified = bSummaryEntered = false;
    int32 Cells = 0;
    if (Input.Vertices.Num() <= 0 || Input.Vertices.Num() > MaxVertices || Input.Triangles.Num() <= 0 || Input.Triangles.Num() > MaxTriangles)
    { return Fail(EError::Oversize, TEXT("mesh limits")); }
    if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Settings.Dimensions, Cells))
    { return Fail(EError::Capacity, TEXT("sparse dimensions")); }
    if (!(!Settings.CellSize.ContainsNaN()) || !(!Settings.Origin.ContainsNaN()) || Settings.CellSize.X <= 0 || Settings.CellSize.Y <= 0 || Settings.CellSize.Z <= 0 ||
        !FMath::IsFinite(Settings.WeldToleranceMeters) || Settings.WeldToleranceMeters <= 0 ||
        !FMath::IsFinite(Settings.MinimumAreaSquaredMeters4) || Settings.MinimumAreaSquaredMeters4 <= 0 ||
        !FMath::IsFinite(Settings.MinimumShellVolumeMeters3) || Settings.MinimumShellVolumeMeters3 <= 0 ||
        Settings.MaxProbeChain <= 0 || Settings.MaxProbeChain > MaxTopologyCapacity ||
        Settings.MaxPreparationUnits <= 0 || Settings.MaxPreparationUnits > 64ll * 1024 * 1024 ||
        !RuneRoomAescPolicy::Validate(Settings.Policy,FrozenPolicy))
    { return Fail(EError::NonFinite, TEXT("invalid source settings or AESC policy")); }
    if (Input.Units != TEXT("cm") && Input.Units != TEXT("m"))
    { return Fail(EError::InvalidUnits, TEXT("units must be cm or m")); }
    const FVector3f Scale = Input.LocalToWorld.GetScale3D();
    const FQuat4f Rotation = Input.LocalToWorld.GetRotation();
    if (!(!Scale.ContainsNaN()) || !(!Input.LocalToWorld.GetTranslation().ContainsNaN()) || Rotation.ContainsNaN() ||
        FMath::Abs(Rotation.SizeSquared() - 1.f) > 1.e-4f || Scale.X == 0 || Scale.Y == 0 || Scale.Z == 0)
    { return Fail(EError::InvalidTransform, TEXT("finite nonsingular normalized transform required")); }
    bMirror = (Scale.X < 0) ^ (Scale.Y < 0) ^ (Scale.Z < 0);
    Budget = InBudget; BorrowedInput = &Input; InputTransform = Input.LocalToWorld; InputMatrix = InputTransform.ToMatrixWithScale();
    DeclaredSettings = Settings; Voxel = Settings;
    const float Conversion = Input.Units == TEXT("cm") ? .01f : 1.f;
    Voxel.CellSize *= Conversion; Voxel.Origin *= Conversion; UnitsToMeters = 1.0;
    if (!(!Voxel.CellSize.ContainsNaN()) || !(!Voxel.Origin.ContainsNaN()) || Voxel.CellSize.X <= 0 || Voxel.CellSize.Y <= 0 || Voxel.CellSize.Z <= 0)
    { return Fail(EError::NonFinite, TEXT("meter lattice conversion")); }
    IdentityValue.LOD = LOD; IdentityValue.SettingsVersion = Settings.Version;
    MeshHashWork = Mix(Mix(1469598103934665603ull, uint64(Input.Vertices.Num())), uint64(Input.Triangles.Num()));
    MeshHashWork = Mix(MeshHashWork, Input.Units == TEXT("cm") ? 0x636dull : 0x6dull);
    SettingsHashWork = 1469598103934665603ull; TransformHashWork = MaterialHashWork = SettingsHashWork;
    const FResult RLocal = AllocateTopology(Input.Vertices.Num(), Input.Triangles.Num());
    if (RLocal.Error != EError::None) { return RLocal; }
    Stage = EStage::PreparingVertices; OutOwner = this; return {};
}
FResult FSourceJob::BeginClassified(const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget,
    const FVoxelSettings& Settings, uint64 SourceId, const TArray<FInitialCell>& Cells)
{
    InvalidateCanonicalLattice();
    if ((NativeGuard && !HasNativeGuard(InBudget)) || (DiagnosticRequest.Generation && !HasNativeGuard(InBudget)))
    { return {EError::Budget,TEXT("native Job lifetime guard required/mismatched")}; }
    if (DiagnosticReplacementBlocked()) { return {EError::InvalidState,TEXT("diagnostic generation still owned")}; }
    const FIntersectionDiagnosticRequest Queued = DiagnosticRequest;
    RuneRoomSparseVoxel::FSource Previous = Output; Cancel(); ReleaseWorkspace(); Output = MoveTemp(Previous);
    ResetDiagnosticAttempt(); DiagnosticRequest = Queued; CapturedDiagnosticBinding = Queued.Binding;
    bDiagnosticRequestBound = Queued.Generation != 0;
    OwnerThread = FPlatformTLS::GetCurrentThreadId();
    CountersValue = {}; SupportValue = {}; AccuracyValue = {}; IdentityValue = {}; TopologyValue = {}; Failure = {}; Cursor = 0;
    bSummaryEntered = false; bClassified = true; UnitsToMeters = 1.0; Voxel = Settings;
    int32 Count = 0;
    if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Settings.Dimensions, Count) || Cells.Num() == 0 || Cells.Num() > Count || !SourceId ||
        !(!Settings.CellSize.ContainsNaN()) || !(!Settings.Origin.ContainsNaN()) || Settings.CellSize.X <= 0 || Settings.CellSize.Y <= 0 || Settings.CellSize.Z <= 0)
    { return Fail(EError::Capacity, TEXT("classified source bounds/meters")); }
    if (!RuneRoomAescPolicy::Validate(Settings.Policy,FrozenPolicy))
    { return Fail(EError::NonFinite, TEXT("invalid classified AESC policy")); }
    Budget = InBudget; IdentityValue.SourceHash = SourceId; IdentityValue.SettingsVersion = Settings.Version;
    DeclaredSettings = Settings; InputMatrix = FMatrix44f::Identity;
    SettingsHashWork = TransformHashWork = 1469598103934665603ull;
    if (!ReserveArray((NativeGuard ? 0 : sizeof(FSourceJob)) + 16ull * 1024, WorkingCharge) ||
        !ReserveArray(uint64(Cells.Num()) * sizeof(FInitialCell), ClassifiedCharge))
    { return Fail(EError::Budget, TEXT("classified reservation")); }
    Classified.Reserve(Cells.Num());
    if (Classified.GetAllocatedSize() > ClassifiedCharge.GetBytes())
    { return Fail(EError::Budget, TEXT("classified allocator capacity")); }
    BorrowedClassified = &Cells; SubCursor = 0; Stage = EStage::CopyingClassified; return {};
}

FResult FSourceJob::Pump(int32 MaxUnits)
{
    // DIAG-TEMP (remove after localization): log stage transitions only.
    static int64 DiagJobPumpCalls=0; static uint32 DiagLastStage=255;
    const int64 DiagCall=++DiagJobPumpCalls;
    if (uint32(Stage)!=DiagLastStage)
    {
        DiagLastStage=uint32(Stage);
        UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_JOB_STAGE call=%lld stage=%u thread=%u max-units=%d total=%lld intersection=%lld surface=%lld membership=%lld flood=%lld"),
            DiagCall,DiagLastStage,FPlatformTLS::GetCurrentThreadId(),MaxUnits,CountersValue.TotalUnits,
            CountersValue.IntersectionWork,CountersValue.SurfaceWork,CountersValue.MembershipWork,CountersValue.FloodWork);
        GLog->Flush();
    }
    if (NativeGuard && (!Budget.IsValid() || !HasNativeGuard(Budget.ToSharedRef())))
    { return {EError::Budget,TEXT("native Job lifetime guard no longer valid")}; }

    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    // The aggregate payment authorizes this Pump only. Ordinary semantic work may
    // consume it without a DiagnosticDebit; never carry that credit to another call.
    ON_SCOPE_EXIT { bDiagnosticWrapperAllowance = false; };
    if (Stage == EStage::Ready) { return {EError::None, FString()}; }
    if (Stage == EStage::FloodFailed || Stage == EStage::FloodCancelled || Stage == EStage::Failed || Stage == EStage::SurfaceFailed || Stage == EStage::MembershipFailed || Stage == EStage::MembershipCancelled || Stage == EStage::Cancelled || Stage == EStage::Empty) { return Failure.Error == EError::None ? FResult{EError::InvalidState, TEXT("job not started")} : Failure; }
    if (MaxUnits <= 0 || MaxUnits > PumpUnits) { return Stage == EStage::ClassifyingEmptyComponents ? FloodFail(EError::Capacity,TEXT("pump size")) : Stage == EStage::ClassifyingCenters ? MembershipFail(EError::Capacity,TEXT("pump size")) : Fail(EError::Capacity, TEXT("pump size")); }
    CountersValue.PumpUnits = 0; ActivePumpLimit = MaxUnits;
    if (DiagnosticAdmissionState == EDiagnosticAdmission::Admitting) { return PumpDiagnosticAdmission(); }
    if (Stage == EStage::TopologyReady || Stage == EStage::BvhReady || Stage == EStage::IntersectionCertified || Stage == EStage::ContainmentCertified || Stage == EStage::SurfaceMarked || Stage == EStage::MembershipCertified || Stage == EStage::FloodCertified) { return {}; }
    if (Stage == EStage::CopyingClassified)
    {
        while (ClassifiedIdentityCursor < FinalSettingsWordCount)
        {
            if (!Consume(1)) { return {}; }
            const int32 I = ClassifiedIdentityCursor++;
            const uint64 Word = I < DeclaredSettingsWordCount ? SettingsWord(I) :
                CanonicalIdentityWord(I - DeclaredSettingsWordCount);
            SettingsHashWork = Mix(SettingsHashWork,Word);
            if (I >= 19 && I < 35) { TransformHashWork = Mix(TransformHashWork,Word); }
        }
        if (ClassifiedIdentityCursor == FinalSettingsWordCount)
        {
            if (!Consume(1)) { return {}; }
            IdentityValue.TransformHash = TransformHashWork;
            IdentityValue.SourceHash = Mix(IdentityValue.SourceHash,SettingsHashWork);
            if (!IdentityValue.SourceHash) { IdentityValue.SourceHash = 1; }
            ++ClassifiedIdentityCursor;
        }
        while (Cursor < BorrowedClassified->Num() && Consume(1)) { Classified.Add((*BorrowedClassified)[Cursor]); ++Cursor; }
        if (Cursor == BorrowedClassified->Num()) { BorrowedClassified = nullptr; Cursor = 0; Stage = EStage::Summarizing; }
        return {};
    }
    if ((Stage >= EStage::PreparingVertices && Stage <= EStage::AuditingShells) ||
        Stage == EStage::SelectingCanonicalLattice) { return PumpPreparation(); }
    if (Stage == EStage::BuildingBvh) { return BuildBvh(); }
    if (Stage == EStage::CertifyingIntersections) { return PumpIntersectionCertification(); }
    if (Stage == EStage::CertifyingContainment) { return PumpContainmentCertification(); }
    if (Stage == EStage::MarkingSurface) { return PumpSurfaceMarking(); }
    if (Stage == EStage::ClassifyingCenters) { return PumpCellMembership(); }
    if (Stage == EStage::ClassifyingEmptyComponents) { return PumpEmptyComponentFlood(); }
    if (Stage == EStage::PublishingCertified) { return PumpCertifiedPublication(); }
    if (Stage == EStage::Summarizing)
    {
        if (!bSummaryEntered)
        {
            if (!Consume(1)) { return {}; }
            if (Builder.Begin(Budget.ToSharedRef(), Voxel.Dimensions, IdentityValue.SourceHash) != RuneRoomSparseVoxel::EResult::Ok)
            { return Fail(EError::Budget, TEXT("initial builder reservation")); }
            bSummaryEntered = true;
            return {};
        }
        const int32 Total = bClassified ? Classified.Num() : Inside.Num();
        while (Cursor < Total && CountersValue.PumpUnits < MaxUnits)
        {
            FIntVector C;
            RuneRoomSparseVoxel::FCell Cell;
            if (bClassified) { C = Classified[Cursor].Coordinate; Cell = Classified[Cursor].Value; }
            else
            {
                C = FIntVector(Cursor % Voxel.Dimensions.X, (Cursor / Voxel.Dimensions.X) % Voxel.Dimensions.Y,
                    Cursor / (Voxel.Dimensions.X * Voxel.Dimensions.Y));
                Cell.bOccupied = Inside[Cursor] != 0; Cell.Material = Cell.bOccupied ? Voxel.DefaultMaterial : 0;
            }
            int32 Used = 0; bool Accepted = false;
            const RuneRoomSparseVoxel::EResult RLocal = Builder.PumpCell(C, Cell,
                MaxUnits - int32(CountersValue.PumpUnits), Used, Accepted);
            if (!Consume(Used)) { return Fail(EError::Capacity, TEXT("builder work")); }
            if (RLocal != RuneRoomSparseVoxel::EResult::Ok) { return Fail(EError::Budget, TEXT("initial builder write")); }
            if (!Accepted) { return {}; }
            if (Cell.bOccupied)
            {
                const FVector3d Size = FVector3d(Voxel.CellSize) * UnitsToMeters;
                const FVector3d Center = FVector3d(Voxel.Origin) + FVector3d((double(C.X) + .5) * Size.X, (double(C.Y) + .5) * Size.Y, (double(C.Z) + .5) * Size.Z);
                const double Volume = Size.X * Size.Y * Size.Z;
                const FVector3d Low = Center - Size * .5;
                const FVector3d High = Center + Size * .5;
                if (!SupportValue.OccupiedCells) { SupportValue.BoundsMin = Low; SupportValue.BoundsMax = High; }
                else
                {
                    for (int32 Axis = 0; Axis < 3; ++Axis)
                    {
                        SupportValue.BoundsMin[Axis] = FMath::Min(SupportValue.BoundsMin[Axis], Low[Axis]);
                        SupportValue.BoundsMax[Axis] = FMath::Max(SupportValue.BoundsMax[Axis], High[Axis]);
                    }
                }
                SupportValue.Volume += Volume; SupportValue.FirstMoment += Center * Volume;
                ++SupportValue.OccupiedCells;
            }
            ++Cursor;
        }
        if (Cursor < Total || CountersValue.PumpUnits == MaxUnits) { return {}; }
        if (!Consume(1)) { return {}; }
        if (Builder.Commit(Output) != RuneRoomSparseVoxel::EResult::Ok)
        { return Fail(EError::Budget, TEXT("publish")); }
        bCanonicalPublished = true; Stage = EStage::Ready; ReleaseWorkspace(); Budget.Reset();
    }
    return {EError::None, FString()};
}

uint64 FSourceJob::WeldHash(int64 X, int64 Y, int64 Z)
{
    return Mix(Mix(Mix(1469598103934665603ull, uint64(X)), uint64(Y)), uint64(Z));
}
uint64 FSourceJob::SettingsWord(int32 I) const
{
    const FVoxelSettings& S = DeclaredSettings;
    if (I < 3) { return Bits(S.CellSize[I]); }
    if (I < 6) { return Bits(S.Origin[I - 3]); }
    if (I < 9) { return uint64(S.Dimensions[I - 6]); }
    if (I == 9) { return S.DefaultMaterial; }
    if (I == 10) { return S.Version; }
    if (I == 11) { return S.SettingsSalt; }
    if (I == 12) { return IdentityValue.LOD; }
    if (I >= 13 && I <= 15)
    {
        const double D = I == 13 ? S.WeldToleranceMeters : (I == 14 ? S.MinimumAreaSquaredMeters4 : S.MinimumShellVolumeMeters3);
        uint64 B = 0; FMemory::Memcpy(&B, &D, sizeof(B)); return B;
    }
    if (I == 16) { return uint64(S.MaxProbeChain); }
    if (I == 17) { return uint64(S.MaxPreparationUnits); }
    if (I == 18) { return 0x5233630000000003ull; }
    if (I >= 19 && I < 35) { return Bits(InputMatrix.M[(I - 19) / 4][(I - 19) % 4]); }
    if (I == 35) { return S.Policy.VersionValue; }
    if (I == 36) { return uint64(S.Policy.MembershipLimit); }
    if (I == 37) { return uint64(S.Policy.AggregateLimit); }
    return 0;
}
void FSourceJob::StartCanonicalPredicate(uint32 Origin, uint32 Size, uint32 Dimension, uint32 Bound)
{
    Canonical.Words[0] = Origin; Canonical.Words[1] = Size; Canonical.Words[2] = Bound;
    Canonical.Dimension = Dimension; Canonical.DecodeOperand = 0; Canonical.Phase = 0;
    Canonical.Limb = 0; Canonical.Carry = 0; Canonical.bOverflow = false; Canonical.bActive = true;
}
FResult FSourceJob::StepCanonicalSelector()
{
    FCanonicalCursor& C = Canonical;
    // Predicate = 3*(setup + 20 signed emits) + 20 multiply + 20 add + 20 subtract + guard = 124.
    // Control records are additional. Conservative complete selector bound: 13611 records.
    // Original ValidateDimensions remains authoritative (X/Y<=64, Z<=128, product<=524288).
    if (C.bActive)
    {
        if (C.Phase == 0)
        {
            const uint32 Word = C.Words[C.DecodeOperand];
            const uint32 Exponent = (Word >> 23) & 255u;
            if (Exponent == 255u || C.Dimension > 524288u ||
                (C.Words[1] & 0x80000000u))
            { return Fail(EError::NonFinite,TEXT("canonical predicate finite/scalar invariant")); }
            C.Mantissa = (Word & 0x7fffffu) | (Exponent ? 0x800000u : 0u);
            C.Shift = Exponent ? Exponent - 1u : 0u;
            C.bNegative = (Word >> 31) != 0; C.Carry = C.bNegative ? 1u : 0u;
            C.Limb = 0; C.Phase = 1;
        }
        else if (C.Phase == 1)
        {
            const int32 Offset = C.Limb * 16 - int32(C.Shift);
            uint32 Digit = 0;
            if (Offset >= 0 && Offset < 24) { Digit = (C.Mantissa >> uint32(Offset)) & 0xffffu; }
            else if (Offset < 0 && Offset > -16) { Digit = (C.Mantissa << uint32(-Offset)) & 0xffffu; }
            if (C.bNegative)
            {
                const uint32 Sum = (Digit ^ 0xffffu) + uint32(C.Carry);
                Digit = Sum & 0xffffu; C.Carry = Sum >> 16;
            }
            C.Operand[C.DecodeOperand][C.Limb] = uint16(Digit);
            if (++C.Limb == 20)
            {
                C.Limb = 0; C.Carry = 0;
                if (++C.DecodeOperand == 3) { C.Phase = 2; }
                else { C.Phase = 0; }
            }
        }
        else if (C.Phase == 2)
        {
            const uint64 Value = uint64(C.Operand[1][C.Limb]) * C.Dimension + C.Carry;
            C.Product[C.Limb] = uint16(Value & 0xffffu); C.Carry = Value >> 16;
            if (++C.Limb == 20)
            {
                C.bOverflow = C.Carry != 0 || C.Product[19] != 0;
                C.Limb = 0; C.Carry = 0; C.Phase = 3;
            }
        }
        else if (C.Phase == 3)
        {
            const uint32 A = C.Operand[0][C.Limb], B = C.Product[C.Limb];
            const uint32 Value = A + B + uint32(C.Carry);
            C.Accumulator[C.Limb] = uint16(Value & 0xffffu); C.Carry = Value >> 16;
            if (++C.Limb == 20)
            {
                const uint32 ResultTop = C.Accumulator[19];
                C.bOverflow |= ((~(A ^ B) & (A ^ ResultTop)) & 0x8000u) != 0;
                C.Limb = 0; C.Carry = 0; C.Phase = 4;
            }
        }
        else if (C.Phase == 4)
        {
            const uint32 A = C.Accumulator[C.Limb], B = C.Operand[2][C.Limb];
            const uint32 Subtrahend = B + uint32(C.Carry);
            const uint32 Value = A + 0x10000u - Subtrahend;
            C.Accumulator[C.Limb] = uint16(Value & 0xffffu); C.Carry = A < Subtrahend ? 1u : 0u;
            if (++C.Limb == 20)
            {
                const uint32 ResultTop = C.Accumulator[19];
                C.bOverflow |= (((A ^ B) & (A ^ ResultTop)) & 0x8000u) != 0;
                C.Phase = 5;
            }
        }
        else if (C.Phase == 5)
        {
            const uint16 Top = C.Accumulator[19];
            if (C.bOverflow || (Top != 0 && Top != 0xffffu))
            { return Fail(EError::Capacity,TEXT("canonical signed320 overflow/guard")); }
            C.bResult = Top == 0; C.bActive = false;
        }
        else { return Fail(EError::InvalidState,TEXT("canonical predicate cursor")); }
        return {};
    }
    const int32 A = C.Axis;
    switch (C.Control)
    {
    case ECanonicalControl::Entry:
        C.Axis = 0; C.FailingAxes = 0;
        C.OriginBits[0] = Bits(Voxel.Origin.X); C.OriginBits[1] = Bits(Voxel.Origin.Y); C.OriginBits[2] = Bits(Voxel.Origin.Z);
        C.SizeBits[0] = Bits(Voxel.CellSize.X); C.SizeBits[1] = Bits(Voxel.CellSize.Y); C.SizeBits[2] = Bits(Voxel.CellSize.Z);
        C.Control = ECanonicalControl::OldSetup; break;
    case ECanonicalControl::OldSetup:
    case ECanonicalControl::FinalSetup:
        if (Voxel.Dimensions[A] < 1 || Voxel.Dimensions[A] > 524288)
        { return Fail(EError::Capacity,TEXT("canonical admitted dimension invariant")); }
        StartCanonicalPredicate(C.MinBits[A],0,0,C.OriginBits[A]);
        C.Control = C.Control == ECanonicalControl::OldSetup ? ECanonicalControl::OldLower : ECanonicalControl::FinalLower;
        break;
    case ECanonicalControl::OldLower:
        if (!C.bResult) { C.FailingAxes |= uint8(1u << A); }
        StartCanonicalPredicate(C.OriginBits[A],C.SizeBits[A],uint32(Voxel.Dimensions[A]),C.MaxBits[A]);
        C.Control = ECanonicalControl::OldUpper; break;
    case ECanonicalControl::OldUpper:
        if (!C.bResult) { C.FailingAxes |= uint8(1u << A); }
        C.Control = ++C.Axis == 3 ? ECanonicalControl::Choose : ECanonicalControl::OldSetup; break;
    case ECanonicalControl::Choose:
        C.Axis = 0;
        C.Control = C.FailingAxes ? ECanonicalControl::RepairSetup : ECanonicalControl::FinalSetup; break;
    case ECanonicalControl::RepairSetup:
        if (!(C.FailingAxes & (1u << A)))
        {
            if (++C.Axis == 3) { C.Axis = 0; C.Control = ECanonicalControl::FinalSetup; }
            break;
        }
        C.OriginBits[A] = C.MinBits[A]; C.Low = 1; C.High = 0x7f7fffffu; C.Iterations = 0;
        StartCanonicalPredicate(C.OriginBits[A],C.High,uint32(Voxel.Dimensions[A]),C.MaxBits[A]);
        C.Control = ECanonicalControl::Feasibility; break;
    case ECanonicalControl::Feasibility:
        if (!C.bResult) { return Fail(EError::Capacity,TEXT("canonical no finite enclosing cell size")); }
        C.Control = ECanonicalControl::Midpoint; break;
    case ECanonicalControl::Midpoint:
        if (C.Low == C.High) { C.Control = ECanonicalControl::RepairCommit; break; }
        if (C.Low > C.High || C.Iterations >= 31)
        { return Fail(EError::Capacity,TEXT("canonical positive-bit search invariant")); }
        C.Mid = C.Low + (C.High - C.Low) / 2u; ++C.Iterations;
        StartCanonicalPredicate(C.OriginBits[A],C.Mid,uint32(Voxel.Dimensions[A]),C.MaxBits[A]);
        C.Control = ECanonicalControl::SearchResult; break;
    case ECanonicalControl::SearchResult:
        if (C.bResult) { C.High = C.Mid; } else { C.Low = C.Mid + 1u; }
        C.Control = ECanonicalControl::Midpoint; break;
    case ECanonicalControl::RepairCommit:
        if (!C.Low || C.Low > 0x7f7fffffu)
        { return Fail(EError::NonFinite,TEXT("canonical selected size invariant")); }
        C.SizeBits[A] = C.Low;
        if (++C.Axis == 3) { C.Axis = 0; C.Control = ECanonicalControl::FinalSetup; }
        else { C.Control = ECanonicalControl::RepairSetup; }
        break;
    case ECanonicalControl::FinalLower:
        if (!C.bResult) { return Fail(EError::Capacity,TEXT("canonical final lower enclosure")); }
        StartCanonicalPredicate(C.OriginBits[A],C.SizeBits[A],uint32(Voxel.Dimensions[A]),C.MaxBits[A]);
        C.Control = ECanonicalControl::FinalUpper; break;
    case ECanonicalControl::FinalUpper:
        if (!C.bResult) { return Fail(EError::Capacity,TEXT("canonical final upper enclosure")); }
        C.Control = ++C.Axis == 3 ? ECanonicalControl::Commit : ECanonicalControl::FinalSetup; break;
    case ECanonicalControl::Commit:
        // Immutable tuple commit only after all six exact enclosure checks. No cm roundtrip.
        FMemory::Memcpy(&Voxel.Origin.X,&C.OriginBits[0],sizeof(float));
        FMemory::Memcpy(&Voxel.Origin.Y,&C.OriginBits[1],sizeof(float));
        FMemory::Memcpy(&Voxel.Origin.Z,&C.OriginBits[2],sizeof(float));
        FMemory::Memcpy(&Voxel.CellSize.X,&C.SizeBits[0],sizeof(float));
        FMemory::Memcpy(&Voxel.CellSize.Y,&C.SizeBits[1],sizeof(float));
        FMemory::Memcpy(&Voxel.CellSize.Z,&C.SizeBits[2],sizeof(float));
        C.Reset(); Cursor = SubCursor = 0; Stage = EStage::PreparingTriangles; break;
    default: return Fail(EError::InvalidState,TEXT("canonical selector control"));
    }
    return {};
}
FResult FSourceJob::PumpPreparation()
{
    while (CountersValue.PumpUnits < ActivePumpLimit && Stage != EStage::TopologyReady)
    {
        if (CountersValue.TotalUnits >= DeclaredSettings.MaxPreparationUnits)
        { return Fail(EError::WorkLimit, TEXT("preparation elementary-work ceiling")); }
        if (!Consume(1)) { return {}; }
        if (Stage == EStage::PreparingVertices)
        {
            const FVector3f Raw = BorrowedInput->Vertices[Cursor].Position;
            if (SubCursor < 3)
            {
                MeshHashWork = Mix(MeshHashWork, Bits(Raw[SubCursor++]));
            }
            else
            {
                if (!(!Raw.ContainsNaN())) { return Fail(EError::NonFinite, TEXT("input vertex")); }
                const FVector3f World = InputTransform.TransformPosition(Raw) * (BorrowedInput->Units == TEXT("cm") ? .01f : 1.f);
                if (!(!World.ContainsNaN())) { return Fail(EError::NonFinite, TEXT("transformed meter vertex")); }
                WorldVertices[Cursor] = World;
                // Fixed three-axis capture in the existing vertex control record. Strict ties
                // retain the earliest captured endpoint bits, including either signed zero.
                for (int32 Axis = 0; Axis < 3; ++Axis)
                {
                    const double Value = double(World[Axis]);
                    if (Cursor == 0 || Value < TopologyValue.BoundsMinMeters[Axis])
                    { TopologyValue.BoundsMinMeters[Axis] = Value; Canonical.MinBits[Axis] = Bits(World[Axis]); }
                    if (Cursor == 0 || Value > TopologyValue.BoundsMaxMeters[Axis])
                    { TopologyValue.BoundsMaxMeters[Axis] = Value; Canonical.MaxBits[Axis] = Bits(World[Axis]); }
                }
                ++Cursor; SubCursor = 0;
                if (Cursor == WorldVertices.Num()) { Cursor = SubCursor = 0; Stage = EStage::SelectingCanonicalLattice; }
            }
        }
        else if (Stage == EStage::SelectingCanonicalLattice)
        {
            const FResult SelectorResult = StepCanonicalSelector();
            if (SelectorResult.Error != EError::None) { return SelectorResult; }
        }
        else if (Stage == EStage::PreparingTriangles)
        {
            const FSourceTriangle& Raw = BorrowedInput->Triangles[Cursor];
            if (SubCursor < 4)
            {
                const uint64 Word = SubCursor == 0 ? Raw.A : (SubCursor == 1 ? Raw.B : (SubCursor == 2 ? Raw.C : Raw.Material));
                MeshHashWork = Mix(MeshHashWork, Word);
                if (SubCursor == 3)
                {
                    const uint16 Physical = BorrowedInput->bExplicitSectionMapping ? BorrowedInput->SectionPhysical[Raw.Material] : uint16(Raw.Material) + 256;
                    if (!Physical) { return Fail(EError::MaterialAmbiguity,TEXT("missing explicit section mapping")); }
                    MaterialHashWork = Mix(Mix(Mix(MaterialHashWork, Raw.Material), Physical),
                        BorrowedInput->bExplicitSectionMapping ? BorrowedInput->OriginalMaterialSlot[Raw.Material] : Raw.Material);
                }
                ++SubCursor;
            }
            else if (SubCursor == 4)
            {
                if (Raw.A >= uint32(WorldVertices.Num()) || Raw.B >= uint32(WorldVertices.Num()) || Raw.C >= uint32(WorldVertices.Num()))
                { return Fail(EError::InvalidIndex, TEXT("triangle input index")); }
                WorkTriangles[Cursor] = Raw;
                WorkTriangles[Cursor].PhysicalMaterial = BorrowedInput->bExplicitSectionMapping ? BorrowedInput->SectionPhysical[Raw.Material] : uint16(Raw.Material) + 256;
                if (bMirror) { Swap(WorkTriangles[Cursor].B, WorkTriangles[Cursor].C); }
                ++SubCursor;
            }
            else
            {
                TriangleOrder[Cursor] = Cursor; ++Cursor; SubCursor = 0;
                if (Cursor == WorkTriangles.Num()) { Cursor = 0; Stage = EStage::PreparingSettingsHash; }
            }
        }
        else if (Stage == EStage::PreparingSettingsHash)
        {
            if (Cursor < FinalSettingsWordCount)
            {
                const uint64 Word = Cursor < DeclaredSettingsWordCount ? SettingsWord(Cursor) :
                    CanonicalIdentityWord(Cursor - DeclaredSettingsWordCount);
                SettingsHashWork = Mix(SettingsHashWork, Word);
                if (Cursor >= 19 && Cursor < 35) { TransformHashWork = Mix(TransformHashWork, Word); }
                ++Cursor;
            }
            else
            {
                IdentityValue.MeshHash = MeshHashWork; IdentityValue.TransformHash = TransformHashWork;
                IdentityValue.MaterialHash = Mix(MaterialHashWork, DeclaredSettings.DefaultMaterial);
                IdentityValue.SourceHash = Mix(Mix(MeshHashWork, SettingsHashWork), IdentityValue.MaterialHash);
                if (!IdentityValue.SourceHash) { IdentityValue.SourceHash = 1; }
                BorrowedInput = nullptr; Cursor = 0; Stage = EStage::InitializingTopology;
            }
        }
        else if (Stage == EStage::InitializingTopology)
        {
            if (Cursor < EdgeCapacity) { Edges[Cursor].Occupied = false; }
            else if (Cursor < EdgeCapacity + WeldCapacity) { WeldSlots[Cursor - EdgeCapacity].Occupied = false; }
            else if (Cursor < EdgeCapacity + WeldCapacity + Neighbors.Num()) { Neighbors[Cursor - EdgeCapacity - WeldCapacity] = INDEX_NONE; }
            else if (Cursor < EdgeCapacity + WeldCapacity + Neighbors.Num() + TriangleShell.Num())
            { TriangleShell[Cursor - EdgeCapacity - WeldCapacity - Neighbors.Num()] = INDEX_NONE; }
            else { Cursor = 0; Stage = EStage::Welding; continue; }
            ++Cursor;
        }
        else if (Stage == EStage::Welding)
        {
            const FVector3d P(WorldVertices[Cursor]);
            const double Tolerance = Voxel.WeldToleranceMeters;
            if (SubCursor == 0)
            {
                const FVector3d Q = P / Tolerance;
                if (!(!Q.ContainsNaN()) || FMath::Abs(Q.X) > 1.e12 || FMath::Abs(Q.Y) > 1.e12 || FMath::Abs(Q.Z) > 1.e12)
                { return Fail(EError::WeldAmbiguity, TEXT("quantized coordinate range")); }
                Quantized[0] = int64(FMath::FloorToDouble(Q.X)); Quantized[1] = int64(FMath::FloorToDouble(Q.Y)); Quantized[2] = int64(FMath::FloorToDouble(Q.Z));
                NeighborCursor = 0; WeldCandidate = INDEX_NONE; bProbeActive = false; SubCursor = 1;
            }
            else if (SubCursor == 1)
            {
                if (NeighborCursor == 27)
                {
                    SubCursor = WeldCandidate != INDEX_NONE ? 3 : 2; bProbeActive = false; continue;
                }
                const int64 X = Quantized[0] + NeighborCursor % 3 - 1;
                const int64 Y = Quantized[1] + (NeighborCursor / 3) % 3 - 1;
                const int64 Z = Quantized[2] + NeighborCursor / 9 - 1;
                if (!bProbeActive) { ProbeSlot = uint32(WeldHash(X,Y,Z)) & (WeldCapacity - 1); ProbeCount = 0; bProbeActive = true; }
                if (++ProbeCount > FMath::Min(Voxel.MaxProbeChain,WeldCapacity)) { return Fail(EError::CollisionPressure, TEXT("weld lookup probe ceiling")); }
                const FWeldSlot& Slot = WeldSlots[int32(ProbeSlot)];
                if (!Slot.Occupied) { ++NeighborCursor; bProbeActive = false; }
                else
                {
                    if (Slot.X == X && Slot.Y == Y && Slot.Z == Z)
                    {
                        const double D2 = (P - FVector3d(WorldVertices[Slot.Representative])).SizeSquared();
                        if (D2 <= Tolerance * Tolerance)
                        {
                            if (WeldCandidate != INDEX_NONE && WeldCandidate != Slot.Representative)
                            { return Fail(EError::WeldAmbiguity, TEXT("vertex within tolerance of multiple representatives")); }
                            WeldCandidate = Slot.Representative;
                        }
                    }
                    ProbeSlot = (ProbeSlot + 1) & (WeldCapacity - 1);
                }
            }
            else if (SubCursor == 2)
            {
                if (!bProbeActive) { ProbeSlot = uint32(WeldHash(Quantized[0],Quantized[1],Quantized[2])) & (WeldCapacity - 1); ProbeCount = 0; bProbeActive = true; }
                if (++ProbeCount > FMath::Min(Voxel.MaxProbeChain,WeldCapacity)) { return Fail(EError::CollisionPressure, TEXT("weld insertion probe ceiling")); }
                FWeldSlot& Slot = WeldSlots[int32(ProbeSlot)];
                if (!Slot.Occupied)
                {
                    Slot.X = Quantized[0]; Slot.Y = Quantized[1]; Slot.Z = Quantized[2]; Slot.Representative = Cursor; Slot.Occupied = true;
                    WeldCandidate = Cursor; ++TopologyValue.WeldedVertices; SubCursor = 3;
                }
                else { ProbeSlot = (ProbeSlot + 1) & (WeldCapacity - 1); }
            }
            else
            {
                VertexWeld[Cursor] = WeldCandidate; ++Cursor; SubCursor = 0; bProbeActive = false;
                if (Cursor == WorldVertices.Num())
                { WeldSlots.Empty(); WeldCharge.Reset(); Cursor = 0; Stage = EStage::PreparingWeldedTriangles; }
            }
        }
        else if (Stage == EStage::PreparingWeldedTriangles)
        {
            FSourceTriangle& T = WorkTriangles[Cursor];
            T.A = uint32(VertexWeld[T.A]); T.B = uint32(VertexWeld[T.B]); T.C = uint32(VertexWeld[T.C]);
            const FVector3d A(WorldVertices[T.A]), B(WorldVertices[T.B]), C(WorldVertices[T.C]);
            const double AreaSquared = FVector3d::CrossProduct(B-A,C-A).SizeSquared();
            if (T.A == T.B || T.B == T.C || T.C == T.A || !FMath::IsFinite(AreaSquared) || AreaSquared <= Voxel.MinimumAreaSquaredMeters4)
            { return Fail(EError::Degenerate, TEXT("degenerate transformed welded triangle")); }
            ++Cursor;
            if (Cursor == WorkTriangles.Num()) { Cursor = 0; EdgeSide = 0; bProbeActive = false; Stage = EStage::InsertingEdges; }
        }
        else if (Stage == EStage::InsertingEdges)
        {
            const FSourceTriangle& T = WorkTriangles[Cursor];
            const uint32 V[3] = {T.A,T.B,T.C}; const int32 X = int32(V[EdgeSide]), Y = int32(V[(EdgeSide+1)%3]);
            const FEdgeKey Key{FMath::Min(X,Y),FMath::Max(X,Y)};
            if (!bProbeActive) { ProbeSlot = GetTypeHash(Key) & (EdgeCapacity-1); ProbeCount = 0; bProbeActive = true; }
            if (++ProbeCount > FMath::Min(Voxel.MaxProbeChain,EdgeCapacity)) { return Fail(EError::CollisionPressure, TEXT("edge probe ceiling")); }
            FEdgeSlot& Slot = Edges[int32(ProbeSlot)];
            if (!Slot.Occupied || Slot.Key == Key)
            {
                if (!Slot.Occupied)
                { Slot.Key = Key; Slot.Count = Slot.Forward = Slot.Reverse = 0; Slot.FirstTriangle = Cursor; Slot.FirstSide = EdgeSide; Slot.Occupied = true; }
                ++Slot.Count; if (X == Key.A) { ++Slot.Forward; } else { ++Slot.Reverse; }
                if (Slot.Count == 2)
                { Neighbors[Cursor*3+EdgeSide] = Slot.FirstTriangle; Neighbors[Slot.FirstTriangle*3+Slot.FirstSide] = Cursor; }
                if (++EdgeSide == 3) { EdgeSide = 0; ++Cursor; }
                bProbeActive = false;
                if (Cursor == WorkTriangles.Num()) { Cursor = 0; Stage = EStage::AuditingEdges; }
            }
            else { ProbeSlot = (ProbeSlot+1) & (EdgeCapacity-1); }
        }
        else if (Stage == EStage::AuditingEdges)
        {
            const FEdgeSlot& Slot = Edges[Cursor++];
            if (Slot.Occupied)
            {
                if (Slot.Count > 2) { return Fail(EError::NonManifold, TEXT("welded edge incidence greater than two")); }
                if (Slot.Count < 2) { return Fail(EError::OpenShell, TEXT("welded boundary edge")); }
                if (Slot.Forward != 1 || Slot.Reverse != 1) { return Fail(EError::ReversedEdge, TEXT("welded edge directions not opposite")); }
            }
            if (Cursor == EdgeCapacity)
            { Edges.Empty(); EdgesCharge.Reset(); Cursor = 0; SubCursor = 0; SeedCursor = 0; Stage = EStage::DiscoveringShells; }
        }
        else if (Stage == EStage::DiscoveringShells)
        {
            if (ActiveTriangle != INDEX_NONE)
            {
                if (SubCursor < 3)
                {
                    const int32 Next = Neighbors[ActiveTriangle*3+SubCursor++];
                    if (Next == INDEX_NONE) { return Fail(EError::OpenShell, TEXT("missing audited adjacency")); }
                    if (TriangleShell[Next] == INDEX_NONE)
                    {
                        if (StackCount >= ShellStack.Num()) { return Fail(EError::Capacity, TEXT("shell stack")); }
                        TriangleShell[Next] = ActiveShell; ShellStack[StackCount++] = Next;
                    }
                }
                else
                {
                    const FSourceTriangle& T = WorkTriangles[ActiveTriangle];
                    const FVector3d A = FVector3d(WorldVertices[T.A]) - ShellReference;
                    const FVector3d B = FVector3d(WorldVertices[T.B]) - ShellReference;
                    const FVector3d C = FVector3d(WorldVertices[T.C]) - ShellReference;
                    const double Volume = (A | FVector3d::CrossProduct(B,C)) / 6.0;
                    FShellAudit& S = ShellAudits[ActiveShell];
                    S.SignedVolumeMeters3 += Volume; S.FirstMomentMeters4 += (ShellReference+(A+B+C)*.25) * Volume;
                    S.MaterialHash = Mix(S.MaterialHash, T.Material); ++S.TriangleCount; ActiveTriangle = INDEX_NONE;
                }
            }
            else if (StackCount)
            { ActiveTriangle = ShellStack[--StackCount]; SubCursor = 0; }
            else if (SeedCursor < WorkTriangles.Num())
            {
                if (TriangleShell[SeedCursor] == INDEX_NONE)
                {
                    FShellAudit S{}; S.FirstTriangle = SeedCursor; S.FirstMomentMeters4 = FVector3d::ZeroVector;
                    S.MaterialHash = 1469598103934665603ull;
                    ActiveShell = ShellAudits.Add(S); ShellReference = FVector3d(WorldVertices[WorkTriangles[SeedCursor].A]);
                    TriangleShell[SeedCursor] = ActiveShell; ShellStack[StackCount++] = SeedCursor;
                }
                ++SeedCursor;
            }
            else
            { ShellStack.Empty(); ShellStackCharge.Reset(); Cursor = 0; Stage = EStage::AuditingShells; }
        }
        else if (Stage == EStage::AuditingShells)
        {
            if (Cursor < ShellAudits.Num())
            {
                FShellAudit& S = ShellAudits[Cursor++];
                if (!FMath::IsFinite(S.SignedVolumeMeters3) || !(!S.FirstMomentMeters4.ContainsNaN()))
                { return Fail(EError::NonFinite, TEXT("shell signed moments")); }
                if (FMath::Abs(S.SignedVolumeMeters3) <= Voxel.MinimumShellVolumeMeters3)
                { return Fail(EError::ZeroVolume, TEXT("closed shell zero signed volume")); }
                S.bNegativeOrientation = S.SignedVolumeMeters3 < 0; S.bCavityCandidate = S.bNegativeOrientation; S.bContainmentVerified = false;
                TopologyValue.SignedVolumeMeters3 += S.SignedVolumeMeters3; TopologyValue.FirstMomentMeters4 += S.FirstMomentMeters4;
            }
            else
            {
                if (!FMath::IsFinite(TopologyValue.SignedVolumeMeters3) || !(!TopologyValue.FirstMomentMeters4.ContainsNaN()))
                { return Fail(EError::NonFinite, TEXT("aggregate signed moments")); }
                TopologyValue.ShellCount = ShellAudits.Num(); TopologyValue.bClosedOriented = true;
                TopologyValue.bGeometryIntersectionVerified = false; Stage = EStage::TopologyReady;
            }
        }
    }
    return {};
}

FResult FSourceJob::BeginGeometryPreparation(int64 MaxWork, int32 NodeLimit)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    if (Stage != EStage::TopologyReady) { return {EError::InvalidState, TEXT("requires TopologyReady")}; }
    if (MaxWork <= 0 || MaxWork > 64ll * 1024 * 1024 || NodeLimit <= 0 || NodeLimit > MaxBvhNodes)
    { return Fail(EError::Capacity, TEXT("BVH limits")); }
    const int32 T = WorkTriangles.Num();
    if (!ReserveArray(uint64(NodeLimit) * sizeof(FBvhNode), NodesCharge) ||
        !ReserveArray(uint64(T) * sizeof(FBox3f), BvhTempCharge) ||
        !ReserveArray(uint64(T) * sizeof(int32), BvhSortCharge))
    { return Fail(EError::Budget, TEXT("BVH reservation")); }
    Nodes.Reserve(NodeLimit); PrimitiveBounds.Reserve(T); SortTemp.SetNumUninitialized(T);
    if (Nodes.GetAllocatedSize() > NodesCharge.GetBytes() ||
        PrimitiveBounds.GetAllocatedSize() > BvhTempCharge.GetBytes() || SortTemp.GetAllocatedSize() > BvhSortCharge.GetBytes())
    { return Fail(EError::Budget, TEXT("BVH allocator capacity")); }
    BvhLimit = MaxWork; BvhWork = 0; BvhNodeLimit = NodeLimit;
    BoundsCursor = PointCursor = TaskCount = CertificateCursor = 0; RootNode = INDEX_NONE;
#if WITH_DEV_AUTOMATION_TESTS
    bForceOldBvhForTest = false; BvhFaultAfterForTest = -1;
    for (int64& Work : BvhPhaseWorkForTest) { Work = 0; }
#endif
    BvhPhase = EBvhPhase::TriangleBounds; Stage = EStage::BuildingBvh; return {};
}
bool FSourceJob::BvhLess(int32 A, int32 B) const
{
    const double X = (double(PrimitiveBounds[A].Min[SortAxis]) + PrimitiveBounds[A].Max[SortAxis]) * .5;
    const double Y = (double(PrimitiveBounds[B].Min[SortAxis]) + PrimitiveBounds[B].Max[SortAxis]) * .5;
    return X < Y || (X == Y && A < B);
}
FResult FSourceJob::BuildBvh()
{
    while (CountersValue.PumpUnits < ActivePumpLimit && Stage == EStage::BuildingBvh)
    {
        if (BvhWork >= BvhLimit) { return Fail(EError::WorkLimit, TEXT("BVH elementary-work ceiling")); }
#if WITH_DEV_AUTOMATION_TESTS
        if (BvhFaultAfterForTest == BvhWork) { return Fail(EError::Fault, TEXT("BVH injected fault")); }
#endif
        if (!Consume(1)) { return {}; } ++BvhWork;
#if WITH_DEV_AUTOMATION_TESTS
        ++BvhPhaseWorkForTest[int32(BvhPhase)];
#endif
        if (BvhPhase == EBvhPhase::TriangleBounds)
        {
            if (BoundsCursor == WorkTriangles.Num())
            {
                FBvhNode N; N.Count = WorkTriangles.Num(); RootNode = Nodes.Add(N); ++CountersValue.BvhNodes;
                Tasks[TaskCount++] = {RootNode,0,N.Count}; BvhPhase = EBvhPhase::PopTask;
            }
            else if (PointCursor == 0)
            { PrimitiveBounds.Add(FBox3f(EForceInit::ForceInit)); PointCursor = 1; }
            else
            {
                const FSourceTriangle& T = WorkTriangles[BoundsCursor];
                const uint32 Index = PointCursor == 1 ? T.A : (PointCursor == 2 ? T.B : T.C);
                PrimitiveBounds[BoundsCursor] += WorldVertices[Index];
                if (++PointCursor == 4) { PointCursor = 0; ++BoundsCursor; }
            }
        }
        else if (BvhPhase == EBvhPhase::PopTask)
        {
            CertificateCursor = 0;
            if (!TaskCount) { SortTemp.Empty(); BvhSortCharge.Reset(); Stage = EStage::BvhReady; }
            else
            {
                CurrentTask = Tasks[--TaskCount]; BoundsCursor = CurrentTask.First;
                BvhPhase = EBvhPhase::Bounds;
            }
        }
        else if (BvhPhase == EBvhPhase::Bounds)
        {
            if (BoundsCursor < CurrentTask.First + CurrentTask.Count)
            { Nodes[CurrentTask.Node].Bounds += PrimitiveBounds[TriangleOrder[BoundsCursor++]]; }
            else if (CurrentTask.Count <= 8) { BvhPhase = EBvhPhase::PopTask; }
            else
            {
                const FVector3f E = Nodes[CurrentTask.Node].Bounds.Max - Nodes[CurrentTask.Node].Bounds.Min;
                SortAxis = E.X >= E.Y && E.X >= E.Z ? 0 : (E.Y >= E.Z ? 1 : 2);
                Width = 1; Run = 0; CertificateCursor = CurrentTask.First + 1;
                BvhPhase = EBvhPhase::Certificate;
#if WITH_DEV_AUTOMATION_TESTS
                if (bForceOldBvhForTest) { CertificateCursor = 0; BvhPhase = EBvhPhase::SortSetup; }
#endif
            }
        }
        else if (BvhPhase == EBvhPhase::Certificate)
        {
            if (BvhLess(TriangleOrder[CertificateCursor], TriangleOrder[CertificateCursor - 1]))
            { CertificateCursor = 0; Width = 1; Run = 0; BvhPhase = EBvhPhase::SortSetup; }
            else if (++CertificateCursor == CurrentTask.First + CurrentTask.Count)
            { CertificateCursor = 0; PointCursor = 0; BvhPhase = EBvhPhase::Split; }
        }
        else if (BvhPhase == EBvhPhase::SortSetup)
        {
            if (Run >= CurrentTask.Count)
            {
                Width *= 2; Run = 0;
                if (Width >= CurrentTask.Count) { PointCursor = 0; BvhPhase = EBvhPhase::Split; }
            }
            else
            {
                L = CurrentTask.First + Run; LEnd = FMath::Min(L + Width, CurrentTask.First + CurrentTask.Count);
                R = LEnd; REnd = FMath::Min(R + Width, CurrentTask.First + CurrentTask.Count);
                Dest = L; CopyCursor = L; BvhPhase = EBvhPhase::Compare;
            }
        }
        else if (BvhPhase == EBvhPhase::Compare)
        {
            if (L == LEnd && R == REnd) { BvhPhase = EBvhPhase::CopyBack; }
            else
            {
                if (L == LEnd) { Selected = R++; }
                else if (R == REnd) { Selected = L++; }
                else
                {
                    const int32 A = TriangleOrder[L], B = TriangleOrder[R];
                    Selected = BvhLess(A, B) ? L++ : R++;
                }
                BvhPhase = EBvhPhase::Move;
            }
        }
        else if (BvhPhase == EBvhPhase::Move)
        { SortTemp[Dest++] = TriangleOrder[Selected]; BvhPhase = EBvhPhase::Compare; }
        else if (BvhPhase == EBvhPhase::CopyBack)
        {
            if (CopyCursor < REnd) { TriangleOrder[CopyCursor] = SortTemp[CopyCursor]; ++CopyCursor; }
            else { Run += 2 * Width; BvhPhase = EBvhPhase::SortSetup; }
        }
        else if (BvhPhase == EBvhPhase::Split)
        {
            const int32 Half = CurrentTask.Count / 2;
            if (PointCursor < 2)
            {
                if (Nodes.Num() >= BvhNodeLimit) { return Fail(EError::Capacity, TEXT("BVH node ceiling")); }
                FBvhNode N; N.First = CurrentTask.First + (PointCursor == 0 ? 0 : Half);
                N.Count = PointCursor == 0 ? Half : CurrentTask.Count - Half;
                const int32 Index = Nodes.Add(N); ++CountersValue.BvhNodes;
                if (PointCursor++ == 0) { Nodes[CurrentTask.Node].Left = Index; }
                else { Nodes[CurrentTask.Node].Right = Index; }
            }
            else
            {
                if (TaskCount + 2 > 32) { return Fail(EError::Capacity, TEXT("BVH task stack")); }
                const FBvhNode& N = Nodes[CurrentTask.Node];
                Tasks[TaskCount++] = {N.Right, CurrentTask.First + Half, CurrentTask.Count - Half};
                Tasks[TaskCount++] = {N.Left, CurrentTask.First, Half};
                Nodes[CurrentTask.Node].Count = 0; BvhPhase = EBvhPhase::PopTask;
            }
        }
    }
    return {};
}
namespace
{
constexpr int32 ExactLimbs = 96;
struct FExact
{
    uint16 Digit[ExactLimbs] = {};
    bool Negative = false;
    bool Valid = true;
    bool Zero() const
    {
        for (int32 I = 0; I < ExactLimbs; ++I) { if (Digit[I]) { return false; } }
        return true;
    }
    int32 Sign() const { return Zero() ? 0 : (Negative ? -1 : 1); }
};
FExact Negate(FExact A) { if (!A.Zero()) { A.Negative = !A.Negative; } return A; }
int32 CompareMagnitude(const FExact& A, const FExact& B)
{
    for (int32 I = ExactLimbs - 1; I >= 0; --I)
    {
        if (A.Digit[I] != B.Digit[I]) { return A.Digit[I] < B.Digit[I] ? -1 : 1; }
    }
    return 0;
}
FExact Add(const FExact& A, const FExact& B)
{
    FExact R; R.Valid = A.Valid && B.Valid;
    if (A.Negative == B.Negative)
    {
        uint32 Carry = 0; R.Negative = A.Negative;
        for (int32 I = 0; I < ExactLimbs; ++I)
        {
            const uint32 Sum = uint32(A.Digit[I]) + B.Digit[I] + Carry;
            R.Digit[I] = uint16(Sum); Carry = Sum >> 16;
        }
        R.Valid &= Carry == 0;
    }
    else
    {
        const bool ALarger = CompareMagnitude(A,B) >= 0;
        const FExact& Large = ALarger ? A : B;
        const FExact& Small = ALarger ? B : A;
        R.Negative = Large.Negative; uint32 Borrow = 0;
        for (int32 I = 0; I < ExactLimbs; ++I)
        {
            const uint32 Sub = uint32(Small.Digit[I]) + Borrow;
            const uint32 Value = Large.Digit[I];
            R.Digit[I] = uint16(Value - Sub); Borrow = Value < Sub ? 1 : 0;
        }
        R.Valid &= Borrow == 0;
    }
    if (R.Zero()) { R.Negative = false; }
    return R;
}
FExact Subtract(const FExact& A, const FExact& B) { return Add(A,Negate(B)); }
FExact Multiply(const FExact& A, const FExact& B)
{
    FExact R; R.Valid = A.Valid && B.Valid; R.Negative = A.Negative != B.Negative;
    for (int32 I = 0; I < ExactLimbs; ++I)
    {
        uint32 Carry = 0;
        for (int32 J = 0; J < ExactLimbs; ++J)
        {
            if (I + J < ExactLimbs)
            {
                const uint32 Sum = uint32(A.Digit[I]) * B.Digit[J] + R.Digit[I+J] + Carry;
                R.Digit[I+J] = uint16(Sum); Carry = Sum >> 16;
            }
            else if (A.Digit[I] && B.Digit[J]) { R.Valid = false; }
        }
        if (Carry) { R.Valid = false; }
    }
    if (R.Zero()) { R.Negative = false; }
    return R;
}
FExact Dyadic(float Value)
{
    FExact R; const uint32 Word = Bits(Value), Exponent = (Word >> 23) & 255;
    if (Exponent == 255) { R.Valid = false; return R; }
    const uint32 Mantissa = (Word & 0x7fffff) | (Exponent ? 0x800000 : 0);
    const int32 Shift = Exponent ? int32(Exponent) - 1 : 0;
    for (int32 Bit = 0; Bit < 24; ++Bit)
    {
        if (Mantissa & (1u << Bit)) { R.Digit[(Shift+Bit)/16] |= uint16(1u << ((Shift+Bit)%16)); }
    }
    R.Negative = (Word >> 31) != 0 && Mantissa != 0; return R;
}
struct FExactPoint { FExact V[3]; };
FExactPoint Point(const FVector3f& P)
{
    FExactPoint R; for (int32 I = 0; I < 3; ++I) { R.V[I] = Dyadic(P[I]); } return R;
}
FExactPoint Difference(const FExactPoint& A, const FExactPoint& B)
{
    FExactPoint R; for (int32 I = 0; I < 3; ++I) { R.V[I] = Subtract(A.V[I],B.V[I]); } return R;
}
FExactPoint Cross(const FExactPoint& A, const FExactPoint& B)
{
    FExactPoint R;
    for (int32 I = 0; I < 3; ++I)
    {
        R.V[I] = Subtract(Multiply(A.V[(I+1)%3],B.V[(I+2)%3]),Multiply(A.V[(I+2)%3],B.V[(I+1)%3]));
    }
    return R;
}
FExact Dot(const FExactPoint& A, const FExactPoint& B)
{
    FExact R; for (int32 I = 0; I < 3; ++I) { R = Add(R,Multiply(A.V[I],B.V[I])); } return R;
}
bool Valid(const FExactPoint& P) { return P.V[0].Valid && P.V[1].Valid && P.V[2].Valid; }
FExact Orient2(const FExactPoint& A, const FExactPoint& B, const FExactPoint& C, int32 X, int32 Y)
{
    const FExactPoint U = Difference(B,A), V = Difference(C,A);
    return Subtract(Multiply(U.V[X],V.V[Y]),Multiply(U.V[Y],V.V[X]));
}
struct FContactPolicy
{
    FExactPoint Shared[2]; int32 Count = 0; bool ArithmeticValid = true;
    bool Allows(const FExactPoint& Numerator, const FExact& Denominator)
    {
        ArithmeticValid &= Valid(Numerator) && Denominator.Valid && !Denominator.Zero();
        if (!ArithmeticValid || Count == 0) { return false; }
        FExactPoint Delta;
        for (int32 I = 0; I < 3; ++I) { Delta.V[I] = Subtract(Numerator.V[I],Multiply(Shared[0].V[I],Denominator)); }
        ArithmeticValid &= Valid(Delta);
        if (Count == 1) { return Delta.V[0].Zero() && Delta.V[1].Zero() && Delta.V[2].Zero(); }
        const FExactPoint Edge = Difference(Shared[1],Shared[0]), C = Cross(Edge,Delta);
        ArithmeticValid &= Valid(C);
        if (!C.V[0].Zero() || !C.V[1].Zero() || !C.V[2].Zero()) { return false; }
        for (int32 I = 0; I < 3; ++I)
        {
            if (Edge.V[I].Zero()) { continue; }
            FExact Low = Delta.V[I], High = Subtract(Multiply(Edge.V[I],Denominator),Delta.V[I]);
            ArithmeticValid &= High.Valid;
            const int32 Direction = Edge.V[I].Sign() * Denominator.Sign();
            return Low.Sign() * Direction >= 0 && High.Sign() * Direction >= 0;
        }
        ArithmeticValid = false; return false;
    }
};
FExact One() { FExact R; R.Digit[0] = 1; return R; }
bool Inside(const FExactPoint& P, const FExact& D, const FExactPoint T[3], int32 X, int32 Y, bool& ArithmeticValid)
{
    const FExact Winding = Orient2(T[0],T[1],T[2],X,Y);
    ArithmeticValid &= Winding.Valid && !Winding.Zero();
    for (int32 I = 0; I < 3; ++I)
    {
        const FExactPoint E = Difference(T[(I+1)%3],T[I]); FExactPoint Delta;
        for (int32 K = 0; K < 3; ++K) { Delta.V[K] = Subtract(P.V[K],Multiply(T[I].V[K],D)); }
        const FExact Side = Subtract(Multiply(E.V[X],Delta.V[Y]),Multiply(E.V[Y],Delta.V[X]));
        ArithmeticValid &= Valid(Delta) && Side.Valid;
        if (Side.Sign() * D.Sign() * Winding.Sign() < 0) { return false; }
    }
    return ArithmeticValid;
}
FExactPoint Interpolate(const FExactPoint& P, const FExactPoint& Q, const FExact& D, const FExact& T)
{
    const FExactPoint E = Difference(Q,P); FExactPoint R;
    for (int32 I = 0; I < 3; ++I) { R.V[I] = Add(Multiply(P.V[I],D),Multiply(E.V[I],T)); }
    return R;
}
bool SegmentCoplanar(const FExactPoint& P, const FExactPoint& Q, const FExactPoint T[3], int32 X, int32 Y, FContactPolicy& Policy)
{
    const FExact Unit = One();
    if (Inside(P,Unit,T,X,Y,Policy.ArithmeticValid) && !Policy.Allows(P,Unit)) { return false; }
    if (Inside(Q,Unit,T,X,Y,Policy.ArithmeticValid) && !Policy.Allows(Q,Unit)) { return false; }
    for (int32 I = 0; I < 3; ++I)
    {
        const FExactPoint& A = T[I]; const FExactPoint& B = T[(I+1)%3];
        const FExact S0 = Orient2(P,Q,A,X,Y), S1 = Orient2(P,Q,B,X,Y);
        const FExact U0 = Orient2(A,B,P,X,Y), U1 = Orient2(A,B,Q,X,Y);
        Policy.ArithmeticValid &= S0.Valid && S1.Valid && U0.Valid && U1.Valid;
        if (S0.Sign()*S1.Sign() > 0 || U0.Sign()*U1.Sign() > 0) { continue; }
        if (!U0.Zero() || !U1.Zero())
        {
            const FExact D = Subtract(U0,U1);
            if (!Policy.Allows(Interpolate(P,Q,D,U0),D)) { return false; }
        }
        else
        {
            for (const FExactPoint* V : {&A,&B})
            {
                bool Between = true;
                for (int32 K = 0; K < 3; ++K)
                {
                    const FExact L = Subtract(V->V[K],P.V[K]), H = Subtract(V->V[K],Q.V[K]);
                    Policy.ArithmeticValid &= L.Valid && H.Valid;
                    Between &= L.Sign()*H.Sign() <= 0;
                }
                if (Between && !Policy.Allows(*V,Unit)) { return false; }
            }
        }
    }
    return Policy.ArithmeticValid;
}
bool SegmentTriangle(const FExactPoint& P, const FExactPoint& Q, const FExactPoint T[3], const FExactPoint& Normal, int32 X, int32 Y, FContactPolicy& Policy)
{
    const FExact DP = Dot(Normal,Difference(P,T[0])), DQ = Dot(Normal,Difference(Q,T[0]));
    Policy.ArithmeticValid &= DP.Valid && DQ.Valid;
    if (!Policy.ArithmeticValid) { return false; }
    if (DP.Sign()*DQ.Sign() > 0) { return true; }
    if (DP.Zero() && DQ.Zero()) { return SegmentCoplanar(P,Q,T,X,Y,Policy); }
    const FExact D = Subtract(DP,DQ); const FExactPoint N = Interpolate(P,Q,D,DP);
    if (Inside(N,D,T,X,Y,Policy.ArithmeticValid) && !Policy.Allows(N,D)) { return false; }
    return Policy.ArithmeticValid;
}
}

FResult ExactTriangleContact(const FSourceTriangle& TA, const FSourceTriangle& TB,
    const TArray<FVector3f>& Vertices, bool SameShell)
{
    const uint32 IA[3] = {TA.A,TA.B,TA.C}, IB[3] = {TB.A,TB.B,TB.C};
    FExactPoint A[3], B[3]; FContactPolicy Policy;
    for (int32 I = 0; I < 3; ++I)
    {
        if (IA[I] >= uint32(Vertices.Num()) || IB[I] >= uint32(Vertices.Num())) { return {EError::InvalidIndex,TEXT("exact triangle index")}; }
        A[I] = Point(Vertices[IA[I]]); B[I] = Point(Vertices[IB[I]]);
        if (!Valid(A[I]) || !Valid(B[I])) { return {EError::NonFinite,TEXT("exact dyadic coordinate range")}; }
        for (int32 J = 0; J < 3; ++J)
        {
            if (IA[I] == IB[J] && SameShell)
            {
                if (Policy.Count == 2) { return {EError::SelfIntersection,TEXT("duplicate canonical face")}; }
                Policy.Shared[Policy.Count++] = A[I];
            }
        }
    }
    const FExactPoint NA = Cross(Difference(A[1],A[0]),Difference(A[2],A[0]));
    const FExactPoint NB = Cross(Difference(B[1],B[0]),Difference(B[2],B[0]));
    int32 AxisA = INDEX_NONE, AxisB = INDEX_NONE;
    for (int32 I = 0; I < 3; ++I)
    {
        if (!NA.V[I].Zero()) { AxisA = I; }
        if (!NB.V[I].Zero()) { AxisB = I; }
    }
    if (!Valid(NA) || !Valid(NB)) { return {EError::NonFinite,TEXT("exact arithmetic range")}; }
    if (AxisA == INDEX_NONE || AxisB == INDEX_NONE) { return {EError::Degenerate,TEXT("exact zero-area triangle")}; }
    for (int32 I = 0; I < 3; ++I)
    {
        if (!SegmentTriangle(A[I],A[(I+1)%3],B,NB,(AxisB+1)%3,(AxisB+2)%3,Policy) ||
            !SegmentTriangle(B[I],B[(I+1)%3],A,NA,(AxisA+1)%3,(AxisA+2)%3,Policy))
        {
            return {Policy.ArithmeticValid ? EError::SelfIntersection : EError::NonFinite,
                Policy.ArithmeticValid ? TEXT("contact exceeds canonical shared simplex") : TEXT("exact arithmetic range")};
        }
    }
    return {};
}

FResult FExactCursor::Begin(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, int32 SlotCount)
{
    Cancel();
    if (SlotCount < Slots || SlotCount > MaxSlots) { return Fault(EError::Capacity,TEXT("exact arena slot bound")); }
    RuntimeSlots = SlotCount;
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
        uint64(RuntimeSlots * Limbs) * sizeof(uint16) + RuneRoomSparseVoxel::AllocationAllowance, Charge) != RuneRoomSparseVoxel::EResult::Ok)
    { return Fault(EError::Budget,TEXT("exact arena reservation")); }
    Data.SetNumUninitialized(RuntimeSlots * Limbs);
    if (Data.GetAllocatedSize() > Charge.GetBytes()) { return Fault(EError::Budget,TEXT("exact arena allocator capacity")); }
    I = 0; Phase = EExactPhase::Initialize; return {};
}
void FExactCursor::Cancel()
{
    Data.Empty(); Charge.Reset(); Phase = EExactPhase::Empty; Failure = {};
    TotalWork = 0; WorkLimit = MaxTriangleTests; FaultAfter = -1;
}
FResult FExactCursor::Fault(EError Error, const TCHAR* Detail)
{
    Failure = {Error,Detail}; Data.Empty(); Charge.Reset(); Phase = EExactPhase::Failed; return Failure;
}
uint16 FExactCursor::Digit(int32 Slot, int32 Limb) const
{
    return Data.Num() == RuntimeSlots * Limbs && Phase != EExactPhase::Initialize && Slot >= 0 && Slot < RuntimeSlots && Limb >= 0 && Limb < Lengths[Slot] ? Data[Slot*Limbs+Limb] : 0;
}
uint16 FExactCursor::AlignedDigit(int32 Slot, int32 Limb, int32 Offset) const
{
    const int32 Base = Limb - Offset / 16, BitsInLimb = Offset % 16;
    const uint32 Low = Digit(Slot,Base), High = BitsInLimb ? Digit(Slot,Base-1) : 0;
    return uint16((Low << BitsInLimb) | (BitsInLimb ? High >> (16-BitsInLimb) : 0));
}
FResult FExactCursor::Start(EExactOp Op, int32 Destination, int32 Left, int32 Right, float Value)
{
    if (!IsInitialized()) { return {EError::InvalidState,TEXT("exact cursor busy or uninitialized")}; }
    if (Destination < 0 || Destination >= RuntimeSlots || Left < 0 || Left >= RuntimeSlots || Right < 0 || Right >= RuntimeSlots ||
        (Op != EExactOp::Decode && Op != EExactOp::Unit && (Destination == Left || Destination == Right)))
    { return Fault(EError::Capacity,TEXT("exact slot or alias")); }
    Operation = Op; D = Destination; A = Left; B = Right; Word = Bits(Value);
    I = J = Comparison = 0; Carry = 0; ResultLength = 0; LowZeros = LowBits = 0;
    LengthA = Lengths[A]; LengthB = Lengths[B];
    SignA = Signs[A] != 0; SignB = (Signs[B] != 0) != (Op == EExactOp::Subtract);
    ResultSign = Op == EExactOp::Multiply ? SignA != SignB : SignA;
    ResultExponent = ShiftA = ShiftB = Extent = 0;
    Phase = EExactPhase::Setup; return {};
}
FResult FExactCursor::Pump(int32 MaxWork, int32& Used)
{
    Used = 0;
    if (MaxWork <= 0 || MaxWork > PumpUnits) { return Fault(EError::Capacity,TEXT("exact pump limit")); }
    if (Phase == EExactPhase::Failed) { return Failure; }
    if (Phase == EExactPhase::Empty) { return {EError::InvalidState,TEXT("exact cursor empty")}; }
    while (Used < MaxWork && Phase != EExactPhase::Idle && Phase != EExactPhase::Complete)
    {
        if (TotalWork >= WorkLimit) { return Fault(EError::WorkLimit,TEXT("exact elementary ceiling")); }
        if (FaultAfter == 0) { return Fault(EError::Fault,TEXT("exact microstate injected fault")); }
        if (FaultAfter > 0) { --FaultAfter; }
        ++Used; ++TotalWork;
        switch (Phase)
        {
        case EExactPhase::Initialize:
            if (I < RuntimeSlots) { Signs[I] = Lengths[I] = 0; Exponents[I++] = 0; }
            else { I = 0; Phase = EExactPhase::Idle; }
            break;
        case EExactPhase::Setup:
            if (Operation == EExactOp::Decode)
            {
                const uint32 ExponentBits = (Word >> 23) & 255;
                if (ExponentBits == 255) { return Fault(EError::NonFinite,TEXT("exact nonfinite decode")); }
                Mantissa = (Word & 0x7fffff) | (ExponentBits ? 0x800000 : 0);
                ResultExponent = ExponentBits ? int32(ExponentBits)-150 : -149;
                ResultSign = (Word >> 31) != 0; Extent = Mantissa ? 2 : 0;
            }
            else if (Operation == EExactOp::Unit) { Extent = 1; ResultSign = false; }
            else if (Operation == EExactOp::Copy) { Extent = LengthA; ResultExponent = Exponents[A]; ResultSign = SignA; }
            else if (Operation == EExactOp::Multiply)
            {
                Extent = LengthA && LengthB ? LengthA+LengthB : 0;
                ResultExponent = Exponents[A]+Exponents[B];
            }
            else
            {
                ResultExponent = LengthA && LengthB ? FMath::Min(Exponents[A],Exponents[B]) : LengthA ? Exponents[A] : Exponents[B];
                ShiftA = LengthA ? Exponents[A]-ResultExponent : 0;
                ShiftB = LengthB ? Exponents[B]-ResultExponent : 0;
                Extent = FMath::Max(LengthA ? LengthA+(ShiftA+15)/16 : 0,LengthB ? LengthB+(ShiftB+15)/16 : 0);
            }
            if (Extent > Limbs || ResultExponent < -MaxExponent || ResultExponent > MaxExponent)
            { return Fault(EError::NonFinite,TEXT("exact dyadic alignment/product capacity")); }
            Signs[D] = Lengths[D] = 0; Exponents[D] = 0; I = 0; Phase = EExactPhase::Clear;
            break;
        case EExactPhase::Clear:
            if (I < Extent) { Data[D*Limbs+I++] = 0; }
            else
            {
                I = 0;
                if (Operation == EExactOp::Decode) { Phase = EExactPhase::Decode; }
                else if (Operation == EExactOp::Unit) { Data[D*Limbs] = 1; I = Extent-1; Phase = EExactPhase::Normalize; }
                else if (Operation == EExactOp::Copy) { Phase = EExactPhase::Copy; }
                else if (Operation == EExactOp::Multiply) { Phase = Extent ? EExactPhase::Multiply : EExactPhase::Normalize; if (!Extent) { I = -1; } }
                else if (SignA == SignB) { Phase = EExactPhase::Add; }
                else { I = Extent-1; Phase = EExactPhase::Compare; }
            }
            break;
        case EExactPhase::Decode:
            if (I < Extent) { Data[D*Limbs+I] = uint16(Mantissa >> (16*I)); ++I; }
            else { I = Extent-1; Phase = EExactPhase::Normalize; }
            break;
        case EExactPhase::Copy:
            if (I < Extent) { Data[D*Limbs+I] = Data[A*Limbs+I]; ++I; }
            else { ResultLength = Extent; Phase = EExactPhase::Publish; }
            break;
        case EExactPhase::Compare:
            if (I >= 0)
            {
                const uint16 L = AlignedDigit(A,I,ShiftA), R = AlignedDigit(B,I,ShiftB);
                if (L != R) { Comparison = L < R ? -1 : 1; I = -1; }
                else { --I; }
            }
            else { I = 0; ResultSign = Comparison >= 0 ? SignA : SignB; Phase = EExactPhase::Subtract; }
            break;
        case EExactPhase::Add:
            if (I < Extent)
            {
                const uint32 Sum = uint32(AlignedDigit(A,I,ShiftA)) + AlignedDigit(B,I,ShiftB) + Carry;
                Data[D*Limbs+I++] = uint16(Sum); Carry = Sum >> 16;
            }
            else
            {
                if (Carry)
                {
                    if (Extent == Limbs) { return Fault(EError::NonFinite,TEXT("exact add overflow")); }
                    Data[D*Limbs+Extent++] = uint16(Carry); Carry = 0;
                }
                I = Extent-1; Phase = EExactPhase::Normalize;
            }
            break;
        case EExactPhase::Subtract:
            if (I < Extent)
            {
                const uint32 L = AlignedDigit(A,I,ShiftA), R = AlignedDigit(B,I,ShiftB);
                const uint32 Large = Comparison >= 0 ? L : R, Small = (Comparison >= 0 ? R : L) + Carry;
                Data[D*Limbs+I++] = uint16(Large-Small); Carry = Large < Small ? 1 : 0;
            }
            else
            {
                if (Carry) { return Fault(EError::NonFinite,TEXT("exact subtract borrow")); }
                I = Extent-1; Phase = EExactPhase::Normalize;
            }
            break;
        case EExactPhase::Multiply:
        {
            const uint32 Sum = uint32(Data[A*Limbs+I])*Data[B*Limbs+J] + Data[D*Limbs+I+J] + Carry;
            Data[D*Limbs+I+J] = uint16(Sum); Carry = Sum >> 16;
            if (++J == LengthB) { Phase = EExactPhase::RowCarry; }
            break;
        }
        case EExactPhase::RowCarry:
            if (Data[D*Limbs+I+LengthB] != 0) { return Fault(EError::InvalidState,TEXT("exact row carry invariant")); }
            Data[D*Limbs+I+LengthB] = uint16(Carry); Carry = 0; J = 0;
            if (++I == LengthA) { I = Extent-1; Phase = EExactPhase::Normalize; }
            else { Phase = EExactPhase::Multiply; }
            break;
        case EExactPhase::Normalize:
            if (I >= 0 && Data[D*Limbs+I] == 0) { --I; }
            else { ResultLength = I+1; LowZeros = 0; Phase = ResultLength ? EExactPhase::LowScan : EExactPhase::Publish; }
            break;
        case EExactPhase::LowScan:
            if (Data[D*Limbs+LowZeros] == 0) { ++LowZeros; }
            else { Mantissa = Data[D*Limbs+LowZeros]; LowBits = 0; Phase = EExactPhase::LowBits; }
            break;
        case EExactPhase::LowBits:
            if ((Mantissa & 1) == 0) { Mantissa >>= 1; ++LowBits; }
            else
            {
                ResultExponent += 16*LowZeros+LowBits;
                if (ResultExponent < -MaxExponent || ResultExponent > MaxExponent)
                { return Fault(EError::NonFinite,TEXT("exact dyadic exponent capacity")); }
                ResultLength -= LowZeros; I = 0; Phase = EExactPhase::Compact;
            }
            break;
        case EExactPhase::Compact:
            if (I < ResultLength)
            {
                const int32 Source = I+LowZeros;
                const uint32 Low = Data[D*Limbs+Source];
                const uint32 High = LowBits && I+1 < ResultLength ? Data[D*Limbs+Source+1] : 0;
                Data[D*Limbs+I++] = uint16((Low >> LowBits) | (LowBits ? High << (16-LowBits) : 0));
            }
            else { Phase = EExactPhase::CompactTop; }
            break;
        case EExactPhase::CompactTop:
            if (ResultLength && Data[D*Limbs+ResultLength-1] == 0) { --ResultLength; }
            Phase = EExactPhase::Publish;
            break;
        case EExactPhase::Publish:
            Signs[D] = ResultLength && ResultSign ? 1 : 0; Lengths[D] = uint8(ResultLength);
            Exponents[D] = ResultLength ? ResultExponent : 0; Phase = EExactPhase::Complete;
            break;
        default: return Fault(EError::InvalidState,TEXT("exact microstate"));
        }
    }
    return {};
}

namespace
{
enum class EContactCode : uint8 { Decode,Copy,Add,Subtract,Multiply,Unit,Projection,NormalAxis,FlagTrue,FlagFalse,FlagNot,Jump,SharedZero,SharedTwo,Zero,Nonzero,ZeroReject,SameStrictSign,BothZero,InsideNegative,OutsideEdge,Accept,RejectContact,RejectDegenerate };
struct FContactInstruction { EContactCode Code; uint16 D, A, B, Target; };
static_assert(uint8(EContactCode::Decode) == uint8(EExactOp::Decode));
static_assert(uint8(EContactCode::Copy) == uint8(EExactOp::Copy));
static_assert(uint8(EContactCode::Add) == uint8(EExactOp::Add));
static_assert(uint8(EContactCode::Subtract) == uint8(EExactOp::Subtract));
static_assert(uint8(EContactCode::Multiply) == uint8(EExactOp::Multiply));
static_assert(uint8(EContactCode::Unit) == uint8(EExactOp::Unit));
constexpr FContactInstruction ContactProgram[] =
{
    {EContactCode::Subtract,25,3,0,0},
    {EContactCode::Subtract,26,4,1,0},
    {EContactCode::Subtract,27,5,2,0},
    {EContactCode::Subtract,28,6,0,0},
    {EContactCode::Subtract,29,7,1,0},
    {EContactCode::Subtract,30,8,2,0},
    {EContactCode::Multiply,34,26,30,0},
    {EContactCode::Multiply,35,27,29,0},
    {EContactCode::Subtract,31,34,35,0},
    {EContactCode::Multiply,36,27,28,0},
    {EContactCode::Multiply,37,25,30,0},
    {EContactCode::Subtract,32,36,37,0},
    {EContactCode::Multiply,38,25,29,0},
    {EContactCode::Multiply,39,26,28,0},
    {EContactCode::Subtract,33,38,39,0},
    {EContactCode::Copy,18,31,0,0},
    {EContactCode::Copy,19,32,0,0},
    {EContactCode::Copy,20,33,0,0},
    {EContactCode::NormalAxis,0,18,0,0},
    {EContactCode::Subtract,40,12,9,0},
    {EContactCode::Subtract,41,13,10,0},
    {EContactCode::Subtract,42,14,11,0},
    {EContactCode::Subtract,43,15,9,0},
    {EContactCode::Subtract,44,16,10,0},
    {EContactCode::Subtract,45,17,11,0},
    {EContactCode::Multiply,49,41,45,0},
    {EContactCode::Multiply,50,42,44,0},
    {EContactCode::Subtract,46,49,50,0},
    {EContactCode::Multiply,51,42,43,0},
    {EContactCode::Multiply,52,40,45,0},
    {EContactCode::Subtract,47,51,52,0},
    {EContactCode::Multiply,53,40,44,0},
    {EContactCode::Multiply,54,41,43,0},
    {EContactCode::Subtract,48,53,54,0},
    {EContactCode::Copy,21,46,0,0},
    {EContactCode::Copy,22,47,0,0},
    {EContactCode::Copy,23,48,0,0},
    {EContactCode::NormalAxis,1,21,0,0},
    {EContactCode::Unit,24,0,0,0},
    {EContactCode::Projection,1,0,0,0},
    {EContactCode::Subtract,25,0,9,0},
    {EContactCode::Subtract,26,1,10,0},
    {EContactCode::Subtract,27,2,11,0},
    {EContactCode::Multiply,28,21,25,0},
    {EContactCode::Multiply,29,22,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,23,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,3,9,0},
    {EContactCode::Subtract,34,4,10,0},
    {EContactCode::Subtract,35,5,11,0},
    {EContactCode::Multiply,36,21,33,0},
    {EContactCode::Multiply,37,22,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,23,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,996},
    {EContactCode::BothZero,0,32,40,171},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,3,0,0},
    {EContactCode::Subtract,43,4,1,0},
    {EContactCode::Subtract,44,5,2,0},
    {EContactCode::Multiply,48,0,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,1,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,2,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,12,9,0},
    {EContactCode::Subtract,55,13,10,0},
    {EContactCode::Subtract,56,14,11,0},
    {EContactCode::Subtract,57,15,9,0},
    {EContactCode::Subtract,58,16,10,0},
    {EContactCode::Subtract,59,17,11,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,12,9,0},
    {EContactCode::Subtract,64,13,10,0},
    {EContactCode::Subtract,65,14,11,0},
    {EContactCode::Multiply,69,9,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,10,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,11,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,122},
    {EContactCode::Subtract,75,15,12,0},
    {EContactCode::Subtract,76,16,13,0},
    {EContactCode::Subtract,77,17,14,0},
    {EContactCode::Multiply,81,12,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,13,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,14,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,122},
    {EContactCode::Subtract,87,9,15,0},
    {EContactCode::Subtract,88,10,16,0},
    {EContactCode::Subtract,89,11,17,0},
    {EContactCode::Multiply,93,15,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,16,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,17,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,122},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,123},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,996},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,136},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,170},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,157},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,170},
    {EContactCode::Zero,0,106,0,163},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,170},
    {EContactCode::Zero,0,107,0,169},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,170},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Subtract,123,12,9,0},
    {EContactCode::Subtract,124,13,10,0},
    {EContactCode::Subtract,125,14,11,0},
    {EContactCode::Subtract,126,15,9,0},
    {EContactCode::Subtract,127,16,10,0},
    {EContactCode::Subtract,128,17,11,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,12,9,0},
    {EContactCode::Subtract,133,13,10,0},
    {EContactCode::Subtract,134,14,11,0},
    {EContactCode::Multiply,138,9,24,0},
    {EContactCode::Subtract,135,0,138,0},
    {EContactCode::Multiply,139,10,24,0},
    {EContactCode::Subtract,136,1,139,0},
    {EContactCode::Multiply,140,11,24,0},
    {EContactCode::Subtract,137,2,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,222},
    {EContactCode::Subtract,144,15,12,0},
    {EContactCode::Subtract,145,16,13,0},
    {EContactCode::Subtract,146,17,14,0},
    {EContactCode::Multiply,150,12,24,0},
    {EContactCode::Subtract,147,0,150,0},
    {EContactCode::Multiply,151,13,24,0},
    {EContactCode::Subtract,148,1,151,0},
    {EContactCode::Multiply,152,14,24,0},
    {EContactCode::Subtract,149,2,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,222},
    {EContactCode::Subtract,156,9,15,0},
    {EContactCode::Subtract,157,10,16,0},
    {EContactCode::Subtract,158,11,17,0},
    {EContactCode::Multiply,162,15,24,0},
    {EContactCode::Subtract,159,0,162,0},
    {EContactCode::Multiply,163,16,24,0},
    {EContactCode::Subtract,160,1,163,0},
    {EContactCode::Multiply,164,17,24,0},
    {EContactCode::Subtract,161,2,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,222},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,223},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,270},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,0,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,1,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,2,173,0},
    {EContactCode::SharedTwo,0,0,0,236},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,270},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,257},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,270},
    {EContactCode::Zero,0,175,0,263},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,270},
    {EContactCode::Zero,0,176,0,269},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,270},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,12,9,0},
    {EContactCode::Subtract,193,13,10,0},
    {EContactCode::Subtract,194,14,11,0},
    {EContactCode::Subtract,195,15,9,0},
    {EContactCode::Subtract,196,16,10,0},
    {EContactCode::Subtract,197,17,11,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,12,9,0},
    {EContactCode::Subtract,202,13,10,0},
    {EContactCode::Subtract,203,14,11,0},
    {EContactCode::Multiply,207,9,24,0},
    {EContactCode::Subtract,204,3,207,0},
    {EContactCode::Multiply,208,10,24,0},
    {EContactCode::Subtract,205,4,208,0},
    {EContactCode::Multiply,209,11,24,0},
    {EContactCode::Subtract,206,5,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,321},
    {EContactCode::Subtract,213,15,12,0},
    {EContactCode::Subtract,214,16,13,0},
    {EContactCode::Subtract,215,17,14,0},
    {EContactCode::Multiply,219,12,24,0},
    {EContactCode::Subtract,216,3,219,0},
    {EContactCode::Multiply,220,13,24,0},
    {EContactCode::Subtract,217,4,220,0},
    {EContactCode::Multiply,221,14,24,0},
    {EContactCode::Subtract,218,5,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,321},
    {EContactCode::Subtract,225,9,15,0},
    {EContactCode::Subtract,226,10,16,0},
    {EContactCode::Subtract,227,11,17,0},
    {EContactCode::Multiply,231,15,24,0},
    {EContactCode::Subtract,228,3,231,0},
    {EContactCode::Multiply,232,16,24,0},
    {EContactCode::Subtract,229,4,232,0},
    {EContactCode::Multiply,233,17,24,0},
    {EContactCode::Subtract,230,5,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,321},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,322},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,369},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,3,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,4,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,5,242,0},
    {EContactCode::SharedTwo,0,0,0,335},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,369},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,356},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,369},
    {EContactCode::Zero,0,244,0,362},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,369},
    {EContactCode::Zero,0,245,0,368},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,369},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,3,0,0},
    {EContactCode::Subtract,262,4,1,0},
    {EContactCode::Subtract,263,5,2,0},
    {EContactCode::Subtract,264,9,0,0},
    {EContactCode::Subtract,265,10,1,0},
    {EContactCode::Subtract,266,11,2,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,3,0,0},
    {EContactCode::Subtract,271,4,1,0},
    {EContactCode::Subtract,272,5,2,0},
    {EContactCode::Subtract,273,12,0,0},
    {EContactCode::Subtract,274,13,1,0},
    {EContactCode::Subtract,275,14,2,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,12,9,0},
    {EContactCode::Subtract,280,13,10,0},
    {EContactCode::Subtract,281,14,11,0},
    {EContactCode::Subtract,282,0,9,0},
    {EContactCode::Subtract,283,1,10,0},
    {EContactCode::Subtract,284,2,11,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,12,9,0},
    {EContactCode::Subtract,289,13,10,0},
    {EContactCode::Subtract,290,14,11,0},
    {EContactCode::Subtract,291,3,9,0},
    {EContactCode::Subtract,292,4,10,0},
    {EContactCode::Subtract,293,5,11,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,578},
    {EContactCode::SameStrictSign,0,287,296,578},
    {EContactCode::BothZero,0,287,296,468},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,3,0,0},
    {EContactCode::Subtract,299,4,1,0},
    {EContactCode::Subtract,300,5,2,0},
    {EContactCode::Multiply,304,0,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,1,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,2,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,433},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,467},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,454},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,467},
    {EContactCode::Zero,0,317,0,460},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,467},
    {EContactCode::Zero,0,318,0,466},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,467},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,578},
    {EContactCode::Subtract,334,9,0,0},
    {EContactCode::Subtract,335,9,3,0},
    {EContactCode::SameStrictSign,0,334,335,523},
    {EContactCode::Subtract,336,10,1,0},
    {EContactCode::Subtract,337,10,4,0},
    {EContactCode::SameStrictSign,0,336,337,523},
    {EContactCode::Subtract,338,11,2,0},
    {EContactCode::Subtract,339,11,5,0},
    {EContactCode::SameStrictSign,0,338,339,523},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,9,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,10,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,11,345,0},
    {EContactCode::SharedTwo,0,0,0,489},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,523},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,510},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,523},
    {EContactCode::Zero,0,347,0,516},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,523},
    {EContactCode::Zero,0,348,0,522},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,523},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,12,0,0},
    {EContactCode::Subtract,365,12,3,0},
    {EContactCode::SameStrictSign,0,364,365,578},
    {EContactCode::Subtract,366,13,1,0},
    {EContactCode::Subtract,367,13,4,0},
    {EContactCode::SameStrictSign,0,366,367,578},
    {EContactCode::Subtract,368,14,2,0},
    {EContactCode::Subtract,369,14,5,0},
    {EContactCode::SameStrictSign,0,368,369,578},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,12,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,13,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,14,375,0},
    {EContactCode::SharedTwo,0,0,0,544},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,578},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,565},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,578},
    {EContactCode::Zero,0,377,0,571},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,578},
    {EContactCode::Zero,0,378,0,577},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,578},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,3,0,0},
    {EContactCode::Subtract,395,4,1,0},
    {EContactCode::Subtract,396,5,2,0},
    {EContactCode::Subtract,397,12,0,0},
    {EContactCode::Subtract,398,13,1,0},
    {EContactCode::Subtract,399,14,2,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,3,0,0},
    {EContactCode::Subtract,404,4,1,0},
    {EContactCode::Subtract,405,5,2,0},
    {EContactCode::Subtract,406,15,0,0},
    {EContactCode::Subtract,407,16,1,0},
    {EContactCode::Subtract,408,17,2,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,15,12,0},
    {EContactCode::Subtract,413,16,13,0},
    {EContactCode::Subtract,414,17,14,0},
    {EContactCode::Subtract,415,0,12,0},
    {EContactCode::Subtract,416,1,13,0},
    {EContactCode::Subtract,417,2,14,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,15,12,0},
    {EContactCode::Subtract,422,16,13,0},
    {EContactCode::Subtract,423,17,14,0},
    {EContactCode::Subtract,424,3,12,0},
    {EContactCode::Subtract,425,4,13,0},
    {EContactCode::Subtract,426,5,14,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,787},
    {EContactCode::SameStrictSign,0,420,429,787},
    {EContactCode::BothZero,0,420,429,677},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,3,0,0},
    {EContactCode::Subtract,432,4,1,0},
    {EContactCode::Subtract,433,5,2,0},
    {EContactCode::Multiply,437,0,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,1,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,2,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,642},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,676},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,663},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,676},
    {EContactCode::Zero,0,450,0,669},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,676},
    {EContactCode::Zero,0,451,0,675},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,676},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,787},
    {EContactCode::Subtract,467,12,0,0},
    {EContactCode::Subtract,468,12,3,0},
    {EContactCode::SameStrictSign,0,467,468,732},
    {EContactCode::Subtract,469,13,1,0},
    {EContactCode::Subtract,470,13,4,0},
    {EContactCode::SameStrictSign,0,469,470,732},
    {EContactCode::Subtract,471,14,2,0},
    {EContactCode::Subtract,472,14,5,0},
    {EContactCode::SameStrictSign,0,471,472,732},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,12,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,13,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,14,478,0},
    {EContactCode::SharedTwo,0,0,0,698},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,732},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,719},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,732},
    {EContactCode::Zero,0,480,0,725},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,732},
    {EContactCode::Zero,0,481,0,731},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,732},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,15,0,0},
    {EContactCode::Subtract,498,15,3,0},
    {EContactCode::SameStrictSign,0,497,498,787},
    {EContactCode::Subtract,499,16,1,0},
    {EContactCode::Subtract,500,16,4,0},
    {EContactCode::SameStrictSign,0,499,500,787},
    {EContactCode::Subtract,501,17,2,0},
    {EContactCode::Subtract,502,17,5,0},
    {EContactCode::SameStrictSign,0,501,502,787},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,15,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,16,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,17,508,0},
    {EContactCode::SharedTwo,0,0,0,753},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,787},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,774},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,787},
    {EContactCode::Zero,0,510,0,780},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,787},
    {EContactCode::Zero,0,511,0,786},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,787},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,3,0,0},
    {EContactCode::Subtract,528,4,1,0},
    {EContactCode::Subtract,529,5,2,0},
    {EContactCode::Subtract,530,15,0,0},
    {EContactCode::Subtract,531,16,1,0},
    {EContactCode::Subtract,532,17,2,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,3,0,0},
    {EContactCode::Subtract,537,4,1,0},
    {EContactCode::Subtract,538,5,2,0},
    {EContactCode::Subtract,539,9,0,0},
    {EContactCode::Subtract,540,10,1,0},
    {EContactCode::Subtract,541,11,2,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,9,15,0},
    {EContactCode::Subtract,546,10,16,0},
    {EContactCode::Subtract,547,11,17,0},
    {EContactCode::Subtract,548,0,15,0},
    {EContactCode::Subtract,549,1,16,0},
    {EContactCode::Subtract,550,2,17,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,9,15,0},
    {EContactCode::Subtract,555,10,16,0},
    {EContactCode::Subtract,556,11,17,0},
    {EContactCode::Subtract,557,3,15,0},
    {EContactCode::Subtract,558,4,16,0},
    {EContactCode::Subtract,559,5,17,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,996},
    {EContactCode::SameStrictSign,0,553,562,996},
    {EContactCode::BothZero,0,553,562,886},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,3,0,0},
    {EContactCode::Subtract,565,4,1,0},
    {EContactCode::Subtract,566,5,2,0},
    {EContactCode::Multiply,570,0,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,1,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,2,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,851},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,885},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,872},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,885},
    {EContactCode::Zero,0,583,0,878},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,885},
    {EContactCode::Zero,0,584,0,884},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,885},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Subtract,600,15,0,0},
    {EContactCode::Subtract,601,15,3,0},
    {EContactCode::SameStrictSign,0,600,601,941},
    {EContactCode::Subtract,602,16,1,0},
    {EContactCode::Subtract,603,16,4,0},
    {EContactCode::SameStrictSign,0,602,603,941},
    {EContactCode::Subtract,604,17,2,0},
    {EContactCode::Subtract,605,17,5,0},
    {EContactCode::SameStrictSign,0,604,605,941},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,15,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,16,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,17,611,0},
    {EContactCode::SharedTwo,0,0,0,907},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,941},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,928},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,941},
    {EContactCode::Zero,0,613,0,934},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,941},
    {EContactCode::Zero,0,614,0,940},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,941},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,9,0,0},
    {EContactCode::Subtract,631,9,3,0},
    {EContactCode::SameStrictSign,0,630,631,996},
    {EContactCode::Subtract,632,10,1,0},
    {EContactCode::Subtract,633,10,4,0},
    {EContactCode::SameStrictSign,0,632,633,996},
    {EContactCode::Subtract,634,11,2,0},
    {EContactCode::Subtract,635,11,5,0},
    {EContactCode::SameStrictSign,0,634,635,996},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,9,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,10,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,11,641,0},
    {EContactCode::SharedTwo,0,0,0,962},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,983},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Zero,0,643,0,989},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Zero,0,644,0,995},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,996},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Projection,0,0,0,0},
    {EContactCode::Subtract,25,9,0,0},
    {EContactCode::Subtract,26,10,1,0},
    {EContactCode::Subtract,27,11,2,0},
    {EContactCode::Multiply,28,18,25,0},
    {EContactCode::Multiply,29,19,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,20,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,12,0,0},
    {EContactCode::Subtract,34,13,1,0},
    {EContactCode::Subtract,35,14,2,0},
    {EContactCode::Multiply,36,18,33,0},
    {EContactCode::Multiply,37,19,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,20,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,1953},
    {EContactCode::BothZero,0,32,40,1128},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,12,9,0},
    {EContactCode::Subtract,43,13,10,0},
    {EContactCode::Subtract,44,14,11,0},
    {EContactCode::Multiply,48,9,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,10,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,11,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,3,0,0},
    {EContactCode::Subtract,55,4,1,0},
    {EContactCode::Subtract,56,5,2,0},
    {EContactCode::Subtract,57,6,0,0},
    {EContactCode::Subtract,58,7,1,0},
    {EContactCode::Subtract,59,8,2,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,3,0,0},
    {EContactCode::Subtract,64,4,1,0},
    {EContactCode::Subtract,65,5,2,0},
    {EContactCode::Multiply,69,0,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,1,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,2,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,1079},
    {EContactCode::Subtract,75,6,3,0},
    {EContactCode::Subtract,76,7,4,0},
    {EContactCode::Subtract,77,8,5,0},
    {EContactCode::Multiply,81,3,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,4,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,5,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,1079},
    {EContactCode::Subtract,87,0,6,0},
    {EContactCode::Subtract,88,1,7,0},
    {EContactCode::Subtract,89,2,8,0},
    {EContactCode::Multiply,93,6,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,7,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,8,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,1079},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,1080},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,1953},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,1093},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,1127},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,1114},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,1127},
    {EContactCode::Zero,0,106,0,1120},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,1127},
    {EContactCode::Zero,0,107,0,1126},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,1127},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Subtract,123,3,0,0},
    {EContactCode::Subtract,124,4,1,0},
    {EContactCode::Subtract,125,5,2,0},
    {EContactCode::Subtract,126,6,0,0},
    {EContactCode::Subtract,127,7,1,0},
    {EContactCode::Subtract,128,8,2,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,3,0,0},
    {EContactCode::Subtract,133,4,1,0},
    {EContactCode::Subtract,134,5,2,0},
    {EContactCode::Multiply,138,0,24,0},
    {EContactCode::Subtract,135,9,138,0},
    {EContactCode::Multiply,139,1,24,0},
    {EContactCode::Subtract,136,10,139,0},
    {EContactCode::Multiply,140,2,24,0},
    {EContactCode::Subtract,137,11,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,1179},
    {EContactCode::Subtract,144,6,3,0},
    {EContactCode::Subtract,145,7,4,0},
    {EContactCode::Subtract,146,8,5,0},
    {EContactCode::Multiply,150,3,24,0},
    {EContactCode::Subtract,147,9,150,0},
    {EContactCode::Multiply,151,4,24,0},
    {EContactCode::Subtract,148,10,151,0},
    {EContactCode::Multiply,152,5,24,0},
    {EContactCode::Subtract,149,11,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,1179},
    {EContactCode::Subtract,156,0,6,0},
    {EContactCode::Subtract,157,1,7,0},
    {EContactCode::Subtract,158,2,8,0},
    {EContactCode::Multiply,162,6,24,0},
    {EContactCode::Subtract,159,9,162,0},
    {EContactCode::Multiply,163,7,24,0},
    {EContactCode::Subtract,160,10,163,0},
    {EContactCode::Multiply,164,8,24,0},
    {EContactCode::Subtract,161,11,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,1179},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,1180},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,1227},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,9,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,10,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,11,173,0},
    {EContactCode::SharedTwo,0,0,0,1193},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,1227},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,1214},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,1227},
    {EContactCode::Zero,0,175,0,1220},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,1227},
    {EContactCode::Zero,0,176,0,1226},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,1227},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,3,0,0},
    {EContactCode::Subtract,193,4,1,0},
    {EContactCode::Subtract,194,5,2,0},
    {EContactCode::Subtract,195,6,0,0},
    {EContactCode::Subtract,196,7,1,0},
    {EContactCode::Subtract,197,8,2,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,3,0,0},
    {EContactCode::Subtract,202,4,1,0},
    {EContactCode::Subtract,203,5,2,0},
    {EContactCode::Multiply,207,0,24,0},
    {EContactCode::Subtract,204,12,207,0},
    {EContactCode::Multiply,208,1,24,0},
    {EContactCode::Subtract,205,13,208,0},
    {EContactCode::Multiply,209,2,24,0},
    {EContactCode::Subtract,206,14,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,1278},
    {EContactCode::Subtract,213,6,3,0},
    {EContactCode::Subtract,214,7,4,0},
    {EContactCode::Subtract,215,8,5,0},
    {EContactCode::Multiply,219,3,24,0},
    {EContactCode::Subtract,216,12,219,0},
    {EContactCode::Multiply,220,4,24,0},
    {EContactCode::Subtract,217,13,220,0},
    {EContactCode::Multiply,221,5,24,0},
    {EContactCode::Subtract,218,14,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,1278},
    {EContactCode::Subtract,225,0,6,0},
    {EContactCode::Subtract,226,1,7,0},
    {EContactCode::Subtract,227,2,8,0},
    {EContactCode::Multiply,231,6,24,0},
    {EContactCode::Subtract,228,12,231,0},
    {EContactCode::Multiply,232,7,24,0},
    {EContactCode::Subtract,229,13,232,0},
    {EContactCode::Multiply,233,8,24,0},
    {EContactCode::Subtract,230,14,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,1278},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,1279},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,1326},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,12,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,13,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,14,242,0},
    {EContactCode::SharedTwo,0,0,0,1292},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,1326},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,1313},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,1326},
    {EContactCode::Zero,0,244,0,1319},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,1326},
    {EContactCode::Zero,0,245,0,1325},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,1326},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,12,9,0},
    {EContactCode::Subtract,262,13,10,0},
    {EContactCode::Subtract,263,14,11,0},
    {EContactCode::Subtract,264,0,9,0},
    {EContactCode::Subtract,265,1,10,0},
    {EContactCode::Subtract,266,2,11,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,12,9,0},
    {EContactCode::Subtract,271,13,10,0},
    {EContactCode::Subtract,272,14,11,0},
    {EContactCode::Subtract,273,3,9,0},
    {EContactCode::Subtract,274,4,10,0},
    {EContactCode::Subtract,275,5,11,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,3,0,0},
    {EContactCode::Subtract,280,4,1,0},
    {EContactCode::Subtract,281,5,2,0},
    {EContactCode::Subtract,282,9,0,0},
    {EContactCode::Subtract,283,10,1,0},
    {EContactCode::Subtract,284,11,2,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,3,0,0},
    {EContactCode::Subtract,289,4,1,0},
    {EContactCode::Subtract,290,5,2,0},
    {EContactCode::Subtract,291,12,0,0},
    {EContactCode::Subtract,292,13,1,0},
    {EContactCode::Subtract,293,14,2,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,1535},
    {EContactCode::SameStrictSign,0,287,296,1535},
    {EContactCode::BothZero,0,287,296,1425},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,12,9,0},
    {EContactCode::Subtract,299,13,10,0},
    {EContactCode::Subtract,300,14,11,0},
    {EContactCode::Multiply,304,9,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,10,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,11,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,1390},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,1424},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,1411},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,1424},
    {EContactCode::Zero,0,317,0,1417},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,1424},
    {EContactCode::Zero,0,318,0,1423},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,1424},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,1535},
    {EContactCode::Subtract,334,0,9,0},
    {EContactCode::Subtract,335,0,12,0},
    {EContactCode::SameStrictSign,0,334,335,1480},
    {EContactCode::Subtract,336,1,10,0},
    {EContactCode::Subtract,337,1,13,0},
    {EContactCode::SameStrictSign,0,336,337,1480},
    {EContactCode::Subtract,338,2,11,0},
    {EContactCode::Subtract,339,2,14,0},
    {EContactCode::SameStrictSign,0,338,339,1480},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,0,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,1,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,2,345,0},
    {EContactCode::SharedTwo,0,0,0,1446},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,1480},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,1467},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,1480},
    {EContactCode::Zero,0,347,0,1473},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,1480},
    {EContactCode::Zero,0,348,0,1479},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,1480},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,3,9,0},
    {EContactCode::Subtract,365,3,12,0},
    {EContactCode::SameStrictSign,0,364,365,1535},
    {EContactCode::Subtract,366,4,10,0},
    {EContactCode::Subtract,367,4,13,0},
    {EContactCode::SameStrictSign,0,366,367,1535},
    {EContactCode::Subtract,368,5,11,0},
    {EContactCode::Subtract,369,5,14,0},
    {EContactCode::SameStrictSign,0,368,369,1535},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,3,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,4,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,5,375,0},
    {EContactCode::SharedTwo,0,0,0,1501},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,1535},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,1522},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,1535},
    {EContactCode::Zero,0,377,0,1528},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,1535},
    {EContactCode::Zero,0,378,0,1534},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,1535},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,12,9,0},
    {EContactCode::Subtract,395,13,10,0},
    {EContactCode::Subtract,396,14,11,0},
    {EContactCode::Subtract,397,3,9,0},
    {EContactCode::Subtract,398,4,10,0},
    {EContactCode::Subtract,399,5,11,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,12,9,0},
    {EContactCode::Subtract,404,13,10,0},
    {EContactCode::Subtract,405,14,11,0},
    {EContactCode::Subtract,406,6,9,0},
    {EContactCode::Subtract,407,7,10,0},
    {EContactCode::Subtract,408,8,11,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,6,3,0},
    {EContactCode::Subtract,413,7,4,0},
    {EContactCode::Subtract,414,8,5,0},
    {EContactCode::Subtract,415,9,3,0},
    {EContactCode::Subtract,416,10,4,0},
    {EContactCode::Subtract,417,11,5,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,6,3,0},
    {EContactCode::Subtract,422,7,4,0},
    {EContactCode::Subtract,423,8,5,0},
    {EContactCode::Subtract,424,12,3,0},
    {EContactCode::Subtract,425,13,4,0},
    {EContactCode::Subtract,426,14,5,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,1744},
    {EContactCode::SameStrictSign,0,420,429,1744},
    {EContactCode::BothZero,0,420,429,1634},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,12,9,0},
    {EContactCode::Subtract,432,13,10,0},
    {EContactCode::Subtract,433,14,11,0},
    {EContactCode::Multiply,437,9,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,10,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,11,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,1599},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,1633},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,1620},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,1633},
    {EContactCode::Zero,0,450,0,1626},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,1633},
    {EContactCode::Zero,0,451,0,1632},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,1633},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,1744},
    {EContactCode::Subtract,467,3,9,0},
    {EContactCode::Subtract,468,3,12,0},
    {EContactCode::SameStrictSign,0,467,468,1689},
    {EContactCode::Subtract,469,4,10,0},
    {EContactCode::Subtract,470,4,13,0},
    {EContactCode::SameStrictSign,0,469,470,1689},
    {EContactCode::Subtract,471,5,11,0},
    {EContactCode::Subtract,472,5,14,0},
    {EContactCode::SameStrictSign,0,471,472,1689},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,3,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,4,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,5,478,0},
    {EContactCode::SharedTwo,0,0,0,1655},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,1689},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,1676},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,1689},
    {EContactCode::Zero,0,480,0,1682},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,1689},
    {EContactCode::Zero,0,481,0,1688},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,1689},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,6,9,0},
    {EContactCode::Subtract,498,6,12,0},
    {EContactCode::SameStrictSign,0,497,498,1744},
    {EContactCode::Subtract,499,7,10,0},
    {EContactCode::Subtract,500,7,13,0},
    {EContactCode::SameStrictSign,0,499,500,1744},
    {EContactCode::Subtract,501,8,11,0},
    {EContactCode::Subtract,502,8,14,0},
    {EContactCode::SameStrictSign,0,501,502,1744},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,6,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,7,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,8,508,0},
    {EContactCode::SharedTwo,0,0,0,1710},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,1744},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,1731},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,1744},
    {EContactCode::Zero,0,510,0,1737},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,1744},
    {EContactCode::Zero,0,511,0,1743},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,1744},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,12,9,0},
    {EContactCode::Subtract,528,13,10,0},
    {EContactCode::Subtract,529,14,11,0},
    {EContactCode::Subtract,530,6,9,0},
    {EContactCode::Subtract,531,7,10,0},
    {EContactCode::Subtract,532,8,11,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,12,9,0},
    {EContactCode::Subtract,537,13,10,0},
    {EContactCode::Subtract,538,14,11,0},
    {EContactCode::Subtract,539,0,9,0},
    {EContactCode::Subtract,540,1,10,0},
    {EContactCode::Subtract,541,2,11,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,0,6,0},
    {EContactCode::Subtract,546,1,7,0},
    {EContactCode::Subtract,547,2,8,0},
    {EContactCode::Subtract,548,9,6,0},
    {EContactCode::Subtract,549,10,7,0},
    {EContactCode::Subtract,550,11,8,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,0,6,0},
    {EContactCode::Subtract,555,1,7,0},
    {EContactCode::Subtract,556,2,8,0},
    {EContactCode::Subtract,557,12,6,0},
    {EContactCode::Subtract,558,13,7,0},
    {EContactCode::Subtract,559,14,8,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,1953},
    {EContactCode::SameStrictSign,0,553,562,1953},
    {EContactCode::BothZero,0,553,562,1843},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,12,9,0},
    {EContactCode::Subtract,565,13,10,0},
    {EContactCode::Subtract,566,14,11,0},
    {EContactCode::Multiply,570,9,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,10,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,11,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,1808},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,1842},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,1829},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,1842},
    {EContactCode::Zero,0,583,0,1835},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,1842},
    {EContactCode::Zero,0,584,0,1841},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,1842},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Subtract,600,6,9,0},
    {EContactCode::Subtract,601,6,12,0},
    {EContactCode::SameStrictSign,0,600,601,1898},
    {EContactCode::Subtract,602,7,10,0},
    {EContactCode::Subtract,603,7,13,0},
    {EContactCode::SameStrictSign,0,602,603,1898},
    {EContactCode::Subtract,604,8,11,0},
    {EContactCode::Subtract,605,8,14,0},
    {EContactCode::SameStrictSign,0,604,605,1898},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,6,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,7,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,8,611,0},
    {EContactCode::SharedTwo,0,0,0,1864},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,1898},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,1885},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,1898},
    {EContactCode::Zero,0,613,0,1891},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,1898},
    {EContactCode::Zero,0,614,0,1897},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,1898},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,0,9,0},
    {EContactCode::Subtract,631,0,12,0},
    {EContactCode::SameStrictSign,0,630,631,1953},
    {EContactCode::Subtract,632,1,10,0},
    {EContactCode::Subtract,633,1,13,0},
    {EContactCode::SameStrictSign,0,632,633,1953},
    {EContactCode::Subtract,634,2,11,0},
    {EContactCode::Subtract,635,2,14,0},
    {EContactCode::SameStrictSign,0,634,635,1953},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,0,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,1,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,2,641,0},
    {EContactCode::SharedTwo,0,0,0,1919},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,1940},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Zero,0,643,0,1946},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Zero,0,644,0,1952},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,1953},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Projection,1,0,0,0},
    {EContactCode::Subtract,25,3,9,0},
    {EContactCode::Subtract,26,4,10,0},
    {EContactCode::Subtract,27,5,11,0},
    {EContactCode::Multiply,28,21,25,0},
    {EContactCode::Multiply,29,22,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,23,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,6,9,0},
    {EContactCode::Subtract,34,7,10,0},
    {EContactCode::Subtract,35,8,11,0},
    {EContactCode::Multiply,36,21,33,0},
    {EContactCode::Multiply,37,22,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,23,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,2910},
    {EContactCode::BothZero,0,32,40,2085},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,6,3,0},
    {EContactCode::Subtract,43,7,4,0},
    {EContactCode::Subtract,44,8,5,0},
    {EContactCode::Multiply,48,3,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,4,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,5,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,12,9,0},
    {EContactCode::Subtract,55,13,10,0},
    {EContactCode::Subtract,56,14,11,0},
    {EContactCode::Subtract,57,15,9,0},
    {EContactCode::Subtract,58,16,10,0},
    {EContactCode::Subtract,59,17,11,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,12,9,0},
    {EContactCode::Subtract,64,13,10,0},
    {EContactCode::Subtract,65,14,11,0},
    {EContactCode::Multiply,69,9,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,10,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,11,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,2036},
    {EContactCode::Subtract,75,15,12,0},
    {EContactCode::Subtract,76,16,13,0},
    {EContactCode::Subtract,77,17,14,0},
    {EContactCode::Multiply,81,12,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,13,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,14,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,2036},
    {EContactCode::Subtract,87,9,15,0},
    {EContactCode::Subtract,88,10,16,0},
    {EContactCode::Subtract,89,11,17,0},
    {EContactCode::Multiply,93,15,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,16,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,17,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,2036},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,2037},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,2910},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,2050},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,2084},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,2071},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,2084},
    {EContactCode::Zero,0,106,0,2077},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,2084},
    {EContactCode::Zero,0,107,0,2083},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,2084},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Subtract,123,12,9,0},
    {EContactCode::Subtract,124,13,10,0},
    {EContactCode::Subtract,125,14,11,0},
    {EContactCode::Subtract,126,15,9,0},
    {EContactCode::Subtract,127,16,10,0},
    {EContactCode::Subtract,128,17,11,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,12,9,0},
    {EContactCode::Subtract,133,13,10,0},
    {EContactCode::Subtract,134,14,11,0},
    {EContactCode::Multiply,138,9,24,0},
    {EContactCode::Subtract,135,3,138,0},
    {EContactCode::Multiply,139,10,24,0},
    {EContactCode::Subtract,136,4,139,0},
    {EContactCode::Multiply,140,11,24,0},
    {EContactCode::Subtract,137,5,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,2136},
    {EContactCode::Subtract,144,15,12,0},
    {EContactCode::Subtract,145,16,13,0},
    {EContactCode::Subtract,146,17,14,0},
    {EContactCode::Multiply,150,12,24,0},
    {EContactCode::Subtract,147,3,150,0},
    {EContactCode::Multiply,151,13,24,0},
    {EContactCode::Subtract,148,4,151,0},
    {EContactCode::Multiply,152,14,24,0},
    {EContactCode::Subtract,149,5,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,2136},
    {EContactCode::Subtract,156,9,15,0},
    {EContactCode::Subtract,157,10,16,0},
    {EContactCode::Subtract,158,11,17,0},
    {EContactCode::Multiply,162,15,24,0},
    {EContactCode::Subtract,159,3,162,0},
    {EContactCode::Multiply,163,16,24,0},
    {EContactCode::Subtract,160,4,163,0},
    {EContactCode::Multiply,164,17,24,0},
    {EContactCode::Subtract,161,5,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,2136},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,2137},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,2184},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,3,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,4,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,5,173,0},
    {EContactCode::SharedTwo,0,0,0,2150},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,2184},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,2171},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,2184},
    {EContactCode::Zero,0,175,0,2177},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,2184},
    {EContactCode::Zero,0,176,0,2183},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,2184},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,12,9,0},
    {EContactCode::Subtract,193,13,10,0},
    {EContactCode::Subtract,194,14,11,0},
    {EContactCode::Subtract,195,15,9,0},
    {EContactCode::Subtract,196,16,10,0},
    {EContactCode::Subtract,197,17,11,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,12,9,0},
    {EContactCode::Subtract,202,13,10,0},
    {EContactCode::Subtract,203,14,11,0},
    {EContactCode::Multiply,207,9,24,0},
    {EContactCode::Subtract,204,6,207,0},
    {EContactCode::Multiply,208,10,24,0},
    {EContactCode::Subtract,205,7,208,0},
    {EContactCode::Multiply,209,11,24,0},
    {EContactCode::Subtract,206,8,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,2235},
    {EContactCode::Subtract,213,15,12,0},
    {EContactCode::Subtract,214,16,13,0},
    {EContactCode::Subtract,215,17,14,0},
    {EContactCode::Multiply,219,12,24,0},
    {EContactCode::Subtract,216,6,219,0},
    {EContactCode::Multiply,220,13,24,0},
    {EContactCode::Subtract,217,7,220,0},
    {EContactCode::Multiply,221,14,24,0},
    {EContactCode::Subtract,218,8,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,2235},
    {EContactCode::Subtract,225,9,15,0},
    {EContactCode::Subtract,226,10,16,0},
    {EContactCode::Subtract,227,11,17,0},
    {EContactCode::Multiply,231,15,24,0},
    {EContactCode::Subtract,228,6,231,0},
    {EContactCode::Multiply,232,16,24,0},
    {EContactCode::Subtract,229,7,232,0},
    {EContactCode::Multiply,233,17,24,0},
    {EContactCode::Subtract,230,8,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,2235},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,2236},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,2283},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,6,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,7,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,8,242,0},
    {EContactCode::SharedTwo,0,0,0,2249},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,2283},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,2270},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,2283},
    {EContactCode::Zero,0,244,0,2276},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,2283},
    {EContactCode::Zero,0,245,0,2282},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,2283},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,6,3,0},
    {EContactCode::Subtract,262,7,4,0},
    {EContactCode::Subtract,263,8,5,0},
    {EContactCode::Subtract,264,9,3,0},
    {EContactCode::Subtract,265,10,4,0},
    {EContactCode::Subtract,266,11,5,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,6,3,0},
    {EContactCode::Subtract,271,7,4,0},
    {EContactCode::Subtract,272,8,5,0},
    {EContactCode::Subtract,273,12,3,0},
    {EContactCode::Subtract,274,13,4,0},
    {EContactCode::Subtract,275,14,5,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,12,9,0},
    {EContactCode::Subtract,280,13,10,0},
    {EContactCode::Subtract,281,14,11,0},
    {EContactCode::Subtract,282,3,9,0},
    {EContactCode::Subtract,283,4,10,0},
    {EContactCode::Subtract,284,5,11,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,12,9,0},
    {EContactCode::Subtract,289,13,10,0},
    {EContactCode::Subtract,290,14,11,0},
    {EContactCode::Subtract,291,6,9,0},
    {EContactCode::Subtract,292,7,10,0},
    {EContactCode::Subtract,293,8,11,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,2492},
    {EContactCode::SameStrictSign,0,287,296,2492},
    {EContactCode::BothZero,0,287,296,2382},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,6,3,0},
    {EContactCode::Subtract,299,7,4,0},
    {EContactCode::Subtract,300,8,5,0},
    {EContactCode::Multiply,304,3,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,4,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,5,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,2347},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,2381},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,2368},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,2381},
    {EContactCode::Zero,0,317,0,2374},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,2381},
    {EContactCode::Zero,0,318,0,2380},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,2381},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,2492},
    {EContactCode::Subtract,334,9,3,0},
    {EContactCode::Subtract,335,9,6,0},
    {EContactCode::SameStrictSign,0,334,335,2437},
    {EContactCode::Subtract,336,10,4,0},
    {EContactCode::Subtract,337,10,7,0},
    {EContactCode::SameStrictSign,0,336,337,2437},
    {EContactCode::Subtract,338,11,5,0},
    {EContactCode::Subtract,339,11,8,0},
    {EContactCode::SameStrictSign,0,338,339,2437},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,9,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,10,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,11,345,0},
    {EContactCode::SharedTwo,0,0,0,2403},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,2437},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,2424},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,2437},
    {EContactCode::Zero,0,347,0,2430},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,2437},
    {EContactCode::Zero,0,348,0,2436},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,2437},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,12,3,0},
    {EContactCode::Subtract,365,12,6,0},
    {EContactCode::SameStrictSign,0,364,365,2492},
    {EContactCode::Subtract,366,13,4,0},
    {EContactCode::Subtract,367,13,7,0},
    {EContactCode::SameStrictSign,0,366,367,2492},
    {EContactCode::Subtract,368,14,5,0},
    {EContactCode::Subtract,369,14,8,0},
    {EContactCode::SameStrictSign,0,368,369,2492},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,12,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,13,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,14,375,0},
    {EContactCode::SharedTwo,0,0,0,2458},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,2492},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,2479},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,2492},
    {EContactCode::Zero,0,377,0,2485},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,2492},
    {EContactCode::Zero,0,378,0,2491},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,2492},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,6,3,0},
    {EContactCode::Subtract,395,7,4,0},
    {EContactCode::Subtract,396,8,5,0},
    {EContactCode::Subtract,397,12,3,0},
    {EContactCode::Subtract,398,13,4,0},
    {EContactCode::Subtract,399,14,5,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,6,3,0},
    {EContactCode::Subtract,404,7,4,0},
    {EContactCode::Subtract,405,8,5,0},
    {EContactCode::Subtract,406,15,3,0},
    {EContactCode::Subtract,407,16,4,0},
    {EContactCode::Subtract,408,17,5,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,15,12,0},
    {EContactCode::Subtract,413,16,13,0},
    {EContactCode::Subtract,414,17,14,0},
    {EContactCode::Subtract,415,3,12,0},
    {EContactCode::Subtract,416,4,13,0},
    {EContactCode::Subtract,417,5,14,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,15,12,0},
    {EContactCode::Subtract,422,16,13,0},
    {EContactCode::Subtract,423,17,14,0},
    {EContactCode::Subtract,424,6,12,0},
    {EContactCode::Subtract,425,7,13,0},
    {EContactCode::Subtract,426,8,14,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,2701},
    {EContactCode::SameStrictSign,0,420,429,2701},
    {EContactCode::BothZero,0,420,429,2591},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,6,3,0},
    {EContactCode::Subtract,432,7,4,0},
    {EContactCode::Subtract,433,8,5,0},
    {EContactCode::Multiply,437,3,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,4,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,5,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,2556},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,2590},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,2577},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,2590},
    {EContactCode::Zero,0,450,0,2583},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,2590},
    {EContactCode::Zero,0,451,0,2589},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,2590},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,2701},
    {EContactCode::Subtract,467,12,3,0},
    {EContactCode::Subtract,468,12,6,0},
    {EContactCode::SameStrictSign,0,467,468,2646},
    {EContactCode::Subtract,469,13,4,0},
    {EContactCode::Subtract,470,13,7,0},
    {EContactCode::SameStrictSign,0,469,470,2646},
    {EContactCode::Subtract,471,14,5,0},
    {EContactCode::Subtract,472,14,8,0},
    {EContactCode::SameStrictSign,0,471,472,2646},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,12,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,13,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,14,478,0},
    {EContactCode::SharedTwo,0,0,0,2612},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,2646},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,2633},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,2646},
    {EContactCode::Zero,0,480,0,2639},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,2646},
    {EContactCode::Zero,0,481,0,2645},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,2646},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,15,3,0},
    {EContactCode::Subtract,498,15,6,0},
    {EContactCode::SameStrictSign,0,497,498,2701},
    {EContactCode::Subtract,499,16,4,0},
    {EContactCode::Subtract,500,16,7,0},
    {EContactCode::SameStrictSign,0,499,500,2701},
    {EContactCode::Subtract,501,17,5,0},
    {EContactCode::Subtract,502,17,8,0},
    {EContactCode::SameStrictSign,0,501,502,2701},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,15,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,16,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,17,508,0},
    {EContactCode::SharedTwo,0,0,0,2667},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,2701},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,2688},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,2701},
    {EContactCode::Zero,0,510,0,2694},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,2701},
    {EContactCode::Zero,0,511,0,2700},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,2701},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,6,3,0},
    {EContactCode::Subtract,528,7,4,0},
    {EContactCode::Subtract,529,8,5,0},
    {EContactCode::Subtract,530,15,3,0},
    {EContactCode::Subtract,531,16,4,0},
    {EContactCode::Subtract,532,17,5,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,6,3,0},
    {EContactCode::Subtract,537,7,4,0},
    {EContactCode::Subtract,538,8,5,0},
    {EContactCode::Subtract,539,9,3,0},
    {EContactCode::Subtract,540,10,4,0},
    {EContactCode::Subtract,541,11,5,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,9,15,0},
    {EContactCode::Subtract,546,10,16,0},
    {EContactCode::Subtract,547,11,17,0},
    {EContactCode::Subtract,548,3,15,0},
    {EContactCode::Subtract,549,4,16,0},
    {EContactCode::Subtract,550,5,17,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,9,15,0},
    {EContactCode::Subtract,555,10,16,0},
    {EContactCode::Subtract,556,11,17,0},
    {EContactCode::Subtract,557,6,15,0},
    {EContactCode::Subtract,558,7,16,0},
    {EContactCode::Subtract,559,8,17,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,2910},
    {EContactCode::SameStrictSign,0,553,562,2910},
    {EContactCode::BothZero,0,553,562,2800},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,6,3,0},
    {EContactCode::Subtract,565,7,4,0},
    {EContactCode::Subtract,566,8,5,0},
    {EContactCode::Multiply,570,3,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,4,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,5,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,2765},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,2799},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,2786},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,2799},
    {EContactCode::Zero,0,583,0,2792},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,2799},
    {EContactCode::Zero,0,584,0,2798},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,2799},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Subtract,600,15,3,0},
    {EContactCode::Subtract,601,15,6,0},
    {EContactCode::SameStrictSign,0,600,601,2855},
    {EContactCode::Subtract,602,16,4,0},
    {EContactCode::Subtract,603,16,7,0},
    {EContactCode::SameStrictSign,0,602,603,2855},
    {EContactCode::Subtract,604,17,5,0},
    {EContactCode::Subtract,605,17,8,0},
    {EContactCode::SameStrictSign,0,604,605,2855},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,15,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,16,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,17,611,0},
    {EContactCode::SharedTwo,0,0,0,2821},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,2855},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,2842},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,2855},
    {EContactCode::Zero,0,613,0,2848},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,2855},
    {EContactCode::Zero,0,614,0,2854},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,2855},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,9,3,0},
    {EContactCode::Subtract,631,9,6,0},
    {EContactCode::SameStrictSign,0,630,631,2910},
    {EContactCode::Subtract,632,10,4,0},
    {EContactCode::Subtract,633,10,7,0},
    {EContactCode::SameStrictSign,0,632,633,2910},
    {EContactCode::Subtract,634,11,5,0},
    {EContactCode::Subtract,635,11,8,0},
    {EContactCode::SameStrictSign,0,634,635,2910},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,9,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,10,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,11,641,0},
    {EContactCode::SharedTwo,0,0,0,2876},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,2897},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Zero,0,643,0,2903},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Zero,0,644,0,2909},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,2910},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Projection,0,0,0,0},
    {EContactCode::Subtract,25,12,0,0},
    {EContactCode::Subtract,26,13,1,0},
    {EContactCode::Subtract,27,14,2,0},
    {EContactCode::Multiply,28,18,25,0},
    {EContactCode::Multiply,29,19,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,20,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,15,0,0},
    {EContactCode::Subtract,34,16,1,0},
    {EContactCode::Subtract,35,17,2,0},
    {EContactCode::Multiply,36,18,33,0},
    {EContactCode::Multiply,37,19,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,20,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,3867},
    {EContactCode::BothZero,0,32,40,3042},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,15,12,0},
    {EContactCode::Subtract,43,16,13,0},
    {EContactCode::Subtract,44,17,14,0},
    {EContactCode::Multiply,48,12,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,13,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,14,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,3,0,0},
    {EContactCode::Subtract,55,4,1,0},
    {EContactCode::Subtract,56,5,2,0},
    {EContactCode::Subtract,57,6,0,0},
    {EContactCode::Subtract,58,7,1,0},
    {EContactCode::Subtract,59,8,2,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,3,0,0},
    {EContactCode::Subtract,64,4,1,0},
    {EContactCode::Subtract,65,5,2,0},
    {EContactCode::Multiply,69,0,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,1,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,2,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,2993},
    {EContactCode::Subtract,75,6,3,0},
    {EContactCode::Subtract,76,7,4,0},
    {EContactCode::Subtract,77,8,5,0},
    {EContactCode::Multiply,81,3,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,4,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,5,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,2993},
    {EContactCode::Subtract,87,0,6,0},
    {EContactCode::Subtract,88,1,7,0},
    {EContactCode::Subtract,89,2,8,0},
    {EContactCode::Multiply,93,6,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,7,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,8,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,2993},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,2994},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,3867},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,3007},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,3041},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,3028},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,3041},
    {EContactCode::Zero,0,106,0,3034},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,3041},
    {EContactCode::Zero,0,107,0,3040},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,3041},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Subtract,123,3,0,0},
    {EContactCode::Subtract,124,4,1,0},
    {EContactCode::Subtract,125,5,2,0},
    {EContactCode::Subtract,126,6,0,0},
    {EContactCode::Subtract,127,7,1,0},
    {EContactCode::Subtract,128,8,2,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,3,0,0},
    {EContactCode::Subtract,133,4,1,0},
    {EContactCode::Subtract,134,5,2,0},
    {EContactCode::Multiply,138,0,24,0},
    {EContactCode::Subtract,135,12,138,0},
    {EContactCode::Multiply,139,1,24,0},
    {EContactCode::Subtract,136,13,139,0},
    {EContactCode::Multiply,140,2,24,0},
    {EContactCode::Subtract,137,14,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,3093},
    {EContactCode::Subtract,144,6,3,0},
    {EContactCode::Subtract,145,7,4,0},
    {EContactCode::Subtract,146,8,5,0},
    {EContactCode::Multiply,150,3,24,0},
    {EContactCode::Subtract,147,12,150,0},
    {EContactCode::Multiply,151,4,24,0},
    {EContactCode::Subtract,148,13,151,0},
    {EContactCode::Multiply,152,5,24,0},
    {EContactCode::Subtract,149,14,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,3093},
    {EContactCode::Subtract,156,0,6,0},
    {EContactCode::Subtract,157,1,7,0},
    {EContactCode::Subtract,158,2,8,0},
    {EContactCode::Multiply,162,6,24,0},
    {EContactCode::Subtract,159,12,162,0},
    {EContactCode::Multiply,163,7,24,0},
    {EContactCode::Subtract,160,13,163,0},
    {EContactCode::Multiply,164,8,24,0},
    {EContactCode::Subtract,161,14,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,3093},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,3094},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,3141},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,12,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,13,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,14,173,0},
    {EContactCode::SharedTwo,0,0,0,3107},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,3141},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,3128},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,3141},
    {EContactCode::Zero,0,175,0,3134},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,3141},
    {EContactCode::Zero,0,176,0,3140},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,3141},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,3,0,0},
    {EContactCode::Subtract,193,4,1,0},
    {EContactCode::Subtract,194,5,2,0},
    {EContactCode::Subtract,195,6,0,0},
    {EContactCode::Subtract,196,7,1,0},
    {EContactCode::Subtract,197,8,2,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,3,0,0},
    {EContactCode::Subtract,202,4,1,0},
    {EContactCode::Subtract,203,5,2,0},
    {EContactCode::Multiply,207,0,24,0},
    {EContactCode::Subtract,204,15,207,0},
    {EContactCode::Multiply,208,1,24,0},
    {EContactCode::Subtract,205,16,208,0},
    {EContactCode::Multiply,209,2,24,0},
    {EContactCode::Subtract,206,17,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,3192},
    {EContactCode::Subtract,213,6,3,0},
    {EContactCode::Subtract,214,7,4,0},
    {EContactCode::Subtract,215,8,5,0},
    {EContactCode::Multiply,219,3,24,0},
    {EContactCode::Subtract,216,15,219,0},
    {EContactCode::Multiply,220,4,24,0},
    {EContactCode::Subtract,217,16,220,0},
    {EContactCode::Multiply,221,5,24,0},
    {EContactCode::Subtract,218,17,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,3192},
    {EContactCode::Subtract,225,0,6,0},
    {EContactCode::Subtract,226,1,7,0},
    {EContactCode::Subtract,227,2,8,0},
    {EContactCode::Multiply,231,6,24,0},
    {EContactCode::Subtract,228,15,231,0},
    {EContactCode::Multiply,232,7,24,0},
    {EContactCode::Subtract,229,16,232,0},
    {EContactCode::Multiply,233,8,24,0},
    {EContactCode::Subtract,230,17,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,3192},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,3193},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,3240},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,15,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,16,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,17,242,0},
    {EContactCode::SharedTwo,0,0,0,3206},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,3240},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,3227},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,3240},
    {EContactCode::Zero,0,244,0,3233},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,3240},
    {EContactCode::Zero,0,245,0,3239},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,3240},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,15,12,0},
    {EContactCode::Subtract,262,16,13,0},
    {EContactCode::Subtract,263,17,14,0},
    {EContactCode::Subtract,264,0,12,0},
    {EContactCode::Subtract,265,1,13,0},
    {EContactCode::Subtract,266,2,14,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,15,12,0},
    {EContactCode::Subtract,271,16,13,0},
    {EContactCode::Subtract,272,17,14,0},
    {EContactCode::Subtract,273,3,12,0},
    {EContactCode::Subtract,274,4,13,0},
    {EContactCode::Subtract,275,5,14,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,3,0,0},
    {EContactCode::Subtract,280,4,1,0},
    {EContactCode::Subtract,281,5,2,0},
    {EContactCode::Subtract,282,12,0,0},
    {EContactCode::Subtract,283,13,1,0},
    {EContactCode::Subtract,284,14,2,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,3,0,0},
    {EContactCode::Subtract,289,4,1,0},
    {EContactCode::Subtract,290,5,2,0},
    {EContactCode::Subtract,291,15,0,0},
    {EContactCode::Subtract,292,16,1,0},
    {EContactCode::Subtract,293,17,2,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,3449},
    {EContactCode::SameStrictSign,0,287,296,3449},
    {EContactCode::BothZero,0,287,296,3339},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,15,12,0},
    {EContactCode::Subtract,299,16,13,0},
    {EContactCode::Subtract,300,17,14,0},
    {EContactCode::Multiply,304,12,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,13,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,14,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,3304},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,3338},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,3325},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,3338},
    {EContactCode::Zero,0,317,0,3331},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,3338},
    {EContactCode::Zero,0,318,0,3337},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,3338},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,3449},
    {EContactCode::Subtract,334,0,12,0},
    {EContactCode::Subtract,335,0,15,0},
    {EContactCode::SameStrictSign,0,334,335,3394},
    {EContactCode::Subtract,336,1,13,0},
    {EContactCode::Subtract,337,1,16,0},
    {EContactCode::SameStrictSign,0,336,337,3394},
    {EContactCode::Subtract,338,2,14,0},
    {EContactCode::Subtract,339,2,17,0},
    {EContactCode::SameStrictSign,0,338,339,3394},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,0,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,1,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,2,345,0},
    {EContactCode::SharedTwo,0,0,0,3360},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,3394},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,3381},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,3394},
    {EContactCode::Zero,0,347,0,3387},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,3394},
    {EContactCode::Zero,0,348,0,3393},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,3394},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,3,12,0},
    {EContactCode::Subtract,365,3,15,0},
    {EContactCode::SameStrictSign,0,364,365,3449},
    {EContactCode::Subtract,366,4,13,0},
    {EContactCode::Subtract,367,4,16,0},
    {EContactCode::SameStrictSign,0,366,367,3449},
    {EContactCode::Subtract,368,5,14,0},
    {EContactCode::Subtract,369,5,17,0},
    {EContactCode::SameStrictSign,0,368,369,3449},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,3,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,4,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,5,375,0},
    {EContactCode::SharedTwo,0,0,0,3415},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,3449},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,3436},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,3449},
    {EContactCode::Zero,0,377,0,3442},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,3449},
    {EContactCode::Zero,0,378,0,3448},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,3449},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,15,12,0},
    {EContactCode::Subtract,395,16,13,0},
    {EContactCode::Subtract,396,17,14,0},
    {EContactCode::Subtract,397,3,12,0},
    {EContactCode::Subtract,398,4,13,0},
    {EContactCode::Subtract,399,5,14,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,15,12,0},
    {EContactCode::Subtract,404,16,13,0},
    {EContactCode::Subtract,405,17,14,0},
    {EContactCode::Subtract,406,6,12,0},
    {EContactCode::Subtract,407,7,13,0},
    {EContactCode::Subtract,408,8,14,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,6,3,0},
    {EContactCode::Subtract,413,7,4,0},
    {EContactCode::Subtract,414,8,5,0},
    {EContactCode::Subtract,415,12,3,0},
    {EContactCode::Subtract,416,13,4,0},
    {EContactCode::Subtract,417,14,5,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,6,3,0},
    {EContactCode::Subtract,422,7,4,0},
    {EContactCode::Subtract,423,8,5,0},
    {EContactCode::Subtract,424,15,3,0},
    {EContactCode::Subtract,425,16,4,0},
    {EContactCode::Subtract,426,17,5,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,3658},
    {EContactCode::SameStrictSign,0,420,429,3658},
    {EContactCode::BothZero,0,420,429,3548},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,15,12,0},
    {EContactCode::Subtract,432,16,13,0},
    {EContactCode::Subtract,433,17,14,0},
    {EContactCode::Multiply,437,12,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,13,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,14,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,3513},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,3547},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,3534},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,3547},
    {EContactCode::Zero,0,450,0,3540},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,3547},
    {EContactCode::Zero,0,451,0,3546},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,3547},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,3658},
    {EContactCode::Subtract,467,3,12,0},
    {EContactCode::Subtract,468,3,15,0},
    {EContactCode::SameStrictSign,0,467,468,3603},
    {EContactCode::Subtract,469,4,13,0},
    {EContactCode::Subtract,470,4,16,0},
    {EContactCode::SameStrictSign,0,469,470,3603},
    {EContactCode::Subtract,471,5,14,0},
    {EContactCode::Subtract,472,5,17,0},
    {EContactCode::SameStrictSign,0,471,472,3603},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,3,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,4,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,5,478,0},
    {EContactCode::SharedTwo,0,0,0,3569},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,3603},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,3590},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,3603},
    {EContactCode::Zero,0,480,0,3596},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,3603},
    {EContactCode::Zero,0,481,0,3602},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,3603},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,6,12,0},
    {EContactCode::Subtract,498,6,15,0},
    {EContactCode::SameStrictSign,0,497,498,3658},
    {EContactCode::Subtract,499,7,13,0},
    {EContactCode::Subtract,500,7,16,0},
    {EContactCode::SameStrictSign,0,499,500,3658},
    {EContactCode::Subtract,501,8,14,0},
    {EContactCode::Subtract,502,8,17,0},
    {EContactCode::SameStrictSign,0,501,502,3658},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,6,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,7,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,8,508,0},
    {EContactCode::SharedTwo,0,0,0,3624},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,3658},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,3645},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,3658},
    {EContactCode::Zero,0,510,0,3651},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,3658},
    {EContactCode::Zero,0,511,0,3657},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,3658},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,15,12,0},
    {EContactCode::Subtract,528,16,13,0},
    {EContactCode::Subtract,529,17,14,0},
    {EContactCode::Subtract,530,6,12,0},
    {EContactCode::Subtract,531,7,13,0},
    {EContactCode::Subtract,532,8,14,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,15,12,0},
    {EContactCode::Subtract,537,16,13,0},
    {EContactCode::Subtract,538,17,14,0},
    {EContactCode::Subtract,539,0,12,0},
    {EContactCode::Subtract,540,1,13,0},
    {EContactCode::Subtract,541,2,14,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,0,6,0},
    {EContactCode::Subtract,546,1,7,0},
    {EContactCode::Subtract,547,2,8,0},
    {EContactCode::Subtract,548,12,6,0},
    {EContactCode::Subtract,549,13,7,0},
    {EContactCode::Subtract,550,14,8,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,0,6,0},
    {EContactCode::Subtract,555,1,7,0},
    {EContactCode::Subtract,556,2,8,0},
    {EContactCode::Subtract,557,15,6,0},
    {EContactCode::Subtract,558,16,7,0},
    {EContactCode::Subtract,559,17,8,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,3867},
    {EContactCode::SameStrictSign,0,553,562,3867},
    {EContactCode::BothZero,0,553,562,3757},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,15,12,0},
    {EContactCode::Subtract,565,16,13,0},
    {EContactCode::Subtract,566,17,14,0},
    {EContactCode::Multiply,570,12,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,13,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,14,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,3722},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,3756},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,3743},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,3756},
    {EContactCode::Zero,0,583,0,3749},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,3756},
    {EContactCode::Zero,0,584,0,3755},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,3756},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Subtract,600,6,12,0},
    {EContactCode::Subtract,601,6,15,0},
    {EContactCode::SameStrictSign,0,600,601,3812},
    {EContactCode::Subtract,602,7,13,0},
    {EContactCode::Subtract,603,7,16,0},
    {EContactCode::SameStrictSign,0,602,603,3812},
    {EContactCode::Subtract,604,8,14,0},
    {EContactCode::Subtract,605,8,17,0},
    {EContactCode::SameStrictSign,0,604,605,3812},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,6,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,7,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,8,611,0},
    {EContactCode::SharedTwo,0,0,0,3778},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,3812},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,3799},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,3812},
    {EContactCode::Zero,0,613,0,3805},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,3812},
    {EContactCode::Zero,0,614,0,3811},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,3812},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,0,12,0},
    {EContactCode::Subtract,631,0,15,0},
    {EContactCode::SameStrictSign,0,630,631,3867},
    {EContactCode::Subtract,632,1,13,0},
    {EContactCode::Subtract,633,1,16,0},
    {EContactCode::SameStrictSign,0,632,633,3867},
    {EContactCode::Subtract,634,2,14,0},
    {EContactCode::Subtract,635,2,17,0},
    {EContactCode::SameStrictSign,0,634,635,3867},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,0,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,1,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,2,641,0},
    {EContactCode::SharedTwo,0,0,0,3833},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,3854},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Zero,0,643,0,3860},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Zero,0,644,0,3866},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,3867},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Projection,1,0,0,0},
    {EContactCode::Subtract,25,6,9,0},
    {EContactCode::Subtract,26,7,10,0},
    {EContactCode::Subtract,27,8,11,0},
    {EContactCode::Multiply,28,21,25,0},
    {EContactCode::Multiply,29,22,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,23,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,0,9,0},
    {EContactCode::Subtract,34,1,10,0},
    {EContactCode::Subtract,35,2,11,0},
    {EContactCode::Multiply,36,21,33,0},
    {EContactCode::Multiply,37,22,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,23,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,4824},
    {EContactCode::BothZero,0,32,40,3999},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,0,6,0},
    {EContactCode::Subtract,43,1,7,0},
    {EContactCode::Subtract,44,2,8,0},
    {EContactCode::Multiply,48,6,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,7,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,8,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,12,9,0},
    {EContactCode::Subtract,55,13,10,0},
    {EContactCode::Subtract,56,14,11,0},
    {EContactCode::Subtract,57,15,9,0},
    {EContactCode::Subtract,58,16,10,0},
    {EContactCode::Subtract,59,17,11,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,12,9,0},
    {EContactCode::Subtract,64,13,10,0},
    {EContactCode::Subtract,65,14,11,0},
    {EContactCode::Multiply,69,9,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,10,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,11,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,3950},
    {EContactCode::Subtract,75,15,12,0},
    {EContactCode::Subtract,76,16,13,0},
    {EContactCode::Subtract,77,17,14,0},
    {EContactCode::Multiply,81,12,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,13,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,14,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,3950},
    {EContactCode::Subtract,87,9,15,0},
    {EContactCode::Subtract,88,10,16,0},
    {EContactCode::Subtract,89,11,17,0},
    {EContactCode::Multiply,93,15,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,16,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,17,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,3950},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,3951},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,4824},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,3964},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,3998},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,3985},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,3998},
    {EContactCode::Zero,0,106,0,3991},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,3998},
    {EContactCode::Zero,0,107,0,3997},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,3998},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Subtract,123,12,9,0},
    {EContactCode::Subtract,124,13,10,0},
    {EContactCode::Subtract,125,14,11,0},
    {EContactCode::Subtract,126,15,9,0},
    {EContactCode::Subtract,127,16,10,0},
    {EContactCode::Subtract,128,17,11,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,12,9,0},
    {EContactCode::Subtract,133,13,10,0},
    {EContactCode::Subtract,134,14,11,0},
    {EContactCode::Multiply,138,9,24,0},
    {EContactCode::Subtract,135,6,138,0},
    {EContactCode::Multiply,139,10,24,0},
    {EContactCode::Subtract,136,7,139,0},
    {EContactCode::Multiply,140,11,24,0},
    {EContactCode::Subtract,137,8,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,4050},
    {EContactCode::Subtract,144,15,12,0},
    {EContactCode::Subtract,145,16,13,0},
    {EContactCode::Subtract,146,17,14,0},
    {EContactCode::Multiply,150,12,24,0},
    {EContactCode::Subtract,147,6,150,0},
    {EContactCode::Multiply,151,13,24,0},
    {EContactCode::Subtract,148,7,151,0},
    {EContactCode::Multiply,152,14,24,0},
    {EContactCode::Subtract,149,8,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,4050},
    {EContactCode::Subtract,156,9,15,0},
    {EContactCode::Subtract,157,10,16,0},
    {EContactCode::Subtract,158,11,17,0},
    {EContactCode::Multiply,162,15,24,0},
    {EContactCode::Subtract,159,6,162,0},
    {EContactCode::Multiply,163,16,24,0},
    {EContactCode::Subtract,160,7,163,0},
    {EContactCode::Multiply,164,17,24,0},
    {EContactCode::Subtract,161,8,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,4050},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,4051},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,4098},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,6,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,7,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,8,173,0},
    {EContactCode::SharedTwo,0,0,0,4064},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,4098},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,4085},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,4098},
    {EContactCode::Zero,0,175,0,4091},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,4098},
    {EContactCode::Zero,0,176,0,4097},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,4098},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,12,9,0},
    {EContactCode::Subtract,193,13,10,0},
    {EContactCode::Subtract,194,14,11,0},
    {EContactCode::Subtract,195,15,9,0},
    {EContactCode::Subtract,196,16,10,0},
    {EContactCode::Subtract,197,17,11,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,12,9,0},
    {EContactCode::Subtract,202,13,10,0},
    {EContactCode::Subtract,203,14,11,0},
    {EContactCode::Multiply,207,9,24,0},
    {EContactCode::Subtract,204,0,207,0},
    {EContactCode::Multiply,208,10,24,0},
    {EContactCode::Subtract,205,1,208,0},
    {EContactCode::Multiply,209,11,24,0},
    {EContactCode::Subtract,206,2,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,4149},
    {EContactCode::Subtract,213,15,12,0},
    {EContactCode::Subtract,214,16,13,0},
    {EContactCode::Subtract,215,17,14,0},
    {EContactCode::Multiply,219,12,24,0},
    {EContactCode::Subtract,216,0,219,0},
    {EContactCode::Multiply,220,13,24,0},
    {EContactCode::Subtract,217,1,220,0},
    {EContactCode::Multiply,221,14,24,0},
    {EContactCode::Subtract,218,2,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,4149},
    {EContactCode::Subtract,225,9,15,0},
    {EContactCode::Subtract,226,10,16,0},
    {EContactCode::Subtract,227,11,17,0},
    {EContactCode::Multiply,231,15,24,0},
    {EContactCode::Subtract,228,0,231,0},
    {EContactCode::Multiply,232,16,24,0},
    {EContactCode::Subtract,229,1,232,0},
    {EContactCode::Multiply,233,17,24,0},
    {EContactCode::Subtract,230,2,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,4149},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,4150},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,4197},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,0,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,1,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,2,242,0},
    {EContactCode::SharedTwo,0,0,0,4163},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,4197},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,4184},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,4197},
    {EContactCode::Zero,0,244,0,4190},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,4197},
    {EContactCode::Zero,0,245,0,4196},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,4197},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,0,6,0},
    {EContactCode::Subtract,262,1,7,0},
    {EContactCode::Subtract,263,2,8,0},
    {EContactCode::Subtract,264,9,6,0},
    {EContactCode::Subtract,265,10,7,0},
    {EContactCode::Subtract,266,11,8,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,0,6,0},
    {EContactCode::Subtract,271,1,7,0},
    {EContactCode::Subtract,272,2,8,0},
    {EContactCode::Subtract,273,12,6,0},
    {EContactCode::Subtract,274,13,7,0},
    {EContactCode::Subtract,275,14,8,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,12,9,0},
    {EContactCode::Subtract,280,13,10,0},
    {EContactCode::Subtract,281,14,11,0},
    {EContactCode::Subtract,282,6,9,0},
    {EContactCode::Subtract,283,7,10,0},
    {EContactCode::Subtract,284,8,11,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,12,9,0},
    {EContactCode::Subtract,289,13,10,0},
    {EContactCode::Subtract,290,14,11,0},
    {EContactCode::Subtract,291,0,9,0},
    {EContactCode::Subtract,292,1,10,0},
    {EContactCode::Subtract,293,2,11,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,4406},
    {EContactCode::SameStrictSign,0,287,296,4406},
    {EContactCode::BothZero,0,287,296,4296},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,0,6,0},
    {EContactCode::Subtract,299,1,7,0},
    {EContactCode::Subtract,300,2,8,0},
    {EContactCode::Multiply,304,6,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,7,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,8,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,4261},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,4295},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,4282},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,4295},
    {EContactCode::Zero,0,317,0,4288},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,4295},
    {EContactCode::Zero,0,318,0,4294},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,4295},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,4406},
    {EContactCode::Subtract,334,9,6,0},
    {EContactCode::Subtract,335,9,0,0},
    {EContactCode::SameStrictSign,0,334,335,4351},
    {EContactCode::Subtract,336,10,7,0},
    {EContactCode::Subtract,337,10,1,0},
    {EContactCode::SameStrictSign,0,336,337,4351},
    {EContactCode::Subtract,338,11,8,0},
    {EContactCode::Subtract,339,11,2,0},
    {EContactCode::SameStrictSign,0,338,339,4351},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,9,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,10,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,11,345,0},
    {EContactCode::SharedTwo,0,0,0,4317},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,4351},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,4338},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,4351},
    {EContactCode::Zero,0,347,0,4344},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,4351},
    {EContactCode::Zero,0,348,0,4350},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,4351},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,12,6,0},
    {EContactCode::Subtract,365,12,0,0},
    {EContactCode::SameStrictSign,0,364,365,4406},
    {EContactCode::Subtract,366,13,7,0},
    {EContactCode::Subtract,367,13,1,0},
    {EContactCode::SameStrictSign,0,366,367,4406},
    {EContactCode::Subtract,368,14,8,0},
    {EContactCode::Subtract,369,14,2,0},
    {EContactCode::SameStrictSign,0,368,369,4406},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,12,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,13,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,14,375,0},
    {EContactCode::SharedTwo,0,0,0,4372},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,4406},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,4393},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,4406},
    {EContactCode::Zero,0,377,0,4399},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,4406},
    {EContactCode::Zero,0,378,0,4405},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,4406},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,0,6,0},
    {EContactCode::Subtract,395,1,7,0},
    {EContactCode::Subtract,396,2,8,0},
    {EContactCode::Subtract,397,12,6,0},
    {EContactCode::Subtract,398,13,7,0},
    {EContactCode::Subtract,399,14,8,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,0,6,0},
    {EContactCode::Subtract,404,1,7,0},
    {EContactCode::Subtract,405,2,8,0},
    {EContactCode::Subtract,406,15,6,0},
    {EContactCode::Subtract,407,16,7,0},
    {EContactCode::Subtract,408,17,8,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,15,12,0},
    {EContactCode::Subtract,413,16,13,0},
    {EContactCode::Subtract,414,17,14,0},
    {EContactCode::Subtract,415,6,12,0},
    {EContactCode::Subtract,416,7,13,0},
    {EContactCode::Subtract,417,8,14,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,15,12,0},
    {EContactCode::Subtract,422,16,13,0},
    {EContactCode::Subtract,423,17,14,0},
    {EContactCode::Subtract,424,0,12,0},
    {EContactCode::Subtract,425,1,13,0},
    {EContactCode::Subtract,426,2,14,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,4615},
    {EContactCode::SameStrictSign,0,420,429,4615},
    {EContactCode::BothZero,0,420,429,4505},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,0,6,0},
    {EContactCode::Subtract,432,1,7,0},
    {EContactCode::Subtract,433,2,8,0},
    {EContactCode::Multiply,437,6,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,7,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,8,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,4470},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,4504},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,4491},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,4504},
    {EContactCode::Zero,0,450,0,4497},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,4504},
    {EContactCode::Zero,0,451,0,4503},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,4504},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,4615},
    {EContactCode::Subtract,467,12,6,0},
    {EContactCode::Subtract,468,12,0,0},
    {EContactCode::SameStrictSign,0,467,468,4560},
    {EContactCode::Subtract,469,13,7,0},
    {EContactCode::Subtract,470,13,1,0},
    {EContactCode::SameStrictSign,0,469,470,4560},
    {EContactCode::Subtract,471,14,8,0},
    {EContactCode::Subtract,472,14,2,0},
    {EContactCode::SameStrictSign,0,471,472,4560},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,12,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,13,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,14,478,0},
    {EContactCode::SharedTwo,0,0,0,4526},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,4560},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,4547},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,4560},
    {EContactCode::Zero,0,480,0,4553},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,4560},
    {EContactCode::Zero,0,481,0,4559},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,4560},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,15,6,0},
    {EContactCode::Subtract,498,15,0,0},
    {EContactCode::SameStrictSign,0,497,498,4615},
    {EContactCode::Subtract,499,16,7,0},
    {EContactCode::Subtract,500,16,1,0},
    {EContactCode::SameStrictSign,0,499,500,4615},
    {EContactCode::Subtract,501,17,8,0},
    {EContactCode::Subtract,502,17,2,0},
    {EContactCode::SameStrictSign,0,501,502,4615},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,15,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,16,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,17,508,0},
    {EContactCode::SharedTwo,0,0,0,4581},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,4615},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,4602},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,4615},
    {EContactCode::Zero,0,510,0,4608},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,4615},
    {EContactCode::Zero,0,511,0,4614},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,4615},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,0,6,0},
    {EContactCode::Subtract,528,1,7,0},
    {EContactCode::Subtract,529,2,8,0},
    {EContactCode::Subtract,530,15,6,0},
    {EContactCode::Subtract,531,16,7,0},
    {EContactCode::Subtract,532,17,8,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,0,6,0},
    {EContactCode::Subtract,537,1,7,0},
    {EContactCode::Subtract,538,2,8,0},
    {EContactCode::Subtract,539,9,6,0},
    {EContactCode::Subtract,540,10,7,0},
    {EContactCode::Subtract,541,11,8,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,9,15,0},
    {EContactCode::Subtract,546,10,16,0},
    {EContactCode::Subtract,547,11,17,0},
    {EContactCode::Subtract,548,6,15,0},
    {EContactCode::Subtract,549,7,16,0},
    {EContactCode::Subtract,550,8,17,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,9,15,0},
    {EContactCode::Subtract,555,10,16,0},
    {EContactCode::Subtract,556,11,17,0},
    {EContactCode::Subtract,557,0,15,0},
    {EContactCode::Subtract,558,1,16,0},
    {EContactCode::Subtract,559,2,17,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,4824},
    {EContactCode::SameStrictSign,0,553,562,4824},
    {EContactCode::BothZero,0,553,562,4714},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,0,6,0},
    {EContactCode::Subtract,565,1,7,0},
    {EContactCode::Subtract,566,2,8,0},
    {EContactCode::Multiply,570,6,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,7,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,8,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,4679},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,4713},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,4700},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,4713},
    {EContactCode::Zero,0,583,0,4706},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,4713},
    {EContactCode::Zero,0,584,0,4712},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,4713},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Subtract,600,15,6,0},
    {EContactCode::Subtract,601,15,0,0},
    {EContactCode::SameStrictSign,0,600,601,4769},
    {EContactCode::Subtract,602,16,7,0},
    {EContactCode::Subtract,603,16,1,0},
    {EContactCode::SameStrictSign,0,602,603,4769},
    {EContactCode::Subtract,604,17,8,0},
    {EContactCode::Subtract,605,17,2,0},
    {EContactCode::SameStrictSign,0,604,605,4769},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,15,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,16,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,17,611,0},
    {EContactCode::SharedTwo,0,0,0,4735},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,4769},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,4756},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,4769},
    {EContactCode::Zero,0,613,0,4762},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,4769},
    {EContactCode::Zero,0,614,0,4768},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,4769},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,9,6,0},
    {EContactCode::Subtract,631,9,0,0},
    {EContactCode::SameStrictSign,0,630,631,4824},
    {EContactCode::Subtract,632,10,7,0},
    {EContactCode::Subtract,633,10,1,0},
    {EContactCode::SameStrictSign,0,632,633,4824},
    {EContactCode::Subtract,634,11,8,0},
    {EContactCode::Subtract,635,11,2,0},
    {EContactCode::SameStrictSign,0,634,635,4824},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,9,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,10,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,11,641,0},
    {EContactCode::SharedTwo,0,0,0,4790},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,4811},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Zero,0,643,0,4817},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Zero,0,644,0,4823},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,4824},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Projection,0,0,0,0},
    {EContactCode::Subtract,25,15,0,0},
    {EContactCode::Subtract,26,16,1,0},
    {EContactCode::Subtract,27,17,2,0},
    {EContactCode::Multiply,28,18,25,0},
    {EContactCode::Multiply,29,19,26,0},
    {EContactCode::Add,30,28,29,0},
    {EContactCode::Multiply,31,20,27,0},
    {EContactCode::Add,32,30,31,0},
    {EContactCode::Subtract,33,9,0,0},
    {EContactCode::Subtract,34,10,1,0},
    {EContactCode::Subtract,35,11,2,0},
    {EContactCode::Multiply,36,18,33,0},
    {EContactCode::Multiply,37,19,34,0},
    {EContactCode::Add,38,36,37,0},
    {EContactCode::Multiply,39,20,35,0},
    {EContactCode::Add,40,38,39,0},
    {EContactCode::SameStrictSign,0,32,40,5781},
    {EContactCode::BothZero,0,32,40,4956},
    {EContactCode::Subtract,41,32,40,0},
    {EContactCode::Subtract,42,9,15,0},
    {EContactCode::Subtract,43,10,16,0},
    {EContactCode::Subtract,44,11,17,0},
    {EContactCode::Multiply,48,15,41,0},
    {EContactCode::Multiply,49,42,32,0},
    {EContactCode::Add,45,48,49,0},
    {EContactCode::Multiply,50,16,41,0},
    {EContactCode::Multiply,51,43,32,0},
    {EContactCode::Add,46,50,51,0},
    {EContactCode::Multiply,52,17,41,0},
    {EContactCode::Multiply,53,44,32,0},
    {EContactCode::Add,47,52,53,0},
    {EContactCode::Subtract,54,3,0,0},
    {EContactCode::Subtract,55,4,1,0},
    {EContactCode::Subtract,56,5,2,0},
    {EContactCode::Subtract,57,6,0,0},
    {EContactCode::Subtract,58,7,1,0},
    {EContactCode::Subtract,59,8,2,0},
    {EContactCode::Multiply,60,20054,40057,0},
    {EContactCode::Multiply,61,40054,20057,0},
    {EContactCode::Subtract,62,60,61,0},
    {EContactCode::ZeroReject,0,62,0,5783},
    {EContactCode::Subtract,63,3,0,0},
    {EContactCode::Subtract,64,4,1,0},
    {EContactCode::Subtract,65,5,2,0},
    {EContactCode::Multiply,69,0,41,0},
    {EContactCode::Subtract,66,45,69,0},
    {EContactCode::Multiply,70,1,41,0},
    {EContactCode::Subtract,67,46,70,0},
    {EContactCode::Multiply,71,2,41,0},
    {EContactCode::Subtract,68,47,71,0},
    {EContactCode::Multiply,72,20063,40066,0},
    {EContactCode::Multiply,73,40063,20066,0},
    {EContactCode::Subtract,74,72,73,0},
    {EContactCode::InsideNegative,41,62,74,4907},
    {EContactCode::Subtract,75,6,3,0},
    {EContactCode::Subtract,76,7,4,0},
    {EContactCode::Subtract,77,8,5,0},
    {EContactCode::Multiply,81,3,41,0},
    {EContactCode::Subtract,78,45,81,0},
    {EContactCode::Multiply,82,4,41,0},
    {EContactCode::Subtract,79,46,82,0},
    {EContactCode::Multiply,83,5,41,0},
    {EContactCode::Subtract,80,47,83,0},
    {EContactCode::Multiply,84,20075,40078,0},
    {EContactCode::Multiply,85,40075,20078,0},
    {EContactCode::Subtract,86,84,85,0},
    {EContactCode::InsideNegative,41,62,86,4907},
    {EContactCode::Subtract,87,0,6,0},
    {EContactCode::Subtract,88,1,7,0},
    {EContactCode::Subtract,89,2,8,0},
    {EContactCode::Multiply,93,6,41,0},
    {EContactCode::Subtract,90,45,93,0},
    {EContactCode::Multiply,94,7,41,0},
    {EContactCode::Subtract,91,46,94,0},
    {EContactCode::Multiply,95,8,41,0},
    {EContactCode::Subtract,92,47,95,0},
    {EContactCode::Multiply,96,20087,40090,0},
    {EContactCode::Multiply,97,40087,20090,0},
    {EContactCode::Subtract,98,96,97,0},
    {EContactCode::InsideNegative,41,62,98,4907},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,4908},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,5781},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,102,60000,41,0},
    {EContactCode::Subtract,99,45,102,0},
    {EContactCode::Multiply,103,60001,41,0},
    {EContactCode::Subtract,100,46,103,0},
    {EContactCode::Multiply,104,60002,41,0},
    {EContactCode::Subtract,101,47,104,0},
    {EContactCode::SharedTwo,0,0,0,4921},
    {EContactCode::Nonzero,0,99,0,5782},
    {EContactCode::Nonzero,0,100,0,5782},
    {EContactCode::Nonzero,0,101,0,5782},
    {EContactCode::Jump,0,0,0,4955},
    {EContactCode::Subtract,105,60003,60000,0},
    {EContactCode::Subtract,106,60004,60001,0},
    {EContactCode::Subtract,107,60005,60002,0},
    {EContactCode::Multiply,111,106,101,0},
    {EContactCode::Multiply,112,107,100,0},
    {EContactCode::Subtract,108,111,112,0},
    {EContactCode::Multiply,113,107,99,0},
    {EContactCode::Multiply,114,105,101,0},
    {EContactCode::Subtract,109,113,114,0},
    {EContactCode::Multiply,115,105,100,0},
    {EContactCode::Multiply,116,106,99,0},
    {EContactCode::Subtract,110,115,116,0},
    {EContactCode::Nonzero,0,108,0,5782},
    {EContactCode::Nonzero,0,109,0,5782},
    {EContactCode::Nonzero,0,110,0,5782},
    {EContactCode::Zero,0,105,0,4942},
    {EContactCode::Multiply,117,105,41,0},
    {EContactCode::Subtract,118,117,99,0},
    {EContactCode::OutsideEdge,41,105,99,5782},
    {EContactCode::OutsideEdge,41,105,118,5782},
    {EContactCode::Jump,0,0,0,4955},
    {EContactCode::Zero,0,106,0,4948},
    {EContactCode::Multiply,119,106,41,0},
    {EContactCode::Subtract,120,119,100,0},
    {EContactCode::OutsideEdge,41,106,100,5782},
    {EContactCode::OutsideEdge,41,106,120,5782},
    {EContactCode::Jump,0,0,0,4955},
    {EContactCode::Zero,0,107,0,4954},
    {EContactCode::Multiply,121,107,41,0},
    {EContactCode::Subtract,122,121,101,0},
    {EContactCode::OutsideEdge,41,107,101,5782},
    {EContactCode::OutsideEdge,41,107,122,5782},
    {EContactCode::Jump,0,0,0,4955},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Subtract,123,3,0,0},
    {EContactCode::Subtract,124,4,1,0},
    {EContactCode::Subtract,125,5,2,0},
    {EContactCode::Subtract,126,6,0,0},
    {EContactCode::Subtract,127,7,1,0},
    {EContactCode::Subtract,128,8,2,0},
    {EContactCode::Multiply,129,20123,40126,0},
    {EContactCode::Multiply,130,40123,20126,0},
    {EContactCode::Subtract,131,129,130,0},
    {EContactCode::ZeroReject,0,131,0,5783},
    {EContactCode::Subtract,132,3,0,0},
    {EContactCode::Subtract,133,4,1,0},
    {EContactCode::Subtract,134,5,2,0},
    {EContactCode::Multiply,138,0,24,0},
    {EContactCode::Subtract,135,15,138,0},
    {EContactCode::Multiply,139,1,24,0},
    {EContactCode::Subtract,136,16,139,0},
    {EContactCode::Multiply,140,2,24,0},
    {EContactCode::Subtract,137,17,140,0},
    {EContactCode::Multiply,141,20132,40135,0},
    {EContactCode::Multiply,142,40132,20135,0},
    {EContactCode::Subtract,143,141,142,0},
    {EContactCode::InsideNegative,24,131,143,5007},
    {EContactCode::Subtract,144,6,3,0},
    {EContactCode::Subtract,145,7,4,0},
    {EContactCode::Subtract,146,8,5,0},
    {EContactCode::Multiply,150,3,24,0},
    {EContactCode::Subtract,147,15,150,0},
    {EContactCode::Multiply,151,4,24,0},
    {EContactCode::Subtract,148,16,151,0},
    {EContactCode::Multiply,152,5,24,0},
    {EContactCode::Subtract,149,17,152,0},
    {EContactCode::Multiply,153,20144,40147,0},
    {EContactCode::Multiply,154,40144,20147,0},
    {EContactCode::Subtract,155,153,154,0},
    {EContactCode::InsideNegative,24,131,155,5007},
    {EContactCode::Subtract,156,0,6,0},
    {EContactCode::Subtract,157,1,7,0},
    {EContactCode::Subtract,158,2,8,0},
    {EContactCode::Multiply,162,6,24,0},
    {EContactCode::Subtract,159,15,162,0},
    {EContactCode::Multiply,163,7,24,0},
    {EContactCode::Subtract,160,16,163,0},
    {EContactCode::Multiply,164,8,24,0},
    {EContactCode::Subtract,161,17,164,0},
    {EContactCode::Multiply,165,20156,40159,0},
    {EContactCode::Multiply,166,40156,20159,0},
    {EContactCode::Subtract,167,165,166,0},
    {EContactCode::InsideNegative,24,131,167,5007},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,5008},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,5055},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,171,60000,24,0},
    {EContactCode::Subtract,168,15,171,0},
    {EContactCode::Multiply,172,60001,24,0},
    {EContactCode::Subtract,169,16,172,0},
    {EContactCode::Multiply,173,60002,24,0},
    {EContactCode::Subtract,170,17,173,0},
    {EContactCode::SharedTwo,0,0,0,5021},
    {EContactCode::Nonzero,0,168,0,5782},
    {EContactCode::Nonzero,0,169,0,5782},
    {EContactCode::Nonzero,0,170,0,5782},
    {EContactCode::Jump,0,0,0,5055},
    {EContactCode::Subtract,174,60003,60000,0},
    {EContactCode::Subtract,175,60004,60001,0},
    {EContactCode::Subtract,176,60005,60002,0},
    {EContactCode::Multiply,180,175,170,0},
    {EContactCode::Multiply,181,176,169,0},
    {EContactCode::Subtract,177,180,181,0},
    {EContactCode::Multiply,182,176,168,0},
    {EContactCode::Multiply,183,174,170,0},
    {EContactCode::Subtract,178,182,183,0},
    {EContactCode::Multiply,184,174,169,0},
    {EContactCode::Multiply,185,175,168,0},
    {EContactCode::Subtract,179,184,185,0},
    {EContactCode::Nonzero,0,177,0,5782},
    {EContactCode::Nonzero,0,178,0,5782},
    {EContactCode::Nonzero,0,179,0,5782},
    {EContactCode::Zero,0,174,0,5042},
    {EContactCode::Multiply,186,174,24,0},
    {EContactCode::Subtract,187,186,168,0},
    {EContactCode::OutsideEdge,24,174,168,5782},
    {EContactCode::OutsideEdge,24,174,187,5782},
    {EContactCode::Jump,0,0,0,5055},
    {EContactCode::Zero,0,175,0,5048},
    {EContactCode::Multiply,188,175,24,0},
    {EContactCode::Subtract,189,188,169,0},
    {EContactCode::OutsideEdge,24,175,169,5782},
    {EContactCode::OutsideEdge,24,175,189,5782},
    {EContactCode::Jump,0,0,0,5055},
    {EContactCode::Zero,0,176,0,5054},
    {EContactCode::Multiply,190,176,24,0},
    {EContactCode::Subtract,191,190,170,0},
    {EContactCode::OutsideEdge,24,176,170,5782},
    {EContactCode::OutsideEdge,24,176,191,5782},
    {EContactCode::Jump,0,0,0,5055},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,192,3,0,0},
    {EContactCode::Subtract,193,4,1,0},
    {EContactCode::Subtract,194,5,2,0},
    {EContactCode::Subtract,195,6,0,0},
    {EContactCode::Subtract,196,7,1,0},
    {EContactCode::Subtract,197,8,2,0},
    {EContactCode::Multiply,198,20192,40195,0},
    {EContactCode::Multiply,199,40192,20195,0},
    {EContactCode::Subtract,200,198,199,0},
    {EContactCode::ZeroReject,0,200,0,5783},
    {EContactCode::Subtract,201,3,0,0},
    {EContactCode::Subtract,202,4,1,0},
    {EContactCode::Subtract,203,5,2,0},
    {EContactCode::Multiply,207,0,24,0},
    {EContactCode::Subtract,204,9,207,0},
    {EContactCode::Multiply,208,1,24,0},
    {EContactCode::Subtract,205,10,208,0},
    {EContactCode::Multiply,209,2,24,0},
    {EContactCode::Subtract,206,11,209,0},
    {EContactCode::Multiply,210,20201,40204,0},
    {EContactCode::Multiply,211,40201,20204,0},
    {EContactCode::Subtract,212,210,211,0},
    {EContactCode::InsideNegative,24,200,212,5106},
    {EContactCode::Subtract,213,6,3,0},
    {EContactCode::Subtract,214,7,4,0},
    {EContactCode::Subtract,215,8,5,0},
    {EContactCode::Multiply,219,3,24,0},
    {EContactCode::Subtract,216,9,219,0},
    {EContactCode::Multiply,220,4,24,0},
    {EContactCode::Subtract,217,10,220,0},
    {EContactCode::Multiply,221,5,24,0},
    {EContactCode::Subtract,218,11,221,0},
    {EContactCode::Multiply,222,20213,40216,0},
    {EContactCode::Multiply,223,40213,20216,0},
    {EContactCode::Subtract,224,222,223,0},
    {EContactCode::InsideNegative,24,200,224,5106},
    {EContactCode::Subtract,225,0,6,0},
    {EContactCode::Subtract,226,1,7,0},
    {EContactCode::Subtract,227,2,8,0},
    {EContactCode::Multiply,231,6,24,0},
    {EContactCode::Subtract,228,9,231,0},
    {EContactCode::Multiply,232,7,24,0},
    {EContactCode::Subtract,229,10,232,0},
    {EContactCode::Multiply,233,8,24,0},
    {EContactCode::Subtract,230,11,233,0},
    {EContactCode::Multiply,234,20225,40228,0},
    {EContactCode::Multiply,235,40225,20228,0},
    {EContactCode::Subtract,236,234,235,0},
    {EContactCode::InsideNegative,24,200,236,5106},
    {EContactCode::FlagTrue,0,0,0,0},
    {EContactCode::Jump,0,0,0,5107},
    {EContactCode::FlagFalse,0,0,0,0},
    {EContactCode::FlagNot,0,0,0,5154},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,240,60000,24,0},
    {EContactCode::Subtract,237,9,240,0},
    {EContactCode::Multiply,241,60001,24,0},
    {EContactCode::Subtract,238,10,241,0},
    {EContactCode::Multiply,242,60002,24,0},
    {EContactCode::Subtract,239,11,242,0},
    {EContactCode::SharedTwo,0,0,0,5120},
    {EContactCode::Nonzero,0,237,0,5782},
    {EContactCode::Nonzero,0,238,0,5782},
    {EContactCode::Nonzero,0,239,0,5782},
    {EContactCode::Jump,0,0,0,5154},
    {EContactCode::Subtract,243,60003,60000,0},
    {EContactCode::Subtract,244,60004,60001,0},
    {EContactCode::Subtract,245,60005,60002,0},
    {EContactCode::Multiply,249,244,239,0},
    {EContactCode::Multiply,250,245,238,0},
    {EContactCode::Subtract,246,249,250,0},
    {EContactCode::Multiply,251,245,237,0},
    {EContactCode::Multiply,252,243,239,0},
    {EContactCode::Subtract,247,251,252,0},
    {EContactCode::Multiply,253,243,238,0},
    {EContactCode::Multiply,254,244,237,0},
    {EContactCode::Subtract,248,253,254,0},
    {EContactCode::Nonzero,0,246,0,5782},
    {EContactCode::Nonzero,0,247,0,5782},
    {EContactCode::Nonzero,0,248,0,5782},
    {EContactCode::Zero,0,243,0,5141},
    {EContactCode::Multiply,255,243,24,0},
    {EContactCode::Subtract,256,255,237,0},
    {EContactCode::OutsideEdge,24,243,237,5782},
    {EContactCode::OutsideEdge,24,243,256,5782},
    {EContactCode::Jump,0,0,0,5154},
    {EContactCode::Zero,0,244,0,5147},
    {EContactCode::Multiply,257,244,24,0},
    {EContactCode::Subtract,258,257,238,0},
    {EContactCode::OutsideEdge,24,244,238,5782},
    {EContactCode::OutsideEdge,24,244,258,5782},
    {EContactCode::Jump,0,0,0,5154},
    {EContactCode::Zero,0,245,0,5153},
    {EContactCode::Multiply,259,245,24,0},
    {EContactCode::Subtract,260,259,239,0},
    {EContactCode::OutsideEdge,24,245,239,5782},
    {EContactCode::OutsideEdge,24,245,260,5782},
    {EContactCode::Jump,0,0,0,5154},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,261,9,15,0},
    {EContactCode::Subtract,262,10,16,0},
    {EContactCode::Subtract,263,11,17,0},
    {EContactCode::Subtract,264,0,15,0},
    {EContactCode::Subtract,265,1,16,0},
    {EContactCode::Subtract,266,2,17,0},
    {EContactCode::Multiply,267,20261,40264,0},
    {EContactCode::Multiply,268,40261,20264,0},
    {EContactCode::Subtract,269,267,268,0},
    {EContactCode::Subtract,270,9,15,0},
    {EContactCode::Subtract,271,10,16,0},
    {EContactCode::Subtract,272,11,17,0},
    {EContactCode::Subtract,273,3,15,0},
    {EContactCode::Subtract,274,4,16,0},
    {EContactCode::Subtract,275,5,17,0},
    {EContactCode::Multiply,276,20270,40273,0},
    {EContactCode::Multiply,277,40270,20273,0},
    {EContactCode::Subtract,278,276,277,0},
    {EContactCode::Subtract,279,3,0,0},
    {EContactCode::Subtract,280,4,1,0},
    {EContactCode::Subtract,281,5,2,0},
    {EContactCode::Subtract,282,15,0,0},
    {EContactCode::Subtract,283,16,1,0},
    {EContactCode::Subtract,284,17,2,0},
    {EContactCode::Multiply,285,20279,40282,0},
    {EContactCode::Multiply,286,40279,20282,0},
    {EContactCode::Subtract,287,285,286,0},
    {EContactCode::Subtract,288,3,0,0},
    {EContactCode::Subtract,289,4,1,0},
    {EContactCode::Subtract,290,5,2,0},
    {EContactCode::Subtract,291,9,0,0},
    {EContactCode::Subtract,292,10,1,0},
    {EContactCode::Subtract,293,11,2,0},
    {EContactCode::Multiply,294,20288,40291,0},
    {EContactCode::Multiply,295,40288,20291,0},
    {EContactCode::Subtract,296,294,295,0},
    {EContactCode::SameStrictSign,0,269,278,5363},
    {EContactCode::SameStrictSign,0,287,296,5363},
    {EContactCode::BothZero,0,287,296,5253},
    {EContactCode::Subtract,297,287,296,0},
    {EContactCode::Subtract,298,9,15,0},
    {EContactCode::Subtract,299,10,16,0},
    {EContactCode::Subtract,300,11,17,0},
    {EContactCode::Multiply,304,15,297,0},
    {EContactCode::Multiply,305,298,287,0},
    {EContactCode::Add,301,304,305,0},
    {EContactCode::Multiply,306,16,297,0},
    {EContactCode::Multiply,307,299,287,0},
    {EContactCode::Add,302,306,307,0},
    {EContactCode::Multiply,308,17,297,0},
    {EContactCode::Multiply,309,300,287,0},
    {EContactCode::Add,303,308,309,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,313,60000,297,0},
    {EContactCode::Subtract,310,301,313,0},
    {EContactCode::Multiply,314,60001,297,0},
    {EContactCode::Subtract,311,302,314,0},
    {EContactCode::Multiply,315,60002,297,0},
    {EContactCode::Subtract,312,303,315,0},
    {EContactCode::SharedTwo,0,0,0,5218},
    {EContactCode::Nonzero,0,310,0,5782},
    {EContactCode::Nonzero,0,311,0,5782},
    {EContactCode::Nonzero,0,312,0,5782},
    {EContactCode::Jump,0,0,0,5252},
    {EContactCode::Subtract,316,60003,60000,0},
    {EContactCode::Subtract,317,60004,60001,0},
    {EContactCode::Subtract,318,60005,60002,0},
    {EContactCode::Multiply,322,317,312,0},
    {EContactCode::Multiply,323,318,311,0},
    {EContactCode::Subtract,319,322,323,0},
    {EContactCode::Multiply,324,318,310,0},
    {EContactCode::Multiply,325,316,312,0},
    {EContactCode::Subtract,320,324,325,0},
    {EContactCode::Multiply,326,316,311,0},
    {EContactCode::Multiply,327,317,310,0},
    {EContactCode::Subtract,321,326,327,0},
    {EContactCode::Nonzero,0,319,0,5782},
    {EContactCode::Nonzero,0,320,0,5782},
    {EContactCode::Nonzero,0,321,0,5782},
    {EContactCode::Zero,0,316,0,5239},
    {EContactCode::Multiply,328,316,297,0},
    {EContactCode::Subtract,329,328,310,0},
    {EContactCode::OutsideEdge,297,316,310,5782},
    {EContactCode::OutsideEdge,297,316,329,5782},
    {EContactCode::Jump,0,0,0,5252},
    {EContactCode::Zero,0,317,0,5245},
    {EContactCode::Multiply,330,317,297,0},
    {EContactCode::Subtract,331,330,311,0},
    {EContactCode::OutsideEdge,297,317,311,5782},
    {EContactCode::OutsideEdge,297,317,331,5782},
    {EContactCode::Jump,0,0,0,5252},
    {EContactCode::Zero,0,318,0,5251},
    {EContactCode::Multiply,332,318,297,0},
    {EContactCode::Subtract,333,332,312,0},
    {EContactCode::OutsideEdge,297,318,312,5782},
    {EContactCode::OutsideEdge,297,318,333,5782},
    {EContactCode::Jump,0,0,0,5252},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,5363},
    {EContactCode::Subtract,334,0,15,0},
    {EContactCode::Subtract,335,0,9,0},
    {EContactCode::SameStrictSign,0,334,335,5308},
    {EContactCode::Subtract,336,1,16,0},
    {EContactCode::Subtract,337,1,10,0},
    {EContactCode::SameStrictSign,0,336,337,5308},
    {EContactCode::Subtract,338,2,17,0},
    {EContactCode::Subtract,339,2,11,0},
    {EContactCode::SameStrictSign,0,338,339,5308},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,343,60000,24,0},
    {EContactCode::Subtract,340,0,343,0},
    {EContactCode::Multiply,344,60001,24,0},
    {EContactCode::Subtract,341,1,344,0},
    {EContactCode::Multiply,345,60002,24,0},
    {EContactCode::Subtract,342,2,345,0},
    {EContactCode::SharedTwo,0,0,0,5274},
    {EContactCode::Nonzero,0,340,0,5782},
    {EContactCode::Nonzero,0,341,0,5782},
    {EContactCode::Nonzero,0,342,0,5782},
    {EContactCode::Jump,0,0,0,5308},
    {EContactCode::Subtract,346,60003,60000,0},
    {EContactCode::Subtract,347,60004,60001,0},
    {EContactCode::Subtract,348,60005,60002,0},
    {EContactCode::Multiply,352,347,342,0},
    {EContactCode::Multiply,353,348,341,0},
    {EContactCode::Subtract,349,352,353,0},
    {EContactCode::Multiply,354,348,340,0},
    {EContactCode::Multiply,355,346,342,0},
    {EContactCode::Subtract,350,354,355,0},
    {EContactCode::Multiply,356,346,341,0},
    {EContactCode::Multiply,357,347,340,0},
    {EContactCode::Subtract,351,356,357,0},
    {EContactCode::Nonzero,0,349,0,5782},
    {EContactCode::Nonzero,0,350,0,5782},
    {EContactCode::Nonzero,0,351,0,5782},
    {EContactCode::Zero,0,346,0,5295},
    {EContactCode::Multiply,358,346,24,0},
    {EContactCode::Subtract,359,358,340,0},
    {EContactCode::OutsideEdge,24,346,340,5782},
    {EContactCode::OutsideEdge,24,346,359,5782},
    {EContactCode::Jump,0,0,0,5308},
    {EContactCode::Zero,0,347,0,5301},
    {EContactCode::Multiply,360,347,24,0},
    {EContactCode::Subtract,361,360,341,0},
    {EContactCode::OutsideEdge,24,347,341,5782},
    {EContactCode::OutsideEdge,24,347,361,5782},
    {EContactCode::Jump,0,0,0,5308},
    {EContactCode::Zero,0,348,0,5307},
    {EContactCode::Multiply,362,348,24,0},
    {EContactCode::Subtract,363,362,342,0},
    {EContactCode::OutsideEdge,24,348,342,5782},
    {EContactCode::OutsideEdge,24,348,363,5782},
    {EContactCode::Jump,0,0,0,5308},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,364,3,15,0},
    {EContactCode::Subtract,365,3,9,0},
    {EContactCode::SameStrictSign,0,364,365,5363},
    {EContactCode::Subtract,366,4,16,0},
    {EContactCode::Subtract,367,4,10,0},
    {EContactCode::SameStrictSign,0,366,367,5363},
    {EContactCode::Subtract,368,5,17,0},
    {EContactCode::Subtract,369,5,11,0},
    {EContactCode::SameStrictSign,0,368,369,5363},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,373,60000,24,0},
    {EContactCode::Subtract,370,3,373,0},
    {EContactCode::Multiply,374,60001,24,0},
    {EContactCode::Subtract,371,4,374,0},
    {EContactCode::Multiply,375,60002,24,0},
    {EContactCode::Subtract,372,5,375,0},
    {EContactCode::SharedTwo,0,0,0,5329},
    {EContactCode::Nonzero,0,370,0,5782},
    {EContactCode::Nonzero,0,371,0,5782},
    {EContactCode::Nonzero,0,372,0,5782},
    {EContactCode::Jump,0,0,0,5363},
    {EContactCode::Subtract,376,60003,60000,0},
    {EContactCode::Subtract,377,60004,60001,0},
    {EContactCode::Subtract,378,60005,60002,0},
    {EContactCode::Multiply,382,377,372,0},
    {EContactCode::Multiply,383,378,371,0},
    {EContactCode::Subtract,379,382,383,0},
    {EContactCode::Multiply,384,378,370,0},
    {EContactCode::Multiply,385,376,372,0},
    {EContactCode::Subtract,380,384,385,0},
    {EContactCode::Multiply,386,376,371,0},
    {EContactCode::Multiply,387,377,370,0},
    {EContactCode::Subtract,381,386,387,0},
    {EContactCode::Nonzero,0,379,0,5782},
    {EContactCode::Nonzero,0,380,0,5782},
    {EContactCode::Nonzero,0,381,0,5782},
    {EContactCode::Zero,0,376,0,5350},
    {EContactCode::Multiply,388,376,24,0},
    {EContactCode::Subtract,389,388,370,0},
    {EContactCode::OutsideEdge,24,376,370,5782},
    {EContactCode::OutsideEdge,24,376,389,5782},
    {EContactCode::Jump,0,0,0,5363},
    {EContactCode::Zero,0,377,0,5356},
    {EContactCode::Multiply,390,377,24,0},
    {EContactCode::Subtract,391,390,371,0},
    {EContactCode::OutsideEdge,24,377,371,5782},
    {EContactCode::OutsideEdge,24,377,391,5782},
    {EContactCode::Jump,0,0,0,5363},
    {EContactCode::Zero,0,378,0,5362},
    {EContactCode::Multiply,392,378,24,0},
    {EContactCode::Subtract,393,392,372,0},
    {EContactCode::OutsideEdge,24,378,372,5782},
    {EContactCode::OutsideEdge,24,378,393,5782},
    {EContactCode::Jump,0,0,0,5363},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,394,9,15,0},
    {EContactCode::Subtract,395,10,16,0},
    {EContactCode::Subtract,396,11,17,0},
    {EContactCode::Subtract,397,3,15,0},
    {EContactCode::Subtract,398,4,16,0},
    {EContactCode::Subtract,399,5,17,0},
    {EContactCode::Multiply,400,20394,40397,0},
    {EContactCode::Multiply,401,40394,20397,0},
    {EContactCode::Subtract,402,400,401,0},
    {EContactCode::Subtract,403,9,15,0},
    {EContactCode::Subtract,404,10,16,0},
    {EContactCode::Subtract,405,11,17,0},
    {EContactCode::Subtract,406,6,15,0},
    {EContactCode::Subtract,407,7,16,0},
    {EContactCode::Subtract,408,8,17,0},
    {EContactCode::Multiply,409,20403,40406,0},
    {EContactCode::Multiply,410,40403,20406,0},
    {EContactCode::Subtract,411,409,410,0},
    {EContactCode::Subtract,412,6,3,0},
    {EContactCode::Subtract,413,7,4,0},
    {EContactCode::Subtract,414,8,5,0},
    {EContactCode::Subtract,415,15,3,0},
    {EContactCode::Subtract,416,16,4,0},
    {EContactCode::Subtract,417,17,5,0},
    {EContactCode::Multiply,418,20412,40415,0},
    {EContactCode::Multiply,419,40412,20415,0},
    {EContactCode::Subtract,420,418,419,0},
    {EContactCode::Subtract,421,6,3,0},
    {EContactCode::Subtract,422,7,4,0},
    {EContactCode::Subtract,423,8,5,0},
    {EContactCode::Subtract,424,9,3,0},
    {EContactCode::Subtract,425,10,4,0},
    {EContactCode::Subtract,426,11,5,0},
    {EContactCode::Multiply,427,20421,40424,0},
    {EContactCode::Multiply,428,40421,20424,0},
    {EContactCode::Subtract,429,427,428,0},
    {EContactCode::SameStrictSign,0,402,411,5572},
    {EContactCode::SameStrictSign,0,420,429,5572},
    {EContactCode::BothZero,0,420,429,5462},
    {EContactCode::Subtract,430,420,429,0},
    {EContactCode::Subtract,431,9,15,0},
    {EContactCode::Subtract,432,10,16,0},
    {EContactCode::Subtract,433,11,17,0},
    {EContactCode::Multiply,437,15,430,0},
    {EContactCode::Multiply,438,431,420,0},
    {EContactCode::Add,434,437,438,0},
    {EContactCode::Multiply,439,16,430,0},
    {EContactCode::Multiply,440,432,420,0},
    {EContactCode::Add,435,439,440,0},
    {EContactCode::Multiply,441,17,430,0},
    {EContactCode::Multiply,442,433,420,0},
    {EContactCode::Add,436,441,442,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,446,60000,430,0},
    {EContactCode::Subtract,443,434,446,0},
    {EContactCode::Multiply,447,60001,430,0},
    {EContactCode::Subtract,444,435,447,0},
    {EContactCode::Multiply,448,60002,430,0},
    {EContactCode::Subtract,445,436,448,0},
    {EContactCode::SharedTwo,0,0,0,5427},
    {EContactCode::Nonzero,0,443,0,5782},
    {EContactCode::Nonzero,0,444,0,5782},
    {EContactCode::Nonzero,0,445,0,5782},
    {EContactCode::Jump,0,0,0,5461},
    {EContactCode::Subtract,449,60003,60000,0},
    {EContactCode::Subtract,450,60004,60001,0},
    {EContactCode::Subtract,451,60005,60002,0},
    {EContactCode::Multiply,455,450,445,0},
    {EContactCode::Multiply,456,451,444,0},
    {EContactCode::Subtract,452,455,456,0},
    {EContactCode::Multiply,457,451,443,0},
    {EContactCode::Multiply,458,449,445,0},
    {EContactCode::Subtract,453,457,458,0},
    {EContactCode::Multiply,459,449,444,0},
    {EContactCode::Multiply,460,450,443,0},
    {EContactCode::Subtract,454,459,460,0},
    {EContactCode::Nonzero,0,452,0,5782},
    {EContactCode::Nonzero,0,453,0,5782},
    {EContactCode::Nonzero,0,454,0,5782},
    {EContactCode::Zero,0,449,0,5448},
    {EContactCode::Multiply,461,449,430,0},
    {EContactCode::Subtract,462,461,443,0},
    {EContactCode::OutsideEdge,430,449,443,5782},
    {EContactCode::OutsideEdge,430,449,462,5782},
    {EContactCode::Jump,0,0,0,5461},
    {EContactCode::Zero,0,450,0,5454},
    {EContactCode::Multiply,463,450,430,0},
    {EContactCode::Subtract,464,463,444,0},
    {EContactCode::OutsideEdge,430,450,444,5782},
    {EContactCode::OutsideEdge,430,450,464,5782},
    {EContactCode::Jump,0,0,0,5461},
    {EContactCode::Zero,0,451,0,5460},
    {EContactCode::Multiply,465,451,430,0},
    {EContactCode::Subtract,466,465,445,0},
    {EContactCode::OutsideEdge,430,451,445,5782},
    {EContactCode::OutsideEdge,430,451,466,5782},
    {EContactCode::Jump,0,0,0,5461},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,5572},
    {EContactCode::Subtract,467,3,15,0},
    {EContactCode::Subtract,468,3,9,0},
    {EContactCode::SameStrictSign,0,467,468,5517},
    {EContactCode::Subtract,469,4,16,0},
    {EContactCode::Subtract,470,4,10,0},
    {EContactCode::SameStrictSign,0,469,470,5517},
    {EContactCode::Subtract,471,5,17,0},
    {EContactCode::Subtract,472,5,11,0},
    {EContactCode::SameStrictSign,0,471,472,5517},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,476,60000,24,0},
    {EContactCode::Subtract,473,3,476,0},
    {EContactCode::Multiply,477,60001,24,0},
    {EContactCode::Subtract,474,4,477,0},
    {EContactCode::Multiply,478,60002,24,0},
    {EContactCode::Subtract,475,5,478,0},
    {EContactCode::SharedTwo,0,0,0,5483},
    {EContactCode::Nonzero,0,473,0,5782},
    {EContactCode::Nonzero,0,474,0,5782},
    {EContactCode::Nonzero,0,475,0,5782},
    {EContactCode::Jump,0,0,0,5517},
    {EContactCode::Subtract,479,60003,60000,0},
    {EContactCode::Subtract,480,60004,60001,0},
    {EContactCode::Subtract,481,60005,60002,0},
    {EContactCode::Multiply,485,480,475,0},
    {EContactCode::Multiply,486,481,474,0},
    {EContactCode::Subtract,482,485,486,0},
    {EContactCode::Multiply,487,481,473,0},
    {EContactCode::Multiply,488,479,475,0},
    {EContactCode::Subtract,483,487,488,0},
    {EContactCode::Multiply,489,479,474,0},
    {EContactCode::Multiply,490,480,473,0},
    {EContactCode::Subtract,484,489,490,0},
    {EContactCode::Nonzero,0,482,0,5782},
    {EContactCode::Nonzero,0,483,0,5782},
    {EContactCode::Nonzero,0,484,0,5782},
    {EContactCode::Zero,0,479,0,5504},
    {EContactCode::Multiply,491,479,24,0},
    {EContactCode::Subtract,492,491,473,0},
    {EContactCode::OutsideEdge,24,479,473,5782},
    {EContactCode::OutsideEdge,24,479,492,5782},
    {EContactCode::Jump,0,0,0,5517},
    {EContactCode::Zero,0,480,0,5510},
    {EContactCode::Multiply,493,480,24,0},
    {EContactCode::Subtract,494,493,474,0},
    {EContactCode::OutsideEdge,24,480,474,5782},
    {EContactCode::OutsideEdge,24,480,494,5782},
    {EContactCode::Jump,0,0,0,5517},
    {EContactCode::Zero,0,481,0,5516},
    {EContactCode::Multiply,495,481,24,0},
    {EContactCode::Subtract,496,495,475,0},
    {EContactCode::OutsideEdge,24,481,475,5782},
    {EContactCode::OutsideEdge,24,481,496,5782},
    {EContactCode::Jump,0,0,0,5517},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,497,6,15,0},
    {EContactCode::Subtract,498,6,9,0},
    {EContactCode::SameStrictSign,0,497,498,5572},
    {EContactCode::Subtract,499,7,16,0},
    {EContactCode::Subtract,500,7,10,0},
    {EContactCode::SameStrictSign,0,499,500,5572},
    {EContactCode::Subtract,501,8,17,0},
    {EContactCode::Subtract,502,8,11,0},
    {EContactCode::SameStrictSign,0,501,502,5572},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,506,60000,24,0},
    {EContactCode::Subtract,503,6,506,0},
    {EContactCode::Multiply,507,60001,24,0},
    {EContactCode::Subtract,504,7,507,0},
    {EContactCode::Multiply,508,60002,24,0},
    {EContactCode::Subtract,505,8,508,0},
    {EContactCode::SharedTwo,0,0,0,5538},
    {EContactCode::Nonzero,0,503,0,5782},
    {EContactCode::Nonzero,0,504,0,5782},
    {EContactCode::Nonzero,0,505,0,5782},
    {EContactCode::Jump,0,0,0,5572},
    {EContactCode::Subtract,509,60003,60000,0},
    {EContactCode::Subtract,510,60004,60001,0},
    {EContactCode::Subtract,511,60005,60002,0},
    {EContactCode::Multiply,515,510,505,0},
    {EContactCode::Multiply,516,511,504,0},
    {EContactCode::Subtract,512,515,516,0},
    {EContactCode::Multiply,517,511,503,0},
    {EContactCode::Multiply,518,509,505,0},
    {EContactCode::Subtract,513,517,518,0},
    {EContactCode::Multiply,519,509,504,0},
    {EContactCode::Multiply,520,510,503,0},
    {EContactCode::Subtract,514,519,520,0},
    {EContactCode::Nonzero,0,512,0,5782},
    {EContactCode::Nonzero,0,513,0,5782},
    {EContactCode::Nonzero,0,514,0,5782},
    {EContactCode::Zero,0,509,0,5559},
    {EContactCode::Multiply,521,509,24,0},
    {EContactCode::Subtract,522,521,503,0},
    {EContactCode::OutsideEdge,24,509,503,5782},
    {EContactCode::OutsideEdge,24,509,522,5782},
    {EContactCode::Jump,0,0,0,5572},
    {EContactCode::Zero,0,510,0,5565},
    {EContactCode::Multiply,523,510,24,0},
    {EContactCode::Subtract,524,523,504,0},
    {EContactCode::OutsideEdge,24,510,504,5782},
    {EContactCode::OutsideEdge,24,510,524,5782},
    {EContactCode::Jump,0,0,0,5572},
    {EContactCode::Zero,0,511,0,5571},
    {EContactCode::Multiply,525,511,24,0},
    {EContactCode::Subtract,526,525,505,0},
    {EContactCode::OutsideEdge,24,511,505,5782},
    {EContactCode::OutsideEdge,24,511,526,5782},
    {EContactCode::Jump,0,0,0,5572},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,527,9,15,0},
    {EContactCode::Subtract,528,10,16,0},
    {EContactCode::Subtract,529,11,17,0},
    {EContactCode::Subtract,530,6,15,0},
    {EContactCode::Subtract,531,7,16,0},
    {EContactCode::Subtract,532,8,17,0},
    {EContactCode::Multiply,533,20527,40530,0},
    {EContactCode::Multiply,534,40527,20530,0},
    {EContactCode::Subtract,535,533,534,0},
    {EContactCode::Subtract,536,9,15,0},
    {EContactCode::Subtract,537,10,16,0},
    {EContactCode::Subtract,538,11,17,0},
    {EContactCode::Subtract,539,0,15,0},
    {EContactCode::Subtract,540,1,16,0},
    {EContactCode::Subtract,541,2,17,0},
    {EContactCode::Multiply,542,20536,40539,0},
    {EContactCode::Multiply,543,40536,20539,0},
    {EContactCode::Subtract,544,542,543,0},
    {EContactCode::Subtract,545,0,6,0},
    {EContactCode::Subtract,546,1,7,0},
    {EContactCode::Subtract,547,2,8,0},
    {EContactCode::Subtract,548,15,6,0},
    {EContactCode::Subtract,549,16,7,0},
    {EContactCode::Subtract,550,17,8,0},
    {EContactCode::Multiply,551,20545,40548,0},
    {EContactCode::Multiply,552,40545,20548,0},
    {EContactCode::Subtract,553,551,552,0},
    {EContactCode::Subtract,554,0,6,0},
    {EContactCode::Subtract,555,1,7,0},
    {EContactCode::Subtract,556,2,8,0},
    {EContactCode::Subtract,557,9,6,0},
    {EContactCode::Subtract,558,10,7,0},
    {EContactCode::Subtract,559,11,8,0},
    {EContactCode::Multiply,560,20554,40557,0},
    {EContactCode::Multiply,561,40554,20557,0},
    {EContactCode::Subtract,562,560,561,0},
    {EContactCode::SameStrictSign,0,535,544,5781},
    {EContactCode::SameStrictSign,0,553,562,5781},
    {EContactCode::BothZero,0,553,562,5671},
    {EContactCode::Subtract,563,553,562,0},
    {EContactCode::Subtract,564,9,15,0},
    {EContactCode::Subtract,565,10,16,0},
    {EContactCode::Subtract,566,11,17,0},
    {EContactCode::Multiply,570,15,563,0},
    {EContactCode::Multiply,571,564,553,0},
    {EContactCode::Add,567,570,571,0},
    {EContactCode::Multiply,572,16,563,0},
    {EContactCode::Multiply,573,565,553,0},
    {EContactCode::Add,568,572,573,0},
    {EContactCode::Multiply,574,17,563,0},
    {EContactCode::Multiply,575,566,553,0},
    {EContactCode::Add,569,574,575,0},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,579,60000,563,0},
    {EContactCode::Subtract,576,567,579,0},
    {EContactCode::Multiply,580,60001,563,0},
    {EContactCode::Subtract,577,568,580,0},
    {EContactCode::Multiply,581,60002,563,0},
    {EContactCode::Subtract,578,569,581,0},
    {EContactCode::SharedTwo,0,0,0,5636},
    {EContactCode::Nonzero,0,576,0,5782},
    {EContactCode::Nonzero,0,577,0,5782},
    {EContactCode::Nonzero,0,578,0,5782},
    {EContactCode::Jump,0,0,0,5670},
    {EContactCode::Subtract,582,60003,60000,0},
    {EContactCode::Subtract,583,60004,60001,0},
    {EContactCode::Subtract,584,60005,60002,0},
    {EContactCode::Multiply,588,583,578,0},
    {EContactCode::Multiply,589,584,577,0},
    {EContactCode::Subtract,585,588,589,0},
    {EContactCode::Multiply,590,584,576,0},
    {EContactCode::Multiply,591,582,578,0},
    {EContactCode::Subtract,586,590,591,0},
    {EContactCode::Multiply,592,582,577,0},
    {EContactCode::Multiply,593,583,576,0},
    {EContactCode::Subtract,587,592,593,0},
    {EContactCode::Nonzero,0,585,0,5782},
    {EContactCode::Nonzero,0,586,0,5782},
    {EContactCode::Nonzero,0,587,0,5782},
    {EContactCode::Zero,0,582,0,5657},
    {EContactCode::Multiply,594,582,563,0},
    {EContactCode::Subtract,595,594,576,0},
    {EContactCode::OutsideEdge,563,582,576,5782},
    {EContactCode::OutsideEdge,563,582,595,5782},
    {EContactCode::Jump,0,0,0,5670},
    {EContactCode::Zero,0,583,0,5663},
    {EContactCode::Multiply,596,583,563,0},
    {EContactCode::Subtract,597,596,577,0},
    {EContactCode::OutsideEdge,563,583,577,5782},
    {EContactCode::OutsideEdge,563,583,597,5782},
    {EContactCode::Jump,0,0,0,5670},
    {EContactCode::Zero,0,584,0,5669},
    {EContactCode::Multiply,598,584,563,0},
    {EContactCode::Subtract,599,598,578,0},
    {EContactCode::OutsideEdge,563,584,578,5782},
    {EContactCode::OutsideEdge,563,584,599,5782},
    {EContactCode::Jump,0,0,0,5670},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Subtract,600,6,15,0},
    {EContactCode::Subtract,601,6,9,0},
    {EContactCode::SameStrictSign,0,600,601,5726},
    {EContactCode::Subtract,602,7,16,0},
    {EContactCode::Subtract,603,7,10,0},
    {EContactCode::SameStrictSign,0,602,603,5726},
    {EContactCode::Subtract,604,8,17,0},
    {EContactCode::Subtract,605,8,11,0},
    {EContactCode::SameStrictSign,0,604,605,5726},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,609,60000,24,0},
    {EContactCode::Subtract,606,6,609,0},
    {EContactCode::Multiply,610,60001,24,0},
    {EContactCode::Subtract,607,7,610,0},
    {EContactCode::Multiply,611,60002,24,0},
    {EContactCode::Subtract,608,8,611,0},
    {EContactCode::SharedTwo,0,0,0,5692},
    {EContactCode::Nonzero,0,606,0,5782},
    {EContactCode::Nonzero,0,607,0,5782},
    {EContactCode::Nonzero,0,608,0,5782},
    {EContactCode::Jump,0,0,0,5726},
    {EContactCode::Subtract,612,60003,60000,0},
    {EContactCode::Subtract,613,60004,60001,0},
    {EContactCode::Subtract,614,60005,60002,0},
    {EContactCode::Multiply,618,613,608,0},
    {EContactCode::Multiply,619,614,607,0},
    {EContactCode::Subtract,615,618,619,0},
    {EContactCode::Multiply,620,614,606,0},
    {EContactCode::Multiply,621,612,608,0},
    {EContactCode::Subtract,616,620,621,0},
    {EContactCode::Multiply,622,612,607,0},
    {EContactCode::Multiply,623,613,606,0},
    {EContactCode::Subtract,617,622,623,0},
    {EContactCode::Nonzero,0,615,0,5782},
    {EContactCode::Nonzero,0,616,0,5782},
    {EContactCode::Nonzero,0,617,0,5782},
    {EContactCode::Zero,0,612,0,5713},
    {EContactCode::Multiply,624,612,24,0},
    {EContactCode::Subtract,625,624,606,0},
    {EContactCode::OutsideEdge,24,612,606,5782},
    {EContactCode::OutsideEdge,24,612,625,5782},
    {EContactCode::Jump,0,0,0,5726},
    {EContactCode::Zero,0,613,0,5719},
    {EContactCode::Multiply,626,613,24,0},
    {EContactCode::Subtract,627,626,607,0},
    {EContactCode::OutsideEdge,24,613,607,5782},
    {EContactCode::OutsideEdge,24,613,627,5782},
    {EContactCode::Jump,0,0,0,5726},
    {EContactCode::Zero,0,614,0,5725},
    {EContactCode::Multiply,628,614,24,0},
    {EContactCode::Subtract,629,628,608,0},
    {EContactCode::OutsideEdge,24,614,608,5782},
    {EContactCode::OutsideEdge,24,614,629,5782},
    {EContactCode::Jump,0,0,0,5726},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Subtract,630,0,15,0},
    {EContactCode::Subtract,631,0,9,0},
    {EContactCode::SameStrictSign,0,630,631,5781},
    {EContactCode::Subtract,632,1,16,0},
    {EContactCode::Subtract,633,1,10,0},
    {EContactCode::SameStrictSign,0,632,633,5781},
    {EContactCode::Subtract,634,2,17,0},
    {EContactCode::Subtract,635,2,11,0},
    {EContactCode::SameStrictSign,0,634,635,5781},
    {EContactCode::SharedZero,0,0,0,5782},
    {EContactCode::Multiply,639,60000,24,0},
    {EContactCode::Subtract,636,0,639,0},
    {EContactCode::Multiply,640,60001,24,0},
    {EContactCode::Subtract,637,1,640,0},
    {EContactCode::Multiply,641,60002,24,0},
    {EContactCode::Subtract,638,2,641,0},
    {EContactCode::SharedTwo,0,0,0,5747},
    {EContactCode::Nonzero,0,636,0,5782},
    {EContactCode::Nonzero,0,637,0,5782},
    {EContactCode::Nonzero,0,638,0,5782},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Subtract,642,60003,60000,0},
    {EContactCode::Subtract,643,60004,60001,0},
    {EContactCode::Subtract,644,60005,60002,0},
    {EContactCode::Multiply,648,643,638,0},
    {EContactCode::Multiply,649,644,637,0},
    {EContactCode::Subtract,645,648,649,0},
    {EContactCode::Multiply,650,644,636,0},
    {EContactCode::Multiply,651,642,638,0},
    {EContactCode::Subtract,646,650,651,0},
    {EContactCode::Multiply,652,642,637,0},
    {EContactCode::Multiply,653,643,636,0},
    {EContactCode::Subtract,647,652,653,0},
    {EContactCode::Nonzero,0,645,0,5782},
    {EContactCode::Nonzero,0,646,0,5782},
    {EContactCode::Nonzero,0,647,0,5782},
    {EContactCode::Zero,0,642,0,5768},
    {EContactCode::Multiply,654,642,24,0},
    {EContactCode::Subtract,655,654,636,0},
    {EContactCode::OutsideEdge,24,642,636,5782},
    {EContactCode::OutsideEdge,24,642,655,5782},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Zero,0,643,0,5774},
    {EContactCode::Multiply,656,643,24,0},
    {EContactCode::Subtract,657,656,637,0},
    {EContactCode::OutsideEdge,24,643,637,5782},
    {EContactCode::OutsideEdge,24,643,657,5782},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Zero,0,644,0,5780},
    {EContactCode::Multiply,658,644,24,0},
    {EContactCode::Subtract,659,658,638,0},
    {EContactCode::OutsideEdge,24,644,638,5782},
    {EContactCode::OutsideEdge,24,644,659,5782},
    {EContactCode::Jump,0,0,0,5781},
    {EContactCode::Jump,0,0,0,5783},
    {EContactCode::Accept,0,0,0,0},
    {EContactCode::RejectContact,0,0,0,0},
    {EContactCode::RejectDegenerate,0,0,0,0},
};
}

void FSourceJob::PumpDiagnosticExactProbe()
{
    auto& D = DiagnosticProducer;
    const int32 K = D.ExactProbeStep;
    if (K < 8)
    {
        const auto& I = ContactProgram[D.ExactProbePC-7+K];
        D.ExactProbeWords[K][0] = uint16(I.Code);
        D.ExactProbeWords[K][1] = I.D; D.ExactProbeWords[K][2] = I.A; D.ExactProbeWords[K][3] = I.B;
        ++D.ExactProbeStep; return;
    }
    // Recognize only the actual canonical normal dot (original point - plane anchor).
    // No slot-only identity inference: every producer operand in this eight-op pattern agrees.
    const auto& W = D.ExactProbeWords;
    const uint16 Sub = uint16(EContactCode::Subtract), Mul = uint16(EContactCode::Multiply), Add = uint16(EContactCode::Add);
    const int32 Plane = W[3][2] == 18 ? 0 : W[3][2] == 21 ? 1 : -1;
    const int32 Point = W[0][2], Anchor = W[0][3];
    const bool Match = Plane >= 0 && Point%3 == 0 && Point >= (Plane ? 0 : 9) && Point < (Plane ? 9 : 18) &&
        Anchor == (Plane ? 9 : 0) &&
        W[0][0] == Sub && W[1][0] == Sub && W[2][0] == Sub &&
        W[1][2] == Point+1 && W[2][2] == Point+2 && W[1][3] == Anchor+1 && W[2][3] == Anchor+2 &&
        W[3][0] == Mul && W[4][0] == Mul && W[6][0] == Mul &&
        W[3][3] == W[0][1] && W[4][3] == W[1][1] && W[6][3] == W[2][1] &&
        W[4][2] == W[3][2]+1 && W[6][2] == W[3][2]+2 &&
        W[5][0] == Add && W[5][2] == W[3][1] && W[5][3] == W[4][1] &&
        W[7][0] == Add && W[7][2] == W[5][1] && W[7][3] == W[6][1];
    D.Continuation = 0;
    if (!Match) { return; }
    const int32 Local = (Point%9)/3;
    if (Local == D.SharedLocal[Plane ? 0 : 1]) { return; }
    D.ObservationPlane = Plane; D.ObservationLocal = Local;
    D.ObservationPC = D.ExactProbePC; D.ObservationSlot = W[7][1];
    D.ObservationSign = IntersectionCursor->Sign(D.ObservationSlot);
    D.Continuation = 13;
}

int32 FSourceJob::ResolveContactSlot(uint16 Operand) const
{
    if (Operand >= 60000) { return SharedBase[(Operand-60000)/3] + (Operand-60000)%3; }
    if (Operand >= 40000) { return Operand-40000 + (NormalAxis[ContactAxis]+2)%3; }
    if (Operand >= 20000) { return Operand-20000 + (NormalAxis[ContactAxis]+1)%3; }
    return Operand;
}
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559 && std::numeric_limits<float>::digits==24 && std::numeric_limits<float>::max_exponent==128,"pair filter requires IEEE binary32");
void FSourceJob::PumpPairFilterRecord()
{
    const FSourceTriangle& A = WorkTriangles[IntersectionPair.Triangle];
    const FSourceTriangle& B = WorkTriangles[IntersectionPair.OtherTriangle];
    const uint32 IDs[6] = {A.A,A.B,A.C,B.A,B.B,B.C};
    if (PairFilterStep < 18)
    {
        const int32 K = PairFilterStep++;
        uint32 Bits = 0;
        FMemory::Memcpy(&Bits,&WorldVertices[IDs[K/3]][K%3],sizeof(Bits));
        const int32 E = int32((Bits >> 23) & 255);
        if (E == 255)
        {
            ObserveDiagnosticShared1Nonfinite();
            PairFilterStep = 36; PairFilterPC = -2;
        }
        else { PairFilterExponent = FMath::Max(PairFilterExponent,E ? E-127 : -126); }
        return;
    }
    if (PairFilterStep < 36)
    {
        const int32 K = PairFilterStep++ - 18;
        uint32 Bits = 0;
        FMemory::Memcpy(&Bits,&WorldVertices[IDs[K/3]][K%3],sizeof(Bits));
        const int32 E = int32((Bits >> 23) & 255);
        const uint32 M = (Bits & 0x7fffff) | (E ? 0x800000 : 0);
        const int32 Shift = (E ? E-150 : -149) - (PairFilterExponent-17);
        int64 LLocal = 0, H = 0;
        if (Shift >= 0) { LLocal = H = int64(M) << Shift; }
        else if (-Shift >= 24) { H = M ? 1 : 0; }
        else
        {
            const int32 RLocal = -Shift;
            LLocal = M >> RLocal; H = LLocal + ((M & ((uint32(1) << RLocal)-1)) ? 1 : 0);
        }
        PairCoordinates[K] = (Bits >> 31) ? FPairInterval{-H,-LLocal} : FPairInterval{LLocal,H};
        return;
    }
    if (PairFilterPC == -2)
    {
        ++CountersValue.PairFilterFallbacks;
        if (SharedCount == 1) { ++CountersValue.Shared1Fallbacks; }
        ContactPC = -18; ContactState = EContactState::Refining;
        return;
    }
    if (PairSeparatingPC >= 0)
    {
        if (PairSeparatingPC == 0)
        {
            const int32 SharedA = SharedBase[0]/3;
            const uint32 SharedID = IDs[SharedA];
            const int32 SharedB = IDs[3] == SharedID ? 0 : IDs[4] == SharedID ? 1 : 2;
            if (bForcePairVM || SharedCount != 1 ||
                TriangleShell[IntersectionPair.Triangle] != TriangleShell[IntersectionPair.OtherTriangle] ||
                IDs[3+SharedB] != SharedID ||
                IDs[0] == IDs[1] || IDs[0] == IDs[2] || IDs[1] == IDs[2] ||
                IDs[3] == IDs[4] || IDs[3] == IDs[5] || IDs[4] == IDs[5])
            { PairSeparatingPC = -1; return; }
            PairSeparatingPoints[0] = ((SharedA+1)%3)*3;
            PairSeparatingPoints[1] = ((SharedA+2)%3)*3;
            PairSeparatingPoints[2] = 9+((SharedB+1)%3)*3;
            PairSeparatingPoints[3] = 9+((SharedB+2)%3)*3;
            ++PairSeparatingPC; return;
        }
        if (PairSeparatingPC <= 12)
        {
            const int32 K = PairSeparatingPC++ - 1;
            const FPairInterval X = PairCoordinates[PairSeparatingPoints[K/3]+K%3];
            const FPairInterval S = PairCoordinates[SharedBase[0]+K%3];
            PairSeparatingScratch[K] = {X.Lo-S.Hi,X.Hi-S.Lo};
            return;
        }
        if (PairSeparatingPC <= 21)
        {
            const int32 K = PairSeparatingPC++ - 13, Axis = K/3, Op = K%3;
            if (Op < 2)
            {
                const int32 Base = Op*6;
                const FPairInterval X = PairSeparatingScratch[Base+Axis];
                const FPairInterval Y = PairSeparatingScratch[Base+3+Axis];
                PairSeparatingScratch[Op ? 12+Axis : 15] = {X.Lo+Y.Lo,X.Hi+Y.Hi};
            }
            else
            {
                const FPairInterval X = PairSeparatingScratch[15], Y = PairSeparatingScratch[12+Axis];
                PairSeparatingScratch[12+Axis] = {X.Lo-Y.Hi,X.Hi-Y.Lo};
            }
            return;
        }
        const int32 K = PairSeparatingPC++ - 22, Vertex = K/6, Op = K%6;
        if (Op == 0 || Op == 1 || Op == 3)
        {
            const int32 Axis = Op == 3 ? 2 : Op;
            const FPairInterval X = PairSeparatingScratch[12+Axis];
            const FPairInterval Y = PairSeparatingScratch[Vertex*3+Axis];
            const int64 P0 = X.Lo*Y.Lo, P1 = X.Lo*Y.Hi, P2 = X.Hi*Y.Lo, P3 = X.Hi*Y.Hi;
            PairSeparatingScratch[Op ? 15 : 16] = {
                FMath::Min(FMath::Min(P0,P1),FMath::Min(P2,P3)),
                FMath::Max(FMath::Max(P0,P1),FMath::Max(P2,P3))};
            return;
        }
        if (Op == 2 || Op == 4)
        {
            const FPairInterval X = PairSeparatingScratch[16], Y = PairSeparatingScratch[15];
            PairSeparatingScratch[16] = {X.Lo+Y.Lo,X.Hi+Y.Hi};
            return;
        }
        const FPairInterval D = PairSeparatingScratch[16];
        const int32 Sign = D.Lo > 0 ? 1 : D.Hi < 0 ? -1 : 0;
        if (Vertex == 0) { PairSeparatingSign = Sign; }
        if (!Sign || Sign != (Vertex < 2 ? PairSeparatingSign : -PairSeparatingSign))
        { PairSeparatingPC = -1; return; }
        if (Vertex == 3)
        {
            PairSeparatingPC = -1;
            ++CountersValue.CertifiedPairFilters; ++CountersValue.Shared1Accepts;
            ContactState = EContactState::Completed; bIntersectionCandidatePending = false;
        }
        return;
    }
    if (PairFilterPC == -1)
    {
        if (SharedCount == 2)
        {
            PairFilterPoints[0] = SharedBase[0]; PairFilterPoints[1] = SharedBase[1];
            const int32 ThirdA = 3 - SharedBase[0]/3 - SharedBase[1]/3; int32 ThirdB = 0;

            ThirdB = IDs[3] != IDs[SharedBase[0]/3] && IDs[3] != IDs[SharedBase[1]/3] ? 0 : IDs[4] != IDs[SharedBase[0]/3] && IDs[4] != IDs[SharedBase[1]/3] ? 1 : 2;
            PairFilterPoints[2] = ThirdA*3; PairFilterPoints[3] = 9+ThirdB*3;
        }
        else
        {
            const int32 Base = PairFilterPlane ? 9 : 0;
            PairFilterPoints[0] = Base; PairFilterPoints[1] = Base+3; PairFilterPoints[2] = Base+6;
            PairFilterPoints[3] = (PairFilterPlane ? 0 : 9) + PairFilterVertex*3;
        }
        PairFilterPC = 0;
        return;
    }
    if (PairFilterPC < 23)
    {
        if (PairFilterPC < 9)
        {
            const int32 K = PairFilterPC++;
            const FPairInterval X = PairCoordinates[PairFilterPoints[1+K/3]+K%3];
            const FPairInterval Y = PairCoordinates[PairFilterPoints[0]+K%3];
            PairScratch[K] = {X.Lo-Y.Hi,X.Hi-Y.Lo};
            return;
        }
        static const uint8 Ops[14][4] = {
            {1,9,1,5},{1,10,2,4},{0,9,9,10},
            {1,10,2,3},{1,11,0,5},{0,10,10,11},
            {1,11,0,4},{1,12,1,3},{0,11,11,12},
            {1,0,9,6},{1,1,10,7},{1,2,11,8},
            {2,12,0,1},{2,12,12,2}};
        const uint8* O = Ops[PairFilterPC++-9];
        const FPairInterval X = PairScratch[O[2]], Y = PairScratch[O[3]];
        FPairInterval Z;
        if (O[0] == 0) { Z = {X.Lo-Y.Hi,X.Hi-Y.Lo}; }
        else if (O[0] == 2) { Z = {X.Lo+Y.Lo,X.Hi+Y.Hi}; }
        else
        {
            const int64 P0 = X.Lo*Y.Lo, P1 = X.Lo*Y.Hi, P2 = X.Hi*Y.Lo, P3 = X.Hi*Y.Hi;
            Z = {FMath::Min(FMath::Min(P0,P1),FMath::Min(P2,P3)),
                 FMath::Max(FMath::Max(P0,P1),FMath::Max(P2,P3))};
        }
        PairScratch[O[1]] = Z;
        return;
    }
    const FPairInterval D = PairScratch[12];
    const int32 Sign = D.Lo > 0 ? 1 : D.Hi < 0 ? -1 : 0;
    auto& Observation = DiagnosticProducer;
    if (!DiagnosticOwner.IsEmpty() && Observation.bEligible && Observation.bIdentityReady && !Observation.bSignMismatch &&
        PairFilterVertex != Observation.SharedLocal[PairFilterPlane ? 0 : 1])
    {
        Observation.ObservationPlane = PairFilterPlane; Observation.ObservationLocal = PairFilterVertex;
        Observation.ObservationPC = PairFilterPC; Observation.ObservationSlot = INDEX_NONE;
        Observation.ObservationSign = Sign;
        Observation.ObservationDigit = Sign > 0 ? 1 : Sign < 0 ? 2 : D.Lo == 0 && D.Hi == 0 ? 3 : 4;
        Observation.Continuation = 11;
    }
    bool Accept = SharedCount == 2 && Sign != 0;
    if (SharedCount != 2)
    {
        const int32 OppositeBase = PairFilterPlane ? 0 : 3;
        const bool SharedVertex = SharedCount == 1 &&
            IDs[OppositeBase + PairFilterVertex] == IDs[SharedBase[0]/3];
        if (SharedVertex) { ++CountersValue.Shared1AggregationElisions; }
        if (!SharedVertex)
        {
            if (Sign) { PairNonzeroMask |= 1 << PairFilterPlane; }
            if (!Sign || (PairFilterSign && PairFilterSign != Sign)) { PairFilterSign = 2; }
            else if (!PairFilterSign) { PairFilterSign = Sign; }
        }
        if (++PairFilterVertex == 3)
        {
            if (PairFilterSign == 1 || PairFilterSign == -1) { PairSeparatedMask |= 1 << PairFilterPlane; }
            if (PairFilterPlane == 0)
            { PairFilterPlane = 1; PairFilterVertex = PairFilterSign = 0; PairFilterPC = -1; }
            else
            {
                Accept = ((PairSeparatedMask & 1) && (PairNonzeroMask & 2)) ||
                    ((PairSeparatedMask & 2) && (PairNonzeroMask & 1));
                PairFilterPC = -2;
            }
        }
        else { PairFilterPC = -1; }
    }
    else if (!Accept) { PairFilterPC = -2; }
    if (Accept)
    {
        ++CountersValue.CertifiedPairFilters;
        if (SharedCount == 1) { ++CountersValue.Shared1Accepts; }
        ContactState = EContactState::Completed; bIntersectionCandidatePending = false;
    }
}

FResult FSourceJob::PumpContactRecord()
{
    if (ContactState == EContactState::Pending)
    {
        const FSourceTriangle& A = WorkTriangles[IntersectionPair.Triangle];
        const FSourceTriangle& B = WorkTriangles[IntersectionPair.OtherTriangle];
        const uint32 IA[3] = {A.A,A.B,A.C}, IB[3] = {B.A,B.B,B.C};
        if (SharedScan < 9)
        {
            const int32 I = SharedScan/3, J = SharedScan%3;
            if (TriangleShell[IntersectionPair.Triangle] == TriangleShell[IntersectionPair.OtherTriangle] && IA[I] == IB[J])
            {
                if (SharedCount == 2)
                {
                    ObserveDiagnosticCounter(DiagnosticProducer.DuplicateRejects);
                    if (!DiagnosticOwner.IsEmpty()) { DiagnosticProducer.bScanPending = false; DiagnosticProducer.Disposition = 5; }
                    return {EError::SelfIntersection,TEXT("duplicate canonical face")};
                }
                SharedBase[SharedCount++] = I*3;
            }
            ++SharedScan;
        }
        else
        {
            if (IA[0] >= uint32(WorldVertices.Num()) || IA[1] >= uint32(WorldVertices.Num()) || IA[2] >= uint32(WorldVertices.Num()) || IB[0] >= uint32(WorldVertices.Num()) || IB[1] >= uint32(WorldVertices.Num()) || IB[2] >= uint32(WorldVertices.Num()))
            {
                ObserveDiagnosticCounter(DiagnosticProducer.InvalidIndexRejects);
                if (!DiagnosticOwner.IsEmpty()) { DiagnosticProducer.bScanPending = false; DiagnosticProducer.Disposition = 6; }
                return {EError::InvalidIndex,TEXT("filter canonical vertex")};
            }
            ObserveDiagnosticCounter(DiagnosticProducer.Shared[SharedCount]);
            if (!DiagnosticOwner.IsEmpty() && !DiagnosticProducer.bSignMismatch)
            {
                DiagnosticProducer.bScanPending = false;
                DiagnosticProducer.bActivePair = true;
                DiagnosticProducer.Disposition = 4;
                auto& D = DiagnosticProducer;
                D.bEligible = SharedCount == 1 && !D.bSignMismatch &&
                    TriangleShell[IntersectionPair.Triangle] == TriangleShell[IntersectionPair.OtherTriangle];
                if (D.bEligible)
                {
                    D.SharedLocal[0] = uint8(SharedBase[0]/3);
                    D.Field = 0; D.Continuation = 10;
                }
            }
            if (SharedCount == 1)
            {
                ObserveDiagnosticCounter(bForcePairVM ? DiagnosticProducer.Shared1ForcedEntries : DiagnosticProducer.Shared1NaturalEntries);
            }
            PairFilterStep = 0; PairFilterExponent = -126; PairFilterPC = bForcePairVM ? -2 : -1;
            PairFilterPlane = PairFilterVertex = PairFilterSign = 0;
            PairSeparatedMask = PairNonzeroMask = 0;
            PairSeparatingPC = SharedCount == 1 && !bForcePairVM ? 0 : -1;
            PairSeparatingSign = 0;
            if (bForcePairVM) { PairFilterStep = 36; }
            if (SharedCount == 1) { ++CountersValue.Shared1Pairs; }
            ContactState = EContactState::Filtering;
        }
        return {};
    }
    if (ContactState == EContactState::Filtering)
    {
        ++CountersValue.PairFilterWork;
        if (SharedCount == 1) { ++CountersValue.Shared1FilterWork; }
        PumpPairFilterRecord(); return {};
    }
    ++CountersValue.PairVMWork;
    if (SharedCount == 1) { ++CountersValue.Shared1VMWork; }
    if (bContactArithmeticActive)
    {
        if (IntersectionCursor->IsComplete())
        {
            bContactArithmeticActive = false;
            auto& D = DiagnosticProducer;
            if (!DiagnosticOwner.IsEmpty() && D.bEligible && D.bIdentityReady && !D.bSignMismatch &&
                ContactPC >= 7 && ContactProgram[ContactPC].Code == EContactCode::Add)
            { D.ExactProbePC = ContactPC; D.ExactProbeStep = 0; D.Continuation = 12; }
            ++ContactPC; return {};
        }
        return {EError::InvalidState,TEXT("contact arithmetic not drained")};
    }
    if (ContactPC < 0)
    {
        const int32 Component = ContactPC+18, Side = Component/9, Vertex = (Component%9)/3;
        const FSourceTriangle& T = WorkTriangles[Side ? IntersectionPair.OtherTriangle : IntersectionPair.Triangle];
        const uint32 IDs[3] = {T.A,T.B,T.C};
        if (IDs[Vertex] >= uint32(WorldVertices.Num()))
        {
            ObserveDiagnosticCounter(DiagnosticProducer.InvalidIndexRejects);
            return {EError::InvalidIndex,TEXT("contact canonical vertex")};
        }
        const FResult RLocal = IntersectionCursor->Start(EExactOp::Decode,Component,0,1,WorldVertices[IDs[Vertex]][Component%3]);
        if (RLocal.Error == EError::None) { bContactArithmeticActive = true; }
        return RLocal;
    }
    if (ContactPC >= UE_ARRAY_COUNT(ContactProgram)) { return {EError::Capacity,TEXT("contact program bounds")}; }
    const FContactInstruction& I = ContactProgram[ContactPC];
    if (I.Code <= EContactCode::Unit)
    {
        const FResult RLocal = IntersectionCursor->Start(static_cast<EExactOp>(I.Code),I.D,ResolveContactSlot(I.A),ResolveContactSlot(I.B));
        if (RLocal.Error == EError::None) { bContactArithmeticActive = true; }
        return RLocal;
    }
    const int32 SA = IntersectionCursor->Sign(ResolveContactSlot(I.A));
    const int32 SB = IntersectionCursor->Sign(ResolveContactSlot(I.B));
    bool Branch = false;
    switch (I.Code)
    {
    case EContactCode::Projection: ContactAxis = I.D; break;
    case EContactCode::NormalAxis:
        NormalAxis[I.D] = INDEX_NONE;
        for (int32 K=0; K<3; ++K) { if (IntersectionCursor->Sign(I.A+K)) { NormalAxis[I.D] = K; } }
        if (NormalAxis[I.D] == INDEX_NONE) { return {EError::Degenerate,TEXT("exact zero-area triangle")}; }
        if (!DiagnosticOwner.IsEmpty() && DiagnosticProducer.bEligible && DiagnosticProducer.bIdentityReady && !DiagnosticProducer.bSignMismatch)
        {
            DiagnosticProducer.PendingNormalAxis = I.D;
            DiagnosticProducer.PendingNormalPC = ContactPC;
            DiagnosticProducer.Continuation = 9;
        }
        break;
    case EContactCode::FlagTrue: bContactInside = true; break;
    case EContactCode::FlagFalse: bContactInside = false; break;
    case EContactCode::FlagNot: Branch = !bContactInside; break;
    case EContactCode::Jump: Branch = true; break;
    case EContactCode::SharedZero: Branch = SharedCount == 0; break;
    case EContactCode::SharedTwo: Branch = SharedCount == 2; break;
    case EContactCode::Zero: Branch = SA == 0; break;
    case EContactCode::Nonzero: Branch = SA != 0; break;
    case EContactCode::ZeroReject: Branch = SA == 0; break;
    case EContactCode::SameStrictSign: Branch = SA*SB > 0; break;
    case EContactCode::BothZero: Branch = SA == 0 && SB == 0; break;
    case EContactCode::InsideNegative: Branch = SA*SB*IntersectionCursor->Sign(I.D) < 0; break;
    case EContactCode::OutsideEdge: Branch = SA*SB*IntersectionCursor->Sign(I.D) < 0; break;
    case EContactCode::Accept: ContactState = EContactState::Completed; bIntersectionCandidatePending = false; return {};
    case EContactCode::RejectContact: return {EError::SelfIntersection,TEXT("contact exceeds canonical shared simplex")};
    case EContactCode::RejectDegenerate: return {EError::Degenerate,TEXT("exact degenerate projected contact")};
    default: return {EError::InvalidState,TEXT("contact instruction")};
    }
    ContactPC = Branch ? I.Target : ContactPC+1;
    return {};
}

FResult FSourceJob::BeginIntersectionCertification(int64 MaxWork, int64 QueryWork)
{
    if (!DiagnosticRequest.Generation) { return BeginIntersectionSemantic(MaxWork,QueryWork,true); }
    if (OwnerThread != FPlatformTLS::GetCurrentThreadId() || Stage != EStage::BvhReady ||
        DiagnosticAdmissionState != EDiagnosticAdmission::None)
    { return {EError::InvalidState,TEXT("diagnostic admission busy or invalid stage")}; }
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests || QueryWork <= 0 || QueryWork > MaxTriangleTests)
    { return Fail(EError::Capacity,TEXT("intersection certification limits")); }
    if (DiagnosticRequest.Ledger == EDiagnosticLedger::None ||
        (DiagnosticRequest.Ledger == EDiagnosticLedger::Wrapper && !bDiagnosticWrapperAllowance))
    { return Fail(EError::InvalidState,TEXT("missing diagnostic ledger allowance")); }
    bDiagnosticWrapperAllowance = false; // Wrapper arming is its transition, not an admission debit.
    CountersValue.IntersectionCandidates = CountersValue.IntersectionWork = 0;
    CountersValue.CertifiedPairFilters = CountersValue.PairFilterFallbacks = 0;
    CountersValue.PairFilterWork = CountersValue.PairVMWork = CountersValue.PairVMExactWork = 0;
    CountersValue.Shared1Pairs = CountersValue.Shared1Accepts = CountersValue.Shared1Fallbacks = 0;
    CountersValue.Shared1AggregationElisions = CountersValue.Shared1FilterWork = CountersValue.Shared1VMWork = 0;
    DiagnosticProducer = {};
    DiagnosticWork = 0; IntersectionLimit = DiagnosticRequestedLimit = MaxWork;
    DiagnosticRequestedQueryLimit = QueryWork; DiagnosticSemanticSetup = 0; IntersectionFaultAfter = -1;
    DiagnosticAdmissionState = EDiagnosticAdmission::Admitting;
    if (!DiagnosticVm.Begin(Budget.ToSharedRef(),DiagnosticRequest.Generation))
    { return Fail(EError::InvalidState,TEXT("diagnostic VM begin")); }
    return {};
}
FResult FSourceJob::BeginIntersectionSemantic(int64 MaxWork, int64 QueryWork, bool ResetLedger)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    if (Stage != EStage::BvhReady) { return {EError::InvalidState,TEXT("certification requires BvhReady")}; }
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests || QueryWork <= 0 || QueryWork > MaxTriangleTests)
    { return Fail(EError::Capacity,TEXT("intersection certification limits")); }
    if (!ReserveArray(sizeof(FExactCursor),IntersectionCharge)) { return Fail(EError::Budget,TEXT("intersection cursor reservation")); }
    IntersectionCursor = MakeUnique<FExactCursor>();
    const FResult Arena = IntersectionCursor->Begin(Budget.ToSharedRef(),ContactSlots);
    if (Arena.Error != EError::None) { return Fail(Arena.Error,TEXT("intersection owned arena")); }
    IntersectionPair = {}; bIntersectionCandidatePending = false; IntersectionLimit = MaxWork;
    ContactState = EContactState::Completed; ContactPC = SharedCount = SharedScan = ContactAxis = 0;
    SharedBase[0] = SharedBase[1] = 0; NormalAxis[0] = NormalAxis[1] = INDEX_NONE;
    bContactArithmeticActive = bContactInside = false; IntersectionFaultAfter = -1;
    if (ResetLedger) { CountersValue.IntersectionCandidates = CountersValue.IntersectionWork = 0; }
    if (ResetLedger) { CountersValue.CertifiedPairFilters = CountersValue.PairFilterFallbacks = 0; } bForcePairVM = false;
    if (ResetLedger) { CountersValue.PairFilterWork = CountersValue.PairVMWork = CountersValue.PairVMExactWork = 0; }
    if (ResetLedger) { CountersValue.Shared1Pairs = CountersValue.Shared1Accepts = CountersValue.Shared1Fallbacks = 0; }
    if (ResetLedger) { CountersValue.Shared1AggregationElisions = CountersValue.Shared1FilterWork = CountersValue.Shared1VMWork = 0; }
    const FResult RLocal = BeginNodePairQuery(QueryWork);
    if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("intersection query begin failed")); }
    IntersectionSetupRemaining = 3; Stage = EStage::CertifyingIntersections; return {};
}
FResult FSourceJob::PumpIntersectionCertification()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (CountersValue.IntersectionWork >= IntersectionLimit)
        { return Fail(EError::WorkLimit,TEXT("intersection certification work ceiling")); }
        if (IntersectionFaultAfter == 0) { return Fail(EError::Fault,TEXT("intersection counted record fault")); }
        if (DiagnosticProducer.Continuation)
        {
            if (!PumpDiagnosticPairRecord()) { return Failure; }
            continue;
        }
        if (DiagnosticProducer.bTerminalDeferred)
        { ObserveDiagnosticPairTerminal(DiagnosticProducer.TerminalError); continue; }
        if (DiagnosticProducer.bPairTerminal && DiagnosticProducer.TerminalError != EError::None)
        { return Fail(DiagnosticProducer.TerminalError,TEXT("exact contact program rejected")); }
        if (!IntersectionCursor || !Query) { return Fail(EError::InvalidState,TEXT("intersection cursor missing; done is not success")); }
        const int32 Allowance = int32(FMath::Min<int64>(ActivePumpLimit-CountersValue.PumpUnits,
            IntersectionLimit-CountersValue.IntersectionWork));
        if (IntersectionSetupRemaining > 0)
        {
            --IntersectionSetupRemaining; Consume(1); ++CountersValue.IntersectionWork;
            if (IntersectionFaultAfter > 0) { --IntersectionFaultAfter; }
            continue;
        }
        if (!IntersectionCursor->IsInitialized())
        {
            int32 Used = 0;
            const int32 Chunk = IntersectionFaultAfter < 0 ? Allowance : int32(FMath::Min<int64>(Allowance,IntersectionFaultAfter));
            const FResult RLocal = IntersectionCursor->Pump(Chunk,Used);
            Consume(Used); CountersValue.IntersectionWork += Used;
            // Arena initialization is setup; active exact arithmetic belongs to the VM.
            if (bContactArithmeticActive)
            {
                CountersValue.PairVMExactWork += Used; CountersValue.PairVMWork += Used;
                if (SharedCount == 1) { CountersValue.Shared1VMWork += Used; }
            }
            if (IntersectionFaultAfter > 0) { IntersectionFaultAfter -= Used; }
            if (RLocal.Error != EError::None)
            {
                // Distinguish nonfinite decode from other NonFinite arithmetic failures.
                if (Used > 0 && bContactArithmeticActive && ContactPC >= -18 && ContactPC < 0 && RLocal.Error == EError::NonFinite)
                {
                    const int32 Component = ContactPC+18;
                    const FSourceTriangle& T = WorkTriangles[Component/9 ? IntersectionPair.OtherTriangle : IntersectionPair.Triangle];
                    const uint32 IDs[3] = {T.A,T.B,T.C};
                    uint32 Bits = 0;
                    FMemory::Memcpy(&Bits,&WorldVertices[IDs[(Component%9)/3]][Component%3],sizeof(Bits));
                    if (((Bits >> 23) & 255) == 255) { ObserveDiagnosticShared1Nonfinite(); }
                }
                if (Used > 0 && RLocal.Error != EError::WorkLimit && RLocal.Error != EError::Fault)
                {
                    ObserveDiagnosticPairTerminal(RLocal.Error);
                    if (DiagnosticProducer.Continuation) { continue; }
                }
                return Fail(RLocal.Error,TEXT("intersection arithmetic record"));
            }
            continue;
        }
        if (bIntersectionCandidatePending)
        {
            Consume(1); ++CountersValue.IntersectionWork;
            if (IntersectionFaultAfter > 0) { --IntersectionFaultAfter; }
            if (ContactState == EContactState::Completed)
            {
                ++CountersValue.TriangleTests;
                const int32 A = IntersectionPair.Triangle, B = IntersectionPair.OtherTriangle;
                if (!WorkTriangles.IsValidIndex(A) || !WorkTriangles.IsValidIndex(B) || !PrimitiveBounds.IsValidIndex(A) || !PrimitiveBounds.IsValidIndex(B))
                {
                    ObserveDiagnosticCounter(DiagnosticProducer.InvalidIndexRejects);
                    if (!DiagnosticOwner.IsEmpty()) { DiagnosticProducer.bScanPending = false; DiagnosticProducer.Disposition = 6; }
                    return Fail(EError::InvalidIndex,TEXT("contact candidate index"));
                }
                if (!PrimitiveBounds[A].Intersect(PrimitiveBounds[B]))
                {
                    ObserveDiagnosticCounter(DiagnosticProducer.AabbRejected);
                    if (!DiagnosticOwner.IsEmpty()) { DiagnosticProducer.bScanPending = false; DiagnosticProducer.Disposition = 2; }
                    bIntersectionCandidatePending = false; continue;
                }
                SharedCount = SharedScan = 0; SharedBase[0] = SharedBase[1] = 0;
                bContactArithmeticActive = bContactInside = false; ContactState = EContactState::Pending;
                if (!DiagnosticOwner.IsEmpty()) { DiagnosticProducer.Disposition = 3; }
                continue;
            }
            const FResult RLocal = PumpContactRecord();
            if (RLocal.Error != EError::None)
            {
                ObserveDiagnosticPairTerminal(RLocal.Error);
                if (DiagnosticProducer.Continuation) { continue; }
                return Fail(RLocal.Error,TEXT("exact contact program rejected"));
            }
            if (!bIntersectionCandidatePending && ContactState == EContactState::Completed)
            { ObserveDiagnosticPairTerminal(); return {}; }
        }
        else if (Query->Done)
        {
            Consume(1); ++CountersValue.IntersectionWork;
            if (IntersectionFaultAfter > 0) { --IntersectionFaultAfter; }
            if (ContactState != EContactState::Completed || bContactArithmeticActive)
            { return Fail(EError::InvalidState,TEXT("query terminal with unfinished contact")); }
            SealIntersectionDiagnostic(0,1);
            TopologyValue.bGeometryIntersectionVerified = true; Stage = EStage::IntersectionCertified;
            IntersectionCursor.Reset(); IntersectionCharge.Reset(); CancelQuery();
            PrimitiveBounds.Empty(); BvhTempCharge.Reset();
            return {};
        }
        else
        {
            int32 Used = 0; bool Has = false; FQueryCandidate Candidate;
            const int32 Chunk = IntersectionFaultAfter < 0 ? Allowance : int32(FMath::Min<int64>(Allowance,IntersectionFaultAfter));
            const FResult RLocal = PumpQuery(Chunk,Used,Candidate,Has);
            Consume(Used); CountersValue.IntersectionWork += Used;
            if (IntersectionFaultAfter > 0) { IntersectionFaultAfter -= Used; }
            if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("intersection query failed; done is not success")); }
            if (Has)
            {
                IntersectionPair = Candidate; bIntersectionCandidatePending = true; ++CountersValue.IntersectionCandidates;
                ObserveDiagnosticCounter(DiagnosticProducer.CandidateEntries);
                if (!DiagnosticOwner.IsEmpty() && !DiagnosticProducer.bSignMismatch)
                {
                    DiagnosticProducer.Pair = Candidate;
                    DiagnosticProducer.CandidateOrdinal = DiagnosticProducer.CandidateEntries;
                    DiagnosticProducer.bScanPending = true;
                    DiagnosticProducer.Disposition = 1;
                    DiagnosticProducer.bActivePair = DiagnosticProducer.bPairTerminal = false;
                    DiagnosticProducer.bShared1Nonfinite = DiagnosticProducer.bFailureContext = false;
                    DiagnosticProducer.FilterStart = CountersValue.PairFilterWork;
                    DiagnosticProducer.VMStart = CountersValue.PairVMWork;
                    DiagnosticProducer.ExactStart = CountersValue.PairVMExactWork;
                    DiagnosticProducer.DiagnosticStart = DiagnosticWork;
                    DiagnosticProducer.Outcome = 255; DiagnosticProducer.TerminalPC = ~uint64(0);
                    DiagnosticProducer.TerminalError = EError::None;
                    DiagnosticProducer.NormalSuccessMask = 0;
                    DiagnosticProducer.PendingNormalAxis = DiagnosticProducer.PendingNormalPC = INDEX_NONE;
                    DiagnosticProducer.bEligible = DiagnosticProducer.bIdentityReady = DiagnosticProducer.bTerminalDeferred = false;
                    DiagnosticProducer.SharedLocal[0] = DiagnosticProducer.SharedLocal[1] = 255;
                    DiagnosticProducer.NonsharedLocal[0] = DiagnosticProducer.NonsharedLocal[1] =
                        DiagnosticProducer.NonsharedLocal[2] = DiagnosticProducer.NonsharedLocal[3] = 255;
                    DiagnosticProducer.IntervalSignature = DiagnosticProducer.ExactSignature = 0;
                    DiagnosticProducer.PairRepeatCount = 0;
                }
            }
        }
    }
    return {};
}

namespace
{
struct FContainmentInstruction { EExactOp Op; uint16 D, A, B; };
constexpr FContainmentInstruction ContainmentProgram[] =
{
    {EExactOp::Decode,0,0,0},
    {EExactOp::Decode,1,0,0},
    {EExactOp::Decode,2,0,0},
    {EExactOp::Decode,3,0,0},
    {EExactOp::Decode,4,0,0},
    {EExactOp::Decode,5,0,0},
    {EExactOp::Decode,6,0,0},
    {EExactOp::Decode,7,0,0},
    {EExactOp::Decode,8,0,0},
    {EExactOp::Decode,9,0,0},
    {EExactOp::Decode,10,0,0},
    {EExactOp::Decode,11,0,0},
    {EExactOp::Subtract,12,3,0},
    {EExactOp::Subtract,13,4,1},
    {EExactOp::Subtract,14,5,2},
    {EExactOp::Subtract,15,6,0},
    {EExactOp::Subtract,16,7,1},
    {EExactOp::Subtract,17,8,2},
    {EExactOp::Subtract,18,9,0},
    {EExactOp::Subtract,19,10,1},
    {EExactOp::Subtract,20,11,2},
    {EExactOp::Multiply,21,13,17},
    {EExactOp::Multiply,22,14,16},
    {EExactOp::Subtract,23,21,22},
    {EExactOp::Multiply,24,14,15},
    {EExactOp::Multiply,25,12,17},
    {EExactOp::Subtract,26,24,25},
    {EExactOp::Multiply,27,12,16},
    {EExactOp::Multiply,28,13,15},
    {EExactOp::Subtract,29,27,28},
    {EExactOp::Multiply,30,23,18},
    {EExactOp::Multiply,31,26,19},
    {EExactOp::Add,32,30,31},
    {EExactOp::Multiply,33,29,20},
    {EExactOp::Add,34,32,33},
    {EExactOp::Subtract,35,4,1},
    {EExactOp::Subtract,36,5,2},
    {EExactOp::Subtract,37,10,1},
    {EExactOp::Subtract,38,11,2},
    {EExactOp::Multiply,39,35,38},
    {EExactOp::Multiply,40,36,37},
    {EExactOp::Subtract,41,39,40},
    {EExactOp::Subtract,42,7,4},
    {EExactOp::Subtract,43,8,5},
    {EExactOp::Subtract,44,10,4},
    {EExactOp::Subtract,45,11,5},
    {EExactOp::Multiply,46,42,45},
    {EExactOp::Multiply,47,43,44},
    {EExactOp::Subtract,48,46,47},
    {EExactOp::Subtract,49,1,7},
    {EExactOp::Subtract,50,2,8},
    {EExactOp::Subtract,51,10,7},
    {EExactOp::Subtract,52,11,8},
    {EExactOp::Multiply,53,49,52},
    {EExactOp::Multiply,54,50,51},
    {EExactOp::Subtract,55,53,54},
    {EExactOp::Subtract,56,5,2},
    {EExactOp::Subtract,57,3,0},
    {EExactOp::Subtract,58,11,2},
    {EExactOp::Subtract,59,9,0},
    {EExactOp::Multiply,60,56,59},
    {EExactOp::Multiply,61,57,58},
    {EExactOp::Subtract,62,60,61},
    {EExactOp::Subtract,63,8,5},
    {EExactOp::Subtract,64,6,3},
    {EExactOp::Subtract,65,11,5},
    {EExactOp::Subtract,66,9,3},
    {EExactOp::Multiply,67,63,66},
    {EExactOp::Multiply,68,64,65},
    {EExactOp::Subtract,69,67,68},
    {EExactOp::Subtract,70,2,8},
    {EExactOp::Subtract,71,0,6},
    {EExactOp::Subtract,72,11,8},
    {EExactOp::Subtract,73,9,6},
    {EExactOp::Multiply,74,70,73},
    {EExactOp::Multiply,75,71,72},
    {EExactOp::Subtract,76,74,75},
    {EExactOp::Subtract,77,3,0},
    {EExactOp::Subtract,78,4,1},
    {EExactOp::Subtract,79,9,0},
    {EExactOp::Subtract,80,10,1},
    {EExactOp::Multiply,81,77,80},
    {EExactOp::Multiply,82,78,79},
    {EExactOp::Subtract,83,81,82},
    {EExactOp::Subtract,84,6,3},
    {EExactOp::Subtract,85,7,4},
    {EExactOp::Subtract,86,9,3},
    {EExactOp::Subtract,87,10,4},
    {EExactOp::Multiply,88,84,87},
    {EExactOp::Multiply,89,85,86},
    {EExactOp::Subtract,90,88,89},
    {EExactOp::Subtract,91,0,6},
    {EExactOp::Subtract,92,1,7},
    {EExactOp::Subtract,93,9,6},
    {EExactOp::Subtract,94,10,7},
    {EExactOp::Multiply,95,91,94},
    {EExactOp::Multiply,96,92,93},
    {EExactOp::Subtract,97,95,96},
};
constexpr int32 ContainmentProgramCount = UE_ARRAY_COUNT(ContainmentProgram);
constexpr int32 ContainmentNormalSlots[3] = {23,26,29};
constexpr int32 ContainmentEdgeSlots[9] = {41,48,55,62,69,76,83,90,97};
constexpr int32 ContainmentPlaneSlot = 34;
constexpr int32 ContainmentSumSlot = 98;
constexpr int32 ContainmentNextSumSlot = 99;
constexpr int32 ContainmentSlotCount = 100;
constexpr bool ValidateContainmentProgram()
{
    bool Assigned[ContainmentSlotCount] = {};
    for (int32 PC = 0; PC < ContainmentProgramCount; ++PC)
    {
        const FContainmentInstruction& I = ContainmentProgram[PC];
        if (I.D >= ContainmentSumSlot || I.A >= ContainmentSlotCount || I.B >= ContainmentSlotCount) { return false; }
        if (I.Op != EExactOp::Decode &&
            (!Assigned[I.A] || !Assigned[I.B] || I.D == I.A || I.D == I.B)) { return false; }
        Assigned[I.D] = true;
    }
    for (int32 Slot = 0; Slot < ContainmentSumSlot; ++Slot)
    { if (!Assigned[Slot]) { return false; } }
    return true;
}
static_assert(ContainmentProgramCount == 98 && ValidateContainmentProgram(),"containment definite assignment and nonalias");
static_assert(ContainmentSlotCount <= FExactCursor::MaxSlots,"containment arena cap");
}

FResult FSourceJob::BeginContainmentCertification(int64 MaxWork)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    if (Stage != EStage::IntersectionCertified || !TopologyValue.bClosedOriented ||
        !TopologyValue.bGeometryIntersectionVerified)
    { return {EError::InvalidState,TEXT("containment requires intersection certificate")}; }
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests)
    { return Fail(EError::Capacity,TEXT("containment ceiling")); }
    if (!ReserveArray(uint64(ShellAudits.Num()) * sizeof(FShellContainment),ContainmentCharge) ||
        !ReserveArray(sizeof(FExactCursor) + uint64(WorldVertices.Num()) * 2 * sizeof(int32) +
            2 * RuneRoomSparseVoxel::AllocationAllowance,ContainmentScratchCharge)) { return Fail(EError::Budget,TEXT("containment reservation")); }
    VertexIncidence.SetNumUninitialized(WorldVertices.Num()); VertexSeed.SetNumUninitialized(WorldVertices.Num());
    ContainmentShells.SetNumUninitialized(ShellAudits.Num());
    if (ContainmentShells.GetAllocatedSize() > ContainmentCharge.GetBytes() ||
        VertexIncidence.GetAllocatedSize() + VertexSeed.GetAllocatedSize() + sizeof(FExactCursor) > ContainmentScratchCharge.GetBytes())
    { return Fail(EError::Budget,TEXT("containment allocator capacity")); }
    ContainmentCursor = MakeUnique<FExactCursor>();
    const FResult RLocal = ContainmentCursor->Begin(Budget.ToSharedRef(),ContainmentSlotCount);
    if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("containment exact arena")); }
    ContainmentValue = {}; ContainmentLimit = MaxWork; ContainmentFaultAfter = -1;
    CountersValue.ContainmentWork = CountersValue.ContainmentTriangleTests = 0;
    ContainmentPhase = EContainmentPhase::Incidence;
    ContainmentIndex = ContainmentSide = FanVertex = FanCount = ContainmentShell = ContainmentTarget = 0;
    FanTriangle = FanPrevious = INDEX_NONE; ContainmentTriangle = ContainmentAxis = ContainmentPC = OrientationStep = 0;
    bContainmentParentProbe = bContainmentParentFound = false;
    bContainmentArithmeticActive = bContainmentPredicateReady = bContainmentParity = false;
    Stage = EStage::CertifyingContainment; return {};
}

FResult FSourceJob::PumpContainmentPredicate()
{
    if (bContainmentArithmeticActive)
    {
        if (!ContainmentCursor->IsComplete())
        {
            int32 Used = 0; const FResult RLocal = ContainmentCursor->Pump(1,Used);
            return RLocal;
        }
        bContainmentArithmeticActive = false; ++ContainmentPC; return {};
    }
    if (ContainmentPC >= ContainmentProgramCount)
    { bContainmentPredicateReady = true; return {}; }
    const FContainmentInstruction& I = ContainmentProgram[ContainmentPC];
    float Value = 0;
    if (I.Op == EExactOp::Decode)
    {
        const FSourceTriangle& T = WorkTriangles[ContainmentTriangle];
        const uint32 IDs[3] = {T.A,T.B,T.C};
        const FVector3f P = WorldVertices[WorkTriangles[ShellAudits[ContainmentShell].FirstTriangle].A];
        Value = I.D < 9 ? WorldVertices[IDs[I.D / 3]][I.D % 3] : P[I.D - 9];
    }
    const FResult RLocal = ContainmentCursor->Start(I.Op,I.D,I.A,I.B,Value);
    bContainmentArithmeticActive = RLocal.Error == EError::None; return RLocal;
}

FResult FSourceJob::PumpContainmentCertification()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (CountersValue.ContainmentWork >= ContainmentLimit)
        { return Fail(EError::WorkLimit,TEXT("containment counted ceiling")); }
        if (ContainmentFaultAfter == 0) { return Fail(EError::Fault,TEXT("containment record fault")); }
        if (!ContainmentCursor) { return Fail(EError::InvalidState,TEXT("containment cursor missing")); }
        Consume(1); ++CountersValue.ContainmentWork;
        if (ContainmentFaultAfter > 0) { --ContainmentFaultAfter; }
        if (!ContainmentCursor->IsInitialized())
        {
            int32 Used = 0; const FResult RLocal = ContainmentCursor->Pump(1,Used);
            if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("containment initialization")); }
            continue;
        }
        if (ContainmentPhase == EContainmentPhase::Incidence)
        {
            if (ContainmentIndex < WorldVertices.Num())
            { VertexIncidence[ContainmentIndex] = 0; VertexSeed[ContainmentIndex++] = INDEX_NONE; }
            else if (ContainmentSide < WorkTriangles.Num() * 3)
            {
                const int32 T = ContainmentSide / 3, Side = ContainmentSide++ % 3;
                const FSourceTriangle& F = WorkTriangles[T]; const uint32 IDs[3] = {F.A,F.B,F.C};
                const uint32 V = IDs[Side]; ++VertexIncidence[V]; VertexSeed[V] = T;
            }
            else { ContainmentPhase = EContainmentPhase::Fans; }
        }
        else if (ContainmentPhase == EContainmentPhase::Fans)
        {
            if (FanVertex == WorldVertices.Num())
            { ContainmentPhase = EContainmentPhase::Orientations; ContainmentIndex = 0; continue; }
            if (!VertexIncidence[FanVertex]) { ++FanVertex; continue; }
            if (FanTriangle == INDEX_NONE)
            { FanTriangle = VertexSeed[FanVertex]; FanPrevious = INDEX_NONE; FanCount = 0; }
            const FSourceTriangle& T = WorkTriangles[FanTriangle]; const uint32 IDs[3] = {T.A,T.B,T.C};
            int32 Next = INDEX_NONE;
            for (int32 Side = 0; Side < 3; ++Side)
            {
                if ((IDs[Side] == uint32(FanVertex) || IDs[(Side+1)%3] == uint32(FanVertex)) &&
                    Neighbors[FanTriangle*3+Side] != FanPrevious)
                { Next = Neighbors[FanTriangle*3+Side]; break; }
            }
            if (Next == INDEX_NONE || ++FanCount > VertexIncidence[FanVertex])
            { return Fail(EError::NonManifold,TEXT("vertex link is not one cycle")); }
            FanPrevious = FanTriangle; FanTriangle = Next;
            if (Next == VertexSeed[FanVertex])
            {
                if (FanCount != VertexIncidence[FanVertex])
                { return Fail(EError::NonManifold,TEXT("disconnected vertex link")); }
                ++FanVertex; FanTriangle = FanPrevious = INDEX_NONE;
            }
        }
        else if (ContainmentPhase == EContainmentPhase::Orientations)
        {
            if (ContainmentIndex < ContainmentShells.Num())
            { ContainmentShells[ContainmentIndex++] = {}; continue; }
            if (ContainmentShell == ShellAudits.Num())
            {
                ContainmentShell = ContainmentTarget = ContainmentTriangle = 0;
                ContainmentPC = 0; ContainmentPhase = EContainmentPhase::Pairs; continue;
            }
            if (OrientationStep == 0)
            {
                const FResult RLocal = ContainmentCursor->Start(EExactOp::Decode,ContainmentSumSlot,0,0,0);
                if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("orientation accumulator")); }
                OrientationStep = 1; continue;
            }
            if (ContainmentTriangle == WorkTriangles.Num())
            {
                const int32 Sign = ContainmentCursor->Sign(ContainmentSumSlot);
                if (!Sign) { return Fail(EError::ZeroVolume,TEXT("exact zero shell volume")); }
                if ((Sign > 0) != ShellAudits[ContainmentShell].bNegativeOrientation)
                { return Fail(EError::AmbiguousParity,TEXT("rounded shell orientation disagrees with exact sum")); }
                ContainmentShells[ContainmentShell].ExactOrientationSign = Sign;
                ++ContainmentShell; ContainmentTriangle = ContainmentPC = OrientationStep = 0;
                bContainmentPredicateReady = false; continue;
            }
            if (OrientationStep == 1)
            {
                if (TriangleShell[ContainmentTriangle] != ContainmentShell) { ++ContainmentTriangle; continue; }
                if (!bContainmentPredicateReady)
                {
                    const FResult RLocal = PumpContainmentPredicate();
                    if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("exact orientation determinant")); }
                    continue;
                }
                const FResult RLocal = ContainmentCursor->Start(EExactOp::Add,ContainmentNextSumSlot,ContainmentSumSlot,ContainmentPlaneSlot);
                if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("exact shell sum")); }
                OrientationStep = 2; continue;
            }
            if (OrientationStep == 2)
            {
                const FResult RLocal = ContainmentCursor->Start(EExactOp::Copy,ContainmentSumSlot,ContainmentNextSumSlot,ContainmentNextSumSlot);
                if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("exact shell sum copy")); }
                OrientationStep = 3; continue;
            }
            ++ContainmentTriangle; ContainmentPC = 0; OrientationStep = 1;
            bContainmentPredicateReady = false;
        }
        else if (ContainmentPhase == EContainmentPhase::Pairs)
        {
            if (ContainmentShell == ShellAudits.Num())
            { ContainmentShell = ContainmentTarget = 0; ContainmentPhase = EContainmentPhase::Parents; continue; }
            if (ContainmentTarget == ShellAudits.Num())
            { ++ContainmentShell; ContainmentTarget = ContainmentTriangle = ContainmentAxis = ContainmentPC = 0; continue; }
            if (ContainmentTarget == ContainmentShell) { ++ContainmentTarget; continue; }
            if (ContainmentTriangle == WorkTriangles.Num())
            {
                if (bContainmentParentProbe)
                {
                    if (bContainmentParity)
                    {
                        if (bContainmentParentFound) { return Fail(EError::AmbiguousParity,TEXT("multiple immediate parents")); }
                        bContainmentParentFound = true;
                        ContainmentShells[ContainmentShell].ParentShell = ContainmentTarget;
                    }
                    ContainmentTarget = ContainmentTargetSaved;
                    ContainmentTriangle = ContainmentAxis = ContainmentPC = 0;
                    bContainmentParity = bContainmentPredicateReady = bContainmentParentProbe = false;
                    ContainmentPhase = EContainmentPhase::Parents; continue;
                }
                if (bContainmentParity)
                {
                    FShellContainment& S = ContainmentShells[ContainmentShell]; ++S.Depth;
                    S.ParentShell = ContainmentTarget;
                }
                ++ContainmentTarget; ContainmentTriangle = ContainmentAxis = ContainmentPC = 0;
                bContainmentParity = bContainmentPredicateReady = false; continue;
            }
            if (TriangleShell[ContainmentTriangle] != ContainmentTarget) { ++ContainmentTriangle; continue; }
            if (!bContainmentPredicateReady)
            {
                const FResult RLocal = PumpContainmentPredicate();
                if (RLocal.Error != EError::None) { return Fail(RLocal.Error,TEXT("exact containment predicate")); }
                continue;
            }
            ++CountersValue.ContainmentTriangleTests;
            const int32 Plane = ContainmentCursor->Sign(ContainmentPlaneSlot);
            if (!Plane)
            {
                for (int32 Axis = 0; Axis < 3; ++Axis)
                {
                    if (!ContainmentCursor->Sign(ContainmentNormalSlots[Axis])) { continue; }
                    const int32 E0 = ContainmentCursor->Sign(ContainmentEdgeSlots[Axis*3]);
                    const int32 E1 = ContainmentCursor->Sign(ContainmentEdgeSlots[Axis*3+1]);
                    const int32 E2 = ContainmentCursor->Sign(ContainmentEdgeSlots[Axis*3+2]);
                    if ((E0 >= 0 && E1 >= 0 && E2 >= 0) || (E0 <= 0 && E1 <= 0 && E2 <= 0))
                    { return Fail(EError::SelfIntersection,TEXT("containment witness on shell boundary")); }
                }
            }
            const int32 N = ContainmentCursor->Sign(ContainmentNormalSlots[0]);
            if (N)
            {
                int32 PerturbedPlane = Plane;
                for (int32 Axis = 0; !PerturbedPlane && Axis < 3; ++Axis)
                { PerturbedPlane = ContainmentCursor->Sign(ContainmentNormalSlots[Axis]); }
                bool InsideLocal = true;
                for (int32 Edge = 0; Edge < 3; ++Edge)
                {
                    int32 E = ContainmentCursor->Sign(ContainmentEdgeSlots[Edge]);
                    if (!E) { E = -ContainmentCursor->Sign(35 + Edge*7 + 1); }
                    if (!E) { E = ContainmentCursor->Sign(35 + Edge*7); }
                    if (!E || E != N) { InsideLocal = false; }
                }
                if (InsideLocal && PerturbedPlane != N) { bContainmentParity = !bContainmentParity; }
            }
            ++ContainmentTriangle;
            ContainmentPC = 0; bContainmentPredicateReady = false;
        }
        else if (ContainmentPhase == EContainmentPhase::Parents)
        {
            if (ContainmentShell == ShellAudits.Num())
            { ContainmentIndex = 0; ContainmentPhase = EContainmentPhase::Validate; continue; }
            FShellContainment& S = ContainmentShells[ContainmentShell];
            if (ContainmentTarget == 0) { S.ParentShell = INDEX_NONE; bContainmentParentFound = false; }
            if (S.Depth == 0) { S.ParentShell = INDEX_NONE; ++ContainmentShell; ContainmentTarget = 0; continue; }
            if (ContainmentTarget == ShellAudits.Num())
            {
                if (S.ParentShell == INDEX_NONE) { return Fail(EError::AmbiguousParity,TEXT("missing containment parent")); }
                ++ContainmentShell; ContainmentTarget = 0; continue;
            }
            const int32 Candidate = ContainmentTarget++;
            if (Candidate == ContainmentShell || ContainmentShells[Candidate].Depth != S.Depth-1) { continue; }
            ContainmentTargetSaved = ContainmentTarget;
            ContainmentTarget = Candidate; ContainmentTriangle = ContainmentAxis = ContainmentPC = 0;
            bContainmentParity = bContainmentPredicateReady = false; bContainmentParentProbe = true;
            ContainmentPhase = EContainmentPhase::Pairs;
        }
        else if (ContainmentPhase == EContainmentPhase::Validate)
        {
            if (ContainmentIndex < ShellAudits.Num())
            {
                const int32 I = ContainmentIndex++; FShellContainment& S = ContainmentShells[I];
                S.bCavity = (S.Depth & 1) != 0;
                if (S.bCavity != ShellAudits[I].bNegativeOrientation)
                {
                    // Preserve the rejecting predicate; record its already-paid inputs before Fail releases them.
                    const FShellAudit& Audit = ShellAudits[I];
                    const uint32 WitnessVertex = WorkTriangles[Audit.FirstTriangle].A;
                    const FVector3f Witness = WorldVertices[WitnessVertex];
                    const FString Detail = FString::Printf(TEXT("shell orientation must alternate with containment depth: shell=%d/%d depth=%d parent=%d negative=%d volume=%.17g exact=%d witness=%u:(%.9g,%.9g,%.9g)"),
                        I,ShellAudits.Num(),S.Depth,S.ParentShell,int32(Audit.bNegativeOrientation),
                        Audit.SignedVolumeMeters3,S.ExactOrientationSign,WitnessVertex,
                        double(Witness.X),double(Witness.Y),double(Witness.Z));
                    return Fail(EError::ReversedEdge,*Detail);
                }
            }
            else { ContainmentPhase = EContainmentPhase::Publish; }
        }
        else
        {
            if (ContainmentPhase != EContainmentPhase::Publish || !ContainmentCursor->IsComplete() ||
                bContainmentArithmeticActive || bContainmentPredicateReady || bContainmentParentProbe)
            { return Fail(EError::InvalidState,TEXT("containment terminal arithmetic or phase")); }
            ContainmentValue.Identity = IdentityValue; ContainmentValue.ShellCount = ShellAudits.Num();
            ContainmentValue.bVerified = true; Stage = EStage::ContainmentCertified;
            ContainmentCursor.Reset(); VertexIncidence.Empty(); VertexSeed.Empty(); ContainmentScratchCharge.Reset();
            Neighbors.Empty(); AdjacencyCharge.Reset();
            return {};
        }
    }
    return {};
}

void FSourceJob::ReleasePublication()
{
    Builder.Cancel(); PublicationMaterials.Empty(); PublicationCharge.Reset();
    PublicationFaultAfter = -1;
}
FResult FSourceJob::BeginCertifiedPublication(int64 MaxWork)
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    int32 Count = 0;
    if (Stage != EStage::FloodCertified || !Budget || !IsFloodCertified() || !IsMembershipCertified() ||
        !IsSurfaceMarked() || !IsContainmentCertified() || !TopologyValue.bGeometryIntersectionVerified ||
        !(FloodValue.Identity == IdentityValue) || !(MembershipValue.Identity == IdentityValue) ||
        !(SurfaceValue.Identity == IdentityValue) || !(ContainmentValue.Identity == IdentityValue) ||
        !RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Voxel.Dimensions,Count) ||
        MembershipCells.Num() != Count || EmptyFloodCells.Num() != Count || FloodValue.Cells != Count ||
        ContainmentShells.Num() != ShellAudits.Num() || TriangleShell.Num() != WorkTriangles.Num() ||
        !IdentityValue.SourceHash || bClassified)
    { return {EError::InvalidState,TEXT("publication requires complete retained identity-matching certificates")}; }
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests)
    { return {EError::Capacity,TEXT("publication work ceiling")}; }
    ReleasePublication(); AccuracyValue = {}; SupportValue = {};
    if (!ReserveArray(uint64(ShellAudits.Num())*sizeof(FShellMaterial),PublicationCharge))
    { return Fail(EError::Budget,TEXT("publication shell materials reservation")); }
    PublicationMaterials.SetNumUninitialized(ShellAudits.Num());
    if (PublicationMaterials.GetAllocatedSize() > PublicationCharge.GetBytes())
    { return Fail(EError::Budget,TEXT("publication material capacity")); }
    PublicationLimit = MaxWork; PublicationWork = 0;
    PublicationIndex = PublicationCell = PublicationAccepted = 0;
    PublicationReference = INDEX_NONE; PublicationPhase = EPublicationPhase::ShellClear;
    Failure = {}; Stage = EStage::PublishingCertified; return {};
}
FResult FSourceJob::PumpCertifiedPublication()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (PublicationWork >= PublicationLimit)
        { return Fail(EError::WorkLimit,TEXT("publication elementary work ceiling")); }
        if (PublicationFaultAfter == 0) { return Fail(EError::Fault,TEXT("publication record fault")); }
        if (PublicationPhase == EPublicationPhase::Write)
        {
            const int32 Available = int32(FMath::Min<int64>(ActivePumpLimit-CountersValue.PumpUnits,
                PublicationLimit-PublicationWork));
            const int32 Work = PublicationFaultAfter > 0 ? int32(FMath::Min<int64>(Available,PublicationFaultAfter)) : Available;
            const FIntVector C(PublicationCell%Voxel.Dimensions.X,
                (PublicationCell/Voxel.Dimensions.X)%Voxel.Dimensions.Y,
                PublicationCell/(Voxel.Dimensions.X*Voxel.Dimensions.Y));
            int32 Used = 0; bool Accepted = false;
            // DIAG-TEMP (remove after localization): paired builder enter/exit trace.
            static int64 DiagWrites=0; const int64 DiagW=++DiagWrites;
            const bool DiagLog=(PublicationCell>=65000 || DiagW<=8);
            const double DiagT0=FPlatformTime::Seconds();
            if (DiagLog)
            {
                UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_ENTER n=%lld cell=%d cell-xyz=%d,%d,%d pubwork=%lld limit=%lld accepted=%d work=%d builder=%d"),
                    DiagW,PublicationCell,C.X,C.Y,C.Z,PublicationWork,PublicationLimit,PublicationAccepted,Work,int32(Builder.State()));
                GLog->Flush();
            }
            const auto RLocal = Builder.PumpCell(C,PublicationValue,Work,Used,Accepted);
            if (DiagLog)
            {
                UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_EXIT n=%lld cell=%d used=%d accepted=%d dt-ms=%.2f result=%d"),
                    DiagW,PublicationCell,Used,Accepted,(FPlatformTime::Seconds()-DiagT0)*1000.0,int32(RLocal));
                GLog->Flush();
            }
            if (Used < 0 || Used > Work || !Consume(Used))
            { return Fail(EError::InvalidState,TEXT("publication builder work accounting")); }
            PublicationWork += Used;
            if (PublicationFaultAfter > 0) { PublicationFaultAfter -= Used; }
            if (RLocal != RuneRoomSparseVoxel::EResult::Ok)
            { return Fail(EError::Budget,TEXT("publication initial builder write")); }
            if (!Accepted) { return {}; }
            ++PublicationAccepted; PublicationPhase = EPublicationPhase::Summary; continue;
        }
        if (!Consume(1)) { return {}; }
        ++PublicationWork;
        if (PublicationFaultAfter > 0) { --PublicationFaultAfter; }
        if (PublicationPhase == EPublicationPhase::ShellClear)
        {
            if (PublicationIndex == PublicationMaterials.Num())
            { PublicationIndex = 0; PublicationPhase = EPublicationPhase::Triangles; continue; }
            PublicationMaterials[PublicationIndex++] = {0,false,false,0};
        }
        else if (PublicationPhase == EPublicationPhase::Triangles)
        {
            if (PublicationIndex == WorkTriangles.Num())
            { PublicationIndex = 0; PublicationPhase = EPublicationPhase::ShellAudit; continue; }
            const int32 S = TriangleShell[PublicationIndex];
            if (!PublicationMaterials.IsValidIndex(S))
            { return Fail(EError::InvalidState,TEXT("publication triangle shell index")); }
            FShellMaterial& M = PublicationMaterials[S];
            const FSourceTriangle& Triangle = WorkTriangles[PublicationIndex++];
            const uint8 Id = Triangle.Material;
            const uint16 Physical = Triangle.PhysicalMaterial ? Triangle.PhysicalMaterial : uint16(Id) + 256;
            if (M.Seen && M.Physical != Physical) { M.Mixed = true; }
            if (!M.Seen) { M.Material = Id; M.Physical = Physical; M.Seen = true; }
            ++M.Triangles;
        }
        else if (PublicationPhase == EPublicationPhase::ShellAudit)
        {
            if (PublicationIndex == ShellAudits.Num())
            { PublicationPhase = EPublicationPhase::BuilderBegin; continue; }
            const int32 I = PublicationIndex++;
            const FShellAudit& S = ShellAudits[I];
            const FShellMaterial& M = PublicationMaterials[I];
            if (!M.Seen || M.Triangles != S.TriangleCount || !FMath::IsFinite(S.SignedVolumeMeters3) ||
                !(!S.FirstMomentMeters4.ContainsNaN()) ||
                (S.SignedVolumeMeters3 < 0) != ContainmentShells[I].bCavity)
            { return Fail(EError::InvalidState,TEXT("publication certified analytic shell reference")); }
            if (!ContainmentShells[I].bCavity && M.Mixed)
            { return Fail(EError::MaterialAmbiguity,TEXT("heterogeneous shell sections do not define an interior material interface")); }
            AccuracyValue.ReferenceVolumeMeters3 += S.SignedVolumeMeters3;
            AccuracyValue.ReferenceFirstMomentMeters4 += S.FirstMomentMeters4;
        }
        else if (PublicationPhase == EPublicationPhase::BuilderBegin)
        {
            if (Builder.Begin(Budget.ToSharedRef(),Voxel.Dimensions,IdentityValue.SourceHash) != RuneRoomSparseVoxel::EResult::Ok)
            { return Fail(EError::Budget,TEXT("publication pending grid reservation")); }
            PublicationPhase = EPublicationPhase::Cell;
        }
        else if (PublicationPhase == EPublicationPhase::Cell)
        {
            if (PublicationCell == MembershipCells.Num())
            { PublicationPhase = EPublicationPhase::Audit; continue; }
            const FIntVector C(PublicationCell%Voxel.Dimensions.X,
                (PublicationCell/Voxel.Dimensions.X)%Voxel.Dimensions.Y,
                PublicationCell/(Voxel.Dimensions.X*Voxel.Dimensions.Y));
            const FCellMembership& M = MembershipCells[PublicationCell];
            const FSurfaceCell* S = SurfaceCell(C);
            bPublicationHasContact = S && S->FirstReference != INDEX_NONE;
            PublicationValue = {}; PublicationOwner = INDEX_NONE; PublicationContactCount = 0;
            PublicationReference = bPublicationHasContact ? S->FirstReference : INDEX_NONE;
            const EFloodRegion F = EmptyFloodCells[PublicationCell].Region;
            if (!bPublicationHasContact)
            {
                if (M.Region == ECenterRegion::Solid && F == EFloodRegion::SolidRegion)
                { PublicationOwner = M.DeepestShell; }
                else if (!((M.Region == ECenterRegion::Cavity && F == EFloodRegion::Cavity) ||
                    (M.Region == ECenterRegion::Exterior && (F == EFloodRegion::ExteriorReachable || F == EFloodRegion::ExteriorPocket))))
                { return Fail(EError::InvalidState,TEXT("publication surface-free flood/membership disagreement")); }
            }
            else
            {
                if (F != EFloodRegion::Unresolved || S->bNeedsExactRefinement)
                { return Fail(EError::InvalidState,TEXT("publication unresolved surface prerequisite")); }
                if (M.Region == ECenterRegion::Solid) { PublicationOwner = M.DeepestShell; }
                else if (M.Region == ECenterRegion::Boundary)
                {
                    if (!ContainmentShells.IsValidIndex(M.BoundaryShell) || M.BoundaryReferences <= 0)
                    { return Fail(EError::AmbiguousParity,TEXT("publication boundary shell witness")); }
                    if (!ContainmentShells[M.BoundaryShell].bCavity) { PublicationOwner = M.BoundaryShell; }
                }
                else if (M.Region != ECenterRegion::Cavity && M.Region != ECenterRegion::Exterior)
                { return Fail(EError::AmbiguousParity,TEXT("publication unresolved center")); }
            }
            if (PublicationOwner != INDEX_NONE)
            {
                if (!PublicationMaterials.IsValidIndex(PublicationOwner) || ContainmentShells[PublicationOwner].bCavity ||
                    !PublicationMaterials[PublicationOwner].Seen || PublicationMaterials[PublicationOwner].Mixed)
                { return Fail(EError::MaterialAmbiguity,TEXT("publication solid material owner")); }
                PublicationValue.bOccupied = true;
                PublicationValue.Material = PublicationMaterials[PublicationOwner].Material;
                if (bPublicationHasContact && S->bMixedShell)
                { return Fail(EError::MaterialAmbiguity,TEXT("occupied boundary cell has competing shell/material contacts")); }
            }
            PublicationPhase = EPublicationPhase::Contact;
        }
        else if (PublicationPhase == EPublicationPhase::Contact)
        {
            if (PublicationReference == INDEX_NONE)
            { PublicationPhase = EPublicationPhase::Write; continue; }
            if (!SurfaceRefs.IsValidIndex(PublicationReference) || ++PublicationContactCount > SurfaceRefs.Num())
            { return Fail(EError::InvalidState,TEXT("publication surface reference chain")); }
            const FSurfaceReference& RLocal = SurfaceRefs[PublicationReference];
            if (!WorkTriangles.IsValidIndex(RLocal.Triangle))
            { return Fail(EError::InvalidState,TEXT("publication surface triangle index")); }
            const int32 ContactShell = TriangleShell[RLocal.Triangle];
            const bool OwnBoundary = ContactShell == PublicationOwner ||
                (ContainmentShells.IsValidIndex(ContactShell) && ContainmentShells[ContactShell].bCavity &&
                    ContainmentShells[ContactShell].ParentShell == PublicationOwner);
            if (PublicationValue.bOccupied && (!OwnBoundary ||
                (WorkTriangles[RLocal.Triangle].PhysicalMaterial ? WorkTriangles[RLocal.Triangle].PhysicalMaterial :
                    uint16(WorkTriangles[RLocal.Triangle].Material) + 256) != PublicationMaterials[PublicationOwner].Physical))
            { return Fail(EError::MaterialAmbiguity,TEXT("boundary attribution conflicts with certified solid shell")); }
            PublicationReference = RLocal.Next;
        }
        else if (PublicationPhase == EPublicationPhase::Summary)
        {
            if (PublicationValue.bOccupied)
            {
                const FVector3d Size(Voxel.CellSize);
                const FIntVector C(PublicationCell%Voxel.Dimensions.X,
                    (PublicationCell/Voxel.Dimensions.X)%Voxel.Dimensions.Y,
                    PublicationCell/(Voxel.Dimensions.X*Voxel.Dimensions.Y));
                const FVector3d Center = FVector3d(Voxel.Origin) + FVector3d((C.X+.5)*Size.X,(C.Y+.5)*Size.Y,(C.Z+.5)*Size.Z);
                const double Volume = Size.X*Size.Y*Size.Z;
                if (!FMath::IsFinite(Volume) || Volume <= 0 || !(!Center.ContainsNaN()))
                { return Fail(EError::NonFinite,TEXT("publication positive finite cell mass geometry")); }
                const FVector3d Low = Center-Size*.5, High = Center+Size*.5;
                if (!SupportValue.OccupiedCells) { SupportValue.BoundsMin = Low; SupportValue.BoundsMax = High; }
                else
                {
                    SupportValue.BoundsMin = FVector3d(FMath::Min(SupportValue.BoundsMin.X,Low.X),FMath::Min(SupportValue.BoundsMin.Y,Low.Y),FMath::Min(SupportValue.BoundsMin.Z,Low.Z));
                    SupportValue.BoundsMax = FVector3d(FMath::Max(SupportValue.BoundsMax.X,High.X),FMath::Max(SupportValue.BoundsMax.Y,High.Y),FMath::Max(SupportValue.BoundsMax.Z,High.Z));
                }
                SupportValue.Volume += Volume; SupportValue.FirstMoment += Center*Volume; ++SupportValue.OccupiedCells;
            }
            ++PublicationCell; PublicationPhase = EPublicationPhase::Cell;
        }
        else if (PublicationPhase == EPublicationPhase::Audit)
        {
            // DIAG-TEMP (remove after localization): audit entry visibility.
            { static int64 DiagAudits=0; const int64 DiagA=++DiagAudits;
              UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_AUDIT_ENTER n=%lld cells=%d accepted=%d refs=%lld work=%lld"),DiagA,PublicationCell,PublicationAccepted,PublicationReference,PublicationWork);
              GLog->Flush(); }
            const double Reference = AccuracyValue.ReferenceVolumeMeters3;
            if (!FMath::IsFinite(Reference) || Reference <= 0 || !(!AccuracyValue.ReferenceFirstMomentMeters4.ContainsNaN()) ||
                !FMath::IsFinite(SupportValue.Volume) || SupportValue.Volume <= 0 || !(!SupportValue.FirstMoment.ContainsNaN()) ||
                SupportValue.OccupiedCells <= 0)
            { return Fail(EError::ZeroVolume,TEXT("publication positive finite analytic/voxel volume")); }
            AccuracyValue.RelativeVolumeError = FMath::Abs(SupportValue.Volume-Reference)/Reference;
            AccuracyValue.CenterDiscrepancyMeters = (SupportValue.CenterOfMass()-AccuracyValue.ReferenceFirstMomentMeters4/Reference).Length();
            const double Diagonal = FVector3d(Voxel.CellSize).Length();
            if (!FMath::IsFinite(AccuracyValue.RelativeVolumeError) || !FMath::IsFinite(AccuracyValue.CenterDiscrepancyMeters) ||
                !FMath::IsFinite(Diagonal) || Diagonal <= 0 || AccuracyValue.RelativeVolumeError > .05 ||
                AccuracyValue.CenterDiscrepancyMeters > Diagonal)
            { return Fail(EError::Accuracy,TEXT("publication volume error exceeds 5 percent or COM exceeds one cell diagonal; refine explicitly")); }
            AccuracyValue.bVerified = true; PublicationPhase = EPublicationPhase::Publish;
        }
        else if (PublicationPhase == EPublicationPhase::Publish)
        {
            if (!AccuracyValue.bVerified || PublicationCell != MembershipCells.Num() || PublicationAccepted != PublicationCell ||
                PublicationIndex != ShellAudits.Num() || PublicationReference != INDEX_NONE ||
                Builder.State() != RuneRoomSparseVoxel::EState::Preparing || !IsFloodCertified() || !IsMembershipCertified() ||
                !IsSurfaceMarked() || !IsContainmentCertified() || !TopologyValue.bGeometryIntersectionVerified ||
                !(FloodValue.Identity == IdentityValue) || !(MembershipValue.Identity == IdentityValue) ||
                !(SurfaceValue.Identity == IdentityValue) || !(ContainmentValue.Identity == IdentityValue))
            { return Fail(EError::InvalidState,TEXT("publication exhaustive terminal guard")); }
            RuneRoomSparseVoxel::FSource Ready;
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_COMMIT_ENTER cells=%d accepted=%d work=%lld"),PublicationCell,PublicationAccepted,PublicationWork); GLog->Flush();
            if (Builder.Commit(Ready) != RuneRoomSparseVoxel::EResult::Ok || !Ready.IsValid())
            { return Fail(EError::Budget,TEXT("publication commit")); }
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_COMMIT_EXIT committed")); GLog->Flush();
            Output = MoveTemp(Ready); bCanonicalPublished = true;
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_OUTPUT_ASSIGNED")); GLog->Flush();
            Stage = EStage::Ready;
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_STAGE_READY")); GLog->Flush();
            ReleaseWorkspace();
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_WORKSPACE_RELEASED")); GLog->Flush();
            Budget.Reset();
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PUB_BUDGET_RELEASED")); GLog->Flush();
            return {};
        }
        else { return Fail(EError::InvalidState,TEXT("publication unknown phase")); }
    }
    return {};
}

void FSourceJob::ReleaseEmptyFlood()
{
    EmptyFloodCells.Empty(); EmptyFloodQueue.Empty(); EmptyFloodCharge.Reset(); FloodValue = {};
    EmptyFloodHead = EmptyFloodTail = 0; FloodFaultAfter = -1;
}
FResult FSourceJob::FloodFail(EError Error, const TCHAR* Detail)
{
    ReleaseEmptyFlood(); Failure = {Error,Detail}; Stage = EStage::FloodFailed; return Failure;
}
FResult FSourceJob::BeginEmptyComponentFlood(int64 MaxWork)
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    if (Stage != EStage::MembershipCertified || !Budget || !IsMembershipCertified() || !IsSurfaceMarked() ||
        !IsContainmentCertified() || !TopologyValue.bGeometryIntersectionVerified ||
        !(MembershipValue.Identity == IdentityValue) || !(SurfaceValue.Identity == IdentityValue) ||
        !(ContainmentValue.Identity == IdentityValue) || ContainmentShells.Num() != ContainmentValue.ShellCount)
    { return {EError::InvalidState,TEXT("flood requires retained exact unclipped surface/membership/shell certificates")}; }
    int32 Count = 0;
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests ||
        !RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Voxel.Dimensions,Count) ||
        Count > RuneRoomSparseVoxel::MaxCells || MembershipCells.Num() != Count || MembershipValue.Cells != Count)
    { return {EError::Capacity,TEXT("flood work/dimensions/membership count")}; }
    ReleaseEmptyFlood();
    const uint64 Bytes = uint64(Count)*(sizeof(FFloodCell)+sizeof(int32)) +
        RuneRoomSparseVoxel::AllocationAllowance;
    if (!ReserveArray(Bytes,EmptyFloodCharge))
    { return FloodFail(EError::Budget,TEXT("flood co-resident staging reservation; no prerequisite eviction")); }
    EmptyFloodCells.SetNumUninitialized(Count); EmptyFloodQueue.SetNumUninitialized(Count);
    if (EmptyFloodCells.GetAllocatedSize()+EmptyFloodQueue.GetAllocatedSize() > EmptyFloodCharge.GetBytes())
    { return FloodFail(EError::Budget,TEXT("flood actual allocator capacity")); }
    EmptyFloodInit = EmptyFloodScan = EmptyFloodHead = EmptyFloodTail = EmptyFloodFinish = 0;
    EmptyFloodCurrent = EmptyFloodPending = EmptyFloodComponent = EmptyFloodShell = INDEX_NONE;
    EmptyFloodSide = 0; EmptyFloodRegion = ECenterRegion::Unresolved; bEmptyFloodBoundary = false;
    EmptyFloodLimit = MaxWork; EmptyFloodPhase = EEmptyFloodPhase::InitializeQueue;
    CountersValue.FloodWork = CountersValue.FloodVisits = CountersValue.FloodEnqueues = CountersValue.FloodNeighbors = 0;
    Failure = {}; Stage = EStage::ClassifyingEmptyComponents; return {};
}
const FFloodCell* FSourceJob::FloodCell(const FIntVector& C) const
{
    if (!IsFloodCertified() || C.X<0 || C.Y<0 || C.Z<0 || C.X>=Voxel.Dimensions.X ||
        C.Y>=Voxel.Dimensions.Y || C.Z>=Voxel.Dimensions.Z) { return nullptr; }
    return &EmptyFloodCells[C.X+Voxel.Dimensions.X*(C.Y+Voxel.Dimensions.Y*C.Z)];
}
FResult FSourceJob::PumpEmptyComponentFlood()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (CountersValue.FloodWork >= EmptyFloodLimit)
        { return FloodFail(EError::WorkLimit,TEXT("flood elementary work ceiling")); }
        if (FloodFaultAfter == 0) { return FloodFail(EError::Fault,TEXT("flood record fault")); }
        if (!Consume(1)) { return {}; }
        ++CountersValue.FloodWork;
        if (FloodFaultAfter > 0) { --FloodFaultAfter; }
        const int32 Count = EmptyFloodCells.Num();
        const auto Coordinates = [this](int32 I)
        {
            return FIntVector(I%Voxel.Dimensions.X,(I/Voxel.Dimensions.X)%Voxel.Dimensions.Y,
                I/(Voxel.Dimensions.X*Voxel.Dimensions.Y));
        };
        if (EmptyFloodPhase == EEmptyFloodPhase::InitializeQueue)
        {
            if (EmptyFloodInit == Count)
            { EmptyFloodInit = 0; EmptyFloodPhase = EEmptyFloodPhase::Initialize; continue; }
            EmptyFloodQueue[EmptyFloodInit++] = INDEX_NONE;
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::Initialize)
        {
            if (EmptyFloodInit == Count) { EmptyFloodPhase = EEmptyFloodPhase::Scan; continue; }
            const int32 I = EmptyFloodInit++;
            EmptyFloodCells[I] = {INDEX_NONE,EFloodRegion::Unresolved};
            const FCellMembership& M = MembershipCells[I];
            const FSurfaceCell* S = SurfaceCell(Coordinates(I));
            const bool Contact = S && S->FirstReference != INDEX_NONE;
            if (M.Region == ECenterRegion::Unresolved ||
                (M.Region == ECenterRegion::Boundary && (!Contact || M.BoundaryReferences <= 0)))
            { return FloodFail(EError::AmbiguousParity,TEXT("flood membership/surface contradiction")); }
            if (M.Region == ECenterRegion::Exterior)
            {
                if (M.DeepestShell != INDEX_NONE || M.Depth != INDEX_NONE || M.BoundaryReferences != 0)
                { return FloodFail(EError::AmbiguousParity,TEXT("flood exterior shell contradiction")); }
            }
            else if (M.Region == ECenterRegion::Solid || M.Region == ECenterRegion::Cavity)
            {
                if (!ContainmentShells.IsValidIndex(M.DeepestShell) || M.BoundaryReferences != 0 ||
                    M.Depth != ContainmentShells[M.DeepestShell].Depth ||
                    (M.Region == ECenterRegion::Cavity) != ContainmentShells[M.DeepestShell].bCavity)
                { return FloodFail(EError::AmbiguousParity,TEXT("flood region/shell contradiction")); }
            }
            else if (M.Region != ECenterRegion::Boundary)
            { return FloodFail(EError::InvalidState,TEXT("flood invalid center region")); }
            if (Contact || M.Region == ECenterRegion::Boundary)
            { ++FloodValue.UnresolvedCells; }
            else if (M.Region == ECenterRegion::Solid)
            { EmptyFloodCells[I].Region = EFloodRegion::SolidRegion; }
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::Scan)
        {
            if (EmptyFloodScan == Count) { EmptyFloodPhase = EEmptyFloodPhase::Publish; continue; }
            const int32 I = EmptyFloodScan++;
            const FCellMembership& M = MembershipCells[I];
            const FSurfaceCell* S = SurfaceCell(Coordinates(I));
            if (EmptyFloodCells[I].Component != INDEX_NONE || (S && S->FirstReference != INDEX_NONE) ||
                (M.Region != ECenterRegion::Exterior && M.Region != ECenterRegion::Cavity)) { continue; }
            EmptyFloodHead = EmptyFloodTail = EmptyFloodFinish = 0;
            EmptyFloodComponent = FloodValue.Components++; EmptyFloodRegion = M.Region;
            EmptyFloodShell = M.DeepestShell; bEmptyFloodBoundary = false;
            EmptyFloodPending = I; EmptyFloodPhase = EEmptyFloodPhase::Enqueue;
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::Enqueue)
        {
            if (!EmptyFloodCells.IsValidIndex(EmptyFloodPending) || EmptyFloodTail >= Count ||
                EmptyFloodCells[EmptyFloodPending].Component != INDEX_NONE)
            { return FloodFail(EError::Capacity,TEXT("flood queue duplicate/overflow/index")); }
            EmptyFloodCells[EmptyFloodPending].Component = EmptyFloodComponent;
            EmptyFloodQueue[EmptyFloodTail++] = EmptyFloodPending; ++CountersValue.FloodEnqueues;
            FloodValue.QueueHighWater = FMath::Max(FloodValue.QueueHighWater,EmptyFloodTail);
            EmptyFloodPhase = EmptyFloodCurrent == INDEX_NONE ? EEmptyFloodPhase::Pop : EEmptyFloodPhase::Neighbor;
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::Pop)
        {
            if (EmptyFloodHead == EmptyFloodTail)
            { EmptyFloodFinish = 0; EmptyFloodPhase = EEmptyFloodPhase::FinishComponent; continue; }
            EmptyFloodCurrent = EmptyFloodQueue[EmptyFloodHead++]; ++CountersValue.FloodVisits;
            if (!EmptyFloodCells.IsValidIndex(EmptyFloodCurrent) ||
                EmptyFloodCells[EmptyFloodCurrent].Component != EmptyFloodComponent)
            { return FloodFail(EError::Fault,TEXT("flood queue corruption")); }
            const FIntVector C = Coordinates(EmptyFloodCurrent);
            const bool Edge = C.X==0 || C.Y==0 || C.Z==0 || C.X==Voxel.Dimensions.X-1 ||
                C.Y==Voxel.Dimensions.Y-1 || C.Z==Voxel.Dimensions.Z-1;
            if (Edge && EmptyFloodRegion == ECenterRegion::Cavity)
            { return FloodFail(EError::AmbiguousParity,TEXT("unclipped cavity cannot reach a non-surface domain face")); }
            bEmptyFloodBoundary |= Edge; EmptyFloodSide = 0; EmptyFloodPhase = EEmptyFloodPhase::Neighbor;
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::Neighbor)
        {
            if (EmptyFloodSide == 6) { EmptyFloodCurrent = INDEX_NONE; EmptyFloodPhase = EEmptyFloodPhase::Pop; continue; }
            FIntVector C = Coordinates(EmptyFloodCurrent);
            const int32 Side = EmptyFloodSide++; ++CountersValue.FloodNeighbors;
            C[Side/2] += (Side&1) ? 1 : -1;
            if (C.X<0 || C.Y<0 || C.Z<0 || C.X>=Voxel.Dimensions.X || C.Y>=Voxel.Dimensions.Y || C.Z>=Voxel.Dimensions.Z)
            { continue; }
            const int32 I = C.X+Voxel.Dimensions.X*(C.Y+Voxel.Dimensions.Y*C.Z);
            const FSurfaceCell* S = SurfaceCell(C);
            if (S && S->FirstReference != INDEX_NONE) { continue; }
            const FCellMembership& M = MembershipCells[I];
            if (M.Region != EmptyFloodRegion || M.DeepestShell != EmptyFloodShell)
            { return FloodFail(EError::AmbiguousParity,TEXT("surface-free face adjacency contradicts exact membership")); }
            const int32 Component = EmptyFloodCells[I].Component;
            if (Component == EmptyFloodComponent) { continue; }
            if (Component != INDEX_NONE)
            { return FloodFail(EError::Fault,TEXT("flood adjacent cells assigned to different components")); }
            EmptyFloodPending = I; EmptyFloodPhase = EEmptyFloodPhase::Enqueue;
        }
        else if (EmptyFloodPhase == EEmptyFloodPhase::FinishComponent)
        {
            if (EmptyFloodFinish < EmptyFloodTail)
            {
                const int32 I = EmptyFloodQueue[EmptyFloodFinish++];
                EmptyFloodCells[I].Region = EmptyFloodRegion == ECenterRegion::Cavity ? EFloodRegion::Cavity :
                    bEmptyFloodBoundary ? EFloodRegion::ExteriorReachable : EFloodRegion::ExteriorPocket;
                continue;
            }
            if (EmptyFloodRegion == ECenterRegion::Cavity) { ++FloodValue.CavityComponents; }
            else { ++FloodValue.ExteriorComponents; if (!bEmptyFloodBoundary) { ++FloodValue.ExteriorPockets; } }
            EmptyFloodCurrent = INDEX_NONE; EmptyFloodPhase = EEmptyFloodPhase::Scan;
        }
        else
        {
            if (EmptyFloodPhase != EEmptyFloodPhase::Publish || EmptyFloodInit != Count || EmptyFloodScan != Count ||
                EmptyFloodHead != EmptyFloodTail || CountersValue.FloodVisits != CountersValue.FloodEnqueues ||
                CountersValue.FloodNeighbors != 6*CountersValue.FloodVisits)
            { return FloodFail(EError::InvalidState,TEXT("flood terminal guard")); }
            FloodValue.Identity = IdentityValue; FloodValue.Cells = Count; FloodValue.bVerified = true;
            Stage = EStage::FloodCertified; return {};
        }
    }
    return {};
}

void FSourceJob::ReleaseMembership()
{
    MembershipCursor.Reset(); MembershipCells.Empty(); MembershipParity.Empty(); MembershipScratchCharge.Reset(); MembershipCharge.Reset();
    MembershipValue = {}; bMembershipArithmetic = false; MembershipFaultAfter = -1;
    bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
    MembershipCenterReturn = EMembershipCenterReturn::None;
    MembershipStackSize = 0; MembershipNode = INDEX_NONE;
    MembershipIntervalPC = 0; MembershipSlabSign = 2; bMembershipBoundValid = false;
    MembershipTriangleFilterPC = 0; MembershipTriangleEdgeSigns = 0;
    MembershipRayNormalSign = MembershipRayPlaneSign = 0;
    // Candidate intervals are inaccessible until the paid filter init/decode records.
    for (int32 Axis=0; Axis<3; ++Axis)
    {
        bMembershipIntervalValid[Axis] = false; MembershipIntervalExponent[Axis] = 0;
        MembershipCenterIntervals[Axis] = {};
    }
    MembershipIntervalOperands[0] = {}; MembershipIntervalOperands[1] = {}; MembershipBoundInterval = {};
#if WITH_DEV_AUTOMATION_TESTS
    MembershipTraceForTest = nullptr; bMembershipEnumerateOnlyForTest = false;
#endif
}
FResult FSourceJob::MembershipFail(EError Error, const TCHAR* Detail)
{
    ReleaseMembership(); Failure = {Error,Detail}; Stage = EStage::MembershipFailed;
    return Failure;
}
FResult FSourceJob::BeginCellMembership()
{
    return BeginCellMembership(FrozenPolicy.MembershipLimit);
}
FResult FSourceJob::BeginCellMembership(int64 MaxWork)
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    if (Stage != EStage::SurfaceMarked || !SurfaceValue.bExactOverlapVerified || !ContainmentValue.bVerified ||
        !TopologyValue.bGeometryIntersectionVerified || !(SurfaceValue.Identity == IdentityValue) ||
        !(ContainmentValue.Identity == IdentityValue))
    { return {EError::InvalidState,TEXT("membership requires exact surface and shell certificates")}; }
    if (!RuneRoomAescPolicy::ValidateMembershipRequest(MaxWork,FrozenPolicy))
    { return {EError::Capacity,TEXT("membership work ceiling")}; }
    int32 Count = 0;
    if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Voxel.Dimensions,Count))
    { return {EError::Capacity,TEXT("membership dimensions")}; }
    ReleaseMembership();
    if (!ReserveArray(uint64(Count)*sizeof(FCellMembership),MembershipCharge) ||
        !ReserveArray(sizeof(FExactCursor) + uint64(ShellAudits.Num()) + RuneRoomSparseVoxel::AllocationAllowance,MembershipScratchCharge))
    { return MembershipFail(EError::Budget,TEXT("membership staging reservation")); }
    MembershipCells.SetNumUninitialized(Count); MembershipParity.SetNumUninitialized(ShellAudits.Num());
    if (MembershipCells.GetAllocatedSize() > MembershipCharge.GetBytes() ||
        MembershipParity.GetAllocatedSize() + sizeof(FExactCursor) > MembershipScratchCharge.GetBytes())
    { return MembershipFail(EError::Budget,TEXT("membership allocator capacity")); }
    MembershipCursor = MakeUnique<FExactCursor>();
    const FResult RLocal = MembershipCursor->Begin(Budget.ToSharedRef(),110);
    if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("membership exact arena")); }
    MembershipLimit = MaxWork; MembershipCursor->SetWorkLimit(MembershipLimit);
    MembershipCellIndex = MembershipClear = MembershipPC = MembershipTriangle = MembershipShell = 0;
    MembershipPhase = EMembershipPhase::Clear; CountersValue.MembershipWork = CountersValue.MembershipTriangleTests = 0;
    CountersValue.MembershipNodeVisits = CountersValue.MembershipLeafAttempts = 0;
#if WITH_DEV_AUTOMATION_TESTS
    FMemory::Memzero(MembershipCursorStageWork,sizeof(MembershipCursorStageWork));
    CountersValue.MembershipCursorWorkForTest=0;
    MembershipCursorStage=0;
    MembershipTraceCountForTest = MembershipStackHighWaterForTest = 0;
    bMembershipEnumerationDoneForTest = false;
#endif
    Failure = {}; Stage = EStage::ClassifyingCenters; return {};
}
const FCellMembership* FSourceJob::CellMembership(const FIntVector& C) const
{
    if (!MembershipValue.bVerified || C.X<0 || C.Y<0 || C.Z<0 || C.X>=Voxel.Dimensions.X ||
        C.Y>=Voxel.Dimensions.Y || C.Z>=Voxel.Dimensions.Z) { return nullptr; }
    return &MembershipCells[C.X + Voxel.Dimensions.X*(C.Y + Voxel.Dimensions.Y*C.Z)];
}
FResult FSourceJob::PumpMembershipPredicate()
{
    if (!bMembershipCenterValid || MembershipCenterCell != MembershipCellIndex)
    {
        if (bMembershipArithmetic || MembershipCenterReturn != EMembershipCenterReturn::None)
        { return {EError::InvalidState,TEXT("membership center predicate request")}; }
        bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
        MembershipCenterReturn = EMembershipCenterReturn::Triangle;
        MembershipPhase = EMembershipPhase::Center; return {};
    }
    if (bMembershipArithmetic) { bMembershipArithmetic = false; ++MembershipPC; return {}; }
    if (MembershipPC == 33)
    {
        const int32 Y0=MembershipCursor->Sign(37), Y1=MembershipCursor->Sign(44), Y2=MembershipCursor->Sign(51);
        const int32 Z0=MembershipCursor->Sign(38), Z1=MembershipCursor->Sign(45), Z2=MembershipCursor->Sign(52);
        const int32 E0=MembershipCursor->Sign(41), E1=MembershipCursor->Sign(48), E2=MembershipCursor->Sign(55);
        const bool CoordinateOutside=(Y0>0 && Y1>0 && Y2>0) || (Y0<0 && Y1<0 && Y2<0) ||
            (Z0>0 && Z1>0 && Z2>0) || (Z0<0 && Z1<0 && Z2<0);
        const bool EdgeOutside=(E0>0 || E1>0 || E2>0) && (E0<0 || E1<0 || E2<0);
        if (CoordinateOutside || EdgeOutside)
        {
            ++CountersValue.MembershipTriangleTests; ++CountersValue.MembershipEarlyRejections;
            MembershipPC=0; MembershipPhase=EMembershipPhase::Leaf; return {};
        }
    }
    if (MembershipPC == 56 && (MembershipCursor->Sign(ContainmentNormalSlots[0]) ||
        MembershipCursor->Sign(ContainmentPlaneSlot)))
    { ++CountersValue.MembershipProjectionSkips; MembershipPhase=EMembershipPhase::Decide; return {}; }
    if (MembershipPC == ContainmentProgramCount) { MembershipPhase = EMembershipPhase::Decide; return {}; }
    const int32 Instruction=MembershipPC<12 ? MembershipPC : MembershipPC<33 ? MembershipPC+23 :
        MembershipPC<56 ? MembershipPC-21 : MembershipPC;
    const FContainmentInstruction& I = ContainmentProgram[Instruction];
#if WITH_DEV_AUTOMATION_TESTS
    MembershipCursorStage = Instruction < 35 ? 0 : Instruction < 56 ? 1 : Instruction < 98 ? 2 : 4;
#endif
    FResult RLocal;
    if (MembershipPC >= 9 && MembershipPC < 12)
    { RLocal = MembershipCursor->Start(EExactOp::Copy,I.D,100+MembershipPC-9); }
    else
    {
        float Value = 0;
        if (I.Op == EExactOp::Decode)
        {
            const FSourceTriangle& T = WorkTriangles[MembershipTriangle];
            const uint32 Vertex = Instruction<3 ? T.A : Instruction<6 ? T.B : T.C;
            Value = WorldVertices[Vertex][Instruction%3];
        }
        RLocal = MembershipCursor->Start(I.Op,I.D,I.A,I.B,Value);
    }
    bMembershipArithmetic = RLocal.Error == EError::None; return RLocal;
}
FResult FSourceJob::PumpCellMembership()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (CountersValue.MembershipWork >= MembershipLimit)
        { return MembershipFail(EError::WorkLimit,TEXT("membership elementary work ceiling")); }
        if (MembershipFaultAfter == 0) { return MembershipFail(EError::Fault,TEXT("membership record fault")); }
        if (!MembershipCursor) { return MembershipFail(EError::InvalidState,TEXT("membership cursor missing")); }
        Consume(1); ++CountersValue.MembershipWork;
        if (MembershipFaultAfter > 0) { --MembershipFaultAfter; }
        if (!MembershipCursor->IsInitialized())
        {
            int32 Used = 0; const FResult RLocal = MembershipCursor->Pump(1,Used);
#if WITH_DEV_AUTOMATION_TESTS
            MembershipCursorStageWork[MembershipCursorStage] += Used;
            CountersValue.MembershipCursorWorkForTest += Used;
#endif
            if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("membership arithmetic")); }
            continue;
        }
        if (MembershipPhase == EMembershipPhase::Clear)
        {
            if (MembershipClear < MembershipCells.Num())
            {
                MembershipCells[MembershipClear++] = {ECenterRegion::Unresolved,INDEX_NONE,INDEX_NONE,INDEX_NONE,0,0,true};
            }
            else
            {
                MembershipPhase = EMembershipPhase::CellPrepare; MembershipPC = 0;
            }
        }
        else if (MembershipPhase == EMembershipPhase::CellPrepare)
        {
            bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
            MembershipCenterReturn = EMembershipCenterReturn::None;
            MembershipShell = MembershipTriangle = MembershipInsideCount = 0;
            MembershipDeepest = INDEX_NONE; MembershipIntervalPC = 0;
            MembershipPhase = EMembershipPhase::IntervalPrepare;
        }
        else if (MembershipPhase == EMembershipPhase::Center)
        {
#if WITH_DEV_AUTOMATION_TESTS
            if (MembershipCenterReturn == EMembershipCenterReturn::None && MembershipPC == 0 && !bMembershipArithmetic)
            { return MembershipFail(EError::InvalidState,TEXT("membership center return target")); }
#endif
            if (MembershipCenterReturn != EMembershipCenterReturn::Slab &&
                MembershipCenterReturn != EMembershipCenterReturn::Triangle)
            { return MembershipFail(EError::InvalidState,TEXT("membership center return target")); }
            if (bMembershipArithmetic) { bMembershipArithmetic = false; ++MembershipCenterPC; continue; }
            if (MembershipCenterPC == 18)
            {
                bMembershipCenterValid = true; MembershipCenterCell = MembershipCellIndex;
                MembershipPhase = MembershipCenterReturn == EMembershipCenterReturn::Slab ?
                    EMembershipPhase::Slab : EMembershipPhase::Triangle;
                MembershipCenterReturn = EMembershipCenterReturn::None; continue;
            }
            if (MembershipCenterPC < 0 || MembershipCenterPC > 18)
            { return MembershipFail(EError::InvalidState,TEXT("membership center instruction")); }
            const int32 Axis = MembershipCenterPC/6, Step = MembershipCenterPC%6;
            const int32 XY = MembershipCellIndex/Voxel.Dimensions.X;
            const int32 Index = Axis==0 ? MembershipCellIndex%Voxel.Dimensions.X : Axis==1 ? XY%Voxel.Dimensions.Y : XY/Voxel.Dimensions.Y;
            FResult RLocal;
            if (Step==0) { RLocal=MembershipCursor->Start(EExactOp::Decode,103,0,0,Voxel.Origin[Axis]); }
            else if (Step==1) { RLocal=MembershipCursor->Start(EExactOp::Decode,104,0,0,Voxel.CellSize[Axis]); }
            else if (Step==2) { RLocal=MembershipCursor->Start(EExactOp::Decode,105,0,0,float(Index)+.5f); }
            else if (Step==3) { RLocal=MembershipCursor->Start(EExactOp::Multiply,106,104,105); }
            else if (Step==4) { RLocal=MembershipCursor->Start(EExactOp::Add,107,103,106); }
            else { RLocal=MembershipCursor->Start(EExactOp::Copy,100+Axis,107); }
            if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("exact lattice center")); }
            bMembershipArithmetic = true;
        }
        else if (MembershipPhase == EMembershipPhase::IntervalPrepare)
        {
            if (MembershipIntervalPC == 15)
            { MembershipPhase = EMembershipPhase::ClearShells; continue; }
            const int32 Axis = MembershipIntervalPC/5, Step = MembershipIntervalPC%5;
            const int32 XY = MembershipCellIndex/Voxel.Dimensions.X;
            const int32 Index = Axis==0 ? MembershipCellIndex%Voxel.Dimensions.X :
                Axis==1 ? XY%Voxel.Dimensions.Y : XY/Voxel.Dimensions.Y;
            const uint32 Odd = uint32(Index)*2+1;
            const float Value = Step==1 || Step==3 ? Voxel.CellSize[Axis] : Voxel.Origin[Axis];
            uint32 Bits = 0; FMemory::Memcpy(&Bits,&Value,sizeof(Bits));
            const int32 E = int32((Bits>>23)&255);
            if (Step == 0)
            {
                bMembershipIntervalValid[Axis] = E!=255;
                MembershipCenterIntervals[Axis] = {};
                MembershipIntervalExponent[Axis] = E ? E-127 : -126;
                MembershipIntervalOperands[0] = {}; MembershipIntervalOperands[1] = {};
            }
            else if (Step == 1)
            {
                bMembershipIntervalValid[Axis] = bMembershipIntervalValid[Axis] && E!=255 && Odd<=uint32(MAX_int32);
                MembershipIntervalExponent[Axis] = FMath::Max(MembershipIntervalExponent[Axis],
                    (E ? E-127 : -126)+int32(FMath::CeilLogTwo(Odd)));
            }
            else if (Step == 2 || Step == 3)
            {
                if (bMembershipIntervalValid[Axis])
                {
                    bMembershipIntervalValid[Axis] = DecodeDyadicInterval(Bits,Step==2 ? 1 : Odd,
                        MembershipIntervalExponent[Axis],MembershipIntervalOperands[Step-2]);
                }
            }
            else if (bMembershipIntervalValid[Axis])
            {
                MembershipCenterIntervals[Axis] = {
                    2*MembershipIntervalOperands[0].Lo+MembershipIntervalOperands[1].Lo,
                    2*MembershipIntervalOperands[0].Hi+MembershipIntervalOperands[1].Hi};
            }
            ++MembershipIntervalPC;
        }
        else if (MembershipPhase == EMembershipPhase::ClearShells)
        {
            if (MembershipShell < MembershipParity.Num()) { MembershipParity[MembershipShell++] = 0; }
            else { MembershipStackClear = MembershipStackSize = MembershipVisits = 0; MembershipPhase = EMembershipPhase::StackClear; }
        }
        else if (MembershipPhase == EMembershipPhase::StackClear)
        {
            if (MembershipStackClear < MembershipStackCapacity)
            { MembershipStack[MembershipStackClear++] = FIntPoint(INDEX_NONE,0); }
            else
            {
                if (!Nodes.IsValidIndex(RootNode)) { return MembershipFail(EError::Fault,TEXT("membership BVH root")); }
                MembershipStack[MembershipStackSize++] = FIntPoint(RootNode,0);
#if WITH_DEV_AUTOMATION_TESTS
                MembershipStackHighWaterForTest = FMath::Max(MembershipStackHighWaterForTest,MembershipStackSize);
#endif
                MembershipPhase = EMembershipPhase::Node;
            }
        }
        else if (MembershipPhase == EMembershipPhase::Node)
        {
            if (!MembershipStackSize)
            {
#if WITH_DEV_AUTOMATION_TESTS
                if (bMembershipEnumerateOnlyForTest)
                { bMembershipEnumerationDoneForTest = true; return {}; }
#endif
                MembershipShell = 0; MembershipPhase = EMembershipPhase::Shells; continue;
            }
            const FIntPoint Entry = MembershipStack[--MembershipStackSize];
            MembershipStack[MembershipStackSize] = FIntPoint(INDEX_NONE,0);
            MembershipNode = Entry.X; MembershipNodeDepth = Entry.Y;
            ++CountersValue.MembershipNodeVisits;
            if (!Nodes.IsValidIndex(MembershipNode) || MembershipNodeDepth < 0 ||
                MembershipNodeDepth > MembershipMaxDepth || ++MembershipVisits > Nodes.Num())
            { return MembershipFail(EError::Fault,TEXT("membership BVH traversal structure")); }
            MembershipSlab = MembershipSlabStep = 0;
            bMembershipBoundaryBox = bMembershipCrossingBox = true;
            MembershipPhase = EMembershipPhase::Slab;
        }
        else if (MembershipPhase == EMembershipPhase::Slab)
        {
            if (MembershipSlab == 6)
            {
                if (!bMembershipBoundaryBox && !bMembershipCrossingBox)
                { MembershipPhase = EMembershipPhase::Node; continue; }
                const FBvhNode& N = Nodes[MembershipNode];
                if (N.Count > 0)
                {
                    if (N.Count > 8 || N.First < 0 || N.First > TriangleOrder.Num()-N.Count ||
                        N.Left != INDEX_NONE || N.Right != INDEX_NONE)
                    { return MembershipFail(EError::Fault,TEXT("membership BVH leaf")); }
                    MembershipLeaf = 0; MembershipPhase = EMembershipPhase::Leaf;
                }
                else
                {
                    if (N.Count != 0 || N.Left == N.Right || !Nodes.IsValidIndex(N.Left) ||
                        !Nodes.IsValidIndex(N.Right) || MembershipNodeDepth >= MembershipMaxDepth)
                    { return MembershipFail(EError::Fault,TEXT("membership BVH children")); }
                    MembershipPhase = EMembershipPhase::PushLeft;
                }
                continue;
            }
            const int32 Axis = MembershipSlab/2;
            const bool Upper = (MembershipSlab%2) != 0;
            if (MembershipSlabStep == 0)
            {
                const FBvhNode& N = Nodes[MembershipNode];
                const float Bound = Upper ? N.Bounds.Max[Axis] : N.Bounds.Min[Axis];
                if (!FMath::IsFinite(Bound) || N.Bounds.Min[Axis] > N.Bounds.Max[Axis])
                { return MembershipFail(EError::Fault,TEXT("membership BVH finite slab")); }
                MembershipSlabSign = 2; bMembershipBoundValid = false;
                if (bMembershipIntervalValid[Axis])
                {
                    uint32 Bits = 0; FMemory::Memcpy(&Bits,&Bound,sizeof(Bits));
                    bMembershipBoundValid = DecodeDyadicInterval(Bits,1,MembershipIntervalExponent[Axis],MembershipBoundInterval);
                }
                MembershipSlabStep = 3;
            }
            else if (MembershipSlabStep == 3)
            {
                if (bMembershipBoundValid && bMembershipIntervalValid[Axis])
                {
                    const int64 Lo = MembershipCenterIntervals[Axis].Lo-2*MembershipBoundInterval.Hi;
                    const int64 Hi = MembershipCenterIntervals[Axis].Hi-2*MembershipBoundInterval.Lo;
                    if (Lo>0) { MembershipSlabSign = 1; }
                    else if (Hi<0) { MembershipSlabSign = -1; }
                }
                MembershipSlabStep = MembershipSlabSign==2 ? 4 : 2;
            }
            else if ((MembershipSlabStep == 4 || MembershipSlabStep == 1) &&
                (!bMembershipCenterValid || MembershipCenterCell != MembershipCellIndex))
            {
                if (bMembershipArithmetic || MembershipCenterReturn != EMembershipCenterReturn::None)
                { return MembershipFail(EError::InvalidState,TEXT("membership center slab request")); }
                bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
                MembershipCenterReturn = EMembershipCenterReturn::Slab;
                MembershipPhase = EMembershipPhase::Center;
            }
            else if (MembershipSlabStep == 4)
            {
                const FBvhNode& N = Nodes[MembershipNode];
                const float Bound = Upper ? N.Bounds.Max[Axis] : N.Bounds.Min[Axis];
                const FResult RLocal = MembershipCursor->Start(EExactOp::Decode,108,0,0,Bound);
                if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("membership slab decode")); }
                MembershipSlabStep = 1;
            }
            else if (MembershipSlabStep == 1)
            {
                const FResult RLocal = MembershipCursor->Start(EExactOp::Subtract,109,100+Axis,108);
                if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("membership exact slab difference")); }
                MembershipSlabStep = 2;
            }
            else
            {
                const int32 S = MembershipSlabSign==2 ? MembershipCursor->Sign(109) : MembershipSlabSign;
                if (Upper ? S > 0 : S < 0) { bMembershipBoundaryBox = false; }
                if (Axis == 0)
                {
                    if (Upper && S >= 0) { bMembershipCrossingBox = false; }
                }
                else if (Upper ? S >= 0 : S < 0) { bMembershipCrossingBox = false; }
                ++MembershipSlab; MembershipSlabStep = 0;
            }
        }
        else if (MembershipPhase == EMembershipPhase::PushLeft || MembershipPhase == EMembershipPhase::PushRight)
        {
            if (MembershipStackSize >= MembershipStackCapacity)
            { return MembershipFail(EError::Fault,TEXT("membership BVH fixed stack")); }
            const FBvhNode& N = Nodes[MembershipNode];
            const bool Left = MembershipPhase == EMembershipPhase::PushLeft;
            MembershipStack[MembershipStackSize++] = FIntPoint(Left ? N.Left : N.Right,MembershipNodeDepth+1);
#if WITH_DEV_AUTOMATION_TESTS
            MembershipStackHighWaterForTest = FMath::Max(MembershipStackHighWaterForTest,MembershipStackSize);
#endif
            MembershipPhase = Left ? EMembershipPhase::PushRight : EMembershipPhase::Node;
        }
        else if (MembershipPhase == EMembershipPhase::Leaf)
        {
            const FBvhNode& N = Nodes[MembershipNode];
            if (MembershipLeaf == N.Count) { MembershipPhase = EMembershipPhase::Node; continue; }
            ++CountersValue.MembershipLeafAttempts;
            MembershipTriangle = TriangleOrder[N.First+MembershipLeaf++];
            if (!WorkTriangles.IsValidIndex(MembershipTriangle))
            { return MembershipFail(EError::Fault,TEXT("membership BVH triangle index")); }
#if WITH_DEV_AUTOMATION_TESTS
            if (MembershipTraceForTest)
            {
                if (MembershipTraceCountForTest >= MembershipTraceCapacityForTest)
                { return MembershipFail(EError::Capacity,TEXT("test-only candidate trace capacity")); }
                MembershipTraceForTest[MembershipTraceCountForTest++] = MembershipTriangle;
            }
            if (bMembershipEnumerateOnlyForTest) { continue; }
#endif
            MembershipPC = 0; MembershipTriangleFilterPC = 0;
            MembershipPhase = EMembershipPhase::TriangleFilter;
        }
        else if (MembershipPhase == EMembershipPhase::TriangleFilter)
        {
            // Each dispatch is one paid bounded record, including init, miss and decision.
            // Decode bounds are 2^19; twice-center bounds are 3*2^19, so each
            // doubled vertex-center endpoint is <=5*2^19. Products <=25*2^38,
            // determinant endpoints <=50*2^38 < 2^44: all arithmetic fits int64.
            const int32 PC = MembershipTriangleFilterPC++;
            auto Fallback = [this]() { MembershipPC = 0; MembershipPhase = EMembershipPhase::Triangle; };
            auto Reject = [this]()
            {
                ++CountersValue.MembershipTriangleTests; ++CountersValue.MembershipEarlyRejections;
                MembershipPhase = EMembershipPhase::Leaf;
            };
            if (PC == 0)
            {
                MembershipTriangleEdgeSigns = 0;
                if (!bMembershipIntervalValid[1] || !bMembershipIntervalValid[2]) { Fallback(); }
            }
            else if (PC <= 12)
            {
                const int32 K = (PC-1)/2, Axis = 1+K%2;
                if ((PC-1)%2 == 0)
                {
                    const FSourceTriangle& T = WorkTriangles[MembershipTriangle];
                    const uint32 Vertex = K/2==0 ? T.A : K/2==1 ? T.B : T.C;
                    const float Value = WorldVertices[Vertex][Axis];
                    uint32 Bits = 0; FMemory::Memcpy(&Bits,&Value,sizeof(Bits));
                    if (!DecodeDyadicInterval(Bits,1,MembershipIntervalExponent[Axis],MembershipTriangleProducts[0]))
                    { Fallback(); }
                }
                else
                {
                    const FSurfaceInterval V = MembershipTriangleProducts[0], C = MembershipCenterIntervals[Axis];
                    MembershipTriangleIntervals[K] = {2*V.Lo-C.Hi,2*V.Hi-C.Lo};
                }
            }
            else if (PC == 13)
            {
                const auto* Q = MembershipTriangleIntervals;
                // Negating all signs gives exact slots 37/44/51 and 38/45/52.
                if ((Q[0].Lo>0 && Q[2].Lo>0 && Q[4].Lo>0) ||
                    (Q[0].Hi<0 && Q[2].Hi<0 && Q[4].Hi<0) ||
                    (Q[1].Lo>0 && Q[3].Lo>0 && Q[5].Lo>0) ||
                    (Q[1].Hi<0 && Q[3].Hi<0 && Q[5].Hi<0)) { Reject(); }
            }
            else if (PC <= 25)
            {
                const int32 Edge = (PC-14)/4, Step = (PC-14)%4;
                const int32 A = Edge*2, B = ((Edge+1)%3)*2;
                if (Step < 2)
                {
                    // cross(A-center,B-center) equals cross(B-A,center-A):
                    // ContainmentProgram slots 41,48,55, respectively, times
                    // positive 4*2^(18-YExponent)*2^(18-ZExponent).
                    const FSurfaceInterval X = MembershipTriangleIntervals[A+Step];
                    const FSurfaceInterval Y = MembershipTriangleIntervals[B+1-Step];
                    const int64 ProductLoLo = X.Lo*Y.Lo, ProductLoHi = X.Lo*Y.Hi, ProductHiLo = X.Hi*Y.Lo, ProductHiHi = X.Hi*Y.Hi;
                    MembershipTriangleProducts[Step] = {
                        FMath::Min(FMath::Min(ProductLoLo,ProductLoHi),FMath::Min(ProductHiLo,ProductHiHi)),
                        FMath::Max(FMath::Max(ProductLoLo,ProductLoHi),FMath::Max(ProductHiLo,ProductHiHi))};
                }
                else if (Step == 2)
                {
                    const FSurfaceInterval X = MembershipTriangleProducts[0], Y = MembershipTriangleProducts[1];
                    MembershipTriangleProducts[0] = {X.Lo-Y.Hi,X.Hi-Y.Lo};
                }
                else
                {
                    const FSurfaceInterval E = MembershipTriangleProducts[0];
                    if (E.Lo>0) { MembershipTriangleEdgeSigns |= 1; }
                    else if (E.Hi<0) { MembershipTriangleEdgeSigns |= 2; }
                    else { Fallback(); continue; } // Unknown or equality: pristine exact path.
                    if (MembershipTriangleEdgeSigns == 3) { Reject(); }
                }
            }
            else if (PC == 26)
            {
                MembershipRayNormalSign = MembershipRayPlaneSign = 0;
                if (!bMembershipIntervalValid[0]) { Fallback(); }
            }
            else if (PC <= 32)
            {
                const int32 VertexIndex = (PC-27)/2;
                if ((PC-27)%2 == 0)
                {
                    const FSourceTriangle& T = WorkTriangles[MembershipTriangle];
                    const uint32 Vertex = VertexIndex==0 ? T.A : VertexIndex==1 ? T.B : T.C;
                    const float Value = WorldVertices[Vertex][0];
                    uint32 Bits = 0; FMemory::Memcpy(&Bits,&Value,sizeof(Bits));
                    if (!DecodeDyadicInterval(Bits,1,MembershipIntervalExponent[0],MembershipTriangleProducts[0]))
                    { Fallback(); }
                }
                else
                {
                    const FSurfaceInterval V = MembershipTriangleProducts[0], C = MembershipCenterIntervals[0];
                    MembershipRaySlots[3*VertexIndex] = {2*V.Lo-C.Hi,2*V.Hi-C.Lo};
                }
            }
            else if (PC <= 41)
            {
                const int32 K = PC-33, Axis = K%3;
                const FSurfaceInterval Q = Axis==0 ? MembershipRaySlots[K] :
                    MembershipTriangleIntervals[2*(K/3)+Axis-1];
                constexpr int64 Divisor = 128;
                constexpr int64 RawCap = int64(5)<<19;
                if (Q.Lo < -RawCap || Q.Hi > RawCap || Q.Lo > Q.Hi) { Fallback(); }
                else
                {
                    MembershipRaySlots[K] = {
                        Q.Lo/Divisor - (Q.Lo%Divisor<0 ? 1 : 0),
                        Q.Hi/Divisor + (Q.Hi%Divisor>0 ? 1 : 0)};
                }
            }
            else if (PC <= 44) { MembershipRaySlots[PC-33] = {}; }
            else if (PC <= 67)
            {
                const FContainmentInstruction& I = ContainmentProgram[PC-33];
                const FSurfaceInterval X = MembershipRaySlots[I.A], Y = MembershipRaySlots[I.B];
                if (I.Op == EExactOp::Subtract) { MembershipRaySlots[I.D] = {X.Lo-Y.Hi,X.Hi-Y.Lo}; }
                else if (I.Op == EExactOp::Add) { MembershipRaySlots[I.D] = {X.Lo+Y.Lo,X.Hi+Y.Hi}; }
                else
                {
                    const int64 P00=X.Lo*Y.Lo, P01=X.Lo*Y.Hi, P10=X.Hi*Y.Lo, P11=X.Hi*Y.Hi;
                    MembershipRaySlots[I.D] = {
                        FMath::Min(FMath::Min(P00,P01),FMath::Min(P10,P11)),
                        FMath::Max(FMath::Max(P00,P01),FMath::Max(P10,P11))};
                }
            }
            else if (PC == 68 || PC == 69)
            {
                const FSurfaceInterval S = MembershipRaySlots[PC==68 ? 23 : 34];
                const int32 Sign = S.Lo>0 ? 1 : S.Hi<0 ? -1 : 0;
                if (!Sign) { Fallback(); }
                else if (PC==68) { MembershipRayNormalSign = Sign; }
                else { MembershipRayPlaneSign = Sign; }
            }
            else
            {
                const int32 EdgeSign = MembershipTriangleEdgeSigns==1 ? 1 : -1;
                if (EdgeSign==MembershipRayNormalSign && MembershipRayPlaneSign!=MembershipRayNormalSign)
                { MembershipParity[TriangleShell[MembershipTriangle]] ^= 1; }
                ++CountersValue.MembershipTriangleTests;
                MembershipPC=0; MembershipPhase=EMembershipPhase::Leaf;
            }
        }
        else if (MembershipPhase == EMembershipPhase::Triangle)
        {
            const FResult RLocal = PumpMembershipPredicate();
            if (RLocal.Error != EError::None) { return MembershipFail(RLocal.Error,TEXT("membership predicate")); }
        }
        else if (MembershipPhase == EMembershipPhase::Decide)
        {
            ++CountersValue.MembershipTriangleTests;
            const int32 Shell = TriangleShell[MembershipTriangle];
            const int32 Plane = MembershipCursor->Sign(ContainmentPlaneSlot);
            bool Boundary = false;
            if (!Plane)
            {
                for (int32 Axis = 0; Axis<(MembershipCursor->Sign(ContainmentNormalSlots[0]) ? 1 : 3); ++Axis)
                {
                    if (!MembershipCursor->Sign(ContainmentNormalSlots[Axis])) { continue; }
                    const int32 E0=MembershipCursor->Sign(ContainmentEdgeSlots[Axis*3]);
                    const int32 E1=MembershipCursor->Sign(ContainmentEdgeSlots[Axis*3+1]);
                    const int32 E2=MembershipCursor->Sign(ContainmentEdgeSlots[Axis*3+2]);
                    if ((E0>=0 && E1>=0 && E2>=0) || (E0<=0 && E1<=0 && E2<=0)) { Boundary = true; }
                }
            }
            FCellMembership& Cell = MembershipCells[MembershipCellIndex];
            if (Boundary)
            {
                if (!Cell.BoundaryReferences) { Cell.BoundaryShell=Shell; Cell.BoundaryTriangle=MembershipTriangle; }
                else if (Cell.BoundaryShell != Shell)
                { return MembershipFail(EError::AmbiguousParity,TEXT("certified disjoint shells share center")); }
                ++Cell.BoundaryReferences;
            }
            const int32 N = MembershipCursor->Sign(ContainmentNormalSlots[0]);
            if (N)
            {
                int32 PerturbedPlane = Plane;
                for (int32 Axis=0; !PerturbedPlane && Axis<3; ++Axis)
                { PerturbedPlane=MembershipCursor->Sign(ContainmentNormalSlots[Axis]); }
                bool InsideLocal = true;
                for (int32 Edge=0; Edge<3; ++Edge)
                {
                    int32 E=MembershipCursor->Sign(ContainmentEdgeSlots[Edge]);
                    if (!E) { E=-MembershipCursor->Sign(35+Edge*7+1); }
                    if (!E) { E=MembershipCursor->Sign(35+Edge*7); }
                    if (!E || E!=N) { InsideLocal=false; }
                }
                if (InsideLocal && PerturbedPlane!=N) { MembershipParity[Shell] ^= 1; }
            }
            MembershipPC=0; MembershipPhase=EMembershipPhase::Leaf;
        }
        else if (MembershipPhase == EMembershipPhase::Shells)
        {
            if (MembershipShell < MembershipParity.Num())
            {
                const int32 Shell=MembershipShell++;
                if (!MembershipParity[Shell]) { continue; }
                ++MembershipInsideCount;
                if (MembershipDeepest==INDEX_NONE || ContainmentShells[Shell].Depth>ContainmentShells[MembershipDeepest].Depth)
                { MembershipDeepest=Shell; }
            }
            else { MembershipPhase=EMembershipPhase::Store; }
        }
        else if (MembershipPhase == EMembershipPhase::Store)
        {
            FCellMembership& Cell=MembershipCells[MembershipCellIndex];
            if (Cell.BoundaryReferences)
            {
                Cell.Region=ECenterRegion::Boundary;
                Cell.DeepestShell=Cell.BoundaryShell; Cell.Depth=ContainmentShells[Cell.BoundaryShell].Depth;
            }
            else
            {
                if (MembershipDeepest!=INDEX_NONE && MembershipInsideCount!=ContainmentShells[MembershipDeepest].Depth+1)
                { return MembershipFail(EError::AmbiguousParity,TEXT("center containment chain inconsistent")); }
                Cell.DeepestShell=MembershipDeepest;
                Cell.Depth=MembershipDeepest==INDEX_NONE ? INDEX_NONE : ContainmentShells[MembershipDeepest].Depth;
                Cell.Region=MembershipDeepest==INDEX_NONE ? ECenterRegion::Exterior :
                    ContainmentShells[MembershipDeepest].bCavity ? ECenterRegion::Cavity : ECenterRegion::Solid;
            }
            ++MembershipCellIndex; MembershipPC=0;
            MembershipTriangleFilterPC = 0; MembershipTriangleEdgeSigns = 0;
            MembershipRayNormalSign = MembershipRayPlaneSign = 0;
            bMembershipIntervalValid[0] = bMembershipIntervalValid[1] = bMembershipIntervalValid[2] = false;
            bMembershipBoundValid = false; MembershipSlabSign = 2;
            bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
            MembershipCenterReturn = EMembershipCenterReturn::None;
            MembershipPhase=MembershipCellIndex==MembershipCells.Num() ? EMembershipPhase::Publish : EMembershipPhase::CellPrepare;
        }
        else
        {
            if (MembershipPhase!=EMembershipPhase::Publish || !MembershipCursor->IsInitialized() || bMembershipArithmetic ||
                bMembershipCenterValid || MembershipCenterCell != INDEX_NONE ||
                MembershipCenterReturn != EMembershipCenterReturn::None || MembershipCellIndex!=MembershipCells.Num())
            {
                return MembershipFail(EError::InvalidState,*FString::Printf(
                    TEXT("membership terminal guard phase=%d cursor=%d arithmetic=%d center=%d cell=%d return=%d index=%d/%d"),
                    int32(MembershipPhase),MembershipCursor ? int32(MembershipCursor->State()) : -1,
                    bMembershipArithmetic ? 1 : 0,bMembershipCenterValid ? 1 : 0,MembershipCenterCell,
                    int32(MembershipCenterReturn),MembershipCellIndex,MembershipCells.Num()));
            }
            MembershipValue.Identity=IdentityValue; MembershipValue.Cells=MembershipCells.Num();
            MembershipValue.bVerified=true; Stage=EStage::MembershipCertified;
            bMembershipIntervalValid[0] = bMembershipIntervalValid[1] = bMembershipIntervalValid[2] = false;
            bMembershipBoundValid = false; MembershipSlabSign = 2; MembershipIntervalPC = 0;
            MembershipTriangleFilterPC = 0; MembershipTriangleEdgeSigns = 0;
            MembershipRayNormalSign = MembershipRayPlaneSign = 0;
            bMembershipCenterValid = false; MembershipCenterCell = INDEX_NONE; MembershipCenterPC = 0;
            MembershipCenterReturn = EMembershipCenterReturn::None;
            MembershipCursor.Reset(); MembershipParity.Empty(); MembershipScratchCharge.Reset(); return {};
        }
    }
    return {};
}

void FSourceJob::ReleaseSurface()
{
    SurfaceCursor.Reset(); SurfaceRefs.Empty(); SurfaceScratchCharge.Reset(); SurfaceCharge.Reset();
    for (auto& Chunk : SurfaceChunks) { Chunk.Reset(); } // <=128 teardown descriptors, no raster work.
    SurfaceValue = {}; bSurfaceArithmetic = false; SurfaceFaultAfter = -1;
    bSurfaceTriangleCached = false; SurfaceCachedAxes = SurfaceCachedProjections = 0;
    bSurfaceFilterReady=bSurfaceFilterUsable=false;
    bSurfaceBoundaryCertified=false; SurfaceBoundaryPC=0;
    SurfaceBoundaryLowSign=SurfaceBoundaryHighSign=2;
    SurfaceCandidateProofs=0;
    SurfaceFilterPC=0; SurfaceFilterAxis=INDEX_NONE; SurfaceFilterExponent=-149;
}
FResult FSourceJob::SurfaceFail(EError Error, const TCHAR* Detail)
{
    ReleaseSurface(); Failure = {Error,Detail}; Stage = EStage::SurfaceFailed;
    // Unlike general preparation failure, retain certified immutable geometry and previous Output.
    return Failure;
}
FResult FSourceJob::BeginSurfaceMarking(int64 MaxWork, int32 ReferenceLimit)
{
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    if (Stage != EStage::ContainmentCertified || !ContainmentValue.bVerified ||
        !(ContainmentValue.Identity == IdentityValue) || !TopologyValue.bGeometryIntersectionVerified)
    { return {EError::InvalidState,TEXT("surface requires intersection and containment certificates")}; }
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests || ReferenceLimit <= 0 || ReferenceLimit > RuneRoomSparseVoxel::MaxCells)
    { return {EError::Capacity,TEXT("surface work/reference ceiling")}; }
    ReleaseSurface();
    if (!ReserveArray(uint64(ReferenceLimit)*sizeof(FSurfaceReference),SurfaceCharge) ||
        !ReserveArray(sizeof(FExactCursor),SurfaceScratchCharge))
    { return SurfaceFail(EError::Budget,TEXT("surface staging reservation")); }
    SurfaceRefs.Reserve(ReferenceLimit);
    if (SurfaceRefs.GetAllocatedSize() > SurfaceCharge.GetBytes() || sizeof(FExactCursor) > SurfaceScratchCharge.GetBytes())
    { return SurfaceFail(EError::Budget,TEXT("surface staging allocator")); }
    SurfaceCursor = MakeUnique<FExactCursor>();
    const FResult RLocal = SurfaceCursor->Begin(Budget.ToSharedRef(),107);
    if (RLocal.Error != EError::None) { return SurfaceFail(RLocal.Error,TEXT("surface exact arena")); }
    SurfaceLimit = MaxWork; SurfaceReferenceLimit = ReferenceLimit;
    SurfaceTriangle = SurfaceAxis = SurfaceBoundary = SurfacePC = 0;
    CountersValue.SurfaceWork = CountersValue.SurfaceCandidates = CountersValue.SurfaceMarks = 0;
    Failure = {}; SurfacePhase = ESurfacePhase::Triangle; Stage = EStage::MarkingSurface;
    return {};
}
const FSurfaceCell* FSourceJob::SurfaceCell(const FIntVector& C) const
{
    if (!IsSurfaceMarked() || C.X < 0 || C.Y < 0 || C.Z < 0 || C.X >= Voxel.Dimensions.X ||
        C.Y >= Voxel.Dimensions.Y || C.Z >= Voxel.Dimensions.Z) { return nullptr; }
    const int32 NX = (Voxel.Dimensions.X+15)/16, NY = (Voxel.Dimensions.Y+15)/16;
    const int32 Chunk = C.X/16 + NX*(C.Y/16 + NY*(C.Z/16));
    const int32 Local = C.X%16 + 16*(C.Y%16 + 16*(C.Z%16));
    return SurfaceChunks[Chunk] ? &SurfaceChunks[Chunk]->Cells[Local] : nullptr;
}
// Surface-only fixed-scale integer enclosures. Each call is ONE paid surface record.
// Decoded endpoints <= 2^19, edges <= 2^20, normal components <= 2^41.
// Cell-bound endpoints <= 2^20; normal products <= 2^61, two-term sums <= 2^62,
// three-term sums <= 3*2^61 < 2^63. Triangle projections <= 3*2^60.
// Edge x unit axes <= 2^20; support min/max cannot enlarge endpoint bounds.
// A common positive dyadic scale is omitted; axis scales may differ without
// changing SAT signs. No floating arithmetic or rounding-mode assumptions.
// Shared binary32 * nonnegative integer enclosure, BEFORE quantization.
// Each caller pays a scheduler record. The common positive dyadic scale is
// 2^(SurfaceFilterExponent-FractionBits); no floating rounding assumptions.
bool FSourceJob::DecodeSurfaceInterval(uint32 B, uint32 Index, FSurfaceInterval& Out) const
{
    return DecodeDyadicInterval(B,Index,SurfaceFilterExponent,Out);
}
bool FSourceJob::DecodeDyadicInterval(uint32 B, uint32 Index, int32 Exponent, FSurfaceInterval& Out)
{
    constexpr int32 FractionBits = 18;
    constexpr int32 OperandBits = FractionBits+1;
    constexpr uint64 OperandLimit = uint64(1)<<OperandBits;
    static_assert(FractionBits>=0 && FractionBits<=18, "Surface interval int64 bound");
    const int32 E=int32((B>>23)&255);
    if (E==255 || Index>uint32(MAX_int32)) { return false; }
    const uint64 M=uint64((B&0x7fffff)|(E?0x800000:0))*Index;
    const int32 Shift=(E?E-150:-149)-(Exponent-FractionBits);
    uint64 LowerMagnitude=0,UpperMagnitude=0;
    if (!M) { Out={0,0}; return true; }
    if (Shift>=0)
    {
        if (Shift>OperandBits || M>(OperandLimit>>Shift)) { return false; }
        LowerMagnitude=UpperMagnitude=M<<Shift;
    }
    else if (-Shift>=64) { UpperMagnitude=1; }
    else
    {
        const int32 RightShift=-Shift;
        LowerMagnitude=M>>RightShift; UpperMagnitude=LowerMagnitude+((M&((uint64(1)<<RightShift)-1))?1:0);
    }
    if (UpperMagnitude>OperandLimit) { return false; }
    Out=(B>>31)?FSurfaceInterval{-int64(UpperMagnitude),-int64(LowerMagnitude)}:FSurfaceInterval{int64(LowerMagnitude),int64(UpperMagnitude)};
    return true;
}
void FSourceJob::PumpSurfaceFilterRecord()
{
    auto Add = [](FSurfaceInterval X, FSurfaceInterval Y) -> FSurfaceInterval
    { return {X.Lo+Y.Lo,X.Hi+Y.Hi}; };
    auto Sub = [](FSurfaceInterval X, FSurfaceInterval Y) -> FSurfaceInterval
    { return {X.Lo-Y.Hi,X.Hi-Y.Lo}; };
    auto Mul = [](FSurfaceInterval X, FSurfaceInterval Y) -> FSurfaceInterval
    {
        const int64 A=X.Lo*Y.Lo, B=X.Lo*Y.Hi, C=X.Hi*Y.Lo, D=X.Hi*Y.Hi;
        return {FMath::Min(FMath::Min(A,B),FMath::Min(C,D)),
                FMath::Max(FMath::Max(A,B),FMath::Max(C,D))};
    };
    auto BitsOf = [](float V) -> uint32
    { uint32 B=0; FMemory::Memcpy(&B,&V,sizeof(B)); return B; };
    auto Decode = [this](uint32 B, uint32 Index, FSurfaceInterval& Out) -> bool
    { return DecodeSurfaceInterval(B,Index,Out); };
    const auto& T=WorkTriangles[SurfaceTriangle];
    auto Input = [this,&T](int32 K) -> float
    {
        if (K<9) { return WorldVertices[K/3==0?T.A:(K/3==1?T.B:T.C)][K%3]; }
        return K<12?Voxel.Origin[K-9]:Voxel.CellSize[K-12];
    };
    if (SurfacePhase==ESurfacePhase::FilterPrepare)
    {
        const int32 P=SurfaceFilterPC++;
        if (P<15)
        {
            const uint32 B=BitsOf(Input(P)); const int32 E=int32((B>>23)&255);
            if (E==255 || (P>=12 && Voxel.Dimensions[P-12]<=0))
            { bSurfaceFilterUsable=false; SurfacePhase=ESurfacePhase::Axis; return; }
            const int32 Extra=P>=12?int32(FMath::CeilLogTwo(uint32(Voxel.Dimensions[P-12]))):0;
            SurfaceFilterExponent=FMath::Max(SurfaceFilterExponent,(E?E-127:-126)+Extra);
        }
        else if (P<27)
        {
            const int32 K=P-15;
            if (!Decode(BitsOf(Input(K)),1,SurfaceFilterPoints[K]))
            { bSurfaceFilterUsable=false; SurfacePhase=ESurfacePhase::Axis; }
        }
        else if (P<36)
        {
            const int32 K=P-27, E=K/3, A=K%3;
            SurfaceFilterEdges[K]=Sub(SurfaceFilterPoints[3*((E+1)%3)+A],SurfaceFilterPoints[3*E+A]);
        }
        else if (P<153)
        {
            const int32 K=(P-36)/3, Step=(P-36)%3, Axis=K/3, Component=K%3;
            if (Axis<3)
            {
                if (Step==2) { SurfaceFilterAxes[K]={Axis==Component?1:0,Axis==Component?1:0}; }
                return;
            }
            const int32 U=(Component+1)%3,V=(Component+2)%3;
            const int32 Edge=Axis==3?0:(Axis-4)/3, Basis=Axis==3?0:(Axis-4)%3;
            const FSurfaceInterval RightU=Axis==3?SurfaceFilterEdges[3+U]:FSurfaceInterval{U==Basis?1:0,U==Basis?1:0};
            const FSurfaceInterval RightV=Axis==3?SurfaceFilterEdges[3+V]:FSurfaceInterval{V==Basis?1:0,V==Basis?1:0};
            if (Step==0) { SurfaceFilterScratch[0]=Mul(SurfaceFilterEdges[3*Edge+U],RightV); }
            else if (Step==1) { SurfaceFilterScratch[1]=Mul(SurfaceFilterEdges[3*Edge+V],RightU); }
            else { SurfaceFilterAxes[K]=Sub(SurfaceFilterScratch[0],SurfaceFilterScratch[1]); }
        }
        else if (P<348)
        {
            const int32 K=(P-153)/5, Step=(P-153)%5, Axis=K/3, Vertex=K%3;
            if (Step<3) { SurfaceFilterScratch[Step]=Mul(SurfaceFilterAxes[3*Axis+Step],SurfaceFilterPoints[3*Vertex+Step]); }
            else if (Step==3) { SurfaceFilterScratch[3]=Add(SurfaceFilterScratch[0],SurfaceFilterScratch[1]); }
            else { SurfaceFilterProjections[K]=Add(SurfaceFilterScratch[3],SurfaceFilterScratch[2]); }
        }
        else
        { bSurfaceFilterReady=bSurfaceFilterUsable=true; SurfacePhase=ESurfacePhase::Axis; }
        return;
    }
    // Fallback preserves only this candidate's certified non-separation bits.
    // Candidate initialized exact control state; no exact slot/cache bit was touched.
    auto Fallback = [this]() { SurfacePhase=ESurfacePhase::Overlap; };
    if (SurfaceFilterAxis==INDEX_NONE)
    {
        const int32 K=SurfaceFilterPC++, A=K/2;
        const int64 Index=int64(SurfaceAt[A])+(K%2);
        FSurfaceInterval Product;
        if (Index<0 || Index>MAX_int32 ||
            !Decode(BitsOf(Voxel.CellSize[A]),uint32(Index),Product)) { Fallback(); return; }
        SurfaceFilterBounds[K]=Add(SurfaceFilterPoints[9+A],Product);
        if (SurfaceFilterPC==6) { SurfaceFilterAxis=0; SurfaceFilterPC=0; }
        return;
    }
    const int32 Axis=SurfaceFilterAxis, P=SurfaceFilterPC++;
    if (P<9)
    {
        const int32 Component=P/3, Step=P%3;
        const FSurfaceInterval A=SurfaceFilterAxes[3*Axis+Component];
        if (Step<2)
        { SurfaceFilterScratch[Step]=Mul(A,SurfaceFilterBounds[2*Component+Step]); }
        else
        {
            const FSurfaceInterval EndpointLow=SurfaceFilterScratch[0], EndpointHigh=SurfaceFilterScratch[1];
            // min/max of both endpoint products encloses the exact support,
            // including uncertain axis signs (no rounded-box substitution).
            const FSurfaceInterval Min={FMath::Min(EndpointLow.Lo,EndpointHigh.Lo),FMath::Min(EndpointLow.Hi,EndpointHigh.Hi)};
            const FSurfaceInterval Max={FMath::Max(EndpointLow.Lo,EndpointHigh.Lo),FMath::Max(EndpointLow.Hi,EndpointHigh.Hi)};
            SurfaceFilterScratch[2]=Component?Add(SurfaceFilterScratch[2],Min):Min;
            SurfaceFilterScratch[3]=Component?Add(SurfaceFilterScratch[3],Max):Max;
        }
        return;
    }
    if (P<12)
    {
        const FSurfaceInterval V=SurfaceFilterProjections[3*Axis+P-9];
        if (P==9) { SurfaceFilterScratch[4]=SurfaceFilterScratch[5]=V; }
        else
        {
            auto& Min=SurfaceFilterScratch[4]; auto& Max=SurfaceFilterScratch[5];
            Min={FMath::Min(Min.Lo,V.Lo),FMath::Min(Min.Hi,V.Hi)};
            Max={FMath::Max(Max.Lo,V.Lo),FMath::Max(Max.Hi,V.Hi)};
        }
        return;
    }
    const auto BMin=SurfaceFilterScratch[2], BMax=SurfaceFilterScratch[3];
    const auto TMin=SurfaceFilterScratch[4], TMax=SurfaceFilterScratch[5];
    const bool Zero=SurfaceFilterAxes[3*Axis].Lo==0 && SurfaceFilterAxes[3*Axis].Hi==0 &&
        SurfaceFilterAxes[3*Axis+1].Lo==0 && SurfaceFilterAxes[3*Axis+1].Hi==0 &&
        SurfaceFilterAxes[3*Axis+2].Lo==0 && SurfaceFilterAxes[3*Axis+2].Hi==0;
    if (TMax.Hi<BMin.Lo || BMax.Hi<TMin.Lo) { SurfacePhase=ESurfacePhase::Advance; return; }
    // Enclosure intersection is NOT sufficient: require inner inequalities.
    // Equality/uncertainty leaves this axis unresolved, retaining closed contacts.
    // Keep examining the other axes: uncertainty cannot revoke their sound proofs.
    if (Zero || (TMax.Lo>BMin.Hi && BMax.Lo>TMin.Hi))
    { SurfaceCandidateProofs |= uint16(1u<<Axis); }
    if (++SurfaceFilterAxis==13)
    { SurfacePhase=SurfaceCandidateProofs==uint16(0x1fff)?ESurfacePhase::Store:ESurfacePhase::Overlap; }
    SurfaceFilterPC=0;
}
// One counted scheduler record; all arithmetic runs in the persistent limb cursor.
FResult FSourceJob::PumpSurfaceOverlapRecord()
{
    if (bSurfaceArithmetic) { bSurfaceArithmetic = false; ++SurfaceSatPC; return {}; }
    auto Start = [this](EExactOp Op, int32 D, int32 A=0, int32 B=1, float V=0.f)
    {
        const FResult R = SurfaceCursor->Start(Op,D,A,B,V);
        if (R.Error == EError::None) { bSurfaceArithmetic = true; }
        return R;
    };
    if (SurfaceSatAxis == INDEX_NONE)
    {
        // slots: vertices0..8, closed bounds9..14, edges15..23;
        // scratch27..30, zero45, unit46. No destination aliases an operand.
        if (SurfaceSatPC == 0 && bSurfaceTriangleCached) { SurfaceSatPC=9; return {}; }
        if (SurfaceSatPC < 9)
        {
            const auto& T = WorkTriangles[SurfaceTriangle];
            const uint32 V = SurfaceSatPC/3 == 0 ? T.A : (SurfaceSatPC/3 == 1 ? T.B : T.C);
            return Start(EExactOp::Decode,SurfaceSatPC,0,1,WorldVertices[V][SurfaceSatPC%3]);
        }
        if (SurfaceSatPC < 27)
        {
            const int32 A=(SurfaceSatPC-9)/6, P=(SurfaceSatPC-9)%6;
            switch (P)
            {
            case 0: return Start(EExactOp::Decode,27,0,1,Voxel.Origin[A]);
            case 1: return Start(EExactOp::Decode,28,0,1,Voxel.CellSize[A]);
            case 2: return Start(EExactOp::Decode,29,0,1,float(SurfaceAt[A]));
            case 3: return Start(EExactOp::Multiply,30,28,29);
            case 4: return Start(EExactOp::Add,9+2*A,27,30);
            default: return Start(EExactOp::Add,10+2*A,9+2*A,28);
            }
        }
        if (SurfaceSatPC == 27 && bSurfaceTriangleCached) { SurfaceSatPC=38; return {}; }
        if (SurfaceSatPC < 36)
        {
            const int32 E=(SurfaceSatPC-27)/3, A=(SurfaceSatPC-27)%3;
            return Start(EExactOp::Subtract,15+3*E+A,3*((E+1)%3)+A,3*E+A);
        }
        if (SurfaceSatPC < 38) { return Start(EExactOp::Decode,45+SurfaceSatPC-36,0,1,float(SurfaceSatPC-36)); }
        bSurfaceTriangleCached=true; SurfaceSatAxis=SurfaceSatPC=0; return {};
    }
    // ONE paid control record per reuse. Initialization above is deliberately
    // retained: unresolved axes need exact vertices, bounds, edges, zero/unit,
    // and subsequent candidates must see truthful triangle/axis/projection caches.
    // A skipped axis writes no exact cache bit or slot.
    if (SurfaceSatPC == 0 && (SurfaceCandidateProofs & uint16(1u<<SurfaceSatAxis)))
    {
        if (SurfaceSatAxis < 3) { SurfaceCoordinateOverlap |= uint8(1u<<SurfaceSatAxis); }
        if (++SurfaceSatAxis == 13) { SurfacePhase=ESurfacePhase::Store; }
        SurfaceSatPC=0; SurfaceSatDecision=0; SurfaceSatNonzero=0; SurfaceSatCoordinate=INDEX_NONE;
        return {};
    }
    if (SurfaceSatAxis < 3)
    {
        if (SurfaceSatPC < 6)
        {
            const int32 P = SurfaceSatPC;
            return Start(EExactOp::Subtract,39+P,3*(P%3)+SurfaceSatAxis,
                9+2*SurfaceSatAxis+(P<3?0:1));
        }
        const bool Below = SurfaceCursor->Sign(39)<0 && SurfaceCursor->Sign(40)<0 && SurfaceCursor->Sign(41)<0;
        const bool Above = SurfaceCursor->Sign(42)>0 && SurfaceCursor->Sign(43)>0 && SurfaceCursor->Sign(44)>0;
        if (Below || Above) { SurfacePhase=ESurfacePhase::Advance; }
        else
        {
            SurfaceCoordinateOverlap |= uint8(1u<<SurfaceSatAxis);
            ++SurfaceSatAxis; SurfaceSatPC=0;
        }
        return {};
    }
    const int32 CacheBit=1<<(SurfaceSatAxis-3);
    const int32 AxisSlot=47+6*(SurfaceSatAxis-3);
    if (SurfaceSatPC == 0 && (SurfaceCachedAxes & CacheBit)) { SurfaceSatPC=9; return {}; }
    if (SurfaceSatPC < 9)
    {
        // Normal e0 cross e1, then all nine e_i cross box basis_j.
        const int32 Component=SurfaceSatPC/3, Step=SurfaceSatPC%3;
        const int32 U=(Component+1)%3, V=(Component+2)%3;
        const int32 Edge=SurfaceSatAxis==3?0:(SurfaceSatAxis-4)/3;
        const int32 Basis=SurfaceSatAxis==3?0:(SurfaceSatAxis-4)%3;
        const int32 RightU=SurfaceSatAxis==3?18+U:(U==Basis?46:45);
        const int32 RightV=SurfaceSatAxis==3?18+V:(V==Basis?46:45);
        if (Step==0) { return Start(EExactOp::Multiply,30,15+3*Edge+U,RightV); }
        if (Step==1) { return Start(EExactOp::Multiply,31,15+3*Edge+V,RightU); }
        return Start(EExactOp::Subtract,AxisSlot+Component,30,31);
    }
    if (SurfaceSatPC == 9 && !(SurfaceCachedAxes & CacheBit))
    { SurfaceCachedAxes |= CacheBit; return {}; }
    if (SurfaceSatPC == 9 && SurfaceSatDecision < 4)
    {
        if (SurfaceSatDecision < 3)
        {
            const int32 Component = SurfaceSatDecision++;
            if (SurfaceCursor->Sign(AxisSlot+Component) != 0)
            { ++SurfaceSatNonzero; SurfaceSatCoordinate=Component; }
        }
        else
        {
            ++SurfaceSatDecision;
            if (SurfaceSatNonzero == 0 || (SurfaceSatNonzero == 1 &&
                (SurfaceCoordinateOverlap & uint8(1u<<SurfaceSatCoordinate)) != 0))
            {
                if (SurfaceSatNonzero == 0) { ++CountersValue.SurfaceZeroAxisSkips; }
                else { ++CountersValue.SurfaceCoordinateAxisSkips; }
                if (++SurfaceSatAxis == 13) { SurfacePhase=ESurfacePhase::Store; }
                SurfaceSatPC=0; SurfaceSatDecision=0; SurfaceSatNonzero=0; SurfaceSatCoordinate=INDEX_NONE;
            }
        }
        return {};
    }
    if (SurfaceSatPC == 9 && (SurfaceCachedProjections & CacheBit)) { SurfaceSatPC=24; return {}; }
    if (SurfaceSatPC == 24 && !(SurfaceCachedProjections & CacheBit))
    { SurfaceCachedProjections |= CacheBit; return {}; }
    if (SurfaceSatPC < 34)
    {
        // Project triangle vertices and exact box support extrema, NOT rounded corners.
        const int32 Point=(SurfaceSatPC-9)/5, Step=(SurfaceSatPC-9)%5;
        if (Step < 3)
        {
            const int32 Coordinate=Point<3 ? 3*Point+Step :
                9+2*Step+((SurfaceCursor->Sign(AxisSlot+Step)<0) == (Point==3) ? 1 : 0);
            return Start(EExactOp::Multiply,30+Step,AxisSlot+Step,Coordinate);
        }
        if (Step==3) { return Start(EExactOp::Add,33,30,31); }
        return Start(EExactOp::Add,Point<3?AxisSlot+3+Point:34+Point,33,32);
    }
    if (SurfaceSatPC < 40)
    {
        const int32 P=SurfaceSatPC-34;
        return Start(EExactOp::Subtract,39+P,AxisSlot+3+P%3,P<3?37:38);
    }
    // Strict separation only: zero projections/axes and all boundary contacts survive.
    const bool Below=SurfaceCursor->Sign(39)<0 && SurfaceCursor->Sign(40)<0 && SurfaceCursor->Sign(41)<0;
    const bool Above=SurfaceCursor->Sign(42)>0 && SurfaceCursor->Sign(43)>0 && SurfaceCursor->Sign(44)>0;
    if (Below || Above) { SurfacePhase=ESurfacePhase::Advance; }
    else if (++SurfaceSatAxis==13) { SurfacePhase=ESurfacePhase::Store; }
    else
    {
        SurfaceSatPC=0; SurfaceSatDecision=0; SurfaceSatNonzero=0; SurfaceSatCoordinate=INDEX_NONE;
    }
    return {};
}

FResult FSourceJob::PumpSurfaceMarking()
{
    while (CountersValue.PumpUnits < ActivePumpLimit)
    {
        if (CountersValue.SurfaceWork >= SurfaceLimit) { return SurfaceFail(EError::WorkLimit,TEXT("surface work ceiling")); }
        if (SurfaceFaultAfter >= 0 && CountersValue.SurfaceWork >= SurfaceFaultAfter)
        { return SurfaceFail(EError::Fault,TEXT("surface injected fault")); }
        if (!Consume(1)) { return {}; }
        ++CountersValue.SurfaceWork;
        if (!SurfaceCursor) { return SurfaceFail(EError::InvalidState,TEXT("surface missing arena")); }
        if (!SurfaceCursor->IsInitialized())
        {
            int32 Used = 0; const FResult RLocal = SurfaceCursor->Pump(1,Used);
            if (RLocal.Error != EError::None || Used != 1)
            { return SurfaceFail(RLocal.Error == EError::None ? EError::InvalidState : RLocal.Error,TEXT("surface exact microrecord")); }
            continue;
        }
        if (SurfacePhase == ESurfacePhase::Triangle)
        {
            if (SurfaceTriangle == WorkTriangles.Num()) { SurfacePhase = ESurfacePhase::Publish; continue; }
            bSurfaceTriangleCached=false; SurfaceCachedAxes=SurfaceCachedProjections=0;
            bSurfaceFilterReady=bSurfaceFilterUsable=false;
            bSurfaceBoundaryCertified=false; SurfaceBoundaryPC=0;
            SurfaceBoundaryLowSign=SurfaceBoundaryHighSign=2;
            SurfaceCandidateProofs=0;
            SurfaceFilterPC=0; SurfaceFilterAxis=INDEX_NONE; SurfaceFilterExponent=-149;
            SurfaceAxis = 0; SurfacePhase = ESurfacePhase::FilterPrepare;
        }
        else if (SurfacePhase == ESurfacePhase::FilterPrepare || SurfacePhase == ESurfacePhase::Filter)
        { PumpSurfaceFilterRecord(); }
        else if (SurfacePhase == ESurfacePhase::Axis)
        {
            bSurfaceBoundaryCertified=false; SurfaceBoundaryPC=0;
            SurfaceBoundaryLowSign=SurfaceBoundaryHighSign=2;
            const FSourceTriangle& T = WorkTriangles[SurfaceTriangle];
            const float A = WorldVertices[T.A][SurfaceAxis], B = WorldVertices[T.B][SurfaceAxis], C = WorldVertices[T.C][SurfaceAxis];
            // min/max only select existing finite canonical dyadics: no arithmetic rounding.
            SurfaceMin = FMath::Min(A,FMath::Min(B,C)); SurfaceMax = FMath::Max(A,FMath::Max(B,C));
            SurfaceLow[SurfaceAxis] = INDEX_NONE; SurfaceHigh[SurfaceAxis] = INDEX_NONE;
            SurfaceSearchMode = 0; SurfaceSearchLow = 0; SurfaceSearchHigh = Voxel.Dimensions[SurfaceAxis];
            SurfaceBoundary = 0; SurfacePhase = ESurfacePhase::Boundary;
        }
        else if (SurfacePhase == ESurfacePhase::Boundary)
        {
            SurfacePC = 0; bSurfaceArithmetic = false;
            bSurfaceBoundaryCertified=false; SurfaceBoundaryPC=0;
            SurfaceBoundaryLowSign=SurfaceBoundaryHighSign=2;
            SurfacePhase=ESurfacePhase::Arithmetic;
            bool UseFilter=bSurfaceFilterReady && bSurfaceFilterUsable;
#if WITH_DEV_AUTOMATION_TESTS
            UseFilter=UseFilter && !bExhaustiveSurfaceBounds;
#endif
            if (UseFilter && SurfaceBoundary>=0 && SurfaceBoundary<=MAX_int32)
            { SurfacePhase=ESurfacePhase::BoundaryFilter; }
        }
        else if (SurfacePhase == ESurfacePhase::BoundaryFilter)
        {
            // One decode/add/sign per paid record; never starts or mutates the
            // exact cursor. Failure leaves the original nine instructions pristine.
            const int32 P=SurfaceBoundaryPC++;
            if (P<4)
            {
                const float V=P==0?Voxel.Origin[SurfaceAxis]:(P==1?Voxel.CellSize[SurfaceAxis]:(P==2?SurfaceMin:SurfaceMax));
                uint32 Bits=0; FMemory::Memcpy(&Bits,&V,sizeof(Bits));
                if (!DecodeSurfaceInterval(Bits,P==1?uint32(SurfaceBoundary):1,SurfaceBoundaryIntervals[P]))
                { SurfacePhase=ESurfacePhase::Arithmetic; }
            }
            else if (P==4)
            {
                // Both operands <=2^19 in magnitude, sum <=2^20.
                auto& Bound=SurfaceBoundaryIntervals[0];
                const auto Product=SurfaceBoundaryIntervals[1];
                Bound={Bound.Lo+Product.Lo,Bound.Hi+Product.Hi};
            }
            else
            {
                const auto Bound=SurfaceBoundaryIntervals[0];
                const auto Target=SurfaceBoundaryIntervals[P==5?2:3];
                // Strict gaps prove signs without subtraction overflow. Only
                // coincident singletons prove zero; interval contact is unknown.
                const int32 Sign=Bound.Hi<Target.Lo?-1:(Bound.Lo>Target.Hi?1:
                    (Bound.Lo==Bound.Hi && Target.Lo==Target.Hi && Bound.Lo==Target.Lo?0:2));
                if (P==5) { SurfaceBoundaryLowSign=Sign; }
                else
                {
                    SurfaceBoundaryHighSign=Sign;
                    bSurfaceBoundaryCertified=SurfaceBoundaryLowSign!=2 && SurfaceBoundaryHighSign!=2;
                    SurfacePhase=bSurfaceBoundaryCertified?ESurfacePhase::Compare:ESurfacePhase::Arithmetic;
                }
            }
        }
        else if (SurfacePhase == ESurfacePhase::Arithmetic)
        {
            if (bSurfaceArithmetic) { bSurfaceArithmetic = false; ++SurfacePC; }
            else if (SurfacePC == 9) { SurfacePhase = ESurfacePhase::Compare; }
            else
            {
                FResult RLocal;
                switch (SurfacePC)
                {
                case 0: RLocal=SurfaceCursor->Start(EExactOp::Decode,0,0,0,Voxel.Origin[SurfaceAxis]); break;
                case 1: RLocal=SurfaceCursor->Start(EExactOp::Decode,1,0,0,Voxel.CellSize[SurfaceAxis]); break;
                case 2: RLocal=SurfaceCursor->Start(EExactOp::Decode,2,0,0,float(SurfaceBoundary)); break;
                case 3: RLocal=SurfaceCursor->Start(EExactOp::Multiply,3,1,2); break;
                case 4: RLocal=SurfaceCursor->Start(EExactOp::Add,4,0,3); break;
                case 5: RLocal=SurfaceCursor->Start(EExactOp::Decode,5,0,0,SurfaceMin); break;
                case 6: RLocal=SurfaceCursor->Start(EExactOp::Decode,6,0,0,SurfaceMax); break;
                case 7: RLocal=SurfaceCursor->Start(EExactOp::Subtract,7,4,5); break;
                default: RLocal=SurfaceCursor->Start(EExactOp::Subtract,8,4,6); break;
                }
                if (RLocal.Error != EError::None) { return SurfaceFail(RLocal.Error,TEXT("surface exact instruction")); }
                bSurfaceArithmetic = true;
            }
        }
        else if (SurfacePhase == ESurfacePhase::Compare)
        {
            const int32 N = Voxel.Dimensions[SurfaceAxis];
            const int32 LowSign = bSurfaceBoundaryCertified?SurfaceBoundaryLowSign:SurfaceCursor->Sign(7);
            const int32 HighSign = bSurfaceBoundaryCertified?SurfaceBoundaryHighSign:SurfaceCursor->Sign(8);
            if ((SurfaceBoundary == 0 && LowSign > 0) || (SurfaceBoundary == N && HighSign < 0))
            { return SurfaceFail(EError::Capacity,TEXT("surface outside closed lattice; clipping forbidden")); }
            bool AxisDone = false;
#if WITH_DEV_AUTOMATION_TESTS
            if (bExhaustiveSurfaceBounds)
            {
                if (LowSign >= 0 && SurfaceLow[SurfaceAxis] == INDEX_NONE)
                { SurfaceLow[SurfaceAxis] = FMath::Max(0,SurfaceBoundary-1); }
                if (HighSign <= 0) { SurfaceHigh[SurfaceAxis] = FMath::Min(N-1,SurfaceBoundary); }
                AxisDone = ++SurfaceBoundary > N;
            }
            else
#endif
            if (SurfaceSearchMode == 0)
            { SurfaceSearchMode = 1; SurfaceBoundary = N; }
            else if (SurfaceSearchMode == 1)
            { SurfaceSearchMode = 2; SurfaceBoundary = N/2; }
            else if (SurfaceSearchMode == 2)
            {
                if (LowSign >= 0) { SurfaceSearchHigh = SurfaceBoundary; }
                else { SurfaceSearchLow = SurfaceBoundary+1; }
                if (SurfaceSearchLow == SurfaceSearchHigh)
                {
                    SurfaceLow[SurfaceAxis] = FMath::Max(0,SurfaceSearchLow-1);
                    SurfaceSearchMode = 3; SurfaceSearchLow = 0; SurfaceSearchHigh = N;
                    SurfaceBoundary = (N+1)/2;
                }
                else { SurfaceBoundary = SurfaceSearchLow+(SurfaceSearchHigh-SurfaceSearchLow)/2; }
            }
            else
            {
                if (HighSign <= 0) { SurfaceSearchLow = SurfaceBoundary; }
                else { SurfaceSearchHigh = SurfaceBoundary-1; }
                AxisDone = SurfaceSearchLow == SurfaceSearchHigh;
                if (AxisDone) { SurfaceHigh[SurfaceAxis] = FMath::Min(N-1,SurfaceSearchLow); }
                else { SurfaceBoundary = SurfaceSearchLow+(SurfaceSearchHigh-SurfaceSearchLow+1)/2; }
            }
            if (!AxisDone) { SurfacePhase = ESurfacePhase::Boundary; }
            else if (SurfaceLow[SurfaceAxis] < 0 || SurfaceHigh[SurfaceAxis] < SurfaceLow[SurfaceAxis])
            { return SurfaceFail(EError::InvalidState,TEXT("surface interval")); }
            else if (++SurfaceAxis < 3) { SurfacePhase = ESurfacePhase::Axis; }
            else { SurfaceAt = SurfaceLow; SurfacePhase = ESurfacePhase::Candidate; }
        }
        else if (SurfacePhase == ESurfacePhase::Candidate)
        {
            ++CountersValue.SurfaceCandidates;
            SurfaceSatAxis=INDEX_NONE; SurfaceSatPC=0; bSurfaceArithmetic=false;
            SurfaceCoordinateOverlap=0; SurfaceSatDecision=0; SurfaceSatNonzero=0; SurfaceSatCoordinate=INDEX_NONE;
            SurfaceCandidateProofs=0;
            SurfaceFilterPC=0; SurfaceFilterAxis=INDEX_NONE;
            SurfacePhase=bSurfaceFilterReady && bSurfaceFilterUsable?ESurfacePhase::Filter:ESurfacePhase::Overlap;
        }
        else if (SurfacePhase == ESurfacePhase::Overlap)
        {
            const FResult RLocal=PumpSurfaceOverlapRecord();
            if (RLocal.Error!=EError::None) { return SurfaceFail(RLocal.Error,TEXT("surface SAT instruction")); }
        }
        else if (SurfacePhase == ESurfacePhase::Store)
        {
            // Capacity and sparse allocation apply ONLY to proved overlaps.
            const int32 NX = (Voxel.Dimensions.X+15)/16, NY = (Voxel.Dimensions.Y+15)/16;
            SurfaceChunkIndex = SurfaceAt.X/16 + NX*(SurfaceAt.Y/16 + NY*(SurfaceAt.Z/16));
            SurfaceLocalIndex = SurfaceAt.X%16 + 16*(SurfaceAt.Y%16 + 16*(SurfaceAt.Z%16));
            if (SurfaceRefs.Num() >= SurfaceReferenceLimit)
            { return SurfaceFail(EError::Capacity,TEXT("surface incidence cap; no dropped references")); }
            if (!SurfaceChunks[SurfaceChunkIndex])
            {
                RuneRoomSparseVoxel::FReservation Charge;
                if (!ReserveArray(sizeof(FSurfaceChunk) + RuneRoomSparseVoxel::CellsPerChunk*sizeof(FSurfaceCell) +
                    RuneRoomSparseVoxel::AllocationAllowance,Charge))
                { return SurfaceFail(EError::Budget,TEXT("surface sparse chunk")); }
                auto Chunk = MakeUnique<FSurfaceChunk>(); Chunk->Charge = MoveTemp(Charge);
                Chunk->Cells.SetNumUninitialized(RuneRoomSparseVoxel::CellsPerChunk);
                if (Chunk->Cells.GetAllocatedSize() + sizeof(FSurfaceChunk) > Chunk->Charge.GetBytes())
                { return SurfaceFail(EError::Budget,TEXT("surface chunk allocator")); }
                SurfaceChunks[SurfaceChunkIndex] = MoveTemp(Chunk);
                SurfaceClear = 0; SurfacePhase = ESurfacePhase::ClearChunk;
            }
            else { SurfacePhase = ESurfacePhase::Mark; }
        }
        else if (SurfacePhase == ESurfacePhase::ClearChunk)
        {
            SurfaceChunks[SurfaceChunkIndex]->Cells[SurfaceClear++] = {INDEX_NONE,INDEX_NONE,0,false,false,false};
            if (SurfaceClear == RuneRoomSparseVoxel::CellsPerChunk) { SurfacePhase = ESurfacePhase::Mark; }
        }
        else if (SurfacePhase == ESurfacePhase::Mark)
        {
            FSurfaceCell& Cell = SurfaceChunks[SurfaceChunkIndex]->Cells[SurfaceLocalIndex];
            const int32 Shell = TriangleShell[SurfaceTriangle]; const uint8 Material = WorkTriangles[SurfaceTriangle].Material;
            if (Cell.FirstReference == INDEX_NONE)
            { Cell.Shell = Shell; Cell.Material = Material; ++CountersValue.SurfaceMarks; }
            else
            {
                Cell.bMixedShell |= Cell.Shell != Shell; Cell.bMixedMaterial |= Cell.Material != Material;
                // Values are only meaningful when their corresponding mixed bit is false.
                if (Cell.bMixedShell) { Cell.Shell = INDEX_NONE; }
                if (Cell.bMixedMaterial) { Cell.Material = 0; }
            }
            SurfaceRefs.Add({SurfaceTriangle,Cell.FirstReference}); Cell.FirstReference = SurfaceRefs.Num()-1;
            Cell.bNeedsExactRefinement = false;
            SurfacePhase=ESurfacePhase::Advance;
        }
        else if (SurfacePhase == ESurfacePhase::Advance)
        {
            // Paid reset before changing candidate or triangle identity.
            SurfaceCandidateProofs=0;
            if (++SurfaceAt.X > SurfaceHigh.X)
            {
                SurfaceAt.X = SurfaceLow.X;
                if (++SurfaceAt.Y > SurfaceHigh.Y)
                {
                    SurfaceAt.Y = SurfaceLow.Y;
                    if (++SurfaceAt.Z > SurfaceHigh.Z) { ++SurfaceTriangle; SurfacePhase = ESurfacePhase::Triangle; continue; }
                }
            }
            SurfacePhase = ESurfacePhase::Candidate;
        }
        else
        {
            if (SurfacePhase != ESurfacePhase::Publish || bSurfaceArithmetic || !SurfaceCursor->IsComplete())
            { return SurfaceFail(EError::InvalidState,TEXT("surface terminal guard")); }
            SurfaceValue.Identity = IdentityValue; SurfaceValue.CandidateCells = int32(CountersValue.SurfaceMarks);
            SurfaceValue.References = SurfaceRefs.Num(); SurfaceValue.bConservativeComplete = true;
            SurfaceValue.bExactOverlapVerified = true;
            SurfaceCursor.Reset(); SurfaceScratchCharge.Reset(); Stage = EStage::SurfaceMarked; return {};
        }
    }
    return {};
}

void FSourceJob::CancelQuery()
{
    Query.Reset(); QueryCharge.Reset();
}
bool FSourceJob::IsQueryDone() const { return !Query || Query->Done; }
FResult FSourceJob::StartQuery(int64 MaxWork)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    if (Stage != EStage::BvhReady) { return {EError::InvalidState, TEXT("requires BvhReady owner")}; }
    CancelQuery();
    if (MaxWork <= 0 || MaxWork > MaxTriangleTests) { return {EError::Capacity, TEXT("query work limit")}; }
    if (!ReserveArray(sizeof(FQueryState), QueryCharge)) { return {EError::Budget, TEXT("query reservation")}; }
    Query = MakeUnique<FQueryState>(); Query->Limit = MaxWork;
    Query->Stack[Query->StackSize++] = FIntPoint(RootNode,RootNode); Query->StackHighWater = 1; return {};
}
FResult FSourceJob::BeginAabbQuery(const FBox3f& Bounds, int64 MaxWork)
{
    if (!Bounds.IsValid || !(!Bounds.Min.ContainsNaN()) || !(!Bounds.Max.ContainsNaN()))
    { return {EError::NonFinite, TEXT("query bounds")}; }
    const FResult Result = StartQuery(MaxWork);
    if (Result.Error == EError::None) { Query->Kind = FQueryState::EKind::Aabb; Query->Box = Bounds; }
    return Result;
}
FResult FSourceJob::BeginRayQuery(const FVector3d& Origin, const FVector3d& Direction, int64 MaxWork)
{
    if (!(!Origin.ContainsNaN()) || !(!Direction.ContainsNaN()) || Direction.IsNearlyZero(0.0))
    { return {EError::NonFinite, TEXT("query ray")}; }
    const FResult Result = StartQuery(MaxWork);
    if (Result.Error == EError::None)
    { Query->Kind = FQueryState::EKind::Ray; Query->Origin = Origin; Query->Direction = Direction; }
    return Result;
}
FResult FSourceJob::BeginNodePairQuery(int64 MaxWork)
{
    const FResult Result = StartQuery(MaxWork);
    if (Result.Error == EError::None) { Query->Kind = FQueryState::EKind::Pairs; }
    return Result;
}
bool FSourceJob::QueryOverlaps(const FBox3f& Bounds) const
{
    if (Query->Kind == FQueryState::EKind::Aabb) { return Bounds.Intersect(Query->Box); }
    double Low = 0.0, High = TNumericLimits<double>::Max();
    for (int32 Axis = 0; Axis < 3; ++Axis)
    {
        const double O = Query->Origin[Axis], D = Query->Direction[Axis];
        if (D == 0.0) { if (O < Bounds.Min[Axis] || O > Bounds.Max[Axis]) { return false; } }
        else
        {
            const double A = (double(Bounds.Min[Axis]) - O) / D, B = (double(Bounds.Max[Axis]) - O) / D;
            if (!FMath::IsFinite(A) || !FMath::IsFinite(B)) { return true; }
            Low = FMath::Max(Low,FMath::Min(A,B)); High = FMath::Min(High,FMath::Max(A,B));
            if (Low > High) { return false; }
        }
    }
    return true;
}
FResult FSourceJob::PumpQuery(int32 MaxWork, int32& Used, FQueryCandidate& Candidate, bool& HasCandidate)
{
    check(OwnerThread == FPlatformTLS::GetCurrentThreadId());
    Used = 0; HasCandidate = false; Candidate = {};
    if (!Query || (Stage != EStage::BvhReady && Stage != EStage::CertifyingIntersections)) { return {EError::InvalidState, TEXT("no live query")}; }
    if (MaxWork <= 0 || MaxWork > PumpUnits) { return {EError::Capacity, TEXT("query pump size")}; }
    auto StrictDisjoint = [](const FBox3f& A, const FBox3f& B)
    {
        return A.Max.X < B.Min.X || B.Max.X < A.Min.X || A.Max.Y < B.Min.Y || B.Max.Y < A.Min.Y ||
            A.Max.Z < B.Min.Z || B.Max.Z < A.Min.Z;
    };
    while (Used < MaxWork && !Query->Done)
    {
        if (Query->Work >= Query->Limit) { CancelQuery(); return {EError::WorkLimit, TEXT("query elementary-work ceiling")}; }
        ++Used; ++Query->Work;
        if (Query->LeafA != INDEX_NONE)
        {
            const FBvhNode& A = Nodes[Query->LeafA];
            const FBvhNode& B = Nodes[Query->LeafB];
            Candidate.Triangle = TriangleOrder[A.First + Query->A];
            if (Query->Kind != FQueryState::EKind::Pairs)
            {
                if (++Query->A >= A.Count) { Query->LeafA = INDEX_NONE; }
                HasCandidate = true; return {};
            }
            Candidate.OtherTriangle = TriangleOrder[B.First + Query->B];
            const bool SameLeaf = Query->LeafA == Query->LeafB;
            if (Candidate.Triangle > Candidate.OtherTriangle) { Swap(Candidate.Triangle, Candidate.OtherTriangle); }
            if (SameLeaf)
            {
                ++Query->B;
                if (Query->B >= B.Count) { Query->B = Query->A + 2; ++Query->A; }
                if (Query->A >= A.Count - 1) { Query->LeafA = INDEX_NONE; }
            }
            else
            {
                ++Query->B;
                if (Query->B >= B.Count) { Query->B = 0; ++Query->A; }
                if (Query->A >= A.Count) { Query->LeafA = INDEX_NONE; }
            }
            if (!StrictDisjoint(PrimitiveBounds[Candidate.Triangle], PrimitiveBounds[Candidate.OtherTriangle]))
            { HasCandidate = true; return {}; }
        }
        else if (!Query->StackSize) { Query->Done = true; }
        else
        {
            const FIntPoint Pair = Query->Stack[--Query->StackSize];
            const FBvhNode& A = Nodes[Pair.X]; const FBvhNode& B = Nodes[Pair.Y];
            const bool Pairs = Query->Kind == FQueryState::EKind::Pairs;
            if (Pairs ? StrictDisjoint(A.Bounds, B.Bounds) : !QueryOverlaps(A.Bounds)) { continue; }
            if (!Pairs)
            {
                if (A.Count) { Query->LeafA = Pair.X; Query->LeafB = Pair.X; Query->A = 0; Query->B = Query->Kind == FQueryState::EKind::Pairs ? 1 : 0; }
                else
                {
                    if (Query->StackSize + 2 > Query->StackLimit) { CancelQuery(); return {EError::Capacity, TEXT("query traversal stack")}; }
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Right, Pair.Y);
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Left, Pair.Y);
                }
            }
            else if (A.Count && B.Count)
            {
                if (Pair.X != Pair.Y || A.Count > 1)
                { Query->LeafA = Pair.X; Query->LeafB = Pair.Y; Query->A = 0; Query->B = Pair.X == Pair.Y ? 1 : 0; }
            }
            else
            {
                const int32 PushCount = Pair.X == Pair.Y ? 3 : 2;
                if (Query->StackSize + PushCount > Query->StackLimit) { CancelQuery(); return {EError::Capacity, TEXT("query traversal stack")}; }
                if (Pair.X == Pair.Y)
                {
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Right, A.Right);
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Left, A.Right);
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Left, A.Left);
                }
                else if (!A.Count)
                {
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Right, Pair.Y);
                    Query->Stack[Query->StackSize++] = FIntPoint(A.Left, Pair.Y);
                }
                else
                {
                    Query->Stack[Query->StackSize++] = FIntPoint(Pair.X, B.Right);
                    Query->Stack[Query->StackSize++] = FIntPoint(Pair.X, B.Left);
                }
            }
            Query->StackHighWater = FMath::Max(Query->StackHighWater,Query->StackSize);
        }
    }
    return {};
}
void FSourceJob::Cancel()
{
    InvalidateCanonicalLattice();
    if (OwnerThread) { check(OwnerThread == FPlatformTLS::GetCurrentThreadId()); }
    SealIntersectionDiagnostic(8,3);
    if (DiagnosticAdmissionState == EDiagnosticAdmission::Admitting) { DiagnosticVm.Cancel(); DiagnosticAdmissionState = EDiagnosticAdmission::Refused; }
    DiagnosticRequest = {}; bDiagnosticRequestBound = bDiagnosticWrapperAllowance = false;
    if (Stage == EStage::ClassifyingEmptyComponents || Stage == EStage::FloodFailed ||
        Stage == EStage::FloodCancelled || Stage == EStage::FloodCertified)
    {
        ReleaseEmptyFlood(); Stage = EStage::FloodCancelled;
        Failure = {EError::Cancelled,TEXT("flood cancelled; prerequisite certificates and prior output retained")}; return;
    }
    if (Stage == EStage::ClassifyingCenters || Stage == EStage::MembershipFailed || Stage == EStage::MembershipCancelled)
    {
        ReleaseMembership(); Stage = EStage::MembershipCancelled;
        Failure = {EError::Cancelled,TEXT("membership cancelled; certificates and prior output retained")}; return;
    }
    if (Stage != EStage::Ready && Stage != EStage::Failed)
    { Stage = EStage::Cancelled; Failure = {EError::Cancelled, TEXT("cancelled")}; }
    TopologyValue.bGeometryIntersectionVerified = false; ReleaseWorkspace(); Budget.Reset();
}
}
