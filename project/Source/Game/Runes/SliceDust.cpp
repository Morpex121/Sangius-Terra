#include "SliceDust.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "GameFramework/PlayerController.h"

void SliceDust::Burst(UWorld* World, FVector Position, FVector Normal, double DustKg)
{
    if (!IsValid(World) || World->IsNetMode(NM_DedicatedServer) || !FApp::CanEverRender() ||
        !FMath::IsFinite(DustKg) || DustKg <= 0. || Position.ContainsNaN() || Normal.ContainsNaN()) return;
    auto* PC = World->GetFirstPlayerController();
    if (!PC) return;
    FVector Eye;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Eye, Rotation);
    const auto* Frame=FTerraWorldFrame::Get(World);
    const double Range=Frame && Frame->Links ? Frame->Links->DustRangeCm() : 3000.;
    if (FVector::DistSquared(Eye, Position) > FMath::Square(Range)) return;
    if (Frame && Frame->Links && !Frame->Links->ReserveDustBurst(World)) return;
    if (FVector::DotProduct(Normal, Eye-Position) < 0.) Normal = -Normal;

    static const FSoftObjectPath Fx(TEXT("/Niagara/DefaultAssets/Templates/Systems/DirectionalBurstLightweight.DirectionalBurstLightweight"));
    const double Start = World->GetTimeSeconds();
    auto Emit = [Weak = TWeakObjectPtr<UWorld>(World), Start, Position, Normal, DustKg]()
    {
        UWorld* W = Weak.Get();
        if (!W || W->bIsTearingDown || W->GetTimeSeconds()-Start > .35) return;
        if(W->GetTimeSeconds()<Start) return;
        auto* Viewer=W->GetFirstPlayerController();
        if(!Viewer) return;
        FVector CurrentEye;
        FRotator CurrentRotation;
        Viewer->GetPlayerViewPoint(CurrentEye,CurrentRotation);
        const auto* CurrentFrame=FTerraWorldFrame::Get(W);
        const double CurrentRange=CurrentFrame && CurrentFrame->Links ? CurrentFrame->Links->DustRangeCm() : 3000.;
        if(FVector::DistSquared(CurrentEye,Position)>FMath::Square(CurrentRange)) return;
        auto* Asset = Cast<UNiagaraSystem>(Fx.ResolveObject());
        if (!Asset) return;
        const double Scale = FMath::Clamp(.32 * FMath::Pow(DustKg, 1./3.), .12, .85);
        const auto Links=CurrentFrame?CurrentFrame->Links:TSharedPtr<FTerraSystemLinks>();
        constexpr auto Kind=FTerraSystemLinks::EFxKind::Dust;
        if(Links && !Links->AdmitNiagara(W,Kind)) return;
        if(UNiagaraFunctionLibrary::SpawnSystemAtLocation(W, Asset, Position, Normal.Rotation(),
            FVector(Scale), true, true, ENCPoolMethod::AutoRelease, true) && Links)
            Links->RecordNiagaraStart(Kind);
    };
    if (Fx.ResolveObject()) Emit();
    else UAssetManager::GetStreamableManager().RequestAsyncLoad(Fx, FStreamableDelegate::CreateLambda(Emit));
}
