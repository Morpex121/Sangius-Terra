#pragma once

#include "CastRequest.h"
#include "../Runes/FieldState.h"

struct FCastResult
{
    bool bSuccess = false;
    FFieldState ResultingFieldDelta;
    // Keep the absolute result too. Reconstructing it from a rounded delta loses precision.
    FFieldState AppliedState;
};

FCastResult DispatchCast(const FCastRequest& Request, const FFieldState& CurrentState,
    const FEnvironmentState& Env);
