#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace P3
{
struct FVec
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

inline bool SamePoint(const FVec& A, const FVec& B)
{
    return A.X == B.X && A.Y == B.Y && A.Z == B.Z;
}

struct FChainCaptureState
{
    std::string SourceId;
    FVec EntryPoint;
    FVec ExternalEndpoint;
    bool bIsActive = false;
    bool bEndpointPreserved = false;
};

inline bool IsChainEndpointPreserved(const FChainCaptureState& State)
{
    return State.bIsActive && State.bEndpointPreserved &&
        !SamePoint(State.EntryPoint, State.ExternalEndpoint);
}

class FCaptureModel
{
public:
    bool CaptureChain(const std::string& SourceId, const FVec& EntryPoint,
        const FVec& ExternalEndpoint, bool bIsPlayerOwned = false)
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        if (SourceId.empty() || bIsPlayerOwned || SamePoint(EntryPoint, ExternalEndpoint) ||
            Active.find(SourceId) != Active.end())
        {
            return false;
        }
        FChainCaptureState State{SourceId, EntryPoint, ExternalEndpoint, true, true};
        if (!IsChainEndpointPreserved(State))
        {
            return false;
        }
        Active.emplace(SourceId, State);
        return true;
    }

    bool CancelCapture(const std::string& SourceId)
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        return Active.erase(SourceId) != 0;
    }

    bool HasActiveCapture(const std::string& SourceId) const
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        return Active.find(SourceId) != Active.end();
    }

    bool Break(const std::string& SourceId)
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        return Broken.insert(SourceId).second;
    }

    bool IsBroken(const std::string& SourceId) const
    {
        std::lock_guard<std::mutex> Lock(Mutex);
        return Broken.find(SourceId) != Broken.end();
    }

private:
    mutable std::mutex Mutex;
    std::unordered_map<std::string, FChainCaptureState> Active;
    std::unordered_set<std::string> Broken;
};
}
