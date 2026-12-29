#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/SliceRouter.h"
#include "World/ZoneStateSubsystem.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// Opt-in standalone acceptance only. A process-local GUID spans two map travels.
namespace TerraSaveVisual
{
static int32 Stage = 0;
static FName Slot;
void Configure(UZoneStateSubsystem* Zones)
{
    if (!Zones || !FParse::Param(FCommandLine::Get(),TEXT("AM02Visual")) ||
        !Zones->GetWorld()->GetMapName().EndsWith(TEXT("L_TerraLab"))) return;
    if (Slot.IsNone()) Slot = FName(*(TEXT("AM02Visual_")+FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    Zones->ZoneIdOverride = Slot;
}

void Start(UWorld* W, FName Zone)
{
    if (Slot.IsNone() || Zone!=Slot) return;
    ++Stage;
    auto* PC = W->GetFirstPlayerController();
    UGameplayStatics::SetGlobalTimeDilation(W,.025f);
    AActor* Focus = nullptr;
    int32 Live = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        const FString Id = ZoneBodyPersistence::FindBodyId(*It).ToString();
        if (!Id.StartsWith(TEXT("TT5_Copper")) || It->IsHidden() || It->ActorHasTag(TEXT("SliceKerfChip"))) continue;
        ++Live;
        if (!Focus || It->GetActorLocation().Z>Focus->GetActorLocation().Z) Focus = *It;
    }
    UE_LOG(LogTemp,Display,TEXT("AM02Visual begin stage=%d live=%d slot=%s"),Stage,Live,*Slot.ToString());
    if (!Focus || !PC || Live!=Stage) { FPlatformMisc::RequestExit(false); return; }
    auto* S = Focus->FindComponentByClass<UMaterialStateComponent>();
    if (Stage==1)
    {
        S->ApplyHeatEnergy(0.f);
        const double H = S->Profile.EnthalpyJPerKgAtTemperature(S->Profile.MeltingPoint_K)
            + .5*S->Profile.LatentHeatFusion_JPerKg;
        S->ApplyHeatEnergy(S->GetMassKg()*H-S->Profile.InternalEnergy_J);
    }
    const FVector Origin = Focus->GetActorLocation();
    const FVector Eye = Origin + FVector(-115,-95,52);
    ACameraActor* Cam = W->SpawnActor<ACameraActor>();
    if (!Cam) { FPlatformMisc::RequestExit(false); return; }
    Cam->SetActorLocationAndRotation(Eye,(Origin-Eye).Rotation());
    PC->SetViewTarget(Cam);
    UE_LOG(LogTemp,Display,TEXT("AM02Visual target=%s eye=%s solid=%.6f"),*Origin.ToString(),*Eye.ToString(),S->Profile.SolidFraction);
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
        [Weak=TWeakObjectPtr<AActor>(Focus),Origin,Frame=0](float) mutable -> bool
    {
        AActor* A = Weak.Get();
        if (!A || A->IsHidden()) { FPlatformMisc::RequestExit(false); return false; }
        ++Frame;
        if (Frame==30)
        {
            auto* Root = CastChecked<UPrimitiveComponent>(A->GetRootComponent());
            const FString Path = FPaths::ProjectSavedDir()/TEXT("Screenshots")/
                FString::Printf(TEXT("%s-%d.png"),*Slot.ToString(),Stage);
            UE_LOG(LogTemp,Display,TEXT("AM02Visual stage=%d sim=%d onscreen=%.5f deltaCm=%.6g shot=%s"),
                Stage,Root->IsSimulatingPhysics(),Root->GetLastRenderTimeOnScreen(),
                FVector::Dist(Origin,A->GetActorLocation()),*Path);
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(Path),false,false);
        }
        if (Frame<38 || FScreenshotRequest::IsScreenshotRequested()) return true;
        UWorld* World = A->GetWorld();
        auto* Zones = World->GetSubsystem<UZoneStateSubsystem>();
        if (Stage==3)
        {
            UE_LOG(LogTemp,Display,TEXT("AM02Visual complete"));
            Zones->ForgetZone(Slot);
            FPlatformMisc::RequestExit(false);
            return false;
        }
        const bool Ok = SliceRouter::TrySlice(A,A->GetActorLocation(),
            Stage==1 ? FVector::UpVector : FVector::ForwardVector,11.f);
        UE_LOG(LogTemp,Display,TEXT("AM02Visual cut=%d dirty=%d"),Ok,Zones->IsDirty(Slot));
        if (Ok && !Zones->IsDirty(Slot))
            UGameplayStatics::OpenLevel(World,FName(TEXT("/Game/SangiusTerra/L_TerraLab")));
        else FPlatformMisc::RequestExit(false);
        return false;
    }));
}
}
#endif
