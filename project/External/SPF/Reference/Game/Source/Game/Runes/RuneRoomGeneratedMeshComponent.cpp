#include "RuneRoomGeneratedMeshComponent.h"
#include "PrimitiveSceneProxy.h"
#include "MeshBatch.h"
#include "MeshElementCollector.h"
#include "SceneManagement.h"
#include "LocalVertexFactory.h"
#include "RenderResource.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "GlobalRenderResources.h"
#if PLATFORM_WINDOWS
#include "ID3D12DynamicRHI.h"
#endif

namespace RuneRoomRenderAdapter
{
/** All RHI/VF state is render-thread-only. Atomics carry acknowledgements, never budget ownership. */
class FNativeResources final : public IResources, public TSharedFromThis<FNativeResources,ESPMode::ThreadSafe>
{
public:
    virtual bool IsNative() const override { return true; }
    FVertexBuffer Position,Tangent,UV;
    FIndexBuffer Index;
    FLocalVertexFactory Factory{GMaxRHIFeatureLevel,"RuneRoomImmutable"};
    FShaderResourceViewRHIRef PositionSRV,TangentSRV,UVSRV;
    FGPUFenceRHIRef UploadFence,RetirementFence;
    std::atomic<uint32> Commands{0},Proxies{0};
    std::atomic<bool> PublishedReady{false},ReleaseReady{false},Error{false};
    std::atomic<uint64> MeasuredBytes{0};
    std::atomic<uint32> MeasuredBuffers{0};
    std::atomic<bool> AllocationMeasured{false},RetirementMeasured{false};
    std::atomic<uint64> PhysicalTransactionId{0};
    bool bInitialized=false,bSealed=false,bRetiring=false,bPollQueued=false;
    bool bReleasedRT=false; // RT only
    uint32 VertexCount=0,IndexCount=0;
    template<class F> bool Queue(F&& Function)
    {
        check(IsInGameThread());
        if (Commands.load()>=MaxOutstanding) return false;
        ++Commands; const auto Self=AsShared();
        ENQUEUE_RENDER_COMMAND(RuneRoomCommand)([Self,Function=MoveTemp(Function)](FRHICommandListImmediate& RHICmdList) mutable
        { Function(*Self,RHICmdList); --Self->Commands; });
        return true;
    }
    virtual bool Initialize(uint32 V,uint32 I,uint64 InPhysicalTransactionId) override
    {
        if (bInitialized || bRetiring) return false;
        PhysicalTransactionId.store(InPhysicalTransactionId);
        if (!Queue([V,I](FNativeResources& R,FRHICommandListImmediate& C)
        {
            R.Position.VertexBufferRHI=C.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(TEXT("RunePosition"),FMath::Max(1u,V)*sizeof(FPosition)).AddUsage(BUF_ShaderResource|BUF_Dynamic).DetermineInitialState());
            R.Tangent.VertexBufferRHI=C.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(TEXT("RuneTangent"),FMath::Max(1u,V)*sizeof(FTangents)).AddUsage(BUF_ShaderResource|BUF_Dynamic).DetermineInitialState());
            R.UV.VertexBufferRHI=C.CreateBuffer(FRHIBufferCreateDesc::CreateVertex(TEXT("RuneUV"),FMath::Max(1u,V)*sizeof(FTexCoord)).AddUsage(BUF_ShaderResource|BUF_Dynamic).DetermineInitialState());
            R.Index.IndexBufferRHI=C.CreateBuffer(FRHIBufferCreateDesc::CreateIndex(TEXT("RuneIndex"),FMath::Max(1u,I)*4,4).AddUsage(BUF_Dynamic).DetermineInitialState());
            R.Error.store(!R.Position.VertexBufferRHI || !R.Tangent.VertexBufferRHI || !R.UV.VertexBufferRHI || !R.Index.IndexBufferRHI);
#if PLATFORM_WINDOWS
            if (!R.Error.load() && IsRHID3D12())
            {
                ID3D12DynamicRHI* D3D12=GetID3D12DynamicRHI();
                const int64 P=D3D12->RHIGetResourceMemorySize(R.Position.VertexBufferRHI.GetReference());
                const int64 T=D3D12->RHIGetResourceMemorySize(R.Tangent.VertexBufferRHI.GetReference());
                const int64 U=D3D12->RHIGetResourceMemorySize(R.UV.VertexBufferRHI.GetReference());
                const int64 IndexBytes=D3D12->RHIGetResourceMemorySize(R.Index.IndexBufferRHI.GetReference());
                if (P>0 && T>0 && U>0 && IndexBytes>0)
                { R.MeasuredBytes.store(uint64(P)+uint64(T)+uint64(U)+uint64(IndexBytes)); R.MeasuredBuffers.store(4); R.AllocationMeasured.store(true); }
            }
#endif
        })) return false;
        VertexCount=V; IndexCount=I; bInitialized=true; return true;
    }
    virtual bool Upload(EStream S,uint32 Offset,const void* Data,uint32 Bytes) override
    {
        check(IsInGameThread());
        const uint32 Capacity=S==EStream::Index ? IndexCount*4 : VertexCount*(S==EStream::Position?sizeof(FPosition):(S==EStream::Tangent?sizeof(FTangents):sizeof(FTexCoord)));
        if (!bInitialized || bSealed || bRetiring || !Bytes || Bytes>UploadBlockBytes || Offset>Capacity || Bytes>Capacity-Offset || Commands.load()>=MaxOutstanding) return false;
        // Adapter has reserved two maximum upload copies before any allocation.
        TUniquePtr<uint8[]> Copy(new uint8[Bytes]); FMemory::Memcpy(Copy.Get(),Data,Bytes);
        return Queue([S,Offset,Bytes,Copy=MoveTemp(Copy)](FNativeResources& R,FRHICommandListImmediate& C)
        {
            if (R.Error.load()) return;
            FRHIBuffer* Buffer=S==EStream::Position ? R.Position.VertexBufferRHI.GetReference() :
                (S==EStream::Tangent ? R.Tangent.VertexBufferRHI.GetReference() : (S==EStream::UV ? R.UV.VertexBufferRHI.GetReference() : R.Index.IndexBufferRHI.GetReference()));
            void* Dest=C.LockBuffer(Buffer,Offset,Bytes,RLM_WriteOnly);
            if (!Dest) { R.Error.store(true); return; }
            FMemory::Memcpy(Dest,Copy.Get(),Bytes); C.UnlockBuffer(Buffer);
        });
    }
    virtual bool Seal() override
    {
        if (!bInitialized || bSealed || bRetiring) return false;
        if (!Queue([](FNativeResources& R,FRHICommandListImmediate& C)
        {
            if (R.Error.load()) return;
            R.PositionSRV=C.CreateShaderResourceView(R.Position.VertexBufferRHI,FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_R32_FLOAT));
            R.TangentSRV=C.CreateShaderResourceView(R.Tangent.VertexBufferRHI,FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_A32B32G32R32F));
            R.UVSRV=C.CreateShaderResourceView(R.UV.VertexBufferRHI,FRHIViewDesc::CreateBufferSRV().SetType(FRHIViewDesc::EBufferType::Typed).SetFormat(PF_G32R32F));
            FLocalVertexFactory::FDataType D;
            D.PositionComponent=FVertexStreamComponent(&R.Position,0,sizeof(FPosition),VET_Float3);
            D.TangentBasisComponents[0]=FVertexStreamComponent(&R.Tangent,0,sizeof(FTangents),VET_Float4);
            D.TangentBasisComponents[1]=FVertexStreamComponent(&R.Tangent,16,sizeof(FTangents),VET_Float4);
            D.TextureCoordinates.Add(FVertexStreamComponent(&R.UV,0,sizeof(FTexCoord),VET_Float2));
            D.PositionComponentSRV=R.PositionSRV; D.TangentsSRV=R.TangentSRV; D.TextureCoordinatesSRV=R.UVSRV;
            D.NumTexCoords=1; D.LightMapCoordinateIndex=0;
            R.Factory.SetData(C,D); R.Factory.InitResource(C);
            R.UploadFence=RHICreateGPUFence(TEXT("RuneUpload")); C.WriteGPUFence(R.UploadFence);
        })) return false;
        bSealed=true; return true;
    }
    virtual void Poll() override
    {
        check(IsInGameThread());
        if (ReleaseReady.load() || PublishedReady.load() && !bRetiring || Commands.load()!=0 || (!bSealed && !bRetiring)) return;
        Queue([](FNativeResources& R,FRHICommandListImmediate& C)
        {
            if (!R.bReleasedRT && R.UploadFence && R.UploadFence->Poll()) R.PublishedReady.store(true);
            if (R.bReleasedRT && R.RetirementFence && R.RetirementFence->Poll())
            {
                R.RetirementFence.SafeRelease();
                // A GPU fence proves command completion only. It does not prove that
                // the D3D12 allocator released the bytes for this transaction. Keep
                // this false until an authoritative engine allocator callback records
                // the matching PhysicalTransactionId and native retirement receipt.
                R.RetirementMeasured.store(false);
                R.ReleaseReady.store(true);
            }
        });
    }
    virtual bool Ready() const override { return PublishedReady.load() && !Error.load(); }
    virtual bool Failed() const override { return Error.load(); }
    virtual uint32 Outstanding() const override { return Commands.load(); }
    virtual void Retire() override
    {
        check(IsInGameThread());
        if (bRetiring || Proxies.load()!=0 || Commands.load()!=0) return;
        // No Initialize command was submitted: no GPU work/resource exists to fence.
        if (!bInitialized) { bRetiring=true; ReleaseReady.store(true); return; }
        if (!Queue([](FNativeResources& R,FRHICommandListImmediate& C)
        {
            R.PublishedReady.store(false);
            if (R.Factory.IsInitialized()) R.Factory.ReleaseResource();
            R.PositionSRV.SafeRelease(); R.TangentSRV.SafeRelease(); R.UVSRV.SafeRelease();
            if (R.Position.IsInitialized()) R.Position.ReleaseResource();
            if (R.Tangent.IsInitialized()) R.Tangent.ReleaseResource();
            if (R.UV.IsInitialized()) R.UV.ReleaseResource();
            if (R.Index.IsInitialized()) R.Index.ReleaseResource();
            // Directly assigned RHI refs are explicitly cleared even if FRenderResource wasn't initialized.
            R.Position.VertexBufferRHI.SafeRelease(); R.Tangent.VertexBufferRHI.SafeRelease(); R.UV.VertexBufferRHI.SafeRelease(); R.Index.IndexBufferRHI.SafeRelease();
            R.UploadFence.SafeRelease(); R.bReleasedRT=true;
            R.RetirementFence=RHICreateGPUFence(TEXT("RuneRetirement")); C.WriteGPUFence(R.RetirementFence);
        })) return;
        bRetiring=true;
    }
    virtual bool Retired() const override { return ReleaseReady.load() && Commands.load()==0 && Proxies.load()==0; }
    virtual bool NativeAllocationMeasured(uint64& OutBytes,uint32& OutBuffers) const override
    { OutBytes=MeasuredBytes.load(); OutBuffers=MeasuredBuffers.load(); return AllocationMeasured.load(); }
    virtual bool NativeRetirementRequired() const override { return bInitialized; }
    virtual bool NativeRetirementMeasured() const override { return RetirementMeasured.load(); }
    virtual uint64 NativePhysicalTransactionId() const override { return PhysicalTransactionId.load(); }
};
TSharedPtr<IResources,ESPMode::ThreadSafe> MakeNativeResources()
{ return MakeShared<FNativeResources,ESPMode::ThreadSafe>(); }

