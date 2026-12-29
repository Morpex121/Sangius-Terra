#include "RunePhysicsStepTime.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#if WITH_DEV_AUTOMATION_TESTS
// Local fixture only, 6000 integer units per second; no gameplay manager.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFinalRdRemainder,"Game.Central.FinalRD.Remainder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFinalRdRemainder::RunTest(const FString&)
{
    struct FSample
    {
        int32 Done=0, Lost=0, Carry=0;
        bool Feed(int32 Frame,int32 Cap)
        {
            if (Frame<0 || Frame>6000 || Cap<0 || Cap>32) return false;
            const int32 Total=Carry+Frame, Due=Total/60, Run=FMath::Min(Cap,Due);
            if (Done>MAX_int32-Run || Lost>MAX_int32-(Due-Run)) return false;
            if (Run)
            {
                RunePhysicsStepTime::FLedger Partition;
                RunePhysicsStepTime::EFailure Error;
                if (!Partition.Begin(double(Run)/100.,Error)) return false;
                for (int32 I=1;I<=Run;++I)
                {
                    RunePhysicsStepTime::FDuration Segment;
                    if (!Partition.StageBoundary(double(I)/100.,Segment,Error) ||
                        FMath::Abs(Segment.RoundedSeconds+Segment.ResidualSeconds-.01)>1.e-15) return false;
                }
                if (!Partition.IsComplete()) return false;
            }
            Done+=Run;
            Lost+=Due-Run;
            Carry=Total%60;
            return true;
        }
        bool Restore(const TArray<uint8>& Bytes)
        {
            if (Bytes.Num()!=16) return false;
            FMemoryReader Reader(Bytes);
            int32 Schema=0;
            FSample Temp;
            Reader<<Schema<<Temp.Done<<Temp.Lost<<Temp.Carry;
            if (Reader.IsError() || Schema!=1 || Temp.Done<0 || Temp.Lost<0 ||
                Temp.Carry<0 || Temp.Carry>=60) return false;
            *this=Temp;
            return true;
        }
    };
    FSample Fixed,Variable,Hitch,Restart;
    for (int I=0;I<60;++I) if (!Fixed.Feed(100,8)) return false;
    for (int I=0;I<20;++I) if (!Variable.Feed(13,8) || !Variable.Feed(287,8)) return false;
    TestTrue(TEXT("60 frames, variable dt"),Fixed.Done==100 && Fixed.Carry==0 &&
        Variable.Done==Fixed.Done && Variable.Lost==0 && Variable.Carry==0);
    TestTrue(TEXT("55 ms hitch"),Hitch.Feed(330,2) && Hitch.Done==2 && Hitch.Lost==3 && Hitch.Carry==30);
    TestTrue(TEXT("paused"),Hitch.Feed(0,2) && Hitch.Carry==30 && Hitch.Done==2);
    TArray<uint8> Bytes;
    int32 Schema=1;
    { FMemoryWriter Writer(Bytes); Writer<<Schema<<Hitch.Done<<Hitch.Lost<<Hitch.Carry; }
    TestTrue(TEXT("resume without double spending"),Restart.Restore(Bytes) && Restart.Feed(30,2) &&
        Restart.Done==3 && Restart.Lost==3 && Restart.Carry==0);
    Bytes[0]=2;
    TestTrue(TEXT("invalid"),!Restart.Restore(Bytes) && !Restart.Feed(-1,2) && Restart.Done==3);
    Bytes.Pop();
    TestFalse(TEXT("truncated"),Restart.Restore(Bytes));
    Restart={};
    return TestTrue(TEXT("reset"),Restart.Done==0 && Restart.Lost==0 && Restart.Carry==0);
}
#endif
