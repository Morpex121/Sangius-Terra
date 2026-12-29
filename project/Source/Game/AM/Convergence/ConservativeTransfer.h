#pragma once

namespace TerraTransfer
{
    bool AuditCharge(double MassKg, double Kelvin, double Source, double Distributed);
    // One owner. These two values are projections onto homogeneous child volumes.
    bool SplitCharge(float Charge, double VolumeA, double VolumeB, float& A, float& B);
    double JouleHeat(double Conductance, double VoltageSquaredSeconds, double Seconds);
    double SteamPressure(double Moles, double Kelvin, double VolumeM3, double GasConstant);
}
