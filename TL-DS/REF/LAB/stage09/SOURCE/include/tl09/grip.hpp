// tl09/grip.hpp — standalone constitutive model for the synthetic soft grip.
// This is an independent re-implementation of the layered Neo-Hookean + HGO
// formula recorded in project/Source/Game/CharacterPhysics/MatterSeparationSoftMaterial.cpp
// (commit 2a91c99cdcac42816d200b64bc389c4cb889eeca). It is used here only to
// study behaviour, monotonicity, inverse accuracy and failure modes.
// Synthetic fixture only; no real human injury thresholds.
#pragma once
#include <cstdint>

namespace tl09
{
    struct FMat3
    {
        double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    };

    struct GripLayer
    {
        double fraction = 0.0;
        double muPa = 0.0;
        double lambdaPa = 0.0;
        double fiberK1Pa = 0.0;
        double fiberK2 = 0.0;
        double fiberDir[3] = {1.0, 0.0, 0.0};
    };

    struct GripEval
    {
        double energyDensityJPerM3 = 0.0;
        double pk1[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        double detF = 0.0;
        double fiberI4 = 1.0;
        bool ok = false;
        int failure = 0; // 0 None, 1 InvalidInput, 2 NonFinite
    };

    bool matDeterminant(const double M[3][3], double& outDet);
    bool matInverseTranspose(const double M[3][3], double outInvT[3][3]);
    double neoHookeanEnergy(const double F[3][3], double muPa, double lambdaPa);
    bool neoHookeanPK1(const double F[3][3], double muPa, double lambdaPa, double outP[3][3]);
    double fiberEnergy(const double F[3][3], const double dir[3], double k1Pa, double k2);
    bool fiberPK1(const double F[3][3], const double dir[3], double k1Pa, double k2, double outP[3][3]);
    bool evaluateLayered(const GripLayer* layers, int32_t count, const double F[3][3], GripEval& out);

    // Synthetic grip fixture used by the production source:
    // 3 layers, AreaM2 = 0.003, strain domain [0, 0.5].
    void defaultGripLayers(GripLayer outLayers[3]);
    constexpr double kGripAreaM2 = 0.003;
    constexpr double kGripMaxStrain = 0.5;

    // Returns negative sentinel (-1) on invalid input or out-of-domain strain.
    double gripForceN(double strain);
    // Returns negative sentinel (-1) on invalid input, negative force or
    // force above the admissible maximum. Bisection with 20 steps (final
    // resolution 0.5/2^20 ~= 4.77e-7 strain).
    double gripStrain(double forceN);
}
