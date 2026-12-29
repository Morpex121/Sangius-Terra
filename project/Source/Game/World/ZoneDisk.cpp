#include "World/ZoneStateSubsystem.h"
#include "World/TerraSystemLinks.h"
#include "Levels/ZoneBodyRestore.h"
#include "WMS/WmsCopperRuntime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace ZoneDisk
{
constexpr uint32 Footer = 0x32444c57;
static uint32 Hash(const TArray<uint8>& Data)
{
    uint32 Result = 2166136261u;
    for (uint8 Byte : Data) { Result = (Result ^ Byte) * 16777619u; }
    return Result;
}

// Keep the ordinary UE SaveGame header and payload readable by WD3 callers.
// A trailer detects incomplete/changed v2 writes before applying any rows.
bool Replace(const FString& Path, const TArray<uint8>& Bytes)
{
    const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp");
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path),true);
    if (FFileHelper::SaveArrayToFile(Bytes,*Temp))
    {
#if PLATFORM_WINDOWS
        const FString From = FPaths::ConvertRelativePathToFull(Temp);
        const FString To = FPaths::ConvertRelativePathToFull(Path);
        if (::MoveFileExW(*From,*To,MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
#else
        if (IFileManager::Get().Move(*Path,*Temp,true)) return true;
#endif
    }
    IFileManager::Get().Delete(*Temp);
    return false;
}

static bool ValidRows(const UZoneSaveGame& Save, const TArray<FZoneChangeRecord>& History)
{
    TSet<FName> Dead;
    for (const auto& Change : History)
        if (Change.ChangeType == EZoneChangeType::Destroyed) Dead.Add(Change.TargetId);
    TMap<FName,int32> Dust, Sides;
    for (const auto& Pair : Save.BodyRecords)
    {
        const auto& R = Pair.Value;
        if (Pair.Key != R.BodyId || !ZoneBodyRestore::Validate(R)) return false;
        if (R.Role == EZoneBodyRole::Tombstone && !Dead.Contains(R.BodyId)) return false;
        if (!R.ParentId.IsNone())
        {
            const auto* Parent = Save.BodyRecords.Find(R.ParentId);
            if (!Parent || Parent->Role != EZoneBodyRole::Tombstone ||
                !R.BodyId.ToString().StartsWith(R.ParentId.ToString()+TEXT(".c1."))) return false;
            if (R.Role == EZoneBodyRole::Dust) ++Dust.FindOrAdd(R.ParentId);
            if (R.BodyId.ToString().StartsWith(R.ParentId.ToString()+TEXT(".c1.s"))) ++Sides.FindOrAdd(R.ParentId);
        }
        else if (R.Role != EZoneBodyRole::Source && R.Role != EZoneBodyRole::Tombstone) return false;
    }
    for (const auto& Pair : Save.BodyRecords)
        if (Pair.Value.Role == EZoneBodyRole::Tombstone &&
            (Dust.FindRef(Pair.Key)!=1 || Sides.FindRef(Pair.Key)!=2)) return false;
    return true;
}
}

bool UZoneStateSubsystem::WriteZone(FName ZoneId)
{
    if (ZoneId.IsNone() || QuarantinedZones.Contains(ZoneId) ||
        (!ZoneChanges.Contains(ZoneId) && !ZoneBodies.Contains(ZoneId))) return false;
    // WMS-owned copper zone: legacy slot is never written/parallel authority.
    if (UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(GetWorld(), ZoneId))
    {
        if (UWmsCopperRuntimeSubsystem* Wms = UWmsCopperRuntimeSubsystem::Get(GetWorld()))
            return Wms->RequestCaptureCommit(GetWorld(), ZoneId);
        return false;
    }
    DirtyZones.Add(ZoneId);
    const FString Path = UZoneSaveGame::ZoneSlotFilePath(ZoneId);
    auto* Frame = ZoneId==ResolveZoneId() ? FTerraWorldFrame::Get(GetWorld()) : nullptr;
    if (Frame && !Frame->Writing()) return Frame->Valid(); // dirty until explicit whole-world commit
    TArray<uint8> Old;
    if (!Frame && FPaths::FileExists(Path))
    {
        const uint32* Expected = LoadedHashes.Find(ZoneId);
        if (!Expected || !FFileHelper::LoadFileToArray(Old,*Path) || *Expected != ZoneDisk::Hash(Old))
            return false; // never overwrite an unseen or externally modified slot
    }
    UZoneSaveGame* Save = NewObject<UZoneSaveGame>();
    Save->SchemaVersion = 2;
    Save->Zones.Add(ZoneId).Records = GetZoneChanges(ZoneId);
    if (const auto* Rows = ZoneBodies.Find(ZoneId)) Save->BodyRecords = *Rows;
    if (const auto* Legacy = LegacyBodies.Find(ZoneId)) Save->Bodies = *Legacy;
    TArray<uint8> Bytes;
    if (!UGameplayStatics::SaveGameToMemory(Save,Bytes)) return false;
    const uint32 Tail[] = {ZoneDisk::Hash(Bytes),ZoneDisk::Footer};
    Bytes.Append(reinterpret_cast<const uint8*>(Tail),sizeof(Tail));
    if (Frame) return Frame->PutZone(Bytes);
    if (!ZoneDisk::Replace(Path,Bytes)) return false;
    LoadedHashes.Add(ZoneId,ZoneDisk::Hash(Bytes));
    DirtyZones.Remove(ZoneId);
    return true;
}

