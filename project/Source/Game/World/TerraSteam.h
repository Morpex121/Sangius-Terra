#pragma once
#include "Materials/Matter/MatterGasCore.h"

// Derived local forecast. No second water inventory and no feedback into phase state.
// Fixed 2 m grid, independent of SAR levels. The outer ring is a closed boundary.
namespace TerraSteam
{
struct FLocalCloud
{
    static constexpr int32 Side=5;
    static constexpr int32 Count=Side*Side*Side;
    double Mol[Count]={};
    double Sum=0.,WeightedK=0.;
    static int32 Node(int32 X,int32 Y,int32 Z) { return X+Side*(Y+Side*Z); }

    void Add(const FVector& DeltaCm,double Kg,double K)
    {
        if(!(Kg>0. && K>0.) || !FMath::IsFinite(Kg+K) || DeltaCm.ContainsNaN() ||
            DeltaCm.GetAbsMax()>=500.) return;
        const auto Grid=[](double Cm){return FMath::Clamp(FMath::FloorToInt((Cm+500.)/200.),0,Side-1);};
        const double N=Kg/.01801528;
        Mol[Node(Grid(DeltaCm.X),Grid(DeltaCm.Y),Grid(DeltaCm.Z))]+=N;
        Sum+=N;
        WeightedK+=N*K;
    }

    bool Forecast(FString& Report) const
    {
        using namespace MatterNative;
        Report.Reset();
        if(Sum==0.) return true;
        const double K=WeightedK/Sum;
        if(!FMath::IsFinite(K) || !(K>0.)) return false;
        static const FName Steam(TEXT("H2O_vapor"));
        TArray<FMatterGasVolume> Cells;
        Cells.SetNum(Count);
        for(int32 I=0;I<Count;++I)
        {
            Cells[I].VolumeM3=8.;
            Cells[I].TemperatureK=K;
            Cells[I].Moles.Add(MatterNativeNamedAmount(Steam,Mol[I]));
        }
        static const TArray<FIntPoint> Faces=[]()
        {
            TArray<FIntPoint> Result;
            Result.Reserve(300);
            for(int32 Z=0;Z<Side;++Z)
                for(int32 Y=0;Y<Side;++Y)
                    for(int32 X=0;X<Side;++X)
                    {
                        const int32 I=Node(X,Y,Z);
                        if(X+1<Side) Result.Emplace(I,I+1);
                        if(Y+1<Side) Result.Emplace(I,I+Side);
                        if(Z+1<Side) Result.Emplace(I,I+Side*Side);
                    }
            return Result;
        }();
        // Illustrative mixing diffusivity 0.5 m²/s. Conductance = D A / (L R T).
        FMatterGasChain Chain;
        if(!Chain.Configure({Steam},Cells,1./(MatterNativeGasConstant*K)).IsOk()) return false;
        const int32 Center=Node(2,2,2);
        const double Before=Chain.Pressure(Center);
        for(int32 I=0;I<4;++I)
        {
            int32 Steps=0;
            if(!Chain.StepEdges(Faces,.25,.25,Steps).IsOk()) return false;
        }
        if(!(FMath::Abs(Chain.TotalMoles(Steam)-Sum)<=FMath::Max(1.e-12,Sum*1.e-9))) return false;
        Report=FString::Printf(TEXT(" • пар рядом %.3g Па → %.3g Па (прогноз 1 с)"),Before,Chain.Pressure(Center));
        return true;
    }
};
}
