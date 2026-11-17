#pragma once

#include "CastRequest.h"
#include "../Runes/FieldState.h"

struct FCastResult
{
    bool bSuccess = false;
    FFieldState ResultingFieldDelta;
};

FCastResult DispatchCast(const FCastRequest& Request, const FFieldState& CurrentState,
    const FEnvironmentState& Env);
