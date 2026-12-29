#include "RuneRoomResidentDescription.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshAttributes.h"

namespace RuneRoomSourceAdapter
{
bool FResidentDescriptionCopier::Fail(const TCHAR* Why, FString& Error)
{
    Error=Why; Cancel(); Status=EState::Failed; return false;
}
bool FResidentDescriptionCopier::Begin(const FMeshDescription& Resident, const TArray<FStaticMaterial>& Slots,
    const FTransform3f& Transform, const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    const RuneRoomSourceMaterial::FRegistry& Registry, FString& Error)
{
    check(IsInGameThread());
    Cancel();
    const int32 V=Resident.Vertices().Num(), T=Resident.Triangles().Num(), G=Resident.PolygonGroups().Num();
    VertexEnd=Resident.Vertices().GetArraySize(); GroupEnd=Resident.PolygonGroups().GetArraySize();
    TriangleEnd=Resident.Triangles().GetArraySize();
    if(V<=0 || V>RuneRoomVoxelSource::MaxVertices || T<=0 || T>RuneRoomVoxelSource::MaxTriangles ||
        G<=0 || G>256 || VertexEnd<V || VertexEnd>RuneRoomVoxelSource::MaxVertices ||
        TriangleEnd<T || TriangleEnd>RuneRoomVoxelSource::MaxTriangles || GroupEnd<G || GroupEnd>256 || Slots.Num()>256)
    { return Fail(TEXT("resident description count/sparse ID/slot cap"),Error); }
    const FVector3f S=Transform.GetScale3D();
    if(!(!S.ContainsNaN()) || S.X==0 || S.Y==0 || S.Z==0 || !(!Transform.GetTranslation().ContainsNaN()) ||
        Transform.GetRotation().ContainsNaN() || FMath::Abs(Transform.GetRotation().SizeSquared()-1.f)>1.e-4f)
    { return Fail(TEXT("resident description canonical transform"),Error); }
    const uint64 Bytes=uint64(V)*sizeof(RuneRoomVoxelSource::FSourceVertex)+
        uint64(T)*sizeof(RuneRoomVoxelSource::FSourceTriangle)+uint64(VertexEnd+GroupEnd)*sizeof(int32)+uint64(GroupEnd)*sizeof(FName)+
        sizeof(FResidentDescriptionCopier)+5*RuneRoomSparseVoxel::AllocationAllowance;
    if(Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,Bytes,Charge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("resident description shared geometry/remap reservation"),Error); }
    VertexRemap.SetNumUninitialized(VertexEnd); GroupRemap.SetNumUninitialized(GroupEnd);
    CapturedGroupNames.SetNum(GroupEnd); InitialSlots=Slots.Num();
    Output.Vertices.Reserve(V); Output.Triangles.Reserve(T);
    if(CapturedGroupNames.GetAllocatedSize()+VertexRemap.GetAllocatedSize()+GroupRemap.GetAllocatedSize()+Output.Vertices.GetAllocatedSize()+
        Output.Triangles.GetAllocatedSize()+sizeof(FResidentDescriptionCopier)>Charge.GetBytes())
    { return Fail(TEXT("resident description allocator capacity"),Error); }
    Borrowed=&Resident; MaterialSlots=&Slots; Mapping=Registry;
    Output.LocalToWorld=Transform; Output.Units=TEXT("cm"); Output.bExplicitSectionMapping=true;
    InitialVertices=V; InitialTriangles=T; InitialGroups=G;
    Stage=0; Cursor=0; Status=EState::Vertices; return true;
}
bool FResidentDescriptionCopier::Pump(int32 Limit, int32& Used, FString& Error)
{
    check(IsInGameThread());
    Used=0;
    if(Ready()) { return true; }
    if(!Borrowed || !MaterialSlots || Limit<=0 || Limit>RuneRoomVoxelSource::PumpUnits)
    { return Fail(TEXT("resident description pump/lifetime"),Error); }
    if(MaterialSlots->Num()!=InitialSlots || Borrowed->Vertices().Num()!=InitialVertices || Borrowed->Triangles().Num()!=InitialTriangles ||
        Borrowed->PolygonGroups().Num()!=InitialGroups || Borrowed->Vertices().GetArraySize()!=VertexEnd ||
        Borrowed->Triangles().GetArraySize()!=TriangleEnd || Borrowed->PolygonGroups().GetArraySize()!=GroupEnd)
    { return Fail(TEXT("resident description changed during copy"),Error); }
    const FStaticMeshConstAttributes Attributes(*Borrowed);
    const auto Positions=Attributes.GetVertexPositions();
    const auto SlotNames=Attributes.GetPolygonGroupMaterialSlotNames();
    while(Used<Limit && !Ready())
    {
        ++Used;
        if(Stage==0)
        {
            if(Cursor==VertexEnd) { Stage=1; Cursor=0; continue; }
            VertexRemap[Cursor++]=INDEX_NONE;
        }
        else if(Stage==1)
        {
            if(Cursor==GroupEnd) { Stage=2; Cursor=0; continue; }
            GroupRemap[Cursor++]=INDEX_NONE;
        }
        else if(Stage==2)
        {
            if(Cursor==VertexEnd)
            {
                if(bValidating && RecordCursor!=InitialVertices)
                { return Fail(TEXT("resident validation vertex count"),Error); }
                Stage=3; Cursor=0; RecordCursor=0; Status=EState::Sections; continue;
            }
            const FVertexID Id(Cursor++);
            if(!Borrowed->Vertices().IsValid(Id)) { continue; }
            const FVector3f P=Positions[Id];
            if(!(!P.ContainsNaN()) || Output.LocalToWorld.TransformPosition(P).ContainsNaN())
            { return Fail(TEXT("resident description nonfinite vertex"),Error); }
            if(bValidating)
            {
                if(!Output.Vertices.IsValidIndex(RecordCursor) || VertexRemap[Id.GetValue()]!=RecordCursor || Output.Vertices[RecordCursor].Position!=P)
                { return Fail(TEXT("resident vertex changed during capture"),Error); }
                ++RecordCursor;
            }
            else { VertexRemap[Id.GetValue()]=Output.Vertices.Num(); Output.Vertices.Add({P}); }
        }
        else if(Stage==3)
        {
            if(Cursor==GroupEnd) { Stage=4; Cursor=0; Status=EState::Triangles; continue; }
            const FPolygonGroupID Id(Cursor);
            if(!Borrowed->PolygonGroups().IsValid(Id)) { ++Cursor; SlotCursor=0; continue; }
            if(!bValidating && SlotCursor==0) CapturedGroupNames[Cursor]=SlotNames[Id];
            if(CapturedGroupNames[Cursor]!=SlotNames[Id])
            { return Fail(TEXT("resident group name changed during slot audit"),Error); }
            if(SlotCursor==MaterialSlots->Num())
            {
                if(SlotMatches!=1)
                { return Fail(SlotMatches?TEXT("resident duplicate material-slot match"):TEXT("resident polygon group has no original material-slot match"),Error); }
                if(bValidating)
                {
                    if(GroupRemap[Cursor]!=MatchedSlot || CapturedGroupNames[Cursor]!=SlotNames[Id])
                    { return Fail(TEXT("resident group/slot changed during capture"),Error); }
                }
                else
                {
                    if(!Mapping.DeclareSection(uint8(Cursor),Error))
                    { return Fail(TEXT("resident polygon group physical mapping"),Error); }
                    GroupRemap[Cursor]=MatchedSlot; CapturedGroupNames[Cursor]=SlotNames[Id];
                    Output.SectionPhysical[Cursor]=Mapping.PhysicalId(uint8(Cursor));
                    Output.OriginalMaterialSlot[Cursor]=uint32(MatchedSlot);
                }
                ++GroupCount; ++Cursor; SlotCursor=SlotMatches=0; MatchedSlot=INDEX_NONE;
                continue;
            }
            const int32 Slot=SlotCursor++;
            if((*MaterialSlots)[Slot].ImportedMaterialSlotName==SlotNames[Id] ||
                (*MaterialSlots)[Slot].MaterialSlotName==SlotNames[Id])
            { ++SlotMatches; MatchedSlot=Slot; }
        }
        else if(Stage==4)
        {
            if(Cursor==TriangleEnd)
            {
                if(Output.Vertices.Num()!=InitialVertices || Output.Triangles.Num()!=InitialTriangles || GroupCount!=InitialGroups)
                { return Fail(TEXT("resident record count mismatch"),Error); }
                if(!bValidating)
                { bValidating=true; Stage=2; Cursor=GroupCount=RecordCursor=0; continue; }
                if(RecordCursor!=InitialTriangles)
                { return Fail(TEXT("resident validation record count"),Error); }
                // No live geometry is used for certification after this point.
                Borrowed=nullptr; MaterialSlots=nullptr; Status=EState::Ready; continue;
            }
            const FTriangleID Id(Cursor++);
            if(!Borrowed->Triangles().IsValid(Id)) { continue; }
            const FPolygonGroupID Group=Borrowed->GetTrianglePolygonGroup(Id);
            const int32 G=Group.GetValue();
            if(!GroupRemap.IsValidIndex(G) || GroupRemap[G]==INDEX_NONE)
            { return Fail(TEXT("resident triangle invalid polygon group"),Error); }
            const auto Instances=Borrowed->GetTriangleVertexInstances(Id);
            if(Instances.Num()!=3) { return Fail(TEXT("resident triangle corner count"),Error); }
            uint32 Indices[3];
            for(int32 K=0; K<3; ++K)
            {
                if(!Borrowed->VertexInstances().IsValid(Instances[K]))
                { return Fail(TEXT("resident triangle invalid instance ID"),Error); }
                const int32 V=Borrowed->GetVertexInstanceVertex(Instances[K]).GetValue();
                if(!VertexRemap.IsValidIndex(V) || VertexRemap[V]==INDEX_NONE)
                { return Fail(TEXT("resident triangle invalid vertex ID"),Error); }
                Indices[K]=uint32(VertexRemap[V]);
            }
            if(bValidating)
            {
                if(!Output.Triangles.IsValidIndex(RecordCursor))
                { return Fail(TEXT("resident validation triangle count"),Error); }
                const auto& T=Output.Triangles[RecordCursor++];
                if(T.A!=Indices[0] || T.B!=Indices[1] || T.C!=Indices[2] || T.Material!=uint8(G))
                { return Fail(TEXT("resident triangle changed during capture"),Error); }
            }
            else { Output.Triangles.Add({Indices[0],Indices[1],Indices[2],uint8(G),0}); }
        }
        else { return Fail(TEXT("resident description invalid stage"),Error); }
    }
    return true;
}
void FResidentDescriptionCopier::Cancel()
{
    check(IsInGameThread());
    Borrowed=nullptr; MaterialSlots=nullptr; CapturedGroupNames.Empty(); Output.Vertices.Empty(); Output.Triangles.Empty();
    VertexRemap.Empty(); GroupRemap.Empty(); Charge.Reset(); Status=EState::Cancelled;
    Cursor=GroupCount=SlotCursor=SlotMatches=RecordCursor=0; MatchedSlot=INDEX_NONE; bValidating=false;
}
}
