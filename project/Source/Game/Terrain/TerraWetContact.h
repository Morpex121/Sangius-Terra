#pragma once
#include "CoreMinimal.h"
class UMaterialStateComponent;
namespace TerraWetContact
{
    void Exchange(UMaterialStateComponent* Hot, UMaterialStateComponent* Water,
        double WaterKg, double LocalHeatCarryJ, double Fraction, double Dt,
        double& Seconds,double& FractionJ,TFunctionRef<void(double)> Deposit);
}
