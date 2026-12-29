// E (D3): первое измерение производительности. Консольная команда Room.FrameBench [N]
// сэмплирует N кадров (default 600) FApp::GetDeltaTime и логирует p50/p95/max мс +
// число активных тел бюджета. Запускать в PIE/Standalone, не в редакторском вьюпорте.
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Runes/RuneActiveBodyBudget.h"

static UWorld* BenchWorld()
{
    if (!GEngine) { return nullptr; }
    for (const FWorldContext& C : GEngine->GetWorldContexts())
    {
        if (C.WorldType == EWorldType::PIE && C.World()) { return C.World(); }
    }
    return GEngine->GetCurrentPlayWorld();
}

static void RoomFrameBench(const TArray<FString>& Args)
{
    int32 Target = 600;
    if (Args.Num() > 0) { Target = FMath::Max(60, FCString::Atoi(*Args[0])); }
    static TArray<double> Samples;
    static FTSTicker::FDelegateHandle Handle;
    Samples.Reset();
    Handle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Target](float) -> bool
    {
        Samples.Add(FApp::GetDeltaTime() * 1000.0);
        if (Samples.Num() >= Target)
        {
            TArray<double> S = Samples;
            S.Sort();
            auto P = [&S](double Q) { return S[FMath::Clamp((int32)(Q * (S.Num() - 1)), 0, S.Num() - 1)]; };
            int32 Active = 0;
            if (UWorld* PW = BenchWorld())
            {
                if (UGameInstance* GI = PW->GetGameInstance())
                {
                    if (URuneActiveBodyBudget* B = GI->GetSubsystem<URuneActiveBodyBudget>()) { Active = B->GetActiveCount(); }
                }
            }
            UE_LOG(LogTemp, Warning, TEXT("FRAMEBENCH n=%d p50=%.3f p95=%.3f max=%.3f ms activeBodies=%d"),
                S.Num(), P(0.5), P(0.95), S.Last(), Active);
            FTSTicker::GetCoreTicker().RemoveTicker(Handle);
            return false;
        }
        return true;
    }));
}

static FAutoConsoleCommand RoomFrameBenchCmd(
    TEXT("Room.FrameBench"),
    TEXT("Sample N frame deltas (default 600), log p50/p95/max ms + active bodies."),
    FConsoleCommandWithArgsDelegate::CreateStatic(&RoomFrameBench));

// E worst-case: spawn N simulating bodies (budget-activated) to stress physics+render.
static void RoomSpawnStress(const TArray<FString>& Args)
{
    int32 N = 200;
    if (Args.Num() > 0) { N = FMath::Clamp(FCString::Atoi(*Args[0]), 1, 400); }
    UWorld* W = BenchWorld();
    if (!W) { UE_LOG(LogTemp, Warning, TEXT("SPAWNSTRESS no play world")); return; }
    UGameInstance* GI = W->GetGameInstance();
    URuneActiveBodyBudget* Budget = GI ? GI->GetSubsystem<URuneActiveBodyBudget>() : nullptr;
    UStaticMesh* Cube = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    int32 Spawned = 0;
    for (int32 I = 0; I < N; ++I)
    {
        FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* A = W->SpawnActor<AActor>(FVector(200 + (I % 20) * 40, 200 + (I / 20) * 40, 100 + (I / 40) * 40), FRotator::ZeroRotator, P);
        if (!A) { continue; }
        UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(A);
        A->SetRootComponent(M);
        if (Cube) { M->SetStaticMesh(Cube); }
        M->SetWorldScale3D(FVector(0.2f));
        M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        M->RegisterComponent();
        M->SetSimulatePhysics(true);
        if (Budget) { Budget->TryActivate(M); }
        ++Spawned;
    }
    UE_LOG(LogTemp, Warning, TEXT("SPAWNSTRESS spawned=%d activeBodies=%d"), Spawned, Budget ? Budget->GetActiveCount() : -1);
}
static FAutoConsoleCommand RoomSpawnStressCmd(
    TEXT("Room.SpawnStress"),
    TEXT("Spawn N simulating budget-activated bodies (default 200) for worst-case bench."),
    FConsoleCommandWithArgsDelegate::CreateStatic(&RoomSpawnStress));