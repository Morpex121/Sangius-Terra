// WORLD-SIMULATION-NATIVE-1: aggregated social/economic Life and Death empire
// model without per-NPC per-frame simulation and without a hardcoded winner.
// Physical truth (persons, grain kg, fuel J) changes only through explicit flows;
// social indices are dimensionless ESTIMATE outputs.
// Port of prototype/worldsim/society.py.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <string>
#include <vector>

namespace WorldSimNative
{
    constexpr int32_t WsSocietyHorizonDays = 3650;
    constexpr int32_t WsSocietyProvincesPerEmpire = 4;

    struct FWsSocietyTransfer
    {
        int32_t Day = 0;
        std::string From;
        std::string To;
        double AmountKg = 0.0;
    };

    struct FWsEmpireResult
    {
        std::string Archetype;
        int32_t Seed = 0;
        int32_t HorizonDays = 0;
        FWsJson Physical;
        FWsJson SocialEstimates;
        std::vector<FWsSocietyTransfer> Transfers;
        // Convenience copies of key physical truth for ensemble/cost callers.
        std::string Outcome;
        double LedgerResidualRel = 0.0;
        double MinStock = 0.0;
        double FinalPopulation = 0.0;
        double FinalGrainKg = 0.0;
        double FinalFuelJ = 0.0;
        double PopulationRatio = 0.0;
        int64_t OpCount = 0;
        int64_t TransferCount = 0;
        double TransferTotalKg = 0.0;
        uint64_t TransferHash = 0;
    };

    FWsEmpireResult WsSocietyRunEmpire(const std::string& Archetype, int32_t Seed,
        int32_t HorizonDays = WsSocietyHorizonDays, bool bPolicyFeedback = true,
        double SocialWeightScale = 1.0, double PopScale = 1.0);

    FWsJson WsSocietyRunEnsemble(const std::vector<int32_t>& Seeds = std::vector<int32_t>(),
        int32_t HorizonDays = WsSocietyHorizonDays);

    struct FWsCostProbeResult
    {
        double Population = 0.0;
        int32_t Days = 0;
        int64_t OpCount = 0;
        double LedgerResidualRel = 0.0;
        double FinalPopulation = 0.0;
    };
    FWsCostProbeResult WsSocietyCostProbe(double Population, int32_t Days = WsSocietyHorizonDays, int32_t Seed = 1000);

    std::vector<int32_t> WsSocietyEnsembleSeeds();
}
