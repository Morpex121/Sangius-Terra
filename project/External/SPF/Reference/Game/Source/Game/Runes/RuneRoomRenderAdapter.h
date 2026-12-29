#pragma once
#include "CoreMinimal.h"
#include "RuneRoomMeshJobs.h"
#include "UObject/GCObject.h"
#include <atomic>

class UMaterialInterface;
class URuneRoomGeneratedMeshComponent;
namespace RuneRoomRenderAdapter
{
using namespace RuneRoomSparseVoxel;
constexpr int32 SectionSlots=512; // original section * 2 + interior; no cross-provenance merge
constexpr uint32 UploadBlockBytes=64*1024;
constexpr uint32 MaxOutstanding=2;
constexpr uint64 CpuWorkCeiling=16ull*1024*1024;
constexpr uint32 MaxUsedQuads=65536; // global candidate cap; reject rather than truncate
constexpr uint64 NativeAllowance=128*1024; // buffer/SRV/VF/proxy/command metadata, not measured allocator proof
struct FPosition { float X,Y,Z; };
struct FTangents { float X[4],Z[4]; };
struct FTexCoord { float U,V; };
struct FSection { uint32 Count,First,Cursor,MaterialKey; bool Declared; };
enum class EState : uint8 { Empty, Cpu, Upload, AwaitingGPU, Ready, Committed, Failed, Cancelled, Stale, Retiring, Retired };
enum class EStream : uint8 { Position,Tangent,UV,Index };
// Interface is also the deterministic fixture seam. Native implementation queues
// render commands only; it NEVER accesses FBudget or game-thread UObject state.
class IResources
{
public:
    virtual ~IResources()=default;
    virtual bool IsNative() const { return false; }
    virtual bool Initialize(uint32 Vertices,uint32 Indices,uint64 PhysicalTransactionId)=0;
    virtual bool Upload(EStream Stream,uint32 Offset,const void* Data,uint32 Bytes)=0;
    virtual bool Seal()=0;
    virtual void Poll()=0;
    virtual bool Ready() const=0; // native: resource ack AND actual GPU fence
    virtual bool Failed() const=0;
    virtual uint32 Outstanding() const=0;
    virtual void Retire()=0;
    virtual bool Retired() const=0; // no proxies, release ack AND GPU retirement fence
    virtual bool NativeAllocationMeasured(uint64& OutBytes,uint32& OutBuffers) const { OutBytes=0; OutBuffers=0; return false; }
    // False means no native initialization was submitted, so no native allocation
    // or fence retirement exists for this transaction. It is not an allocation receipt.
    virtual bool NativeRetirementRequired() const { return true; }
    virtual bool NativeRetirementMeasured() const { return false; }
    virtual uint64 NativePhysicalTransactionId() const { return 0; }
    // Called only by a trusted engine/RHI allocator integration after it has
    // observed native retirement for this transaction. The default rejects it.
    virtual bool RecordNativeRetirement(uint64 InPhysicalTransactionId,uint64 InBytes) { return false; }
};
class FBundle final : public FGCObject
{
public:
    FReservation Charge; // LAST released, after arrays/resources (explicit GT retirement)
    FReservation GeometryCharge;
    RuneRoomMeshJobs::FOutput Source;
    TUniquePtr<FPosition[]> Positions;
    TUniquePtr<FTangents[]> Tangents;
    TUniquePtr<FTexCoord[]> UVs;
    TUniquePtr<uint32[]> Indices;
    FSection Sections[SectionSlots];
    UMaterialInterface* Materials[SectionSlots]={}; // FGCObject retains bindings; no RT UObject resolution
    uint32 ChunkVertexBase[MaxChunks];
    uint32 Vertices=0,IndexCount=0,Quads=0;
    uint64 NativeAllocationBytes=0;
    uint32 NativeAllocationBuffers=0;
    bool bNativeAllocationMeasured=false;
    bool bNativeRetirementMeasured=false;
    uint64 PhysicalTransactionId=0;
    FBox Bounds=FBox(ForceInit);
    TSharedPtr<IResources,ESPMode::ThreadSafe> Resources;
    bool Current() const;
    virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
    virtual FString GetReferencerName() const override { return TEXT("RuneRoomGeneratedRenderBundle"); }
};
using FPublication=TSharedPtr<const FBundle>;
TSharedPtr<IResources,ESPMode::ThreadSafe> MakeNativeResources();
class FAdapter
{
public:
    explicit FAdapter(const TSharedRef<FBudget>& InBudget):Budget(InBudget) {}
    // Must outlive pending native commands. Destructor does NOT synchronously wait.
    // Owner must Cancel, stage Retirement and explicitly ReleaseRetiredAtLifecycleBoundary
    // outside fixed-step/frame execution until all slots drain before destruction.
    ~FAdapter();
    bool Begin(const RuneRoomMeshJobs::FOutput& Source,const TArray<UMaterialInterface*>& Bindings,
        uint64 PhysicalTransactionId=0,
        const TSharedPtr<IResources,ESPMode::ThreadSafe>& Backend={}); // Bindings has512 entries
    EState PumpCpu(int32 Limit,int32& Used,uint32 UploadBytesLimit=UploadBlockBytes);
    // Separate async quota: at most one call/owner/frame, <=512 GT metadata units,
    // <=one RT fence-poll command, no loops/waits; NOT part of PumpCpu Used/Work.
    EState Poll();
    bool CommitIfCurrent(URuneRoomGeneratedMeshComponent& Component);
    void AbortReplacement(); // never clears the committed component
    void Cancel(); // cancel ALL including committed publication
    // One release stage/call, <=2048 fixed metadata units; true ONLY when AllRetired().
    // Live committed publication or lifecycle-held graph means false, not shutdown completion.
    bool Retirement();
    bool ReleaseRetiredAtLifecycleBoundary(); // NON-FRAME: may cascade immutable MeshJobs/source graphs
    bool NeedsLifecycleRelease() const { return LifecycleRetired.IsValid(); }
    bool HasLifecycleRetired() const { return NeedsLifecycleRelease(); }
    bool AllRetired() const { return !Pending && !Committed && !Old && !LifecycleRetired && RetirementStage==0; }
    EState State() const { return Status; }
    uint64 Work() const { return WorkUnits; }
    FPublication Candidate() const { return Status==EState::Ready ? Pending : FPublication(); }
    FPublication Published() const { return Committed; }
    // Query bundle is the SAME immutable geometry/source revision, NOT a Chaos shape.
    // Integration must explicitly route world visibility queries; registration alone won't.
    FPublication QueryBundle() const { return Committed; }
private:
    enum class EStage:uint8 { CountChunks,Allocate,ClearSections,CountSections,Prefix,Vertices,Scatter,InitGPU,Upload,Seal };
    bool Unit(uint32& UploadBudget);
    void Stop(EState State);
    TSharedRef<FBudget> Budget;
    uint32 StageCost() const;
    TSharedPtr<FBundle> Pending,Committed,Old,LifecycleRetired;
    uint32 RetirementStage=0;
    bool bCancelAll=false;
    TWeakObjectPtr<URuneRoomGeneratedMeshComponent> Target;
    EState Status=EState::Empty;
    EStage Stage=EStage::CountChunks;
    uint64 WorkUnits=0;
    uint32 Credit=0,Chunk=0,Entry=0,Section=0,Prefix=0,UploadOffset=0;
    EStream Stream=EStream::Position;
    bool bInitSubmitted=false,bRetireRequested=false;
    uint64 PhysicalTransactionId=0;
};
}
