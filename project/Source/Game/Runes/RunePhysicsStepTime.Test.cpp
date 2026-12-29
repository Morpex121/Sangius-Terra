#include "RunePhysicsStepTime.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStepTimeLedger, "Game.Runes.Physics.StepTime.ExactPartition",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStepTimeLedger::RunTest(const FString&)
{
    using namespace RunePhysicsStepTime;
    FLedger Ledger;
    EFailure Failure;
    FDuration Segment;
    Segment.RoundedSeconds = 123;
    TestFalse(TEXT("not started"), Ledger.StageBoundary(.1, Segment, Failure));
    TestEqual(TEXT("failure output retained"), Segment.RoundedSeconds, 123.0);
    TestTrue(TEXT("begin"), Ledger.Begin(1, Failure));
    const double Tiny = std::numeric_limits<double>::denorm_min();
    TestTrue(TEXT("subnormal boundary"), Ledger.StageBoundary(Tiny, Segment, Failure));
    TestEqual(TEXT("exact tiny duration"), Segment.RoundedSeconds, Tiny);
    FDuration Rest;
    TestTrue(TEXT("remaining"), Ledger.Remaining(Rest, Failure));
    TestEqual(TEXT("rounded remaining"), Rest.RoundedSeconds, 1.0);
    TestEqual(TEXT("lost low bit explicitly retained"), Rest.ResidualSeconds, -Tiny);
    const double Boundaries[] = {.1, .3, .7, 1};
    for (double Boundary : Boundaries)
    {
        TestTrue(TEXT("stage monotone absolute boundary"), Ledger.StageBoundary(Boundary, Segment, Failure));
        TestEqual(TEXT("absolute boundary retained"), Ledger.Boundary(), Boundary);
    }
    TestTrue(TEXT("complete only at exact end boundary"), Ledger.IsComplete());
    TestFalse(TEXT("no event after completed step"), Ledger.RecordInstantaneousEvent(Failure));
    TestFalse(TEXT("cannot silently restart completed ledger"), Ledger.Begin(.5, Failure));
    FLedger Events;
    TestTrue(TEXT("new tick ledger"), Events.Begin(.01, Failure));
    for (uint32 I = 0; I < MaxTransitions; ++I)
    { TestTrue(TEXT("bounded zero-time event"), Events.RecordInstantaneousEvent(Failure)); }
    TestFalse(TEXT("event exhaustion"), Events.RecordInstantaneousEvent(Failure));
    TestEqual(TEXT("events never consume time"), Events.Boundary(), 0.0);
    TestFalse(TEXT("backward/outside step rejected"), Events.StageBoundary(.02, Segment, Failure));
    TestFalse(TEXT("zero progress segment rejected"), Events.StageBoundary(0, Segment, Failure));
    TestFalse(TEXT("NaN rejected"), Events.StageBoundary(std::numeric_limits<double>::quiet_NaN(), Segment, Failure));
    return true;
}
#endif
