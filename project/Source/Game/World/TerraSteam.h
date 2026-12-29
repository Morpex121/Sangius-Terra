#pragma once
#include "Materials/Matter/MatterGasCore.h"
#include "AM/Convergence/ConservativeTransfer.h"
#include "World/TerraSystemsSave.h"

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

    bool Forecast(FString& Report) const { return Integrate(1.,Report,nullptr); }

    bool Integrate(double Dt,FString& Report,TArray<double>* Output,const FTerraBasinVapor* Grid=nullptr) const
    {
        using namespace MatterNative;
        Report.Reset();
        if(Sum==0.) return true;
        const double K=WeightedK/Sum;
        if(!FMath::IsFinite(K) || !(K>0.)) return false;
        static const FName Steam(TEXT("H2O_vapor"));
        TArray<FMatterGasVolume> Cells;
        const int32 Size=Grid?Grid->Moles.Num():Count;
        Cells.SetNum(Size);
        for(int32 I=0;I<Size;++I)
        {
            Cells[I].VolumeM3=8.;
            Cells[I].TemperatureK=K;
            Cells[I].Moles.Add(MatterNativeNamedAmount(Steam,Grid?Grid->Moles[I]:Mol[I]));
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
        TArray<FIntPoint> Joined;
        if(Size>Count)
        {
            // Visit each shared face once, from its lower coordinate.
            Joined.Reserve(3*Size);
            const auto Tile=[Grid](int32 I){return I?Grid->VaporTiles[I-1]:FIntVector::ZeroValue;};
            for(int32 I=0;I<Size/Count;++I)
            {
                for(const auto& Face:Faces) Joined.Emplace(I*Count+Face.X,I*Count+Face.Y);
                for(int32 J=0;J<Size/Count;++J)
                {
                    const auto Delta=Tile(J)-Tile(I);
                    if(Delta!=FIntVector(1,0,0) && Delta!=FIntVector(0,1,0) && Delta!=FIntVector(0,0,1)) continue;
                    for(int32 A=0;A<Side;++A)
                        for(int32 B=0;B<Side;++B)
                        {
                            const int32 Low=Delta.X?Node(0,A,B):Delta.Y?Node(A,0,B):Node(A,B,0);
                            const int32 Stride=Delta.X?1:Delta.Y?Side:Side*Side;
                            Joined.Emplace(I*Count+Low+(Side-1)*Stride,J*Count+Low);
                        }
                }
            }
        }
        FMatterGasChain Chain;
        if(!Chain.Configure({Steam},Cells,1./(MatterNativeGasConstant*K)).IsOk()) return false;
        const int32 Center=Node(2,2,2);
        const double Before=Chain.Pressure(Center);
        if(!(Dt>=0. && Dt<=60.)) return false;
        const int32 Blocks=Dt==0.?0:FMath::Max(1,FMath::CeilToInt(Dt/.25));
        for(int32 I=0;I<Blocks;++I)
        {
            int32 Steps=0;
            if(!Chain.StepEdges(Size>Count?Joined:Faces,Dt/Blocks,.25,Steps).IsOk()) return false;
        }
        if(!(FMath::Abs(Chain.TotalMoles(Steam)-Sum)<=FMath::Max(1.e-12,Sum*1.e-9))) return false;
        if(Output)
        {
            Output->SetNum(Size);
            for(int32 I=0;I<Size;++I) (*Output)[I]=Chain.Volumes[I].Moles[0].Amount;
            return true;
        }
        Report=FString::Printf(TEXT(" • пар рядом %.3g Па → %.3g Па (прогноз 1 с)"),Before,Chain.Pressure(Center));
        return true;
    }
};

inline bool Valid(const FTerraBasinVapor& S)
{
    if(S.CenterCm.ContainsNaN() || S.CenterCm.GetAbsMax()>1.e10) return false;
    if(S.Moles.IsEmpty()) return S.TemperatureK==0. && S.VaporTiles.IsEmpty();
    if(S.VaporTiles.Num()>3) return false;
    for(int32 I=0;I<S.VaporTiles.Num();++I)
    {
        const auto T=S.VaporTiles[I];
        if(T==FIntVector::ZeroValue || S.VaporTiles.Find(T)!=I ||
            (S.CenterCm+FVector(T)*1000.).GetAbsMax()>1.e10+500.) return false;
    }
    if(S.Moles.Num()!=FLocalCloud::Count*(1+S.VaporTiles.Num()) || !(S.TemperatureK>0. && S.TemperatureK<=1.e8)) return false;
    double Total=0.;
    for(double N:S.Moles)
    {
        if(!(N>=0.) || !FMath::IsFinite(N)) return false;
        Total+=N;
    }
    return Total>0. && FMath::IsFinite(Total*S.TemperatureK*10.);
}

inline bool ValidFields(const TMap<FName,FTerraBasinVapor>& Fields)
{
    if(Fields.Num()>2048) return false;
    for(const auto& Field:Fields)
        if(Field.Key.IsNone() || Field.Value.Moles.IsEmpty() || !Valid(Field.Value) ||
            !(Field.Value.PendingLocalS>=0. && Field.Value.PendingLocalS<=60.)) return false;
    return true;
}