class FGeneratedProxy final : public FPrimitiveSceneProxy
{
    TSharedPtr<FNativeResources,ESPMode::ThreadSafe> Resource;
    FSection Sections[SectionSlots];
    FMaterialRenderProxy* Materials[SectionSlots];
    FMaterialRelevance Relevance;
public:
    FGeneratedProxy(const URuneRoomGeneratedMeshComponent* C,const FBundle& B)
        : FPrimitiveSceneProxy(C),Resource(StaticCastSharedPtr<FNativeResources>(B.Resources))
    {
        ++Resource->Proxies;
        for (int32 I=0;I<SectionSlots;++I)
        {
            Sections[I]=B.Sections[I];
            UMaterialInterface* M=B.Materials[I] ? B.Materials[I] : UMaterial::GetDefaultMaterial(MD_Surface);
            Materials[I]=M->GetRenderProxy(); Relevance|=M->GetRelevance_Concurrent(GetScene().GetFeatureLevel());
        }
    }
    virtual ~FGeneratedProxy() override { --Resource->Proxies; }
    virtual SIZE_T GetTypeHash() const override { static uint8 Unique; return reinterpret_cast<SIZE_T>(&Unique); }
    virtual uint32 GetMemoryFootprint() const override { return sizeof(*this)+GetAllocatedSize(); }
    virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views,const FSceneViewFamily& Family,uint32 Visibility,FMeshElementCollector& Collector) const override
    {
        if (!Resource->Ready()) return;
        for (int32 V=0;V<Views.Num();++V)
        {
            if (!(Visibility&(1u<<V))) continue;
            for (int32 I=0;I<SectionSlots;++I)
            {
                const auto& S=Sections[I]; if (!S.Count) continue;
                FMeshBatch& M=Collector.AllocateMesh(); M.VertexFactory=&Resource->Factory;
                M.MaterialRenderProxy=Materials[I]; M.ReverseCulling=IsLocalToWorldDeterminantNegative();
                M.Type=PT_TriangleList; M.DepthPriorityGroup=SDPG_World; M.bCanApplyViewModeOverrides=true;
                auto& E=M.Elements[0]; E.IndexBuffer=&Resource->Index; E.FirstIndex=S.First;
                E.NumPrimitives=S.Count/3; E.MinVertexIndex=0; E.MaxVertexIndex=Resource->VertexCount-1;
                E.PrimitiveUniformBuffer=GetUniformBuffer(); Collector.AddMesh(V,M);
            }
        }
    }
    virtual FPrimitiveViewRelevance GetViewRelevance(const FSceneView* View) const override
    {
        FPrimitiveViewRelevance R; R.bDrawRelevance=IsShown(View); R.bDynamicRelevance=true;
        R.bShadowRelevance=IsShadowCast(View); R.bRenderInMainPass=ShouldRenderInMainPass();
        Relevance.SetPrimitiveViewRelevance(R); return R;
    }
};
}
URuneRoomGeneratedMeshComponent::URuneRoomGeneratedMeshComponent()
{ SetCollisionEnabled(ECollisionEnabled::NoCollision); SetGenerateOverlapEvents(false); }
bool URuneRoomGeneratedMeshComponent::Publish(const RuneRoomRenderAdapter::FPublication& B)
{
    check(IsInGameThread());
    if (!B || !B->Current() || !B->Resources || !B->Resources->Ready()) return false;
    Published=B; UpdateBounds(); MarkRenderStateDirty(); return true;
}
void URuneRoomGeneratedMeshComponent::ClearPublication()
{ check(IsInGameThread()); Published.Reset(); MarkRenderStateDirty(); }
FPrimitiveSceneProxy* URuneRoomGeneratedMeshComponent::CreateSceneProxy()
{
    return Published && Published->Resources->IsNative() && Published->Resources->Ready() && Published->Vertices ?
        new RuneRoomRenderAdapter::FGeneratedProxy(this,*Published) : nullptr;
}
FBoxSphereBounds URuneRoomGeneratedMeshComponent::CalcBounds(const FTransform& T) const
{ return Published && Published->Bounds.IsValid ? FBoxSphereBounds(Published->Bounds).TransformBy(T) : FBoxSphereBounds(FVector::ZeroVector,FVector::ZeroVector,0); }
