#include "World/TerraWorldFrame.h"
#include "World/ZoneStateSubsystem.h"
#include "WMS/WmsCopperRuntime.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Crc.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "HAL/FileManager.h"

namespace ZoneDisk { bool Replace(const FString&, const TArray<uint8>&); }
namespace TerraFrameIO
{
    constexpr int32 MaxPart=32*1024*1024;
    constexpr uint32 Magic=0x32574c54;
    static FString Path(const FString& Base, int64 N){return Base+((N&1)?TEXT(".a"):TEXT(".b"));}
    static bool Read(const FString& File,int64& Serial,uint32& Hash,TArray<uint8>* Parts)
    {
        const int64 Size=IFileManager::Get().FileSize(*File);
        if(Size<32 || Size>int64(MaxPart)*FTerraWorldFrame::Count+128) return false;
        TArray<uint8> Data;
        if(!FFileHelper::LoadFileToArray(Data,*File) || Data.Num()!=Size) return false;
        FMemory::Memcpy(&Hash,Data.GetData()+Size-4,4);
        if(FCrc::MemCrc32(Data.GetData(),Data.Num()-4)!=Hash) return false;
        FMemoryReader R(Data);
        uint32 Tag=0;
        R<<Tag<<Serial;
        if(Tag!=Magic || Serial<=0 || Serial==MAX_int64) return false;
        for(int32 I=0;I<FTerraWorldFrame::Count;++I)
        {
            int32 N=0;
            R<<N;
            if(R.IsError() || N<4 || N>MaxPart || R.Tell()+N>Size-4 ||
                FMemory::Memcmp(Data.GetData()+R.Tell(),"GVAS",4)!=0) return false;
            Parts[I].SetNumUninitialized(N);
            R.Serialize(Parts[I].GetData(),N);
        }
        return !R.IsError() && R.Tell()==Size-4;
    }
}

FTerraWorldFrame* FTerraWorldFrame::Get(UWorld* World)
{
    if(!World || !World->IsGameWorld() || !World->GetMapName().EndsWith(TEXT("L_TerraLab")) ||
        !FParse::Param(FCommandLine::Get(),TEXT("TerraWorldSave")) ||
        UWmsCopperRuntimeSubsystem::IsWmsEnabledByConfig()) return nullptr;
    auto* Zones=World->GetSubsystem<UZoneStateSubsystem>();
    if(!Zones) return nullptr;
    auto& Frame=Zones->WorldFrame;
    if(Frame.Base.IsEmpty())
        Frame.Open(FPaths::ProjectSavedDir()/TEXT("SaveGames/TerraLab_World_v2"));
    return &Frame;
}

bool FTerraWorldFrame::Open(const FString& InBase)
{
    if(!Base.IsEmpty() || InBase.IsEmpty()) return false;
    Base=InBase;
    bool Found=false;
    for(int32 I=0;I<2;++I)
    {
        const FString File=TerraFrameIO::Path(Base,I);
        if(!FPaths::FileExists(File)) continue;
        Found=true;
        TArray<uint8> Parts[Count];
        int64 N=0; uint32 H=0;
        if(!TerraFrameIO::Read(File,N,H,Parts) || (N&1)!=I || N<=Serial) continue;
        Serial=N; Fingerprint=H;
        for(int32 K=0;K<Count;++K) Live[K]=MoveTemp(Parts[K]);
    }
    bValid=!Found || Serial>0;
    UE_LOG(LogTemp,Display,TEXT("WORLD_OPEN revision=%lld valid=%d"),Serial,bValid);
    return bValid;
}

bool FTerraWorldFrame::Begin()
{
    if(!bValid || bWriting || bAdvancing || Serial>=MAX_int64-1) return false;
    bWriting=true;
    return true;
}
void FTerraWorldFrame::Cancel()
{
    for(auto& Bytes:Pending) Bytes.Reset();
    bWriting=false;
}
bool FTerraWorldFrame::Put(EPart Part,USaveGame* Object)
{
    return bWriting && Object && Part>Zone && Part<Count && Pending[Part].IsEmpty() &&
        UGameplayStatics::SaveGameToMemory(Object,Pending[Part]) && Pending[Part].Num()<=TerraFrameIO::MaxPart;
}
bool FTerraWorldFrame::PutZone(const TArray<uint8>& Bytes)
{
    if(!bWriting || !Pending[Zone].IsEmpty() || Bytes.Num()<32 || Bytes.Num()>TerraFrameIO::MaxPart) return false;
    Pending[Zone]=Bytes;
    return true;
}
USaveGame* FTerraWorldFrame::ReadPending(EPart Part) const
{
    if(!bValid || !bWriting || Part<=Zone || Part>=Count || Pending[Part].IsEmpty()) return nullptr;
    return UGameplayStatics::LoadGameFromMemory(Pending[Part]);
}
USaveGame* FTerraWorldFrame::Read(EPart Part) const
{
    return bValid && Serial && Part>Zone && Part<Count ? UGameplayStatics::LoadGameFromMemory(Live[Part]) : nullptr;
}
bool FTerraWorldFrame::Commit()
{
    if(!bWriting) return false;
    for(const auto& P:Pending)
        if(P.Num()<4 || P.Num()>TerraFrameIO::MaxPart || FMemory::Memcmp(P.GetData(),"GVAS",4)!=0) return false;
    // Refuse stale writers. Never overwrite the currently loaded generation.
#if PLATFORM_WINDOWS
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Base),true);
    HANDLE GuardFile=::CreateFileW(*FPaths::ConvertRelativePathToFull(Base+TEXT(".lock")),GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(GuardFile==INVALID_HANDLE_VALUE) return false;
    ON_SCOPE_EXIT { ::CloseHandle(GuardFile); };
#endif
    FTerraWorldFrame Current;
    if(!Current.Open(Base) || Current.Serial!=Serial || Current.Fingerprint!=Fingerprint) return false;
    TArray<uint8> Data;
    int64 N=Serial+1;
    uint32 Tag=TerraFrameIO::Magic;
    FMemoryWriter W(Data);
    W<<Tag<<N;
    for(auto& P:Pending) W<<P;
    uint32 H=FCrc::MemCrc32(Data.GetData(),Data.Num());
    W<<H;
    if(W.IsError() || !ZoneDisk::Replace(TerraFrameIO::Path(Base,N),Data)) return false;
    Serial=N; Fingerprint=H;
    for(int32 I=0;I<Count;++I) Live[I]=MoveTemp(Pending[I]);
    Cancel();
    UE_LOG(LogTemp,Display,TEXT("WORLD_COMMIT revision=%lld bytes=%d"),Serial,Data.Num());
    return true;
}