inline FIntVector TileAt(const FVector& Delta)
{
    const auto Axis=[](double Cm){return FMath::FloorToInt((Cm+500.)/1000.);};
    return FIntVector(Axis(Delta.X),Axis(Delta.Y),Axis(Delta.Z));
}

inline int32 CellAt(const FVector& Delta)
{
    const auto Axis=[](double Cm){return FMath::Clamp(FMath::FloorToInt((Cm+500.)/200.),0,4);};
    return FLocalCloud::Node(Axis(Delta.X),Axis(Delta.Y),Axis(Delta.Z));
}

inline int32 FindTile(const FTerraBasinVapor& S,FIntVector T)
{
    if(T==FIntVector::ZeroValue) return 0;
    const int32 At=S.VaporTiles.Find(T);
    return At==INDEX_NONE?INDEX_NONE:At+1;
}

// At the per-source limit, coarsen the lightest satellite into the nearest
// retained boundary. Preserve moles and leave the first source grid fixed.
inline int32 AllocateTile(FTerraBasinVapor& S,FIntVector T)
{
    constexpr int32 N=FLocalCloud::Count;
    if(S.VaporTiles.Num()<3)
    {
        S.Moles.AddZeroed(N);
        return 1+S.VaporTiles.Add(T);
    }
    int32 Victim=1;
    double Least=0.;
    for(int32 I=1;I<=3;++I)
    {
        double Mass=0.;
        for(int32 J=0;J<N;++J) Mass+=S.Moles[I*N+J];
        if(I==1 || Mass<Least) { Victim=I; Least=Mass; }
    }
    const FVector Offset=FVector(S.VaporTiles[Victim-1])*1000.;
    FVector Relative=Offset;
    int32 Dest=0;
    for(int32 I=1;I<=3;++I)
    {
        if(I==Victim) continue;
        const FVector Delta=Offset-FVector(S.VaporTiles[I-1])*1000.;
        if(Delta.SizeSquared()<Relative.SizeSquared()) { Dest=I; Relative=Delta; }
    }
    S.Moles[Dest*N+CellAt(Relative)]+=Least;
    for(int32 J=0;J<N;++J) S.Moles[Victim*N+J]=0.;
    S.VaporTiles[Victim-1]=T;
    return Victim;
}

// Closed isothermal control volumes in world space.
// Positive phase change enters at the basin, condensation removes a fraction
// of every cell. Replaying a sample never injects its full mass twice.
inline bool Advance(FTerraBasinVapor& S,const FVector& CenterCm,double Kg,double K,double Dt)
{
    if(!Valid(S) || CenterCm.ContainsNaN() || CenterCm.GetAbsMax()>1.e10 || !(Kg>=0. && K>0. && Dt>=0. && Dt<=60.) ||
       !FMath::IsFinite(Kg+K)) return false;
    if(Kg==0.) { S=FTerraBasinVapor{}; return true; }
    const double NextMol=Kg/.01801528;
    double OldMol=0.;
    for(double N:S.Moles) OldMol+=N;
    FLocalCloud Local;
    const double Retained=OldMol>NextMol ? NextMol/OldMol : 1.;
    FTerraBasinVapor Next;
    Next.CenterCm=S.Moles.IsEmpty()?CenterCm:S.CenterCm;
    Next.VaporTiles=S.VaporTiles;
    Next.Moles=S.Moles;
    if(Next.Moles.IsEmpty()) Next.Moles.AddZeroed(FLocalCloud::Count);
    for(double& N:Next.Moles) N*=Retained;
    const double Added=NextMol-OldMol;
    if(Added>0.)
    {
        const FVector Delta=CenterCm-Next.CenterCm;
        const FIntVector T=TileAt(Delta);
        int32 Index=FindTile(Next,T);
        // Keep summation noise from allocating an entire distant grid.
        if(Index==INDEX_NONE && Added<=NextMol*1.e-12)
        {
            const double Scale=NextMol/OldMol;
            for(double& N:Next.Moles) N*=Scale;
        }
        else
        {
            if(Index==INDEX_NONE) Index=AllocateTile(Next,T);
            Next.Moles[Index*FLocalCloud::Count+CellAt(Delta-FVector(T)*1000.)]+=Added;
        }
    }
    Local.Sum=NextMol;
    Local.WeightedK=NextMol*K;
    Next.TemperatureK=K;
    FString Ignored;
    if(!Local.Integrate(Dt,Ignored,&Next.Moles,&Next) || !Valid(Next)) return false;
    S=MoveTemp(Next);
    return true;
}

inline double PressurePa(const FTerraBasinVapor& S,const FVector& PointCm)
{
    if(S.Moles.IsEmpty() || PointCm.ContainsNaN() || PointCm.GetAbsMax()>1.e10+1000.) return 0.;
    const FVector Offset=PointCm-S.CenterCm;
    const FIntVector T=TileAt(Offset);
    const int32 Tile=FindTile(S,T);
    if(Tile==INDEX_NONE) return 0.;
    const int32 I=Tile*FLocalCloud::Count+CellAt(Offset-FVector(T)*1000.);
    if(!S.Moles.IsValidIndex(I)) return 0.;
    return TerraTransfer::SteamPressure(S.Moles[I],S.TemperatureK,8.,MatterNative::MatterNativeGasConstant);
}
}
