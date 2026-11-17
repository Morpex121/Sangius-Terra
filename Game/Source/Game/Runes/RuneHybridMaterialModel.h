#pragma once

#include "CoreMinimal.h"

namespace RuneHybridMaterialModel
{
enum class EFailure : uint8 { None, InvalidInput, NonFinite, Unrepresentable };
struct FResistanceProfile
{
    uint32 Version = 1;
    double ReferenceTemperatureK = 293.15;
    double SofteningPerK = .005;
    double MinimumFraction = .25;
};
GAME_API bool ResistanceFraction(const FResistanceProfile& Profile, double TemperatureK,
    double& OutFraction, EFailure& Failure);
struct FThermalBody
{
    double MassKg = 0;
    double SpecificHeatJPerKgK = 0;
    double TemperatureK = 0;
};
struct FHeatExchange
{
    double TemperatureAK = 0;
    double TemperatureBK = 0;
    double HeatAToBJ = 0;
};
GAME_API bool Exchange(const FThermalBody& A, const FThermalBody& B,
    double ConductanceWPerK, double Seconds, FHeatExchange& Out, EFailure& Failure);
GAME_API bool ApplyHeat(const FThermalBody& Body, double HeatJ, double& OutTemperatureK, EFailure& Failure);
}
