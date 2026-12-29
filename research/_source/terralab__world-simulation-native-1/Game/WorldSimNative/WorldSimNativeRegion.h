// WORLD-SIMULATION-NATIVE-1: region save/load with a moving object crossing a
// region boundary exactly once. Port of prototype/worldsim/region.py.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <string>

namespace WorldSimNative
{
    std::string WsRegionDefaultObjectId();
    std::string WsRegionOfX(double XM);
    FWsJson WsRegionNewWorld(const std::string& ObjectId = std::string());

    // Advance analytically to absolute time TTarget. On failure State is unchanged
    // and bOk=false with Error set (backwards time, malformed state).
    bool WsRegionAdvanceTo(FWsJson& State, double TTarget, std::string& OutError);

    std::string WsRegionSerializeState(const FWsJson& State);
    bool WsRegionDeserializeState(const std::string& Bytes, FWsJson& OutState, std::string& OutError);
    FWsJson WsRegionSnapshotView(const FWsJson& State);
    std::string WsRegionWorldHash(const FWsJson& State);
    double WsRegionTotalCargo(const FWsJson& State);
    int32_t WsRegionObjectMembershipCount(const FWsJson& State);
}
