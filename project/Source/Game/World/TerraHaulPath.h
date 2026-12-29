#pragma once
#include "WMS/WmsDryPlan.h"

namespace TerraHaul
{
    // Geometry is immutable during a trip. Rebuild only the shortest suffix
    // from the saved worker position. No navigation mesh or resident region required.
    struct FLeg
    {
        FVector Next;
        double Distance;
    };
    struct FBarrier
    {
        FVector2D Center,Half;
        bool Round;
        bool Inside(FVector2D P) const
        {
            const auto D=P-Center;
            return Round?D.SizeSquared()<Half.X*Half.X:
                FMath::Abs(D.X)<Half.X && FMath::Abs(D.Y)<Half.Y;
        }
        bool Blocks(FVector2D A,FVector2D B) const
        {
            const auto V=B-A;
            // An existing trip or a pickup can be inside the margin.
            // Permit only a local approach or escape on the near side.
            if(Inside(A) || Inside(B))
            {
                if(Inside(A) && Inside(B)) return false;
                const auto P=Inside(A)?A:B;
                return FVector2D::DotProduct(P-Center,(Inside(A)?B:A)-P)<-1.e-6;
            }
            if(Round)
            {
                const double T=FMath::Clamp(FVector2D::DotProduct(Center-A,V)/FMath::Max(1.e-12,V.SizeSquared()),0.,1.);
                return Inside(A+T*V);
            }
            double Low=0.,High=1.;
            for(int32 Axis=0;Axis<2;++Axis)
            {
                const double D=Center[Axis]-A[Axis];
                if(FMath::Abs(V[Axis])<1.e-9)
                {
                    if(FMath::Abs(D)>=Half[Axis]) return false;
                    continue;
                }
                const double T=D/V[Axis],Span=Half[Axis]/FMath::Abs(V[Axis]);
                Low=FMath::Max(Low,T-Span);
                High=FMath::Min(High,T+Span);
            }
            return Low<High;
        }
    };

    inline FLeg Plan(const WmsDry::FLabRoute& Layout,FVector From,FVector To)
    {
        constexpr double Margin=45.;
        TArray<FBarrier,TInlineAllocator<4>> Walls;
        if(Layout.PoolRadiusCm>0.)
        {
            const double R=Layout.PoolRadiusCm+Margin;
            Walls.Add(FBarrier{Layout.PoolCm,FVector2D(R,R),true});
        }
        for(const auto& Land:Layout.Landforms)
            if(Land.RiseCm>0.) Walls.Add(FBarrier{Land.Center,Land.Size*.5+FVector2D(Margin,Margin),Land.Disc});
        TArray<FVector2D,TInlineAllocator<32>> Nodes;
        Nodes.Emplace(From.X,From.Y);
        Nodes.Emplace(To.X,To.Y);
        auto Clear=[&](int32 A,int32 B)
        {
            for(const auto& Wall:Walls) if(Wall.Blocks(Nodes[A],Nodes[B])) return false;
            return true;
        };
        if(Clear(0,1)) return {To,FVector::Dist(From,To)};
        for(const auto& Wall:Walls)
        {
            if(Wall.Round)
            {
                for(int32 I=0;I<8;++I)
                {
                    const double Angle=I*UE_DOUBLE_PI*.25;
                    Nodes.Add(Wall.Center+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*(Wall.Half.X*1.09));
                }
            }
            else for(double X:{-1.,1.}) for(double Y:{-1.,1.})
                Nodes.Add(Wall.Center+FVector2D(X*(Wall.Half.X+1.),Y*(Wall.Half.Y+1.)));
        }
        struct FCost { double D=MAX_dbl; int32 First=INDEX_NONE; bool Closed=false; };
        TArray<FCost,TInlineAllocator<32>> Cost;
        Cost.SetNum(Nodes.Num());
        Cost[0].D=0.;
        for(;;)
        {
            int32 Selected=INDEX_NONE;
            double Best=MAX_dbl;
            for(int32 K=0;K<Nodes.Num();++K)
                if(!Cost[K].Closed && Cost[K].D<Best){Selected=K;Best=Cost[K].D;}
            if(Selected==INDEX_NONE) return {From,MAX_dbl};
            if(Selected==1) break;
            Cost[Selected].Closed=true;
            for(int32 K=1;K<Nodes.Num();++K)
            {
                if(Cost[K].Closed) continue;
                const double D=Best+(Nodes[K]-Nodes[Selected]).Size();
                if(D>=Cost[K].D || !Clear(Selected,K)) continue;
                Cost[K].D=D;
                Cost[K].First=Selected==0?K:Cost[Selected].First;
            }
        }
        const auto Point=Nodes[Cost[1].First];
        const double Length=Cost[1].D;
        const double Z=FMath::Lerp(From.Z,To.Z,(Point-Nodes[0]).Size()/Length);
        return {FVector(Point,Z),FMath::Sqrt(Length*Length+FMath::Square(To.Z-From.Z))};
    }
}
