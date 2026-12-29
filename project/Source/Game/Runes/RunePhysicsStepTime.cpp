#include "RunePhysicsStepTime.h"
#include <cfenv>
#include <limits>

namespace RunePhysicsStepTime
{
namespace
{
bool Fail(EFailure& Failure, EFailure Reason)
{
    Failure = Reason;
    return false;
}
bool Environment()
{
    volatile double Tiny = std::numeric_limits<double>::denorm_min();
    volatile double Twice = Tiny + Tiny;
    return std::numeric_limits<double>::is_iec559 && std::fegetround() == FE_TONEAREST && Twice > Tiny;
}
FDuration Difference(double End, double Start)
{
    volatile double High = End - Start;
    volatile double BVirtual = End - High;
    volatile double AVirtual = High + BVirtual;
    volatile double BRoundoff = BVirtual - Start;
    volatile double ARoundoff = End - AVirtual;
    volatile double Low = ARoundoff + BRoundoff;
    FDuration Result;
    Result.RoundedSeconds = High;
    Result.ResidualSeconds = Low;
    return Result;
}
}

bool FLedger::Begin(double StepSeconds, EFailure& Failure)
{
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return Fail(Failure, EFailure::InvalidInput);
#else
    if (bStarted || !Environment() || !FMath::IsFinite(StepSeconds) || StepSeconds <= 0 || StepSeconds > 1)
    { return Fail(Failure, EFailure::InvalidInput); }
    EndSeconds = StepSeconds;
    bStarted = true;
    Failure = EFailure::None;
    return true;
#endif
}

bool FLedger::StageBoundary(double AbsoluteSeconds, FDuration& OutSegment, EFailure& Failure)
{
    if (!bStarted) { return Fail(Failure, EFailure::NotStarted); }
    if (IsComplete()) { return Fail(Failure, EFailure::Complete); }
    if (!FMath::IsFinite(AbsoluteSeconds) || AbsoluteSeconds > EndSeconds || !Environment())
    { return Fail(Failure, EFailure::InvalidInput); }
    if (AbsoluteSeconds <= BoundarySeconds) { return Fail(Failure, EFailure::Backward); }
    const FDuration Candidate = Difference(AbsoluteSeconds, BoundarySeconds);
    BoundarySeconds = AbsoluteSeconds;
    OutSegment = Candidate;
    Failure = EFailure::None;
    return true;
}

bool FLedger::RecordInstantaneousEvent(EFailure& Failure)
{
    if (!bStarted) { return Fail(Failure, EFailure::NotStarted); }
    if (IsComplete()) { return Fail(Failure, EFailure::Complete); }
    if (Events == MaxTransitions) { return Fail(Failure, EFailure::Capacity); }
    ++Events;
    Failure = EFailure::None;
    return true;
}

bool FLedger::Remaining(FDuration& Out, EFailure& Failure) const
{
    if (!bStarted) { return Fail(Failure, EFailure::NotStarted); }
    if (!Environment()) { return Fail(Failure, EFailure::InvalidInput); }
    Out = Difference(EndSeconds, BoundarySeconds);
    Failure = EFailure::None;
    return true;
}
}
