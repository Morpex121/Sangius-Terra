#include "Terrain/StTerrainForestSave.h"
#include "Terrain/TerraFirebreak.h"
#include "World/TerraWorldFrame.h"
#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainTreeAim.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"

namespace StTerrainForest
{
    // Keep forest identities separate from ZBID so zone restore never owns these bodies.
    // SliceContinuation copies the tree origin only. New children get their own IDs.
    static FName BodyId(AActor& Actor, FName Restored = NAME_None)
    {
        const FString Prefix(TEXT("ForestId:"));
        FName Id = NAME_None;
        for (const FName& Tag : Actor.Tags)
        {
            FString Value = Tag.ToString();
            if (!Value.RemoveFromStart(Prefix)) continue;
            if (!Id.IsNone() || Value.IsEmpty()) return NAME_None;
            Id = FName(*Value);
            if (Id.IsNone()) return NAME_None;
        }
        if (!Id.IsNone()) return Restored.IsNone() || Restored == Id ? Id : NAME_None;
        Id=Restored.IsNone()?ZoneBodyPersistence::ExchangeId(&Actor):Restored;
        if(Id.IsNone()) Id=FName(*(FString(TEXT("forest_"))+FGuid::NewGuid().ToString(EGuidFormats::Digits)));
        const FString Tagged = Prefix + Id.ToString();
        if (Tagged.Len() >= NAME_SIZE) return NAME_None;
        Actor.Tags.AddUnique(FName(*Tagged));
        return Id;
    }

    static FString Slot(const AStTerrainWorld& Terrain)
    {
        return FString::Printf(TEXT("TerraLab_Forest_v1_%d"), Terrain.Seed);
    }

    static void Checkpoint(UWorld* World)
    {
        if (!World || !World->IsGameWorld()) return;
        for (TActorIterator<AStTerrainWorld> It(World); It; ++It)
        {
            const bool Ok = It->SaveForest();
            UE_LOG(LogTemp, Display, TEXT("FOREST_SAVE success=%d slot=%s"), Ok, *Slot(**It));
            return;
        }
    }

    static FAutoConsoleCommandWithWorld SaveCmd(TEXT("Terra.ForestSave"),
        TEXT("Save activated trees only to the separate forest slot."),
        FConsoleCommandWithWorldDelegate::CreateStatic(&Checkpoint));
}

bool AStTerrainWorld::SaveForest() const
{
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if ((!Frame && ActivatedTreeIds.IsEmpty()) || bForestLoadFailed) return false;
    if (!Frame && UGameplayStatics::DoesSaveGameExist(StTerrainForest::Slot(*this), 0) &&
        !FParse::Param(FCommandLine::Get(), TEXT("TerraForestRestore"))) return false;
    auto* Save = NewObject<UStTerrainForestSave>();
    Save->Version = 1;
    Save->Seed = Seed;
    if(Frame && Firebreak)
    {
        if(!Firebreak->Store(Save->FirebreakV1)) return false;
    }
    else if(Frame && Frame->Revision())
    {
        // Running without the opt-in must not erase the existing plot.
        const auto* Prior=Cast<UStTerrainForestSave>(Frame->Read(FTerraWorldFrame::Forest));
        if(!Prior) return false;
        Save->FirebreakV1=Prior->FirebreakV1;
    }
    Save->Removed = ActivatedTreeIds.Array();
    if(Frame) Save->Removed.Append(Frame->LabTreeOrigins.Array());
    Save->Removed.Sort();
    TSet<FName> SavedIds;
    double Mass = 0.;
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        AActor* A = *It;
        if (!IsValid(A) || A->IsHidden() || !A->ActorHasTag(TEXT("ForestBody"))) continue;
        FString Origin;
        for (const FName& Tag : A->Tags)
        {
            const FString Key=Tag.ToString();
            if (ActivatedTreeIds.Contains(Key) || (Frame && Frame->LabTreeOrigins.Contains(Key)))
            {
                Origin=Key;
                break;
            }
        }
        if (Origin.IsEmpty()) return false;
        FZoneBodyRecord& R = Save->Bodies.AddDefaulted_GetRef();
        const FName Id = StTerrainForest::BodyId(*A);
        if (Id.IsNone() || SavedIds.Contains(Id)) return false;
        SavedIds.Add(Id);
        if (FParse::Param(FCommandLine::Get(), TEXT("TerraTrace")))
            UE_LOG(LogTemp, Display, TEXT("FOREST_ID save actor=%s id=%s"), *A->GetName(), *Id.ToString());
        if (!ZoneBodyPersistence::SnapshotBody(A, Id, R)) return false;
        const bool Standing = A->ActorHasTag(TEXT("MaterialLabTree"));
        R.Role = Standing ? EZoneBodyRole::Source :
            (A->ActorHasTag(TEXT("SliceKerfChip")) ? EZoneBodyRole::Chip : EZoneBodyRole::Side);
        if (!ZoneBodyRestore::ValidateForest(R))
        {
            UE_LOG(LogTemp, Warning, TEXT("FOREST_SAVE invalid %s parts=%d material=%s"),
                *A->GetName(), R.Parts.Num(), *R.MaterialId.ToString());
            return false;
        }
        Save->Origins.Add(Origin);
        Mass += R.MassKg;
    }
    UE_LOG(LogTemp, Display, TEXT("FOREST_SNAPSHOT removed=%d live=%d mass=%.6f"),
        Save->Removed.Num(), Save->Bodies.Num(), Mass);
    if (Frame) return Frame->Put(FTerraWorldFrame::Forest,Save);
    return UGameplayStatics::SaveGameToSlot(Save, StTerrainForest::Slot(*this), 0);
}

