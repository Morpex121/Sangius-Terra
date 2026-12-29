#include "WorldSimNative/WorldSimNativeAgents.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <tuple>

namespace WorldSimNative
{
    namespace WsAgentDetail
    {
        struct FActionSpec
        {
            double DurationS = 0.0;
            int64_t Ap = 0;
            bool bEats = false;
            double FoodKg = 0.0;
            std::string Need;
            double Delta = 0.0;
        };

        FActionSpec Spec(const std::string& Action)
        {
            if (Action == "eat") return FActionSpec{300.0, 2, true, 0.5, "hunger", -0.5};
            if (Action == "rest") return FActionSpec{1800.0, 3, false, 0.0, "fatigue", -0.8};
            if (Action == "social") return FActionSpec{600.0, 2, false, 0.0, "social", -0.8};
            if (Action == "work") return FActionSpec{1800.0, 8, false, 0.0, std::string(), 0.0};
            return FActionSpec{600.0, 0, false, 0.0, std::string(), 0.0};
        }

        double Rand01(int32_t Seed, int32_t Index, const std::string& Salt)
        {
            const uint64_t H = WsCryptoBlake2bU64("ag\x1f" + std::to_string(Seed) + "\x1f"
                + std::to_string(Index) + "\x1f" + Salt);
            return static_cast<double>(H >> 11) / static_cast<double>(1ull << 53);
        }

        double* NeedRef(FWsAgent& A, const std::string& Key)
        {
            if (Key == "hunger") return &A.Needs.Hunger;
            if (Key == "fatigue") return &A.Needs.Fatigue;
            return &A.Needs.Social;
        }

        void AdvanceNeeds(FWsAgent& A, double T)
        {
            const double Dt = T - A.LastUpdateS;
            if (Dt > 0.0)
            {
                const double Hours = Dt / WsAgentHourS;
                const double Rates[3] = {0.08333333333333333, 0.0625, 0.041666666666666664};
                double* Needs[3] = {&A.Needs.Hunger, &A.Needs.Fatigue, &A.Needs.Social};
                for (int i = 0; i < 3; ++i)
                {
                    const double V = *Needs[i] + Rates[i] * Hours;
                    *Needs[i] = V > 1.0 ? 1.0 : (V < 0.0 ? 0.0 : V);
                }
                A.LastUpdateS = T;
            }
        }

        void ResetDay(FWsAgent& A, double T)
        {
            const int64_t Day = static_cast<int64_t>(std::floor(T / WsAgentDayS));
            if (Day != A.ApyDay) { A.ApyDay = Day; A.ApDaySpent = 0; }
        }

        std::string ChooseAction(const FWsAgent& A, double StoreFoodKg)
        {
            std::string Desired;
            if (A.Needs.Hunger >= 0.6) Desired = "eat";
            else if (A.Needs.Fatigue >= 0.7) Desired = "rest";
            else if (A.Needs.Social >= 0.8) Desired = "social";
            else Desired = "work";
            if (Desired == "eat" && StoreFoodKg < 0.5) return "idle";
            const int64_t Remaining = WsAgentBudgetApPerDay - A.ApDaySpent;
            const int64_t Cost = Spec(Desired).Ap;
            if (!WsIsFault(EWsFault::AgentsIgnoreBudget))
            {
                if (Cost > Remaining) return "idle";
            }
            return Desired;
        }

        void ApplyDecision(FWsAgent& A, double T, const std::string& Action, FWsAgentStore& Store)
        {
            const FActionSpec S = Spec(Action);
            if (Action == "eat")
            {
                Store.FoodStoreKg -= S.FoodKg;
                Store.FoodConsumedKg += S.FoodKg;
                ++A.EatCount;
            }
            else if (Action == "rest") ++A.RestCount;
            else if (Action == "social") ++A.SocialCount;
            else if (Action == "work") A.WorkS += S.DurationS;
            else ++A.IdleCount;
            if (!S.Need.empty())
            {
                double* N = NeedRef(A, S.Need);
                *N = std::max(0.0, *N + S.Delta);
            }
            A.ApDaySpent += S.Ap;
            A.ApTotal += S.Ap;
            ++A.ActionsDone;
            A.Actions[Action] += 1;
            A.NextDecisionS = T + S.DurationS;
        }

