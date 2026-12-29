#include "RuneRoomSparseFracture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFractureSharedSchedulerF2c1,
    "Game.Runes.Physics.FullRoom.FractureSharedSchedulerF2c1",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneFractureSharedSchedulerF2c1::RunTest(const FString&)
{
    using namespace RuneRoomSparseFracture;
    auto Budget=MakeShared<FBudget>(); auto Queue=MakeShared<FQueue>(Budget);
    FInitialBuilder Builder; FSource Source;
    if(!TestTrue(TEXT("scheduler fixture builder"),Builder.Begin(Budget,FIntVector(2,2,2),91)==RuneRoomSparseVoxel::EResult::Ok)) return false;
    for(int32 I=0;I<8;++I)
    {
        FCell Cell; Cell.bOccupied=true; Cell.Material=0; bool Accepted=false; int32 Used=0;
        while(!Accepted) if(Builder.PumpCell(FIntVector(I%2,(I/2)%2,I/4),Cell,4096,Used,Accepted)!=RuneRoomSparseVoxel::EResult::Ok) return false;
    }
    if(Builder.Commit(Source)!=RuneRoomSparseVoxel::EResult::Ok) return false;
    FInput Input; Input.Snapshot=Source; Input.Max=FIntVector(1,1,1);
    Input.bUncertifiedFixtureForTest=true; FString Error;
    if(!Input.Materials.Begin(TEXT("Synthetic/F2cScheduler"),EMaterialType::Wood,Error) ||
       !Input.Materials.DeclareSection(0,Error)) return false;
    FJob A(Queue),B(Queue),Third(Queue);
    TestTrue(TEXT("first admitted"),A.Begin(Input)); TestTrue(TEXT("second admitted"),B.Begin(Input));
    TestFalse(TEXT("third denied by unchanged room kernel cap"),Third.Begin(Input));
    TestEqual(TEXT("two live kernels"),Queue->Jobs(),2);
    int32 Cursor=0;
    TestTrue(TEXT("first shared allowance"),PumpShared(A,B,Cursor)<=4096);
    TestTrue(TEXT("second shared allowance"),PumpShared(A,B,Cursor)<=4096);
    TestTrue(TEXT("rotating first grants both work"),A.TotalWork()>0 && B.TotalWork()>0);
    A.Cancel(); B.Cancel(); uint64 Guard=2*JobWork;
    while((A.Status()==EStatus::Cleaning || B.Status()==EStatus::Cleaning) && Guard>0)
    {
        const int32 Used=PumpShared(A,B,Cursor);
        TestTrue(TEXT("cleanup shares same 4096"),Used>=0 && Used<=4096);
        if(Used<=0) break; Guard-=Used;
    }
    TestTrue(TEXT("cancel cleanup terminates"),A.Status()==EStatus::Cancelled && B.Status()==EStatus::Cancelled);
    TestTrue(TEXT("8Mi total inclusive cleanup unchanged"),A.TotalWork()<=JobWork && B.TotalWork()<=JobWork);
    TestTrue(TEXT("queue byte/work ceilings unchanged"),Queue->Bytes()<=QueueBytes && Queue->ReservedWork()<=QueueWork);
    Queue->ReleaseRetiredSources(); return true;
}
#endif
