#include "Misc/AutomationTest.h"
#include "Runes/WaterSphCore.h"
#include <cmath>

#if WITH_DEV_AUTOMATION_TESTS
namespace WaterPressureForm
{
using WaterSph::FCore;
using WaterSph::FParticle;
constexpr float Dt=1.f/240.f;
static void Put(FCore& C,FVector X,float R)
{
    C.AddLatticeGrain(X,FVector::ZeroVector,R,WaterSph::ETier::LocalActive);
}
static FCore Pair(float R=8,float P=700,double Distance=3.)
{
    FCore C;
    Put(C,FVector(-1,11,7),2);
    Put(C,FVector(-1+Distance,11,7),R);
    auto& X=C.GetParticlesMutable();
    X[0].DensityKgM3=1050;
    X[1].DensityKgM3=970;
    X[0].PressurePa=P;
    X[1].PressurePa=P*.5f;
    return C;
}
// Independent double-precision SI derivative of 315/(64 pi h^3)*(1-q^2)^3.
static FVector ForceSI(const FParticle& A,const FParticle& B,double Hcm)
{
    const FVector R=(A.Pos-B.Pos)*.01;
    const double H=Hcm*.01;
    const double Q2=R.SizeSquared()/(H*H);
    if (Q2>=1. || R.Size()<=1.e-6) return FVector::ZeroVector;
    const double Factor=945./(32.*3.14159265358979323846)*FMath::Square(1.-Q2)/std::pow(H,5.);
    return R*(Factor*double(A.MassKg)*B.MassKg*(double(A.PressurePa)+B.PressurePa)/
        (double(A.DensityKgM3)*B.DensityKgM3));
}
static bool Check(FAutomationTestBase& T,FCore C,const TCHAR* Label,bool Visc=false)
{
    C.Params.GravityCmS2=0;
    if (!Visc) C.Params.Viscosity=0;
    C.Probe.Capture=true;
    const auto X=C.GetParticles();
    C.StepForces(Dt);
    FVector Net=FVector::ZeroVector,Torque=Net,DP=Net,DL=Net,Old=Net;
    double Scale=0,Lever=0,Error=0,InP=0,InL=0;
    for (int I=0;I<X.Num();++I)
    {
        const auto& A=X[I];
        const auto& Z=C.GetParticles()[I];
        const FVector F=C.Probe.Accel[I]*(.01*A.MassKg);
        const FVector Radius=A.Pos*.01;
        const FVector Pin=A.Vel*(.01*A.MassKg),Pout=Z.Vel*(.01*Z.MassKg);
        Net+=F; Torque+=FVector::CrossProduct(Radius,F);
        DP+=Pout-Pin;
        DL+=FVector::CrossProduct(Z.Pos*.01,Pout)-FVector::CrossProduct(Radius,Pin);
        Scale+=F.Size(); Lever+=Radius.Size()*F.Size();
        InP+=Pin.Size(); InL+=Radius.Size()*Pin.Size();
        if (Visc) continue;
        FVector Expected=FVector::ZeroVector;
        for (int J=0;J<X.Num();++J)
        {
            if (J==I) continue;
            const auto& B=X[J];
            Expected+=ForceSI(A,B,2.*FMath::Max(A.RadiusCm,B.RadiusCm));
            Old+=ForceSI(A,B,2.*A.RadiusCm)*1.e-8;
        }
        Error+=(F-Expected).Size();
    }
    T.AddInfo(FString::Printf(TEXT("FORM %s n=%d sumAbsN=%.12g netN=%.12g legacyN=%.12g torqueNm=%.12g dP=%.12g dL=%.12g errN=%.12g"),
        Label,X.Num(),Scale,Net.Size(),Old.Size(),Torque.Size(),DP.Size(),DL.Size(),Error));
    // Double accumulation bound and independent float kernel agreement.
    bool Ok=T.TestTrue(TEXT("internal resultant"),Net.Size()<=1.e-12*Scale);
    Ok&=T.TestTrue(TEXT("integrated momentum"),DP.Size()<=1.e-12*(InP+Dt*Scale));
    if (!Visc)
    {
        Ok&=T.TestTrue(TEXT("central torque and angular momentum"),Torque.Size()<=1.e-12*Lever && DL.Size()<=1.e-12*(InL+Dt*Lever));
        Ok&=T.TestTrue(TEXT("force agrees with independent SI oracle"),Error<=5.e-6*Scale);
    }
    return Ok;
}
#define PRESSURE_FORM_TEST(Name) IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPressureForm##Name,"Game.Water.PressureForm." #Name,EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter) bool FPressureForm##Name::RunTest(const FString&)

PRESSURE_FORM_TEST(PairForceAntisymmetry)
{
    for (float P:{700.f,-700.f,0.f})
    {
        auto C=Pair(8,P);
        Check(*this,C,P>0?TEXT("positive"):P<0?TEXT("negative"):TEXT("zero"));
        C.Params.GravityCmS2=0;
        C.StepForces(Dt);
        const double V=C.GetParticles()[0].Vel.X;
        TestTrue(TEXT("repulsion, attraction or exact zero"),P==0?V==0:V*P<0);
    }
    return true;
}
PRESSURE_FORM_TEST(EqualRadiusCompatibility)
{
    auto C=Pair(2);
    Check(*this,C,TEXT("equalR-differentRhoP"));
    auto& X=C.GetParticlesMutable();
    X[1].MassKg=.03125f;
    Check(*this,C,TEXT("equalR-differentM"));
    return true;
}
PRESSURE_FORM_TEST(MixedRadiusMomentum)
{
    auto C=Pair();
    auto& X=C.GetParticlesMutable();
    X[0].Vel.X=5; X[1].Vel.X=-5;
    Check(*this,C,TEXT("counter-pressure"));
    X[0].PressurePa=X[1].PressurePa=0;
    Check(*this,C,TEXT("counter-viscosity"),true);
    return true;
}
PRESSURE_FORM_TEST(OrbitalAngularMomentum)
{
    auto C=Pair(8,1500,6);
    C.GetParticlesMutable()[1].Pos+=FVector(0,2,3);
    return Check(*this,C,TEXT("oblique"));
}
PRESSURE_FORM_TEST(PostMergeMomentum)
{
    FCore C;
    for (int I=0;I<3;++I) Put(C,FVector(2*I,10,5),2);
    if (C.MergePair(0,1)<0) return false;
    C.ComputeDensityPressure();
    return Check(*this,C,TEXT("merged"));
}
PRESSURE_FORM_TEST(PostSplitMomentum)
{
    auto C=Pair(4);
    if (C.SplitGrain(1,42)<0) return false;
    C.ComputeDensityPressure();
    return Check(*this,C,TEXT("split"));
}
static FCore Patch(int N)
{
    FCore C;
    for (int I=0;I<N;++I)
        Put(C,FVector(3*(I%8),3*((I/8)%8),3*(I/64)),I%5?2.f:3.f);
    C.ComputeDensityPressure();
    return C;
}
PRESSURE_FORM_TEST(IsolatedPatchMomentum)
{
    return Check(*this,Patch(64),TEXT("patch"));
}
PRESSURE_FORM_TEST(PressureUnitsDiagnostic)
{
    auto C=Pair(2,700,2);
    C.Params.GravityCmS2=0; C.Probe.Capture=true;
    const auto& X=C.GetParticles();
    const double Ref=ForceSI(X[0],X[1],4.).Size()/X[0].MassKg;
    C.StepForces(Dt);
    const double Actual=.01*C.Probe.Accel[0].Size();
    AddInfo(FString::Printf(TEXT("FORM D2 actualMS2=%.12g referenceMS2=%.12g ratio=%.12g"),Actual,Ref,Actual/Ref));
    return TestTrue(TEXT("production acceleration in SI"),FMath::Abs(Actual/Ref-1.)<1.e-6);
}
PRESSURE_FORM_TEST(MixedResolutionContinuity)
{
    auto C=Pair();
    const auto& X=C.GetParticles();
    const double Small=ForceSI(X[0],X[1],4.).Size();
    const double Max=ForceSI(X[0],X[1],16.).Size();
    const double Mean=ForceSI(X[0],X[1],10.).Size();
    AddInfo(FString::Printf(TEXT("FORM alternatives SI N small=%.12g max=%.12g mean=%.12g avgGrad=%.12g"),Small,Max,Mean,.5*(Small+Max)));
    double Last=0;
    for (float R:{std::nextafter(2.f,0.f),2.f,std::nextafter(2.f,3.f)})
    {
        auto A=Pair(R);
        A.Params.GravityCmS2=0; A.Probe.Capture=true;
        A.StepForces(Dt);
        const double F=A.Probe.Accel[0].Size()*A.GetParticles()[0].MassKg;
        TestTrue(TEXT("continuous at support crossover"),F>0 && (!Last || FMath::Abs(F-Last)<5.e-6*Last));
        Last=F;
    }
    return true;
}
PRESSURE_FORM_TEST(NeighborCoverage)
{
    for (double D:{3.,4.,5.,15.,double(std::nextafter(16.f,0.f)),std::nextafter(16.,0.),16.,17.})
    {
        FCore G=Pair(8,700,D);
        G.Probe.Count=G.Probe.Trace=G.Probe.Capture=true;
        FCore B=G; B.Probe.Brute=true;
        G.StepForces(Dt); B.StepForces(Dt);
        const bool Hit=float(D)<16.f;
        TestTrue(TEXT("both directions use union"),G.Probe.Pairs[1].Num()==(Hit?2:0) &&
            G.Probe.Pairs[1]==B.Probe.Pairs[1]);
        TestTrue(TEXT("support and grid parity"),(G.Probe.Accel[0].X!=0.)==Hit &&
            (G.Probe.Accel[1].X!=0.)==Hit && !FMemory::Memcmp(G.Probe.Accel.GetData(),B.Probe.Accel.GetData(),2*sizeof(FVector)));
    }
    return true;
}
PRESSURE_FORM_TEST(DeterministicReplay)
{
    auto C=Patch(64);
    C.Params.GravityCmS2=0;
    auto Replay=C;
    for (int I=0;I<60;++I)
    {
        C.Step(Dt,I); Replay.Step(Dt,I);
        if (!TestEqual(TEXT("same schedule"),C.HashState(),Replay.HashState())) return false;
    }
    return true;
}
PRESSURE_FORM_TEST(FrameCost)
{
    for (int N:{128,512})
    {
        const auto Base=Patch(N);
        TArray<double> Time,Pressure;
        for (int I=0;I<24;++I)
        {
            FCore C=Base;
            C.Probe.Timed=true;
            const double T=FPlatformTime::Seconds();
            C.StepForces(Dt);
            const double Total=FPlatformTime::Seconds()-T;
            if (I>=3)
            {
                Time.Add(Total*1.e6);
                Pressure.Add(C.Probe.Pressure*1.e6);
            }
        }
        Time.Sort(); Pressure.Sort();
        AddInfo(FString::Printf(TEXT("FORM cost N=%d n=21 forceUs=%.2f/%.2f/%.2f pressureUs=%.2f/%.2f/%.2f"),
            N,Time[10],Time[19],Time[20],Pressure[10],Pressure[19],Pressure[20]));
    }
    return true;
}
#undef PRESSURE_FORM_TEST
}
#endif
