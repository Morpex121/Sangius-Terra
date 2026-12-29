#pragma once
#include "Runes/WaterSphCore.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace WaterBudgetFixture
{
using WaterSph::FCore;
using WaterSph::FParticle;

// Four cells of an ordinary 2 cm lattice. All six distances are inside
// support, independent of input order, grid origin or choice of matching.
inline FVector Centre(int32 Island)
{
    return FVector(-173.25+23*(Island%16), -89.5+23*(Island/16), 50);
}

inline void Seed(FAutomationTestBase& Test,FCore& Core,int32 Islands)
{
    for (int32 I=0;I<Islands;++I)
    {
        for (int32 K=0;K<4;++K)
        {
            const int32 Corner=(K+I)%4;
            const FVector Offset((Corner&1)?1:-1,(Corner&2)?1:-1,0);
            Core.AddLatticeGrain(Centre(I)+Offset,FVector::ZeroVector,2,WaterSph::ETier::LocalActive);
        }
    }
    const auto& P=Core.GetParticles();
    if (!Test.TestEqual(TEXT("four cells per island"),P.Num(),4*Islands)) return;
    bool Valid=!Core.GetVolume().bFrozen && Core.GetVolume().DensityKgM3==1000;
    for (int32 I=0;I<P.Num();++I)
    {
        const auto& A=P[I];
        Valid &= A.MassKg==.008f && A.RadiusCm==2 && A.Vel.IsZero() && A.TemperatureK==WaterSph::WaterRefTemperatureK;
        for (int32 J=0;J<I;++J)
        {
            const double D=FVector::Distance(A.Pos,P[J].Pos);
            Valid &= I/4==J/4 ? D>=2 && D<4 : D>20;
        }
    }
    Test.TestTrue(TEXT("independent contact and separation oracle"),Valid);
}

inline void CheckIslands(FAutomationTestBase& Test,const FCore& Core,int32 Islands,double Rest)
{
    Test.TestTrue(TEXT("target reached"),Core.CapsRespected() && Core.ParticleCount()==Islands &&
        !Core.LastCoarsen().Unresolved() && !Core.LastCoarsen().bExhausted);
    Test.TestEqual(TEXT("no REST transfer"),Core.GetVolume().MassKg,Rest);
    Test.TestEqual(TEXT("three merges per island"),Core.GetVfxStats().CoarsenFines,3*Islands);
    for (int32 I=0;I<Islands;++I)
    {
        const auto* P=Core.GetParticles().FindByPredicate([I](const FParticle& A){return A.Pos.Equals(Centre(I),1.e-6);});
        Test.TestTrue(TEXT("local centre, mass, cell volume, velocity and temperature"),
            P && FMath::Abs(P->MassKg-.032)<=.032e-6 && FMath::Abs(FMath::Cube(double(P->RadiusCm))-32.)<=32.e-6 &&
            P->Vel.IsZero() && P->TemperatureK==WaterSph::WaterRefTemperatureK);
    }
}

inline void CheckSparse(FAutomationTestBase& Test,FCore& Core,const FCore& Before)
{
    const auto& P=Before.GetParticles();
    bool Separated=true;
    for (int32 I=0;I<P.Num();++I)
        for (int32 J=0;J<I;++J)
            Separated &= FVector::Distance(P[I].Pos,P[J].Pos)>=2.*FMath::Max(P[I].RadiusCm,P[J].RadiusCm);
    Test.TestTrue(TEXT("outside both kernels"),Separated);
    for (int32 R=0;R<4;++R)
    {
        const auto& S=Core.LastCoarsen();
        Test.TestTrue(TEXT("complete refusal in one bounded pass"),S.Unresolved() && !S.bExhausted &&
            S.Passes==1 && S.Visits<=32768 && S.Merges==0 && !Core.CapsRespected());
        if (R<3) Core.EnforceCaps();
    }
    Test.TestTrue(TEXT("no REST, ledger or VFX change"),Core.GetVolume().MassKg==Before.GetVolume().MassKg &&
        Core.Ledger().Num()==Before.Ledger().Num() && Core.GetVfxStats().CoarsenFines==Before.GetVfxStats().CoarsenFines);
    if (!Test.TestEqual(TEXT("no deletion"),Core.ParticleCount(),P.Num())) return;
    Test.TestTrue(TEXT("hard ceiling"),Core.ParticleCount()<=FCore::HardParticleLimit);
    for (int32 I=0;I<P.Num();++I)
    {
        const auto& A=Core.GetParticles()[I];
        // Same m and rho imply identical material volume, even for the old
        // off-lattice ring where radius cubed differs from m/rho.
        Test.TestTrue(TEXT("exact identity, position, mass, volume and thermal state"),
            A.Id==P[I].Id && A.Pos==P[I].Pos && A.MassKg==P[I].MassKg && A.RadiusCm==P[I].RadiusCm &&
            A.TemperatureK==P[I].TemperatureK && A.Vel==P[I].Vel &&
            Core.GetVolume().DensityKgM3==Before.GetVolume().DensityKgM3);
    }
}
}
#endif
