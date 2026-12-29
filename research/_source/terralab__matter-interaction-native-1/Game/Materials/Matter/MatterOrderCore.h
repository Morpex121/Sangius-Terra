// MATTER-INTERACTION-NATIVE-1: update-order permutation fixtures (RD E6).
// Archived CVG accumulator (order invariant) vs naive in-place cellular sweep.
#pragma once

#include "CoreMinimal.h"
#include "Materials/Matter/MatterTypes.h"

namespace MatterNative
{
struct FMatterArchivedChain
{
    TArray<double> Temps;
    double Fraction = 0.1;

    FMatterResult Step(const TArray<int32>& Order);
    FMatterResult Run(const TArray<int32>& Order, int32 Steps, TArray<double>& OutTemps);
    uint64 StateHash() const;
};

struct FMatterNaiveInplaceChain
{
    TArray<double> Temps;
    double Fraction = 0.1;

    FMatterResult Step(const TArray<int32>& Order);
    FMatterResult Run(const TArray<int32>& Order, int32 Steps, TArray<double>& OutTemps);
    uint64 StateHash() const;
};

TArray<double> MatterNativeInitialChainTemps(int32 N, double Ambient = 300.0, double HotT = 400.0, int32 HotA = 15, int32 HotB = 16);

// Orders: [0] forward, [1] reverse, [2..6] Python random.Random(seed).shuffle(range(32))
// for seeds 1..5 (RD E6 fixture; constants recorded in FIXTURES.json).
void MatterNativeBuildFixtureOrders(TArray<TArray<int32>>& OutOrders);
} // namespace MatterNative
