#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/StTerrainLakeVolume.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Components/PrimitiveComponent.h"
#include "HAL/IConsoleManager.h"

namespace StTerrainFordProbe
{
    static void Run(const TArray<FString>& Args, UWorld* W)
    {
        if (!W || !W->IsGameWorld() || Args.Num()!=1 ||
            !FParse::Param(FCommandLine::Get(), TEXT("TerraFordProbe"))) return;
        auto* PC = W->GetFirstPlayerController();
        if (!PC) return;
        APawn* Pawn = PC->GetPawn();
        if (!Pawn) return;
        auto* Slots = Pawn->FindComponentByClass<URuneLoadoutComponent>();
        auto* Caster = Pawn->FindComponentByClass<URuneCasterComponent>();
        if (!Slots || !Caster) return;
        if (Args[0] == TEXT("ice") || Args[0] == TEXT("star"))
        {
            const bool Star = Args[0] == TEXT("star");
            const int32 Slot = Star ? 0 : 1;
            if (Star) Slots->SetSlotRune(Slot, ERuneId::TheOne);
            Slots->AddSlotToChain(Slot);
            const bool Accepted = Caster->CastAtCursor();
            UE_LOG(LogTemp, Display, TEXT("FORD_CAST action=%s accepted=%d"), *Args[0], Accepted);
        }
        if (Args[0] == TEXT("down")) PC->SetControlRotation(FRotator(-88.,-90.,0.));
        if (Args[0] == TEXT("level")) PC->SetControlRotation(FRotator(-10.,-90.,0.));
        auto* Base = Pawn->GetMovementBase();
        for (TActorIterator<AStTerrainLakeVolume> It(W); It; ++It)
        {
            UE_LOG(LogTemp, Display, TEXT("FORD_STEP action=%s pos=(%s) base=%s ice=%d solid=%.3f reserved=%.3f"),
                *Args[0], *Pawn->GetActorLocation().ToString(), *GetNameSafe(Base),
                Base && Base->ComponentHasTag(TEXT("LocalLakeIce")), It->GetLocalIceMassKg(),
                It->GetLocalThermalMassKg());
        }
    }
    static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("Terra.FordProbe"),
        TEXT("Development ford route in an isolated profile with -TerraFordProbe."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