bool AStTerrainWorld::LoadForest()
{
    const FString Slot = StTerrainForest::Slot(*this);
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if (Frame && !Frame->Valid()) return false;
    if (Frame ? !Frame->Revision() : !UGameplayStatics::DoesSaveGameExist(Slot, 0)) return true;
    if (!ActivatedTreeIds.IsEmpty()) return false;
    auto* Save = Cast<UStTerrainForestSave>(Frame ? Frame->Read(FTerraWorldFrame::Forest) : UGameplayStatics::LoadGameFromSlot(Slot, 0));
    if (!Save || Save->Version != 1 || Save->Seed != Seed || (!Frame && Save->Removed.IsEmpty()) ||
        Save->Origins.Num() != Save->Bodies.Num()) return false;
    TSet<FString> Ids,LabIds;
    const FString LabPrefix=FTerraWorldFrame::LabTreeOrigin(FString());
    const FString Prefix = FString::Printf(TEXT("tree1/%d/"), Seed);
    for (const FString& Id : Save->Removed)
    {
        if(Frame && Id.StartsWith(LabPrefix))
        {
            if(Id.Len()<=LabPrefix.Len() || Id.Len()>=NAME_SIZE || LabIds.Contains(Id)) return false;
            LabIds.Add(Id);
            continue;
        }
        if (!Id.StartsWith(Prefix) || Ids.Contains(Id)) return false;
        Ids.Add(Id);
    }
    TSet<FName> Seen;
    for (int32 I = 0; I < Save->Bodies.Num(); ++I)
    {
        const auto& R = Save->Bodies[I];
        const auto& Origin=Save->Origins[I];
        const bool Authored=LabIds.Contains(Origin);
        if(Authored && R.Role==EZoneBodyRole::Source &&
            FTerraWorldFrame::LabTreeOrigin(R.BodyId.ToString())!=Origin) return false;
        if ((!Authored && !Ids.Contains(Origin)) || Seen.Contains(R.BodyId) ||
            !ZoneBodyRestore::ValidateForest(R)) return false;
        Seen.Add(R.BodyId);
    }
    TArray<AActor*> Spawned;
    double Mass = 0.;
    for (int32 I = 0; I < Save->Bodies.Num(); ++I)
    {
        const auto& R = Save->Bodies[I];
        AActor* Body = ZoneBodyRestore::SpawnForest(GetWorld(), R);
        if (!Body)
        {
            for (AActor* A : Spawned) A->Destroy();
            return false;
        }
        Spawned.Add(Body);
        if (StTerrainForest::BodyId(*Body, R.BodyId) != R.BodyId ||
            !Body->GetActorLocation().Equals(R.WorldXf.GetLocation(), .1) ||
            !Body->GetActorQuat().Equals(R.WorldXf.GetRotation(), .001))
        {
            for (AActor* A : Spawned) A->Destroy();
            return false;
        }
        if (FParse::Param(FCommandLine::Get(), TEXT("TerraTrace")))
            UE_LOG(LogTemp, Display, TEXT("FOREST_ID load actor=%s id=%s"), *Body->GetName(), *R.BodyId.ToString());
        Body->Tags.AddUnique(TEXT("ForestBody"));
        Body->Tags.AddUnique(FName(*Save->Origins[I]));
        if(Frame) Body->Tags.AddUnique(TEXT("SliceConserveVolume"));
        if(LabIds.Contains(Save->Origins[I]) && R.Role==EZoneBodyRole::Source)
        {
            ZoneBodyPersistence::TagBodyId(Body,R.BodyId);
            Body->Tags.AddUnique(TEXT("TerraTarget"));
            Body->Tags.AddUnique(R.MaterialId);
        }
        Mass += R.MassKg;
    }
    if(Frame) Frame->LabTreeOrigins=MoveTemp(LabIds);
    ActivatedTreeIds = MoveTemp(Ids);
    UE_LOG(LogTemp, Display, TEXT("FOREST_RESTORE removed=%d live=%d mass=%.6f"),
        ActivatedTreeIds.Num(), Spawned.Num(), Mass);
    return true;
}

