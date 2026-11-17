#include "RuneRoomSourceAdapter.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "RuneRoomResidentDescription.h"

namespace RuneRoomSourceAdapter
{
namespace
{
constexpr uint32 RenderIndexCanonicalWindingVersion = 5;
uint64 Mix(uint64 H, uint32 V) { return (H ^ V) * 1099511628211ull; }
uint32 Bits(float V) { uint32 B; FMemory::Memcpy(&B, &V, sizeof(B)); return B; }
}
bool FGeneratedDescriptor::Valid() const
{
    return Revision!=0 && (!HalfExtentCm.ContainsNaN()) && HalfExtentCm.X>0 && HalfExtentCm.Y>0 &&
        HalfExtentCm.Z>0 && HalfExtentCm.GetMax()<=10000;
}
bool FCopier::BeginGenerated(const FGeneratedDescriptor& Descriptor, const FTransform3f& Transform,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error)
{
    check(IsInGameThread()); Cancel();
    const auto S=Transform.GetScale3D();
    if(!Descriptor.Valid() || !(!S.ContainsNaN()) || S.X==0 || S.Y==0 || S.Z==0 ||
        !(!Transform.GetTranslation().ContainsNaN()) || Transform.GetRotation().ContainsNaN() ||
        FMath::Abs(Transform.GetRotation().SizeSquared()-1.f)>1.e-4f)
    { return Fail(TEXT("generated descriptor/frame invalid"),Error); }
    const uint64 Bytes=sizeof(FCopier)+8*sizeof(RuneRoomVoxelSource::FSourceVertex)+
        12*sizeof(RuneRoomVoxelSource::FSourceTriangle)+3*RuneRoomSparseVoxel::AllocationAllowance;
    if(Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,Bytes,CopyCharge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("generated original geometry reservation"),Error); }
    Copied.Vertices.SetNumUninitialized(8); Copied.Triangles.Reserve(12);
    if(sizeof(FCopier)+Copied.Vertices.GetAllocatedSize()+Copied.Triangles.GetAllocatedSize()>CopyCharge.GetBytes())
    { return Fail(TEXT("generated original allocator capacity"),Error); }
    Mapping=Registry;
    if(!Mapping.DeclareSection(0,Error)) { return Fail(TEXT("generated material declaration"),Error); }
    Copied.LocalToWorld=Transform; Copied.Units=TEXT("cm"); Copied.bExplicitSectionMapping=true;
    Copied.SectionPhysical[0]=Mapping.PhysicalId(0); Copied.OriginalMaterialSlot[0]=0;
    Generated=Descriptor; bGenerated=true; Status=EState::Vertices; return true;
}
FCopier::FCopier() = default;
FCopier::~FCopier() { Cancel(); }
bool FCopier::Fail(const TCHAR* Reason, FString& Error)
{
    Error = Reason;
    Cancel();
    Status = EState::Failed;
    return false;
}
bool FCopier::Begin(UStaticMesh* Mesh, const FTransform3f& Transform,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error)
{
    check(IsInGameThread());
    Cancel();
    const FStaticMeshRenderData* Render = Mesh ? Mesh->GetRenderData() : nullptr;
    const FStaticMeshLODResources* LODPtr = Render && !Render->LODResources.IsEmpty() ? &Render->LODResources[0] : nullptr;
    bool bCPU = LODPtr && LODPtr->VertexBuffers.PositionVertexBuffer.GetVertexData() && LODPtr->IndexBuffer.GetIndexDataSize()>0;
#if !WITH_EDITOR
    bCPU = bCPU && Mesh->bAllowCPUAccess;
#endif
    if (!bCPU)
    {
#if WITH_EDITORONLY_DATA
        const FMeshDescription* Resident = Mesh && Mesh->GetNumSourceModels()>0
            ? Mesh->GetSourceModel(0).GetCachedMeshDescription() : nullptr;
        if(Resident)
        {
            DescriptionCopier=MakeUnique<FResidentDescriptionCopier>();
            if(!DescriptionCopier->Begin(*Resident,Mesh->GetStaticMaterials(),Transform,Budget,Registry,Error))
            { return Fail(*Error,Error); }
            MeshOwner.Reset(Mesh); BorrowedMesh=Mesh; BorrowedDescription=Resident;
            Mapping=Registry; Status=EState::Vertices; return true;
        }
#endif
        return Fail(TEXT("no independently resident readable LOD0 render/description; no bulk deserialize, GPU readback or CPU-access mutation"),Error);
    }
    const FStaticMeshLODResources& LOD=*LODPtr;
    const uint32 V = LOD.VertexBuffers.PositionVertexBuffer.GetNumVertices();
    const uint32 I = LOD.IndexBuffer.GetNumIndices();
    if (!V || V > uint32(RuneRoomVoxelSource::MaxVertices) || !I || I % 3 ||
        I / 3 > uint32(RuneRoomVoxelSource::MaxTriangles) || LOD.Sections.IsEmpty() || LOD.Sections.Num() > 256)
    { return Fail(TEXT("render source count/section limits"), Error); }
    const FVector3f S = Transform.GetScale3D();
    if (!(!S.ContainsNaN()) || S.X == 0 || S.Y == 0 || S.Z == 0 ||
        !(!Transform.GetTranslation().ContainsNaN()) || Transform.GetRotation().ContainsNaN() ||
        FMath::Abs(Transform.GetRotation().SizeSquared() - 1.f) > 1.e-4f)
    { return Fail(TEXT("nonsingular canonical rigid-local transform required"), Error); }
    const uint64 Bytes = uint64(V) * sizeof(RuneRoomVoxelSource::FSourceVertex) +
        uint64(I / 3) * sizeof(RuneRoomVoxelSource::FSourceTriangle) + sizeof(FCopier) + 3 * RuneRoomSparseVoxel::AllocationAllowance;
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel, Bytes, CopyCharge) != RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("shared room copied-geometry reservation"), Error); }
    Copied.Vertices.SetNumUninitialized(int32(V));
    Copied.Triangles.Reserve(int32(I / 3));
    if (Copied.Vertices.GetAllocatedSize() + Copied.Triangles.GetAllocatedSize() + sizeof(FCopier) > CopyCharge.GetBytes())
    { return Fail(TEXT("copied-geometry allocator capacity"), Error); }
    Mapping = Registry;
    Copied.LocalToWorld = Transform;
    Copied.Units = TEXT("cm");
    Copied.bExplicitSectionMapping = true;
    MeshOwner.Reset(Mesh);
    BorrowedMesh = Mesh;
    BorrowedRender = Render;
    TotalTriangles = int32(I / 3);
    Status = EState::Vertices;
    return true;
}
bool FCopier::Pump(int32 Limit, int32& Used, FString& Error)
{
    check(IsInGameThread());
    Used = 0;
    if (Limit <= 0 || Limit > RuneRoomVoxelSource::PumpUnits)
    { return Fail(TEXT("copier pump limit"), Error); }
    if(bGenerated)
    {
        static const uint32 Faces[12][3]={{0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
            {1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}};
        while(Used<Limit && Status!=EState::Ready)
        {
            ++Used;
            if(Vertex<8)
            {
                const int32 N=Vertex++;
                const FVector3f Sign((N==1||N==2||N==5||N==6)?1:-1,
                    (N==2||N==3||N==6||N==7)?1:-1,N>=4?1:-1);
                const FVector3f P=Sign*Generated.HalfExtentCm, Q=Copied.LocalToWorld.TransformPosition(P);
                if(!(!Q.ContainsNaN())) { return Fail(TEXT("generated transformed vertex"),Error); }
                Copied.Vertices[N].Position=P;
                if(!N) { Min=Max=Q; } else { Min=Min.ComponentMin(Q); Max=Max.ComponentMax(Q); }
                Digest=Mix(Mix(Mix(Digest,Bits(P.X)),Bits(P.Y)),Bits(P.Z));
            }
            else if(Triangle<12)
            {
                const auto& F=Faces[Triangle++]; Copied.Triangles.Add({F[0],F[1],F[2],0,0});
                Digest=Mix(Mix(Mix(Mix(Digest,F[0]),F[1]),F[2]),0);
            }
            else
            {
                const FVector3f Span=Max-Min;
                if(!(!Span.ContainsNaN()) || Span.X<=0 || Span.Y<=0 || Span.Z<=0)
                { return Fail(TEXT("generated three dimensional bounds"),Error); }
                Voxel.Dimensions=FIntVector(32,32,64); Voxel.CellSize=Span/FVector3f(32,32,64);
                Voxel.Origin=Min; Voxel.Version=4; Voxel.SettingsSalt=Mapping.MappingHash();
                Voxel.MaxPreparationUnits=RuneRoomVoxelSource::MaxTriangleTests; Status=EState::Ready;
            }
        }
        return true;
    }
    if(DescriptionCopier)
    {
#if WITH_EDITORONLY_DATA
        // Once validated, certification reads only the owned captured input, never
        // mixes a later live borrow with its digest/source identity.
        if(!DescriptionCopier->Ready() && (!BorrowedMesh || BorrowedMesh->GetNumSourceModels()==0 ||
            BorrowedMesh->GetSourceModel(0).GetCachedMeshDescription()!=BorrowedDescription))
        { return Fail(TEXT("resident description replaced during copy"),Error); }
#endif
        if(Status==EState::Ready) { return true; }
        if(!DescriptionCopier->Ready())
        {
            if(!DescriptionCopier->Pump(Limit,Used,Error)) { return Fail(*Error,Error); }
            return true;
        }
        const auto& Input=DescriptionCopier->Input();
        while(Used<Limit && Status!=EState::Ready)
        {
            ++Used;
            if(Status==EState::Vertices)
            {
                if(Vertex==Input.Vertices.Num()) { Status=EState::Triangles; continue; }
                const FVector3f P=Input.Vertices[Vertex].Position, Q=Input.LocalToWorld.TransformPosition(P);
                if(!Vertex) { Min=Max=Q; } else { Min=Min.ComponentMin(Q); Max=Max.ComponentMax(Q); }
                Digest=Mix(Mix(Mix(Digest,Bits(P.X)),Bits(P.Y)),Bits(P.Z)); ++Vertex;
            }
            else if(Status==EState::Triangles)
            {
                if(Triangle==Input.Triangles.Num()) { Status=EState::Sections; continue; }
                const auto& T=Input.Triangles[Triangle++];
                Digest=Mix(Mix(Mix(Mix(Digest,T.A),T.B),T.C),T.Material);
            }
            else if(Status==EState::Sections)
            {
                if(Section==256)
                {
                    const FVector3f Span=Max-Min;
                    if(!(!Span.ContainsNaN()) || Span.X<=0 || Span.Y<=0 || Span.Z<=0)
                    { return Fail(TEXT("resident description three dimensional bounds"),Error); }
                    Voxel.Dimensions=FIntVector(32,32,64); Voxel.CellSize=Span/FVector3f(32,32,64);
                    Voxel.Origin=Min; Voxel.Version=4; Voxel.SettingsSalt=Mapping.MappingHash();
                    Voxel.MaxPreparationUnits=RuneRoomVoxelSource::MaxTriangleTests; Status=EState::Ready; continue;
                }
                if(Input.SectionPhysical[Section] && !Mapping.DeclareSection(uint8(Section),Error))
                { return Fail(TEXT("description physical registry"),Error); }
                ++Section;
            }
            else { return Fail(TEXT("resident description digest state"),Error); }
        }
        return true;
    }
    if (!BorrowedMesh || BorrowedMesh->GetRenderData() != BorrowedRender)
    { return Fail(TEXT("render source replaced during copy"), Error); }
    const FStaticMeshLODResources& LOD = BorrowedMesh->GetRenderData()->LODResources[0];
    while (Used < Limit && Status != EState::Ready)
    {
        ++Used;
        if (Status == EState::Vertices)
        {
            if (Vertex == Copied.Vertices.Num()) { Status = EState::Sections; continue; }
            const FVector3f P = LOD.VertexBuffers.PositionVertexBuffer.VertexPosition(Vertex);
            const FVector3f Q = Copied.LocalToWorld.TransformPosition(P);
            if (!(!P.ContainsNaN()) || !(!Q.ContainsNaN())) { return Fail(TEXT("nonfinite copied vertex"), Error); }
            Copied.Vertices[Vertex].Position = P;
            if (!Vertex) { Min = Max = Q; }
            else { Min = Min.ComponentMin(Q); Max = Max.ComponentMax(Q); }
            Digest = Mix(Mix(Mix(Digest, Bits(P.X)), Bits(P.Y)), Bits(P.Z));
            ++Vertex;
        }
        else if (Status == EState::Sections)
        {
            if (Section == LOD.Sections.Num())
            {
                if (Copied.Triangles.Num() != TotalTriangles) { return Fail(TEXT("sections do not partition indices"), Error); }
                const FVector3f Span = Max - Min;
                if (!(!Span.ContainsNaN()) || Span.X <= 0 || Span.Y <= 0 || Span.Z <= 0)
                { return Fail(TEXT("source has no finite three-dimensional bounds"), Error); }
                Voxel.Dimensions = FIntVector(32,32,64);
                Voxel.CellSize = Span / FVector3f(32,32,64);
                Voxel.Origin = Min;
                Voxel.Version = RenderIndexCanonicalWindingVersion;
                Voxel.SettingsSalt = Mapping.MappingHash();
                Voxel.MaxPreparationUnits = RuneRoomVoxelSource::MaxTriangleTests;
                Status = EState::Ready;
                continue;
            }
            const FStaticMeshSection& S = LOD.Sections[Section];
            if (S.FirstIndex != uint32(Copied.Triangles.Num() * 3) || !S.NumTriangles ||
                uint64(S.FirstIndex) + uint64(S.NumTriangles) * 3 > LOD.IndexBuffer.GetNumIndices())
            { return Fail(TEXT("source sections overlap/gap/out of range"), Error); }
            if(S.MaterialIndex<0 || S.MaterialIndex>=BorrowedMesh->GetStaticMaterials().Num() || S.MaterialIndex>=256)
            { return Fail(TEXT("source render material slot out of bounds"),Error); }
            if (!Mapping.DeclareSection(uint8(Section), Error)) { return Fail(TEXT("undeclared section material"), Error); }
            Copied.SectionPhysical[Section] = Mapping.PhysicalId(uint8(Section));
            Copied.OriginalMaterialSlot[Section] = S.MaterialIndex;
            Triangle = 0;
            Status = EState::Triangles;
        }
        else if (Status == EState::Triangles)
        {
            const FStaticMeshSection& S = LOD.Sections[Section];
            if (Triangle == int32(S.NumTriangles)) { ++Section; Status = EState::Sections; continue; }
            const uint32 I = S.FirstIndex + uint32(Triangle) * 3;
            const uint32 A = LOD.IndexBuffer.GetIndex(I), B = LOD.IndexBuffer.GetIndex(I+1), C = LOD.IndexBuffer.GetIndex(I+2);
            if (A >= uint32(Copied.Vertices.Num()) || B >= uint32(Copied.Vertices.Num()) || C >= uint32(Copied.Vertices.Num()))
            { return Fail(TEXT("source render index out of bounds"), Error); }
            Copied.Triangles.Add({A,C,B,uint8(Section),0});
            Digest = Mix(Mix(Mix(Mix(Digest,A),C),B),uint32(Section));
            ++Triangle;
        }
        else { return Fail(TEXT("copier invalid state"), Error); }
    }
    return true;
}
const RuneRoomVoxelSource::FMeshInput& FCopier::Input() const
{ return DescriptionCopier ? DescriptionCopier->Input() : Copied; }
void FCopier::Cancel()
{
    bGenerated=false; Generated={};
    DescriptionCopier.Reset(); BorrowedDescription=nullptr; MeshOwner.Reset();
    Copied.Vertices.Empty(); Copied.Triangles.Empty(); CopyCharge.Reset();
    BorrowedMesh = nullptr; BorrowedRender = nullptr;
    Vertex = Section = Triangle = TotalTriangles = 0;
    Digest = 1469598103934665603ull;
    Status = EState::Cancelled;
}
}