        FWsAgentSummary Summarize(const std::vector<FWsAgent>& Agents, const FWsAgentStore& Store,
            int64_t Steps, int32_t MaxFrame, const std::string& Mode)
        {
            FWsAgentSummary Sum;
            Sum.Mode = Mode;
            Sum.NAgents = static_cast<int32_t>(Agents.size());
            Sum.Steps = Steps;
            Sum.MaxDecisionsInFrame = MaxFrame;
            for (const auto& A : Agents)
            {
                Sum.TotalActions += A.ActionsDone;
                Sum.WorkS += A.WorkS;
                Sum.EatCount += A.EatCount;
                Sum.RestCount += A.RestCount;
                Sum.SocialCount += A.SocialCount;
                Sum.IdleCount += A.IdleCount;
                Sum.MaxApSpentInADay = std::max(Sum.MaxApSpentInADay, A.ApDaySpent);
            }
            Sum.FoodConsumedKg = Store.FoodConsumedKg;
            Sum.FoodStoreFinalKg = Store.FoodStoreKg;
            const double Predicted = Store.InitialFoodKg - Store.FoodConsumedKg;
            Sum.FoodLedgerResidualRel = std::fabs(Predicted - Store.FoodStoreKg)
                / std::max(1.0, Store.InitialFoodKg);
            double MinNeed = 1e300, MaxNeed = -1e300;
            for (const auto& A : Agents)
            {
                const double Values[3] = {A.Needs.Hunger, A.Needs.Fatigue, A.Needs.Social};
                for (double V : Values) { MinNeed = std::min(MinNeed, V); MaxNeed = std::max(MaxNeed, V); }
            }
            Sum.NeedsMin = Agents.empty() ? 0.0 : MinNeed;
            Sum.NeedsMax = Agents.empty() ? 0.0 : MaxNeed;
            std::vector<const FWsAgent*> Sorted;
            for (const auto& A : Agents) Sorted.push_back(&A);
            std::sort(Sorted.begin(), Sorted.end(), [](const FWsAgent* A, const FWsAgent* B) { return A->Id < B->Id; });
            FWsJson Final = FWsJson::MakeArray();
            for (const FWsAgent* A : Sorted)
            {
                FWsJson Row = FWsJson::MakeArray();
                Row.Push(FWsJson::MakeString(A->Id));
                Row.Push(FWsJson::MakeInt(A->ActionsDone));
                Row.Push(FWsJson::MakeDouble(A->WorkS));
                Row.Push(FWsJson::MakeInt(A->ApTotal));
                Row.Push(FWsJson::MakeDouble(WsPythonRound(A->Needs.Hunger, 12)));
                Row.Push(FWsJson::MakeDouble(WsPythonRound(A->Needs.Fatigue, 12)));
                Row.Push(FWsJson::MakeDouble(WsPythonRound(A->Needs.Social, 12)));
                Final.Push(std::move(Row));
            }
            FWsJson State = FWsJson::MakeObject();
            State.Set("final", Final);
            Sum.StateHash = WsStateHash(State);
            return Sum;
        }
    }

    std::string WsAgentId(int32_t Seed, int32_t Index)
    {
        FWsJson Key = FWsJson::MakeObject();
        Key.Set("seed", FWsJson::MakeInt(Seed));
        Key.Set("index", FWsJson::MakeInt(Index));
        return WsStableId("agt", "worldsim/agent/v1", Key);
    }

    bool WsAgentBeginAction(FWsAgent& Agent,FWsAgentStore& Store,double AtS)
    {
        WsAgentDetail::AdvanceNeeds(Agent,AtS);
        WsAgentDetail::ResetDay(Agent,AtS);
        const auto Action=WsAgentDetail::ChooseAction(Agent,Store.FoodStoreKg);
        WsAgentDetail::ApplyDecision(Agent,AtS,Action,Store);
        return Action=="work";
    }

