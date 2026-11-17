#include "RuneRoomGeneratedLifecycle.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
struct FSignals { bool Fence=false,QueryHeld=false,Released=false,Destroyed=false; int32 Pumps=0; };
class FOwner final : public RuneRoomGeneratedLifecycle::IOwner
{
public:
 explicit FOwner(FSignals& In):S(In) {}
 ~FOwner() override { check(IsInGameThread()); S.Destroyed=true; }
 void Cancel() override { Stopped=true; }
 bool NeedsService() const override { return Stopped; }
 void PumpBounded() override { ++S.Pumps; Ready=S.Fence && !S.QueryHeld; }
 bool NeedsRelease() const override { return Ready && !S.Released; }
 void ReleaseGraphs() override { S.Released=true; }
 bool Finished() const override { return S.Released; }
private:
 FSignals& S; bool Stopped=false,Ready=false;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeneratedLifecycleDrain,"Game.Runes.Physics.FullRoom.GeneratedLifecycleDelayedFenceQueryReenter",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGeneratedLifecycleDrain::RunTest(const FString&)
{
 using namespace RuneRoomGeneratedLifecycle;
 FSignals S; FBank B; TUniquePtr<IOwner> O=MakeUnique<FOwner>(S);
 const int32 Slot=B.Admit(O); TestTrue(TEXT("bank owns independently of actor"),Slot!=INDEX_NONE && !O);
 B.Get(Slot)->Cancel(); B.RequestMaintenance(); const uint64 Epoch=B.Epoch();
 TestTrue(TEXT("clock/casts stopped before any graph release"),B.ClockStopped());
 B.Advance(); TestFalse(TEXT("pause transition cannot release"),S.Released);
 B.Advance(); TestFalse(TEXT("delayed fence retains owner"),S.Destroyed);
 S.Fence=true; S.QueryHeld=true; B.Advance(); TestFalse(TEXT("query held prevents release"),S.Released);
 S.QueryHeld=false; B.Advance();
 TestTrue(TEXT("ack and query release allow GT paused destruction"),S.Released && S.Destroyed);
 TestFalse(TEXT("maintenance resumes"),B.ClockStopped());
 TestEqual(TEXT("explicit clock epoch remains for resumed room delta exclusion"),B.Epoch(),Epoch);
 FSignals Reentered; TUniquePtr<IOwner> Again=MakeUnique<FOwner>(Reentered);
 TestTrue(TEXT("reenter reuses retired capacity"),B.Admit(Again)!=INDEX_NONE);
 B.Get(0)->Cancel(); Reentered.Fence=true; B.RequestMaintenance(); B.Advance(); B.Advance();
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeneratedLifecycleCapacity,"Game.Runes.Physics.FullRoom.GeneratedLifecycleCapacityClockPause",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGeneratedLifecycleCapacity::RunTest(const FString&)
{
 using namespace RuneRoomGeneratedLifecycle;
 FSignals Signals[Capacity+1]; FBank B;
 for(int32 N=0;N<Capacity;++N) { TUniquePtr<IOwner> O=MakeUnique<FOwner>(Signals[N]); TestEqual(TEXT("bounded slot"),B.Admit(O),N); }
 TUniquePtr<IOwner> Refused=MakeUnique<FOwner>(Signals[Capacity]);
 TestEqual(TEXT("capacity rejects, not expands"),B.Admit(Refused),INDEX_NONE);
 TestTrue(TEXT("refused ownership retained by caller"),bool(Refused));
 TestTrue(TEXT("capacity requests explicit stopped clock"),B.ClockStopped());
 for(int32 N=0;N<Capacity;++N) { B.Get(N)->Cancel(); Signals[N].Fence=true; }
 B.Advance();
 for(int32 N=0;N<Capacity;++N) { const int32 Before=B.Occupied(); B.Advance(); TestEqual(TEXT("one owner per completion driver turn"),B.Occupied(),Before-1); }
 TestFalse(TEXT("all charged owners drained before resume"),B.ClockStopped());
 return true;
}
#endif
