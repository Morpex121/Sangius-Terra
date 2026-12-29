#pragma once
#include "WorldSimNative/WorldSimNativeEconomy.h"

namespace TerraCraft
{
    // One feed per operation, with mass fractions for coproducts.
    struct FRecipe
    {
        WorldSimNative::FWsEconNetwork Network;
        double OutputKgS = 0.;
    };
    bool Compile(const std::vector<WorldSimNative::FWsEconProcess>& Ops,
        const std::string& Feed, const std::string& Product, FRecipe& Out);
    // Share an elapsed world interval between station work and the next trip.
    // The returned duration belongs to the station clock only.
    inline double StationInterval(double& WorldSeconds,double Rate,double Required)
    {
        const double Available=WorldSeconds*Rate;
        if(!(Available>0. && Required>0.)) return 0.;
        if(Available<=Required)
        {
            WorldSeconds=0.;
            return Available;
        }
        WorldSeconds*=1.-Required/Available;
        return Required;
    }
    const FRecipe& Yard();
}
