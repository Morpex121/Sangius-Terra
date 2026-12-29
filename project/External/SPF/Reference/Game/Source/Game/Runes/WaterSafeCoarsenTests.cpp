#include "Runes/WaterSphCore.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace WaterSph
{
static void Am03Seed(FCore& C, double X, double Speed=0, float Dx=2)
{
    C.AddLatticeGrain(FVector(X,0,0), FVector(Speed,0,0), Dx, ETier::LocalActive);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03Contract, "Game.Water.SafeCoarsen.Contracts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03Contract::RunTest(const FString&)
{
    auto Check = [&](const TCHAR* Name, FCore& C, int32 Target, int32 Expected)
    {
        C.Params.ActiveCapLocal = Target;
        FCore Replay = C;
        const double Rest = C.GetVolume().MassKg;
        auto Totals = [](const FCore& State)
        {
            FVector4 V(0,0,0,0);
            for (const FParticle& P : State.GetParticles())
            {
                V.X += P.MassKg;
                V.Y += FMath::Cube(double(P.RadiusCm));
                V.Z += P.MassKg * P.Vel.X;
                V.W += 0.00005 * P.MassKg * P.Vel.SizeSquared();
            }
            return V;
        };
        const FVector4 Before = Totals(C);
        const uint64 Initial = C.HashState();
        C.EnforceCaps();
        Replay.EnforceCaps();
        const auto& S = C.LastCoarsen();
        AddInfo(FString::Printf(TEXT("AM03A %s %d->%d target=%d d=%lld merges=%d reject=%d passes=%d unresolved=%d"),
            Name,S.Before,S.After,Target,S.Distances,S.Merges,S.Rejected,S.Passes,S.Unresolved()));
        TestEqual(Name,C.ParticleCount(),Expected);
        TestTrue(TEXT("fixed schedule"), Replay.HashState()==C.HashState());
        TestTrue(TEXT("no REST"), C.GetVolume().MassKg==Rest);
        if (S.Before==Expected) TestTrue(TEXT("refusal preserves state"),Initial==C.HashState() && C.Ledger().IsEmpty());
        const FVector4 After = Totals(C);
        for (int32 I=0; I<4; ++I)
            TestTrue(TEXT("mass/cell volume/momentum/KE"),FMath::Abs(After[I]-Before[I])<=1.e-6*FMath::Max(1.,FMath::Abs(Before[I])));
    };
    FCore A;
    for (double X : {0.,2.,10000.,10002.}) Am03Seed(A,X);
    Check(TEXT("A"),A,1,2);
    for (double X : {1.,10001.})
    {
        double Mass=0;
        for (const auto& P:A.GetParticles()) if (FMath::Abs(P.Pos.X-X)<1.e-5) Mass+=P.MassKg;
        TestTrue(TEXT("mass at each original cluster centre"),FMath::Abs(Mass-.016)<1.e-8);
    }
    FCore B;
    for (double X : {0.,2.,4.,6.}) Am03Seed(B,X,100);
    Check(TEXT("B"),B,2,2);
    for (const auto& P:B.GetParticles()) TestTrue(TEXT("one pair per grain"),FMath::Abs(P.MassKg-.016)<1.e-8);
    FCore C;
    for (int I=0;I<16;++I) Am03Seed(C,I*.01);
    Am03Seed(C,500);
    Check(TEXT("C"),C,1,2);
    TestTrue(TEXT("isolated grain stays"),C.GetParticles().ContainsByPredicate([](const FParticle& P){return P.Pos.X==500 && P.MassKg==.008f;}));
    FCore D;
    Am03Seed(D,-1); Am03Seed(D,4,0,4);
    Check(TEXT("D"),D,1,1);
    TestTrue(TEXT("unequal mass centroid"),FMath::Abs(D.GetParticles()[0].Pos.X-31./9.)<1.e-6);
    FCore E;
    Am03Seed(E,0); Am03Seed(E,4);
    Check(TEXT("E"),E,1,2);
    FCore F;
    Am03Seed(F,0,300); Am03Seed(F,1,-300);
    Check(TEXT("F"),F,1,2);
    for (double T : {260.,310.,400.})
    {
        FCore Thermal;
        Am03Seed(Thermal,0); Am03Seed(Thermal,1);
        Thermal.GetParticlesMutable()[1].TemperatureK=T;
        Check(TEXT("F-thermal"),Thermal,1,2);
    }
    FCore G;
    for (double X : {-5.,-3.,3.,5.}) Am03Seed(G,X);
    Check(TEXT("G"),G,2,2);
    FCore Tie;
    for (double X : {-2.,0.,2.}) Am03Seed(Tie,X);
    Check(TEXT("H"),Tie,2,2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03Cost, "Game.Water.SafeCoarsen.Cost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03Cost::RunTest(const FString&)
{
    for (int N : {128,512,2048,4096})
    for (int Dense : {0,1})
    {
        FCore Seed;
        Seed.Params.ActiveCapLocal = Dense || N>512 ? N-1 : N/2;
        for (int I=0;I<N;++I) Am03Seed(Seed,Dense?0:I*2,Dense?I:0);
        double Peak=0,Sum=0,Index=0;
        FCoarsenStats S;
        for (int R=0;R<3;++R)
        {
            FCore C=Seed;
            const double Start=FPlatformTime::Seconds();
            C.EnforceCaps();
            const double Us=(FPlatformTime::Seconds()-Start)*1.e6;
            Peak=FMath::Max(Peak,Us);
            Sum+=Us;
            S=C.LastCoarsen();
            Index+=S.IndexUs;
        }
        AddInfo(FString::Printf(TEXT("AM03A cost n=%d dense=%d d=%lld indexUs=%.2f meanUs=%.2f peakUs=%.2f merges=%d reject=%d unresolved=%d exhausted=%d visits=%d"),
            N,Dense,S.Distances,Index/3,Sum/3,Peak,S.Merges,S.Rejected,S.Unresolved(),S.bExhausted,S.Visits));
        TestTrue(TEXT("accounting"),S.Merges==N-S.After);
        TestTrue(TEXT("bounded work"), S.Visits<=32768 && S.Passes<=4 && S.Merges<=256);
        TestTrue(TEXT("dense motion refused, line reaches target"),
            Dense ? S.Merges==0 && S.OverTarget() && S.Unresolved()==(N==128) && S.bExhausted==(N!=128)
                  : !S.OverTarget() && !S.bExhausted);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAm03Admission, "Game.Water.SafeCoarsen.Admission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAm03Admission::RunTest(const FString&)
{
    FCore C;
    FVolume V;
    V.MassKg=20;
    C.SetVolume(V);
    C.Params.ActiveCapLocal=FCore::HardParticleLimit;
    for (int I=1;I<FCore::HardParticleLimit;++I) Am03Seed(C,10.*I);
    TestEqual(TEXT("partial admission"),C.WakeFromVolume(FVector::ZeroVector,10,3),1);
    TestEqual(TEXT("one debit"),C.Ledger().Num(),1);
    TestTrue(TEXT("unspawned water stays"),V.MassKg-C.GetVolume().MassKg==double(C.GetParticles().Last().MassKg));
    const uint64 Before=C.HashState();
    TestEqual(TEXT("full wake"),C.WakeFromVolume(FVector::ZeroVector,10,1),0);
    TestEqual(TEXT("full split"),C.SplitGrain(0,7),-1);
    TestTrue(TEXT("full lattice"),!C.AddLatticeGrain(FVector::ZeroVector,FVector::ZeroVector,4,ETier::LocalActive));
    TestTrue(TEXT("unchanged"),Before==C.HashState() && C.Ledger().Num()==1 && C.AdmissionRefusals()==4);
    FCore Tagged;
    Am03Seed(Tagged,0); Am03Seed(Tagged,1);
    Tagged.GetParticlesMutable()[1].RegionId=1;
    TestFalse(TEXT("distinct domains"),Tagged.CoarsenOnce());
    Tagged.GetParticlesMutable()[1].RegionId=0;
    V.bFrozen=true;
    Tagged.SetVolume(V);
    TestFalse(TEXT("ice"),Tagged.CoarsenOnce());
    V.bFrozen=false;
    Tagged.SetVolume(V);
    TestTrue(TEXT("local pair"),Tagged.CoarsenOnce());
    FCore Q;
    for (int I=0;I<1024;++I) Am03Seed(Q,2.*I);
    Q.Params.ActiveCapLocal=1;
    Q.EnforceCaps();
    TestTrue(TEXT("stop on quantum"),Q.LastCoarsen().bExhausted && !Q.LastCoarsen().Unresolved()
        && Q.ParticleCount()==768 && !Q.CapsRespected());
    AddInfo(FString::Printf(TEXT("AM03A hard=%d refusals=%lld pending=%d unresolved=%d merges=%d"),
        C.ParticleCount(),C.AdmissionRefusals(),Q.LastCoarsen().bExhausted,Q.LastCoarsen().Unresolved(),Q.LastCoarsen().Merges));
    FCore Rounds;
    for (int I=0;I<32;++I) Am03Seed(Rounds,I*.05);
    Rounds.Params.ActiveCapLocal=1;
    Rounds.EnforceCaps();
    TestTrue(TEXT("round budget with pair left"),Rounds.LastCoarsen().Passes==4 && Rounds.ParticleCount()==2
        && Rounds.LastCoarsen().bExhausted && !Rounds.LastCoarsen().Unresolved());
    Rounds.EnforceCaps();
    TestTrue(TEXT("next request finishes"),Rounds.CapsRespected() && !Rounds.LastCoarsen().bExhausted);
    FCore Visits;
    for (int I=0;I<512;++I) Am03Seed(Visits,0,I);
    Am03Seed(Visits,50); Am03Seed(Visits,52);
    Visits.Params.ActiveCapLocal=513;
    Visits.EnforceCaps();
    TestTrue(TEXT("visit budget despite compatible tail pair"),Visits.LastCoarsen().Visits==32768
        && Visits.LastCoarsen().bExhausted && !Visits.LastCoarsen().Unresolved() && Visits.ParticleCount()==514);
    return true;
}
}
#endif