UZoneStateSubsystem::EZoneLoadStatus UZoneStateSubsystem::RestoreZoneEx(FName ZoneId)
{
    if (ZoneId.IsNone()) return EZoneLoadStatus::Missing;
    // WMS-owned zone never reads legacy slot/generator state.
    if (UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(GetWorld(), ZoneId)) return EZoneLoadStatus::Dirty;
    if (DirtyZones.Contains(ZoneId)) return EZoneLoadStatus::Dirty;
    if (AppliedZones.Contains(ZoneId)) return EZoneLoadStatus::Loaded;
    const FString Path = UZoneSaveGame::ZoneSlotFilePath(ZoneId);
    auto* Frame = ZoneId==ResolveZoneId() ? FTerraWorldFrame::Get(GetWorld()) : nullptr;
    if (Frame && !Frame->Valid()) return EZoneLoadStatus::Corrupt;
    if (Frame ? !Frame->Revision() : !FPaths::FileExists(Path)) return EZoneLoadStatus::Missing;
    QuarantinedZones.Add(ZoneId);
    TArray<uint8> Data;
    if (Frame) Data=Frame->ZoneBytes();
    if ((!Frame && !FFileHelper::LoadFileToArray(Data,*Path)) || Data.Num()<32 || FMemory::Memcmp(Data.GetData(),"GVAS",4)!=0)
        return EZoneLoadStatus::Corrupt;
    const uint32 Fingerprint = ZoneDisk::Hash(Data);
    uint32 Tail[2];
    FMemory::Memcpy(Tail,Data.GetData()+Data.Num()-sizeof(Tail),sizeof(Tail));
    const bool bStamped = Tail[1]==ZoneDisk::Footer;
    if (bStamped)
    {
        Data.SetNum(Data.Num()-sizeof(Tail),EAllowShrinking::No);
        if (ZoneDisk::Hash(Data)!=Tail[0]) return EZoneLoadStatus::Corrupt;
    }
    auto* Save = Cast<UZoneSaveGame>(UGameplayStatics::LoadGameFromMemory(Data));
    if (!Save) return EZoneLoadStatus::Corrupt;
    if (Save->SchemaVersion!=1 && Save->SchemaVersion!=2) return EZoneLoadStatus::UnsupportedVersion;
    const auto* Entry = Save->Zones.Find(ZoneId);
    if (!Entry || Save->Zones.Num()!=1 || (Save->SchemaVersion==2 && !bStamped) ||
        (Save->SchemaVersion==1 && !Save->BodyRecords.IsEmpty()) || !ZoneDisk::ValidRows(*Save,Entry->Records))
        return EZoneLoadStatus::Corrupt;
    if (Frame)
    {
        TArray<FZoneBodyRecord> Rows;
        Save->BodyRecords.GenerateValueArray(Rows);
        if (!FTerraSystemLinks::Validate(*Frame,Rows)) return EZoneLoadStatus::Corrupt;
    }
    ZoneChanges.Add(ZoneId,Entry->Records);
    ZoneBodies.Add(ZoneId,Save->BodyRecords);
    LegacyBodies.Add(ZoneId,Save->Bodies);
    LoadedHashes.Add(ZoneId,Fingerprint);
    QuarantinedZones.Remove(ZoneId);
    ApplyToWorld(ZoneId,ZoneChanges.FindChecked(ZoneId));
    return EZoneLoadStatus::Loaded;
}
