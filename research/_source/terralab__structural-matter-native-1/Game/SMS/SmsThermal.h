#pragma once

#include "SMS/SmsTypes.h"

namespace SmsNative
{
    struct FSmsThermoShockResult
    {
        bool bOk = false;
        double TSurface_K = 0.0;
        double TBack_K = 0.0;
        double Diffusivity_m2s = 0.0;
        double L2ErfcRel = 0.0;
        double FirstElementT_K = 0.0;
        double FirstElementSyyFem_Pa = 0.0;
        double FirstElementOracle_Pa = 0.0;
        double FirstElementRelErr = 0.0;
        double SurfaceSyyExtrapFem_Pa = 0.0;
        double OraclePlaneStrainSurface_Pa = 0.0;
        double SurfaceExtrapRelErr = 0.0;
        ESmsStatus Status = ESmsStatus::Measured;
    };

    // HIGH-06 independent thermoelastic FEM check: 1D implicit heat profile + 1D linear
    // FEM with constrained y,z and free x (except origin). Stress is MEASURED against the
    // independent analytic plane-strain constraint, not set from a tautological oracle.
    FSmsThermoShockResult SmsThermoShockC4eFixed(double L = 0.1, int N = 100,
        double TEnd = 2.0, double Dt = 0.005, double T0 = 293.15, double Ts = 393.15,
        double E = 70.0e9, double Nu = 0.33, double Alpha = 2.3e-5,
        double Rho = 2700.0, double Cp = 900.0, double Kth = 200.0);
}
