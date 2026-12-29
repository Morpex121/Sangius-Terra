#pragma once
#include "Runes/WaterSphCore.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace WaterEnergyOracle
{
struct FState
{
    double M=0,K=0,U=0,H=0;
    FVector P=FVector::ZeroVector,L=FVector::ZeroVector;
    FState(const TArray<WaterSph::FParticle>& Cells,bool Ice,double Tm=273.15f,
        double Cs=2090.,double Cl=4217.,double Fusion=350016.)
    {
        for (const auto& G:Cells)
        {
            const FVector R=G.Pos*.01,V=G.Vel*.01;
            M+=G.MassKg;
            P+=V*G.MassKg;
            L+=FVector::CrossProduct(R,V*G.MassKg);
            K+=.5*G.MassKg*V.SizeSquared();
            U+=9.8*G.MassKg*R.Z;
            H+=G.MassKg*(Ice?Cs*(G.TemperatureK-Tm):Fusion+Cl*(G.TemperatureK-Tm));
        }
    }
    bool SameMotion(const FState& B) const
    {
        return FMath::Abs(M-B.M)<1.e-9 && P.Equals(B.P,1.e-9) && L.Equals(B.L,1.e-9)
            && FMath::Abs(K-B.K)<1.e-9 && FMath::Abs(U-B.U)<1.e-9;
    }
    FString Row(const TCHAR* Label) const
    {
        return FString::Printf(TEXT("ENERGY1 %s M=%.10f P=(%.10f,%.10f,%.10f) L=(%.10f,%.10f,%.10f) K=%.10f U=%.10f H=%.10f"),
            Label,M,P.X,P.Y,P.Z,L.X,L.Y,L.Z,K,U,H);
    }
};
}
#endif
