#pragma once

#include "CoreMinimal.h"

namespace RunePhysicsStepTime
{
constexpr uint32 MaxTransitions = 32;
enum class EFailure : uint8 { None, InvalidInput, NotStarted, Backward, Capacity, Complete };

struct GAME_API FDuration
{
    double RoundedSeconds = 0;
    double ResidualSeconds = 0;
};

class GAME_API FLedger
{
public:
    bool Begin(double StepSeconds, EFailure& Failure);
    bool StageBoundary(double AbsoluteSeconds, FDuration& OutSegment, EFailure& Failure);
    bool RecordInstantaneousEvent(EFailure& Failure);
    bool Remaining(FDuration& Out, EFailure& Failure) const;
    bool IsComplete() const { return bStarted && BoundarySeconds == EndSeconds; }
    double Boundary() const { return BoundarySeconds; }
    double End() const { return EndSeconds; }
    uint32 EventCount() const { return Events; }

private:
    double EndSeconds = 0;
    double BoundarySeconds = 0;
    uint32 Events = 0;
    bool bStarted = false;
};
}