    std::vector<FWsAgent> WsAgentsMake(int32_t N, int32_t Seed)
    {
        using namespace WsAgentDetail;
        std::vector<FWsAgent> Out;
        Out.reserve(N > 0 ? static_cast<size_t>(N) : 0);
        for (int32_t i = 0; i < N; ++i)
        {
            FWsAgent A;
            A.Id = WsAgentId(Seed, i);
            A.Index = i;
            A.Needs.Hunger = 0.2 + 0.6 * Rand01(Seed, i, "hunger");
            A.Needs.Fatigue = 0.2 + 0.6 * Rand01(Seed, i, "fatigue");
            A.Needs.Social = 0.2 + 0.6 * Rand01(Seed, i, "social");
            Out.push_back(std::move(A));
        }
        return Out;
    }

    FWsAgentSummary WsAgentsRunEventDriven(int32_t N, int32_t Seed, double HorizonS)
    {
        using namespace WsAgentDetail;
        std::vector<FWsAgent> Agents = WsAgentsMake(N, Seed);
        FWsAgentStore Store;
        Store.InitialFoodKg = WsAgentInitialFoodKgPerAgent * N;
        Store.FoodStoreKg = Store.InitialFoodKg;
        Store.FoodConsumedKg = 0.0;
        using FHeapItem = std::tuple<double, std::string, int32_t>;
        struct FGreater
        {
            bool operator()(const FHeapItem& A, const FHeapItem& B) const { return A > B; }
        };
        std::priority_queue<FHeapItem, std::vector<FHeapItem>, FGreater> Heap;
        for (const auto& A : Agents) Heap.emplace(0.0, A.Id, A.Index);
        int64_t Steps = 0;
        int32_t MaxFrame = 0;
        while (!Heap.empty())
        {
            std::vector<FHeapItem> Batch;
            while (!Heap.empty() && static_cast<int32_t>(Batch.size()) < WsAgentMaxDecisionsPerFrame)
            {
                const FHeapItem Item = Heap.top(); Heap.pop();
                const double T = std::get<0>(Item);
                if (T >= HorizonS - 1e-12) { Heap.push(Item); break; }
                Batch.push_back(Item);
            }
            if (Batch.empty()) break;
            MaxFrame = std::max(MaxFrame, static_cast<int32_t>(Batch.size()));
            for (const auto& Item : Batch)
            {
                const double T = std::get<0>(Item);
                const int32_t Idx = std::get<2>(Item);
                FWsAgent& A = Agents[Idx];
                AdvanceNeeds(A, T);
                ResetDay(A, T);
                const std::string Action = ChooseAction(A, Store.FoodStoreKg);
                ApplyDecision(A, T, Action, Store);
                ++Steps;
                if (A.NextDecisionS < HorizonS - 1e-12) Heap.emplace(A.NextDecisionS, A.Id, A.Index);
            }
        }
        for (auto& A : Agents) AdvanceNeeds(A, HorizonS);
        return Summarize(Agents, Store, Steps, MaxFrame, "event_driven");
    }

    FWsAgentSummary WsAgentsRunFullTick(int32_t N, int32_t Seed, double Dt, double HorizonS)
    {
        using namespace WsAgentDetail;
        FWsAgentSummary Invalid;
        if (!(Dt > 0.0) || !std::isfinite(Dt)) { Invalid.Mode = "invalid"; return Invalid; }
        std::vector<FWsAgent> Agents = WsAgentsMake(N, Seed);
        FWsAgentStore Store;
        Store.InitialFoodKg = WsAgentInitialFoodKgPerAgent * N;
        Store.FoodStoreKg = Store.InitialFoodKg;
        Store.FoodConsumedKg = 0.0;
        int64_t Steps = 0;
        int64_t Checks = 0;
        double T = 0.0;
        while (T < HorizonS - 1e-12)
        {
            for (auto& A : Agents)
            {
                ++Checks;
                AdvanceNeeds(A, T);
                if (T >= A.NextDecisionS - 1e-9)
                {
                    ResetDay(A, T);
                    const std::string Action = ChooseAction(A, Store.FoodStoreKg);
                    ApplyDecision(A, T, Action, Store);
                    ++Steps;
                }
            }
            T += Dt;
        }
        for (auto& A : Agents) AdvanceNeeds(A, HorizonS);
        FWsAgentSummary Sum = Summarize(Agents, Store, Steps, 0, "full_tick");
        Sum.DtS = Dt;
        Sum.bHasDt = true;
        Sum.StepChecks = Checks;
        return Sum;
    }
}
