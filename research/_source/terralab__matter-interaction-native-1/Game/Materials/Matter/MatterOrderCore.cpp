// MATTER-INTERACTION-NATIVE-1: order-permutation fixtures implementation.
#include "Materials/Matter/MatterOrderCore.h"

namespace MatterNative
{
static FMatterResult MatterNativeValidateOrder(const TArray<int32>& Order, int32 NodeCount)
{
    for (int32 Index : Order)
    {
        if (Index < 0 || Index >= NodeCount)
        {
            return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("order index"));
        }
    }
    return FMatterResult::Ok();
}

static uint64 MatterNativeHashTemps(const TArray<double>& Temps)
{
    FMatterStateHash Hash;
    for (double Value : Temps)
    {
        Hash.MixDouble(Value);
    }
    return Hash.Finish();
}

FMatterResult FMatterArchivedChain::Step(const TArray<int32>& Order)
{
    if (!MatterNativeFinite(Fraction) || Temps.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("archived chain"));
    }
    FMatterResult Check = MatterNativeValidateOrder(Order, Temps.Num());
    if (!Check.IsOk())
    {
        return Check;
    }
    const TArray<double> Old = Temps;
    TArray<double> Deltas;
    Deltas.Init(0.0, Old.Num());
    for (int32 Index : Order)
    {
        if (Index < Old.Num() - 1)
        {
            const double Q = Fraction * (Old[Index] - Old[Index + 1]);
            Deltas[Index] -= Q;
            Deltas[Index + 1] += Q;
        }
    }
    for (int32 i = 0; i < Old.Num(); ++i)
    {
        const double Value = Old[i] + Deltas[i];
        if (!MatterNativeFinite(Value))
        {
            return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("archived chain state"));
        }
        Temps[i] = Value;
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterArchivedChain::Run(const TArray<int32>& Order, int32 Steps, TArray<double>& OutTemps)
{
    if (Steps < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("steps"));
    }
    const int32 NodeCount = Temps.Num();
    FMatterResult Check = MatterNativeValidateOrder(Order, NodeCount);
    if (!Check.IsOk())
    {
        return Check;
    }
    if (!MatterNativeFinite(Fraction))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("fraction"));
    }
    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        FMatterResult StepResult = Step(Order);
        if (!StepResult.IsOk())
        {
            return StepResult;
        }
    }
    OutTemps = Temps;
    return FMatterResult::Ok();
}

uint64 FMatterArchivedChain::StateHash() const
{
    return MatterNativeHashTemps(Temps);
}

FMatterResult FMatterNaiveInplaceChain::Step(const TArray<int32>& Order)
{
    if (!MatterNativeFinite(Fraction) || Temps.Num() == 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::InvalidArgument, TEXT("naive chain"));
    }
    FMatterResult Check = MatterNativeValidateOrder(Order, Temps.Num());
    if (!Check.IsOk())
    {
        return Check;
    }
    for (int32 Index : Order)
    {
        if (Index < Temps.Num() - 1)
        {
            const double Q = Fraction * (Temps[Index] - Temps[Index + 1]);
            Temps[Index] -= Q;
            Temps[Index + 1] += Q;
            if (!MatterNativeFinite(Temps[Index]) || !MatterNativeFinite(Temps[Index + 1]))
            {
                return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("naive chain state"));
            }
        }
    }
    return FMatterResult::Ok();
}

FMatterResult FMatterNaiveInplaceChain::Run(const TArray<int32>& Order, int32 Steps, TArray<double>& OutTemps)
{
    if (Steps < 0)
    {
        return FMatterResult::Refuse(EMatterRefusal::NegativeInput, TEXT("steps"));
    }
    FMatterResult Check = MatterNativeValidateOrder(Order, Temps.Num());
    if (!Check.IsOk())
    {
        return Check;
    }
    if (!MatterNativeFinite(Fraction))
    {
        return FMatterResult::Refuse(EMatterRefusal::NonFiniteInput, TEXT("fraction"));
    }
    for (int32 StepIndex = 0; StepIndex < Steps; ++StepIndex)
    {
        FMatterResult StepResult = Step(Order);
        if (!StepResult.IsOk())
        {
            return StepResult;
        }
    }
    OutTemps = Temps;
    return FMatterResult::Ok();
}

uint64 FMatterNaiveInplaceChain::StateHash() const
{
    return MatterNativeHashTemps(Temps);
}

TArray<double> MatterNativeInitialChainTemps(int32 N, double Ambient, double HotT, int32 HotA, int32 HotB)
{
    TArray<double> Temps;
    Temps.Init(Ambient, FMath::Max(N, 0));
    if (HotA >= 0 && HotA < Temps.Num())
    {
        Temps[HotA] = HotT;
    }
    if (HotB >= 0 && HotB < Temps.Num())
    {
        Temps[HotB] = HotT;
    }
    return Temps;
}

void MatterNativeBuildFixtureOrders(TArray<TArray<int32>>& OutOrders)
{
    OutOrders.Reset();
    TArray<int32> Forward;
    TArray<int32> Reverse;
    for (int32 i = 0; i < 32; ++i)
    {
        Forward.Add(i);
    }
    for (int32 i = 31; i >= 0; --i)
    {
        Reverse.Add(i);
    }
    OutOrders.Add(Forward);
    OutOrders.Add(Reverse);

    static const int32 SeedOrders[5][32] = {
        { 26,17,11,10,28,1,5,4,7,16,9,19,30,13,22,0,21,29,6,12,20,23,14,15,3,31,2,24,25,27,18,8 },
        { 16,25,18,31,29,20,0,4,10,7,14,17,22,28,15,12,13,27,1,24,6,19,8,9,21,23,5,26,11,30,2,3 },
        { 9,24,14,10,28,1,5,3,22,21,13,12,23,16,27,6,7,29,8,25,0,26,2,30,20,31,19,11,4,17,18,15 },
        { 8,5,19,20,26,13,6,10,22,29,14,18,28,21,25,11,16,7,1,30,17,27,0,24,2,4,31,12,23,3,9,15 },
        { 4,12,24,2,28,10,18,27,21,9,19,8,6,17,13,15,29,3,5,1,7,14,0,31,20,30,26,22,25,11,23,16 }
    };
    for (int32 SeedIndex = 0; SeedIndex < 5; ++SeedIndex)
    {
        TArray<int32> Order;
        Order.Reserve(32);
        for (int32 k = 0; k < 32; ++k)
        {
            Order.Add(SeedOrders[SeedIndex][k]);
        }
        OutOrders.Add(Order);
    }
}
} // namespace MatterNative
