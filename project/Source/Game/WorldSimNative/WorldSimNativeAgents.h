// WORLD-SIMULATION-NATIVE-1: event-driven agents with needs, bounded per-day
// action budget, frame decision cap and explicit food ledger.
// Port of prototype/worldsim/agents.py.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace WorldSimNative
{
    constexpr double WsAgentHourS = 3600.0;
    constexpr double WsAgentDayS = 86400.0;
    constexpr int64_t WsAgentBudgetApPerDay = 24;
    constexpr int32_t WsAgentMaxDecisionsPerFrame = 32;
    constexpr double WsAgentInitialFoodKgPerAgent = 10.0;

    std::string WsAgentId(int32_t Seed, int32_t Index);

    struct FWsAgentNeeds { double Hunger = 0.0; double Fatigue = 0.0; double Social = 0.0; };

    struct FWsAgent
    {
        std::string Id;
        int32_t Index = 0;
        FWsAgentNeeds Needs;
        double LastUpdateS = 0.0;
        int64_t ApyDay = 0; // ap_day (day index)
        int64_t ApDaySpent = 0;
        int64_t ApTotal = 0;
        double NextDecisionS = 0.0;
        int64_t ActionsDone = 0;
        double WorkS = 0.0;
        int64_t EatCount = 0, RestCount = 0, SocialCount = 0, IdleCount = 0;
        std::map<std::string, int64_t> Actions;
    };

    struct FWsAgentStore
    {
        double InitialFoodKg = 0.0;
        double FoodStoreKg = 0.0;
        double FoodConsumedKg = 0.0;
    };

    struct FWsAgentSummary
    {
        std::string Mode;
        int32_t NAgents = 0;
        int64_t Steps = 0;
        int64_t TotalActions = 0;
        double WorkS = 0.0;
        int64_t EatCount = 0, RestCount = 0, SocialCount = 0, IdleCount = 0;
        double FoodConsumedKg = 0.0;
        double FoodStoreFinalKg = 0.0;
        double FoodLedgerResidualRel = 0.0;
        int64_t MaxApSpentInADay = 0;
        int32_t MaxDecisionsInFrame = 0;
        double NeedsMin = 0.0;
        double NeedsMax = 0.0;
        std::string StateHash;
        double DtS = 0.0;
        bool bHasDt = false;
        int64_t StepChecks = 0;
    };

    bool WsAgentBeginAction(FWsAgent& Agent,FWsAgentStore& Store,double AtS);
    std::vector<FWsAgent> WsAgentsMake(int32_t N, int32_t Seed);
    FWsAgentSummary WsAgentsRunEventDriven(int32_t N, int32_t Seed, double HorizonS = WsAgentDayS);
    FWsAgentSummary WsAgentsRunFullTick(int32_t N, int32_t Seed, double Dt, double HorizonS = WsAgentDayS);
}
