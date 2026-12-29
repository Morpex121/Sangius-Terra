#pragma once
#include "RuneAggregateAdapter.h"
#include "RuneRoomRigidBody.h"

namespace RuneAggregateRoomAdapter
{
// Existing certified geometry mass/moments are authoritative; no 10 kg fallback.
// Geometry and kinematics are already SI. Material identity comes from the registry.
GAME_API bool ConvertCertified(const RuneRoomRigidBody::FBody& Body,
    uint32 MaterialId, double InternalJ, RuneAggregateSI::FBody& Out);
}
