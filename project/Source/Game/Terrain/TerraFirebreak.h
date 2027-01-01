#pragma once
#include "CoreMinimal.h"

class AStTerrainWorld;
class UStaticMeshComponent;
class FTerraSystemLinks;

// One optional experimental plot per terrain. Indices are immutable authored
// positions, never indices in a streamed foliage component.
struct FTerraFirebreak
{
    static constexpr int32 Count=5;
    enum class EAction : uint8 { Light, Cut, Warm, Cool };
    struct FTree
    {
        int32 Fuel=32;
        float Kelvin=293.15f;
        uint8 Removed=0;
        uint8 Burned=0;
    };
    AStTerrainWorld* Terrain=nullptr;
    FTree Cells[Count];
    FVector Sites[Count];
    TWeakObjectPtr<UStaticMeshComponent> Trunks[Count],Crowns[Count],Foliage[Count];
    int32 Step=0, LastCommand=0, FarSteps=0;
    double Carry=0.;
    bool Remote=false;
    bool Setup(AStTerrainWorld& Owner,const TArray<uint8>& Data);
    bool Store(TArray<uint8>& Data) const;
    void Tick(float Dt);
    void Advance(double Seconds,const FVector& Player);
    void Present();
    bool Apply(EAction Action,int32 Index,int32 Sequence);
    bool ApplyHit(const FVector& Hit,bool Warming);
    FString Summary() const;
    FString StatusText() const;
    static bool Enabled();
private:
    bool Read(const TArray<uint8>& Data);
    void Simulate(const FTerraSystemLinks& Environment);
};
