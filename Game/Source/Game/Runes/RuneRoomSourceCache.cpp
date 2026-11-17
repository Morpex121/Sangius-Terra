#include "RuneRoomSourceCache.h"
#include "Serialization/Archive.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/Guid.h"

namespace RuneRoomSourceCache
{
namespace
{
constexpr uint32 Magic = 0x52534331;
uint64 Mix(uint64 H, uint32 V) { return (H ^ V) * 1099511628211ull; }
void U64(FArchive& A, uint64& V)
{
    uint8 B[8];
    if (A.IsSaving()) { for (int32 I=0; I<8; ++I) { B[I] = uint8(V >> (I*8)); } }
    A.Serialize(B,8);
    if (A.IsLoading()) { V=0; for (int32 I=0; I<8; ++I) { V |= uint64(B[I]) << (I*8); } }
}
}
bool FKey::operator==(const FKey& O) const
{ return AssetRevision == O.AssetRevision && Geometry == O.Geometry && Settings == O.Settings && Mapping == O.Mapping; }
FString FKey::Filename() const
{ return FString::Printf(TEXT("%016llx-%016llx-%016llx-%016llx.rsc"),AssetRevision,Geometry,Settings,Mapping); }
FString FTransfer::Directory()
{ return FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("RuneTests/PhysicsRoom/SourceCache")); }
FTransfer::~FTransfer() { Cancel(); }
void FTransfer::Word(uint32& V)
{
    uint8 B[4];
    if (bWriter) { for (int32 I=0; I<4; ++I) { B[I]=uint8(V >> (I*8)); } }
    File->Serialize(B,4);
    if (!bWriter) { V=uint32(B[0]) | uint32(B[1])<<8 | uint32(B[2])<<16 | uint32(B[3])<<24; }
}
bool FTransfer::Fail(const TCHAR* Reason, FString& Error)
{ Error=Reason; Cancel(); Status=EState::Failed; return false; }
bool FTransfer::Open(const FKey& Key, bool Write, FString& Error)
{
    Cancel(); Identity=Key; bWriter=Write;
    if (!Key.AssetRevision || !Key.Geometry || !Key.Settings || !Key.Mapping)
    { return Fail(TEXT("cache key lacks current independently supplied revision/geometry/settings/mapping"),Error); }
    Target=FPaths::Combine(Directory(),Key.Filename());
    if (Write)
    {
        // DIAG-TEMP (remove after localization): ordered cache open traces with flush.
        UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_CACHE_OPEN dir=%s key=%s"),*Directory(),*Key.Filename()); GLog->Flush();
        if (!IFileManager::Get().MakeDirectory(*Directory(),true)) { return Fail(TEXT("cache directory"),Error); }
        UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_CACHE_DIR_OK")); GLog->Flush();
        Temporary=Target+TEXT(".")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".pending");
        File.Reset(IFileManager::Get().CreateFileWriter(*Temporary));
        UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_CACHE_WRITER created=%d path=%s"),File.IsValid()?1:0,*Temporary); GLog->Flush();
    }
    else
    {
        const int64 Size=IFileManager::Get().FileSize(*Target);
        if (Size<64 || uint64(Size)>MaxFileBytes) { return Fail(TEXT("cache missing/truncated/oversize"),Error); }
        File.Reset(IFileManager::Get().CreateFileReader(*Target));
    }
    if (!File) { return Fail(TEXT("cache open"),Error); }
    uint32 M=Magic,V=FormatVersion;
    Word(M); Word(V);
    FKey Stored=Key;
    U64(*File,Stored.AssetRevision); U64(*File,Stored.Geometry); U64(*File,Stored.Settings); U64(*File,Stored.Mapping);
    if (File->IsError() || M!=Magic || V!=FormatVersion || !(Stored==Key))
    { return Fail(TEXT("cache stale format/key"),Error); }
    return true;
}
bool FTransfer::BeginRead(const FKey& Expected, const RuneRoomVoxelSource::FMeshInput& Descriptor,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error)
{
    if (!Open(Expected,false,Error)) { return false; }
    Word(Vertices); Word(Triangles);
    if (!Vertices || Vertices>uint32(RuneRoomVoxelSource::MaxVertices) || !Triangles ||
        Triangles>uint32(RuneRoomVoxelSource::MaxTriangles) ||
        File->TotalSize()!=int64(48+uint64(Vertices)*12+uint64(Triangles)*16+8))
    { return Fail(TEXT("cache count/checked file length"),Error); }
    const uint64 Bytes=uint64(Vertices)*sizeof(RuneRoomVoxelSource::FSourceVertex)+
        uint64(Triangles)*sizeof(RuneRoomVoxelSource::FSourceTriangle)+sizeof(FTransfer)+3*RuneRoomSparseVoxel::AllocationAllowance;
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,Bytes,Charge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("shared cache decoded reservation"),Error); }
    Decoded.Vertices.SetNumUninitialized(int32(Vertices)); Decoded.Triangles.SetNumUninitialized(int32(Triangles));
    if (Decoded.Vertices.GetAllocatedSize()+Decoded.Triangles.GetAllocatedSize()+sizeof(FTransfer)>Charge.GetBytes())
    { return Fail(TEXT("cache allocator capacity"),Error); }
    Decoded.LocalToWorld=Descriptor.LocalToWorld; Decoded.Units=Descriptor.Units;
    Decoded.bExplicitSectionMapping=Descriptor.bExplicitSectionMapping;
    FMemory::Memcpy(Decoded.SectionPhysical,Descriptor.SectionPhysical,sizeof(Decoded.SectionPhysical));
    FMemory::Memcpy(Decoded.OriginalMaterialSlot,Descriptor.OriginalMaterialSlot,sizeof(Decoded.OriginalMaterialSlot));
    Status=EState::Reading; return true;
}
bool FTransfer::BeginWrite(const FKey& Key, const RuneRoomVoxelSource::FMeshInput& Geometry,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error)
{
    if (!Open(Key,true,Error)) { return false; }
    Vertices=uint32(Geometry.Vertices.Num()); Triangles=uint32(Geometry.Triangles.Num());
    if (!Vertices || Vertices>uint32(RuneRoomVoxelSource::MaxVertices) || !Triangles ||
        Triangles>uint32(RuneRoomVoxelSource::MaxTriangles) || 56+uint64(Vertices)*12+uint64(Triangles)*16>MaxFileBytes)
    { return Fail(TEXT("cache writer source limits"),Error); }
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,sizeof(FTransfer)+RuneRoomSparseVoxel::AllocationAllowance,Charge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("cache writer reservation"),Error); }
    Word(Vertices); Word(Triangles); Borrowed=&Geometry; Status=EState::Writing; return true;
}
bool FTransfer::Pump(int32 Limit, int32& Used, FString& Error)
{
    Used=0;
    if (Limit<=0 || Limit>RuneRoomVoxelSource::PumpUnits || !File ||
        (Status!=EState::Reading && Status!=EState::Writing))
    { return Fail(TEXT("cache pump state/limit"),Error); }
    while (Used<Limit)
    {
        ++Used;
        if (Cursor<Vertices)
        {
            FVector3f P=bWriter ? Borrowed->Vertices[int32(Cursor)].Position : FVector3f::ZeroVector;
            for (int32 Axis=0; Axis<3; ++Axis)
            {
                uint32 W=0; if (bWriter) { FMemory::Memcpy(&W,&P[Axis],4); }
                Word(W); Digest=Mix(Digest,W); if (!bWriter) { FMemory::Memcpy(&P[Axis],&W,4); }
            }
            if (!(!P.ContainsNaN())) { return Fail(TEXT("cache nonfinite vertex"),Error); }
            if (!bWriter) { Decoded.Vertices[int32(Cursor)].Position=P; }
        }
        else if (Cursor<Vertices+Triangles)
        {
            const int32 I=int32(Cursor-Vertices);
            RuneRoomVoxelSource::FSourceTriangle T=bWriter ? Borrowed->Triangles[I] : RuneRoomVoxelSource::FSourceTriangle{};
            uint32 Words[4]={T.A,T.B,T.C,T.Material};
            for (uint32& W:Words) { Word(W); Digest=Mix(Digest,W); }
            if (Words[0]>=Vertices || Words[1]>=Vertices || Words[2]>=Vertices || Words[3]>255)
            { return Fail(TEXT("cache index/section bounds"),Error); }
            if (!bWriter)
            {
                if (!Decoded.bExplicitSectionMapping || !Decoded.SectionPhysical[Words[3]])
                { return Fail(TEXT("cache undeclared section"),Error); }
                Decoded.Triangles[I]={Words[0],Words[1],Words[2],uint8(Words[3]),0};
            }
        }
        else
        {
            uint64 Stored=Digest; U64(*File,Stored);
            if (File->IsError() || Stored!=Digest || Digest!=Identity.Geometry)
            { return Fail(TEXT("cache digest/truncation mismatch"),Error); }
            if (!File->Close()) { return Fail(TEXT("cache close failure"),Error); }
            File.Reset();
            if (bWriter && !IFileManager::Get().Move(*Target,*Temporary,true,true,false,true))
            { return Fail(TEXT("transactional cache rename failure"),Error); }
            Temporary.Empty(); Borrowed=nullptr; Status=EState::Ready; return true;
        }
        if (File->IsError()) { return Fail(TEXT("cache IO failure"),Error); }
        ++Cursor;
    }
    return true;
}
void FTransfer::Cancel()
{
    File.Reset();
    if (!Temporary.IsEmpty()) { IFileManager::Get().Delete(*Temporary,false,true); }
    Temporary.Empty(); Target.Empty(); Borrowed=nullptr;
    Decoded.Vertices.Empty(); Decoded.Triangles.Empty(); Charge.Reset();
    Vertices=Triangles=Cursor=0; Digest=1469598103934665603ull; Status=EState::Cancelled;
}
}
