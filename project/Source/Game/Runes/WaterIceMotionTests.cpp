#include "Misc/AutomationTest.h"
#include "Runes/WaterEnergyOracle.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace WaterEnergyOracle
{
static void Seed(WaterSph::FCore& C,FVector X,FVector V)
{
    C.AddLatticeGrain(X,V,2,WaterSph::ETier::LocalActive);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIceMotionBalance,"Game.Water.Energy.PhaseBalance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIceMotionBalance::RunTest(const FString&)
{
    constexpr double Tm=273.15f;
    for (int I=0;I<5;++I)
    {
        WaterSph::FCore C;
        WaterSph::FVolume V;
        V.MassKg=8;
        V.TemperatureK=Tm;
        C.SetVolume(V);
        if (I==0) Seed(C,FVector(0,0,20),FVector::ZeroVector);
        if (I==1) Seed(C,FVector(0,0,20),FVector(100,0,0));
        if (I==2)
        {
            C.SetBoundary(FBox(FVector(-100,-100,0),FVector(100,100,100)));
            Seed(C,FVector(0,0,2),FVector(100,0,-50));
            const FState Incident(C.GetParticles(),false);
            AddInfo(Incident.Row(TEXT("contact-in")));
            // Cross from exact contact by one representable coordinate.
            C.GetParticlesMutable()[0].Pos.Z=2.-1.e-12;
            TestEqual(TEXT("actual floor hit"),C.ResolveBoundary(),1);
            const FState Supported(C.GetParticles(),false);
            TestTrue(TEXT("only normal momentum and closing KE leave at wall"),
                FMath::Abs(Supported.P.Z-Incident.P.Z-.5*Incident.M)<1.e-9 &&
                FMath::Abs(Incident.K-Supported.K-.125*Incident.M)<1.e-9 &&
                Supported.P.X==Incident.P.X && Supported.U==Incident.U);
        }
        if (I==3 || I==4)
        {
            const FVector Offset=I==3?FVector(10,0,0):FVector(0,10,0);
            Seed(C,Offset,FVector(100,0,0));
            Seed(C,-Offset,FVector(-100,0,0));
        }
        const auto Original=C.GetParticles();
        const FState A(Original,false);
        if (I>=3) TestTrue(TEXT("relative motion"),A.P.IsZero() && A.K>0 && (I==3?A.L.IsZero():!A.L.IsZero()));
        const int32 Count=Original.Num();
        V.bFrozen=true;
        const int Cycles=I==4?4096:1;
        double MaxError=0;
        for (int J=0;J<Cycles;++J)
        {
            if (C.FreezeMovingPatch(V)!=Count) { AddError(TEXT("freeze failed")); return false; }
            C.EnforceCaps();
            const FState B(C.IceCells(),true);
            if (!A.SameMotion(B) || C.ParticleCount()!=0 || C.GetVolume().MassKg!=8.+A.M ||
                FMath::Abs(B.H-A.H+350016.*A.M)>1.e-6)
            { AddError(TEXT("ice balance")); return false; }
            if (C.ThawMovingPatch(Tm)!=Count) { AddError(TEXT("thaw failed")); return false; }
            const FState D(C.GetParticles(),false);
            if (!A.SameMotion(D) || !C.IceCells().IsEmpty() || C.GetVolume().MassKg!=8.)
            { AddError(TEXT("liquid balance")); return false; }
            for (int K=0;K<Count;++K)
            {
                const auto& X=C.GetParticles()[K];
                if (X.Id!=Original[K].Id || X.Pos!=Original[K].Pos || X.Vel!=Original[K].Vel)
                { AddError(TEXT("local parcel changed")); return false; }
            }
            MaxError=FMath::Max(MaxError,FMath::Abs(D.H+D.K+D.U-A.H-A.K-A.U));
            if (J==0)
            {
                AddInfo(FString::Printf(TEXT("ENERGY1 case=%d cycles=%d"),I,Cycles));
                AddInfo(A.Row(TEXT("in")));
                AddInfo(B.Row(TEXT("ice")));
                AddInfo(D.Row(TEXT("out")));
            }
        }
        AddInfo(FString::Printf(TEXT("ENERGY1 maxCycleError=%.12g J"),MaxError));
        TestTrue(TEXT("no cycle drift"),MaxError<1.e-6);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIceAdmission,"Game.Water.Energy.Admission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIceAdmission::RunTest(const FString&)
{
    WaterSph::FCore C;
    for (int I=0;I<C.HardParticleLimit;++I) Seed(C,FVector(2*I,0,0),FVector(0,100,0));
    const auto Before=C.HashState();
    auto V=C.GetVolume();
    V.bFrozen=true;
    V.MassKg=1;
    TestTrue(TEXT("preflight rejects second mass"),C.FreezeMovingPatch(V)<0 && Before==C.HashState() &&
        C.Ledger().IsEmpty() && C.IceCells().IsEmpty());
    V.MassKg=0;
    const auto* Storage=C.GetParticles().GetData();
    TestEqual(TEXT("freeze at capacity"),C.FreezeMovingPatch(V),C.HardParticleLimit);
    const auto Frozen=C.HashState();
    const int32 Entries=C.Ledger().Num();
    Seed(C,FVector::ZeroVector,FVector::ZeroVector);
    TestTrue(TEXT("refusal leaves paid ice intact"),C.IceCells().GetData()==Storage &&
        C.AdmissionRefusals()==1 && C.ThawMovingPatch(-1)<0 && C.HashState()==Frozen &&
        C.Ledger().Num()==Entries && C.ParticleCount()==0);
    TestTrue(TEXT("same allocation restored once"),C.ThawMovingPatch(293.15)==C.HardParticleLimit &&
        C.GetParticles().GetData()==Storage && C.GetVolume().MassKg==0 && C.ThawMovingPatch(293.15)<0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FIceResidual,"Game.Water.Energy.RestResidual",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FIceResidual::RunTest(const FString&)
{
    WaterSph::FCore C;
    C.Params.SleepFramesRequired=1;
    // A simultaneous patch may settle together. The same 512 cells cannot
    // repeatedly discard directed motion without exhausting the lifetime bound.
    WaterSph::FCore Batch;
    Batch.Params.SleepFramesRequired=1;
    double BatchLoss=0;
    for (int Round=0;Round<4;++Round)
    {
        if (Round==0)
            for (int I=0;I<512;++I) Seed(Batch,FVector(2*(I%32),2*(I/32),0),FVector::ZeroVector);
        else if (Batch.WakeFromVolume(FVector::ZeroVector,30,512)!=512) return false;
        for (auto& G:Batch.GetParticlesMutable())
        {
            G.Vel=FVector(.5,0,0);
            G.EnergyJ=.00005*G.MassKg*.25;
        }
        const FState Pre(Batch.GetParticles(),false);
        Batch.StepSleep(1.f/60.f);
        BatchLoss+=Pre.K-FState(Batch.GetParticles(),false).K;
        if (!Round) TestEqual(TEXT("whole first batch sleeps"),Batch.ParticleCount(),0);
        if (Batch.ParticleCount()>0) break;
    }
    AddInfo(FString::Printf(TEXT("ENERGY1 batchLoss=%.12g remaining=%d"),BatchLoss,Batch.ParticleCount()));
    TestTrue(TEXT("batch absolute bound"),BatchLoss<=512.e-6 && Batch.ParticleCount()>0);
    double Lost=0,AbsP=0;
    for (int I=0;I<64;++I)
    {
        if (!I) Seed(C,FVector::ZeroVector,FVector::ZeroVector);
        else if (!C.WakeFromVolume(FVector::ZeroVector,0,1)) return false;
        auto& G=C.GetParticlesMutable()[0];
        G.Vel=FVector(.5,0,0);
        G.EnergyJ=.00005*G.MassKg*.25;
        const FState Input(C.GetParticles(),false);
        C.StepSleep(1.f/60.f);
        if (C.ParticleCount()) break;
        Lost+=Input.K;
        AbsP+=Input.P.Size();
    }
    AddInfo(FString::Printf(TEXT("ENERGY1 REST loss=%.12g J sumAbsP=%.12g"),Lost,AbsP));
    TestTrue(TEXT("finite lifetime approximation"),Lost>0 && Lost<=1.e-6 && AbsP<=1.e-4 &&
        C.ParticleCount()==1 && C.GetParticles()[0].Vel.X==.5);
    return true;
}
}
#endif
