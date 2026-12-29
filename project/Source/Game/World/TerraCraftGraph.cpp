#include "World/TerraCraftGraph.h"
#include <cmath>
#include <set>
#include <limits>

namespace TerraCraft
{
bool Compile(const std::vector<WorldSimNative::FWsEconProcess>& Ops,
    const std::string& Feed, const std::string& Product, FRecipe& Out)
{
    using namespace WorldSimNative;
    if(Ops.empty() || Ops.size()>128 || Feed.empty() || Feed==Product) return false;
    std::map<std::string,const FWsEconProcess*> Pending;
    std::set<std::string> Made{Feed}, Used;
    for(const auto& Op:Ops)
    {
        if(Op.Id.empty() || !Pending.emplace(Op.Id,&Op).second ||
            !Used.insert(Op.Input).second || Op.Outputs.empty() ||
            !(Op.CapacityInputKgS>0.) || !std::isfinite(Op.CapacityInputKgS)) return false;
        double Sum=0.;
        for(const auto& P:Op.Outputs)
        {
            if(P.first.empty() || !Made.insert(P.first).second || !(P.second>0.)) return false;
            Sum+=P.second;
        }
        if(std::abs(Sum-1.)>1.e-10) return false;
    }
    if(!Made.count(Product) || Used.count(Product)) return false;
    FRecipe Candidate;
    auto& N=Candidate.Network;
    N.Materials.push_back(Feed);
    N.Sources.push_back({"closed",Feed,0.,{}});
    std::map<std::string,double> Rates{{Feed,std::numeric_limits<double>::max()}};
    // Deterministic topological order even if the source recipe was shuffled.
    while(!Pending.empty())
    {
        auto It=Pending.begin();
        while(It!=Pending.end() && !Rates.count(It->second->Input)) ++It;
        if(It==Pending.end()) return false;
        const auto& Op=*It->second;
        N.Processes.push_back(Op);
        const double Rate=std::min(Rates.at(Op.Input),Op.CapacityInputKgS);
        for(const auto& P:Op.Outputs)
        {
            N.Materials.push_back(P.first);
            Rates.emplace(P.first,Rate*P.second);
        }
        Pending.erase(It);
    }
    for(const auto& M:N.Materials) N.InitialStocks[M]=0.;
    std::string Error;
    if(!N.Validate(Error)) return false;
    Candidate.OutputKgS=Rates.at(Product);
    if(!(Candidate.OutputKgS>0.)) return false;
    Out=std::move(Candidate);
    return true;
}

const FRecipe& Yard()
{
    static const FRecipe Plan=[]()
    {
        FRecipe Result;
        Compile({{"pack","screened",.25,{{"packed",1.}}},
                 {"screen","dust",.5,{{"screened",1.}}}}, "dust","packed",Result);
        return Result;
    }();
    return Plan;
}
}
