#include "Misc/AutomationTest.h"
#include "Runes/WaterSphCore.h"
#include <cmath>

#if WITH_DEV_AUTOMATION_TESTS
namespace WaterSI
{
using WaterSph::FCore;
using WaterSph::FParticle;
using FCells=TArray<FParticle>;

// Equal material volume on each side of X=0. Only the sampling changes.
static FCore Block(int Left,int Right,double Spacing)
{
    FCore C;
    C.Params.GravityCmS2=0;
    C.Params.Viscosity=0;
    for (int Sign:{-1,1})
    {
        const int D=Sign<0?Left:Right;
        for (int I=0;I<8/D;++I)
        for (int J=0;J<16/D;++J)
        for (int K=0;K<16/D;++K)
            C.AddLatticeGrain(FVector(Sign*(I+.5)*D,(J+.5)*D-8,(K+.5)*D-8)*Spacing,
                FVector::ZeroVector,float(D),WaterSph::ETier::LocalActive);
    }
    return C;
}

struct FBalance
{
    double M=0,K=0,U=0,G=0,H=0,LeftP=0,Radius=0,Vmax=0,Lo=1.e30,Hi=0,Pmin=1.e30,Pmax=-1.e30;
    FVector P=FVector::ZeroVector,L=P;
    FBalance(const FCore& C,const FCells& Initial)
    {
        int I=0;
        for (const auto& X:C.GetParticles())
        {
            const double Mj=X.MassKg,S=X.DensityKgM3/1000.;
            const FVector R=X.Pos*.01,V=X.Vel*.01;
            M+=Mj; P+=Mj*V; L+=FVector::CrossProduct(R,Mj*V);
            K+=.5*Mj*V.SizeSquared();
            U+=Mj*2.*((std::pow(S,6.)-1.)/6.+1./S-1.);
            G+=Mj*C.Params.GravityCmS2*.01*R.Z;
            H+=Mj*4217.*(X.TemperatureK-290.);
            Radius+=Mj*R.SizeSquared();
            Vmax=FMath::Max(Vmax,V.Size());
            Lo=FMath::Min(Lo,double(X.DensityKgM3)); Hi=FMath::Max(Hi,double(X.DensityKgM3));
            Pmin=FMath::Min(Pmin,double(X.PressurePa)); Pmax=FMath::Max(Pmax,double(X.PressurePa));
            if (Initial[I++].Pos.X<0) LeftP+=Mj*V.X;
        }
        if (M>0) Radius=std::sqrt(Radius/M);
    }
};

struct FCflCheck
{
    double DtMax=0,DtMin=1.e30,Ac=0,Adv=0,Nu=0,Acc=0,Amax=0,Interface=0,Vmax=0,PeakRho=0;
    int N=0;
    void Sample(double Dt,const FCells& X,const TArray<FVector>& A,double Viscosity)
    {
        ++N;
        DtMax=FMath::Max(DtMax,Dt); DtMin=FMath::Min(DtMin,Dt);
        double H=1.e20,Speed=0,Accel=0,Sound=0;
        for (int I=0;I<X.Num();++I)
        {
            const auto& G=X[I];
            H=FMath::Min(H,.02*G.RadiusCm);
            Sound=FMath::Max(Sound,std::sqrt(14.)*std::pow(G.DensityKgM3/1000.,3.));
            Speed=FMath::Max(Speed,G.Vel.Size()*.01);
            Accel=FMath::Max(Accel,A[I].Size()*.01);
            PeakRho=FMath::Max(PeakRho,double(G.DensityKgM3));
            if (N==1 && G.Pos.GetAbsMax()<=2.01)
                Interface=FMath::Max(Interface,A[I].Size()*.01);
        }
        Amax=FMath::Max(Amax,Accel); Vmax=FMath::Max(Vmax,Speed);
        Ac=FMath::Max(Ac,Dt*Sound/(.4*H));
        Adv=FMath::Max(Adv,Dt*Speed/(.4*H));
        Nu=FMath::Max(Nu,Dt*Viscosity/(1000.*.125*H*H));
        Acc=FMath::Max(Acc,Dt*std::sqrt(Accel/(.25*H)));
    }
};

// Instantaneous work defect at fixed positions, independent of integration dt.
// Differentiate rho_i=sum m_j W_ij(h_j) along measured velocities in SI.
static double Power(FCore C)
{
    C.Probe.Observe=nullptr;
    C.Probe.Capture=true;
    C.StepForces(0.f);
    double Rate=0;
    const auto& X=C.GetParticles();
    for (int I=0;I<X.Num();++I)
    {
        const auto& A=X[I];
        double Drho=0;
        for (const auto& B:X)
        {
            const double H=.02*B.RadiusCm;
            const FVector R=(A.Pos-B.Pos)*.01;
            const double Q=R.SizeSquared()/(H*H);
            if (Q>=1.) continue;
            const double Grad=-945./(32.*3.14159265358979323846)*FMath::Square(1.-Q)/std::pow(H,5.);
            Drho+=B.MassKg*Grad*FVector::DotProduct(R,(A.Vel-B.Vel)*.01);
        }
        Rate+=A.MassKg*(FVector::DotProduct(A.Vel,C.Probe.Accel[I])*1.e-4+
            A.PressurePa*Drho/FMath::Square(double(A.DensityKgM3)));
    }
    return Rate;
}

static void Run(FAutomationTestBase& T,const TCHAR* Label,FCore C,int Steps,float Dt)
{
    FCflCheck Check;
    C.Probe.Observe=[&](float D,const FCells& X,const TArray<FVector>& A){Check.Sample(D,X,A,C.Params.Viscosity);};
    C.ComputeDensityPressure();
    const auto X=C.GetParticles();
    const FBalance B(C,X);
    for (int I=0;I<Steps;++I) C.Step(Dt,I);
    C.ComputeDensityPressure();
    const FBalance E(C,X);
    const double Drift=E.K+E.U+E.G-B.K-B.U-B.G;
    if (C.HasBoundary())
    {
        int Fast=0,Waiting=0;
        for (const auto& G:C.GetParticles())
        {
            if (G.Vel.Size()>=C.Params.MicroSpeedCmS) ++Fast;
            else if (G.LowEnergyFrames<C.Params.SleepFramesRequired) ++Waiting;
        }
        const double RestH=C.GetVolume().MassKg*4217.*(C.GetVolume().TemperatureK-290.);
        T.AddInfo(FString::Printf(TEXT("SI1 boundary %s fast=%d waiting=%d finalV=%.9g restKg=%.10g totalHeatDelta=%.9g"),
            Label,Fast,Waiting,E.Vmax,C.GetVolume().MassKg,E.H+RestH-B.H));
    }
    const bool Isolated=!C.HasBoundary() && C.Params.GravityCmS2==0 && C.Params.Viscosity==0;
    T.AddInfo(FString::Printf(TEXT("SI1 %s n=%d/%d steps=%d sub=%d dt=%.9g..%.9g rho=%.7g..%.7g peak=%.7g Pa=%.7g..%.7g a=%.8g interface=%.8g v=%.8g dP=%.6g dL=%.6g K=%.10g->%.10g Uc=%.10g->%.10g dG=%.8g active_dH=%.6g residual=%.10g watts=%.9g rms=%.8g->%.8g leftDP=%.8g CFL=%.5g/%.5g/%.5g/%.5g"),
        Label,X.Num(),C.ParticleCount(),Steps,Check.N,Check.DtMin,Check.DtMax,E.Lo,E.Hi,Check.PeakRho,E.Pmin,E.Pmax,
        Check.Amax,Check.Interface,FMath::Max(Check.Vmax,E.Vmax),(E.P-B.P).Size(),(E.L-B.L).Size(),B.K,E.K,B.U,E.U,E.G-B.G,E.H-B.H,
        Drift,Isolated?Power(C):0.,B.Radius,E.Radius,E.LeftP-B.LeftP,Check.Ac,Check.Adv,Check.Acc,Check.Nu));
    T.TestTrue(TEXT("finite and mass closure"),FMath::IsFinite(Drift) && FMath::Abs(E.M+C.GetVolume().MassKg-B.M)<1.e-6);
    if (Isolated && X.Num()==C.ParticleCount())
        T.TestTrue(TEXT("pressure-only P and L"),(E.P-B.P).Size()<1.e-9 && (E.L-B.L).Size()<1.e-9);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSiScenarios,"Game.Water.PressureSI.Scenarios",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSiScenarios::RunTest(const FString&)
{
    auto Fine=Block(2,2,1.);
    Run(*this,TEXT("B-lattice"),Fine,1,.00025f);
    Run(*this,TEXT("C-compress"),Block(2,2,.9),1,.00025f);
    for (int N:{4,16,64})
    {
        Run(*this,TEXT("D-fine"),Block(2,2,.9),N,.004f/N);
        Run(*this,TEXT("D-coarse"),Block(4,4,.9),N,.004f/N);
        Run(*this,TEXT("E-mixed"),Block(2,4,.9),N,.004f/N);
    }
    Run(*this,TEXT("E-rest"),Block(2,4,1.),1,.00025f);
    Run(*this,TEXT("E-world"),Block(2,4,1.),1,1.f/60.f);
    auto Changed=Block(4,4,1.);
    auto Snapshot=[&](const TCHAR* Name)
    {
        Changed.ComputeDensityPressure();
        const FBalance A(Changed,Changed.GetParticles());
        AddInfo(FString::Printf(TEXT("SI1 topology %s m=%.12g K=%.9g Uc=%.10g"),Name,A.M,A.K,A.U));
    };
    Snapshot(TEXT("original"));
    if (Changed.MergePair(0,1)<0) return false;
    Snapshot(TEXT("merged"));
    Run(*this,TEXT("F-merge"),Changed,4,.00025f);
    if (Changed.SplitGrain(0,13)<0) return false;
    Snapshot(TEXT("split"));
    Run(*this,TEXT("G-split"),Changed,4,.00025f);
    for (auto& G:Fine.GetParticlesMutable()) G.Vel.X=G.Pos.X<0?50:-50;
    Run(*this,TEXT("H-counter"),Fine,16,.00025f);
    FCore Pair;
    Pair.Params.GravityCmS2=0; Pair.Params.Viscosity=0;
    for (int Sign:{-1,1}) Pair.AddLatticeGrain(FVector(Sign*1.5,0,0),FVector::ZeroVector,2,WaterSph::ETier::LocalActive);
    Run(*this,TEXT("I-tension"),Pair,40,.0001f);
    Run(*this,TEXT("J-surface"),Block(2,2,1.),16,.00025f);
    FCore Wall;
    Wall.SetBoundary(FBox(FVector(-40,-40,0),FVector(40,40,50)));
    Wall.AddLatticeGrain(FVector(0,0,2.1),FVector(0,0,-200),2,WaterSph::ETier::LocalActive);
    Run(*this,TEXT("K-contact"),Wall,1,.001f);
    auto Column=Block(4,4,1.);
    Column.SetBoundary(FBox(FVector(-8,-8,-8),FVector(8,8,24)));
    Column.Params.GravityCmS2=980;
    Column.Params.Viscosity=.018f;
    Run(*this,TEXT("L-column"),Column,120,1.f/60.f);
    return true;
}
}
#endif
