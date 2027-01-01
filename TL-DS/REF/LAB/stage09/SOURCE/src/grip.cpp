// tl09/grip.cpp — standalone layered soft grip constitutive model.
#include "tl09/grip.hpp"
#include <cmath>

namespace tl09
{
    bool matDeterminant(const double M[3][3], double& outDet)
    {
        outDet = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
            - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
            + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
        return std::isfinite(outDet) != 0;
    }

    bool matInverseTranspose(const double M[3][3], double outInvT[3][3])
    {
        double det = 0.0;
        if (!matDeterminant(M, det) || std::fabs(det) < 1e-30) return false;
        const double cof[3][3] = {
            {(M[1][1] * M[2][2] - M[1][2] * M[2][1]), -(M[1][0] * M[2][2] - M[1][2] * M[2][0]), (M[1][0] * M[2][1] - M[1][1] * M[2][0])},
            {-(M[0][1] * M[2][2] - M[0][2] * M[2][1]), (M[0][0] * M[2][2] - M[0][2] * M[2][0]), -(M[0][0] * M[2][1] - M[0][1] * M[2][0])},
            {(M[0][1] * M[1][2] - M[0][2] * M[1][1]), -(M[0][0] * M[1][2] - M[0][2] * M[1][0]), (M[0][0] * M[1][1] - M[0][1] * M[1][0])}};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                outInvT[i][j] = cof[i][j] / det;
        return true;
    }

    double neoHookeanEnergy(const double F[3][3], double muPa, double lambdaPa)
    {
        double trC = 0.0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                trC += F[i][j] * F[i][j];
        double J = 0.0;
        if (!matDeterminant(F, J) || J <= 0.0) return 0.0;
        const double lnJ = std::log(J);
        return 0.5 * muPa * (trC - 3.0) - muPa * lnJ + 0.5 * lambdaPa * lnJ * lnJ;
    }

    bool neoHookeanPK1(const double F[3][3], double muPa, double lambdaPa, double outP[3][3])
    {
        double J = 0.0;
        double invT[3][3];
        if (!matDeterminant(F, J) || J <= 0.0 || !matInverseTranspose(F, invT)) return false;
        const double lnJ = std::log(J);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                outP[i][j] = muPa * (F[i][j] - invT[i][j]) + lambdaPa * lnJ * invT[i][j];
        return true;
    }

    double fiberEnergy(const double F[3][3], const double dir[3], double k1Pa, double k2)
    {
        if (!(k1Pa > 0.0) || !(k2 > 0.0)) return 0.0;
        double fa[3];
        for (int i = 0; i < 3; ++i)
            fa[i] = F[i][0] * dir[0] + F[i][1] * dir[1] + F[i][2] * dir[2];
        const double i4 = fa[0] * fa[0] + fa[1] * fa[1] + fa[2] * fa[2];
        const double x = i4 - 1.0;
        return (k1Pa / (2.0 * k2)) * (std::exp(k2 * x * x) - 1.0);
    }

    bool fiberPK1(const double F[3][3], const double dir[3], double k1Pa, double k2, double outP[3][3])
    {
        double fa[3];
        for (int i = 0; i < 3; ++i)
            fa[i] = F[i][0] * dir[0] + F[i][1] * dir[1] + F[i][2] * dir[2];
        const double i4 = fa[0] * fa[0] + fa[1] * fa[1] + fa[2] * fa[2];
        const double x = i4 - 1.0;
        const double dw = (k1Pa > 0.0 && k2 > 0.0) ? k1Pa * x * std::exp(k2 * x * x) : 0.0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                outP[i][j] = 2.0 * dw * fa[i] * dir[j];
        return true;
    }

    static bool accumulateLayer(const GripLayer& layer, const double F[3][3], double& inOutEnergy,
        double inOutP[3][3], GripEval& out)
    {
        if (layer.fraction < 0.0 || !(layer.fraction <= 1.0 + 1e-12))
        {
            out.failure = 1;
            return false;
        }
        double pnh[3][3], pf[3][3];
        if (!neoHookeanPK1(F, layer.muPa, layer.lambdaPa, pnh)) { out.failure = 2; return false; }
        const double enh = neoHookeanEnergy(F, layer.muPa, layer.lambdaPa);
        const double ef = fiberEnergy(F, layer.fiberDir, layer.fiberK1Pa, layer.fiberK2);
        if (!fiberPK1(F, layer.fiberDir, layer.fiberK1Pa, layer.fiberK2, pf)) { out.failure = 2; return false; }
        const double w = layer.fraction;
        inOutEnergy += w * (enh + ef);
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                inOutP[i][j] += w * (pnh[i][j] + pf[i][j]);
        return true;
    }

    bool evaluateLayered(const GripLayer* layers, int32_t count, const double F[3][3], GripEval& out)
    {
        out = GripEval{};
        if (!layers || count <= 0 || count > 16) { out.failure = 1; return false; }
        double sum = 0.0;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
            {
                if (!std::isfinite(F[i][j])) { out.failure = 2; return false; }
                out.pk1[i][j] = 0.0;
            }
        for (int l = 0; l < count; ++l)
        {
            sum += layers[l].fraction;
            if (!accumulateLayer(layers[l], F, out.energyDensityJPerM3, out.pk1, out)) return false;
        }
        if (std::fabs(sum - 1.0) > 1e-9) { out.failure = 1; return false; }
        if (!matDeterminant(F, out.detF) || out.detF <= 0.0) { out.failure = 2; return false; }
        for (int l = 0; l < count; ++l)
        {
            if (layers[l].fiberK1Pa > 0.0)
            {
                const double* a = layers[l].fiberDir;
                double fa[3];
                for (int i = 0; i < 3; ++i) fa[i] = F[i][0] * a[0] + F[i][1] * a[1] + F[i][2] * a[2];
                out.fiberI4 = fa[0] * fa[0] + fa[1] * fa[1] + fa[2] * fa[2];
                break;
            }
        }
        out.failure = 0;
        out.ok = true;
        return true;
    }

    void defaultGripLayers(GripLayer outLayers[3])
    {
        outLayers[0] = GripLayer{};
        outLayers[0].fraction = 0.2;
        outLayers[0].muPa = 2.0e5;
        outLayers[0].lambdaPa = 2.0e5;
        outLayers[1] = GripLayer{};
        outLayers[1].fraction = 0.7;
        outLayers[1].muPa = 1.0e6;
        outLayers[1].lambdaPa = 1.0e6;
        outLayers[2] = GripLayer{};
        outLayers[2].fraction = 0.1;
        outLayers[2].muPa = 5.0e5;
        outLayers[2].lambdaPa = 5.0e5;
        outLayers[2].fiberK1Pa = 2.0e5;
        outLayers[2].fiberK2 = 4.0;
        outLayers[2].fiberDir[0] = 1.0;
        outLayers[2].fiberDir[1] = 0.0;
        outLayers[2].fiberDir[2] = 0.0;
    }

    double gripForceN(double strain)
    {
        if (!std::isfinite(strain) || strain < 0.0 || strain > kGripMaxStrain) return -1.0;
        if (strain == 0.0) return 0.0;
        GripLayer layers[3];
        defaultGripLayers(layers);
        const double stretch = 1.0 + strain;
        const double lateral = 1.0 / std::sqrt(stretch);
        const double F[3][3] = {{stretch, 0.0, 0.0}, {0.0, lateral, 0.0}, {0.0, 0.0, lateral}};
        GripEval ev;
        if (!evaluateLayered(layers, 3, F, ev)) return -1.0;
        const auto& P = ev.pk1;
        const double nominal = P[0][0] - 0.5 * (P[1][1] + P[2][2]) * lateral / stretch;
        return std::isfinite(nominal) ? nominal * kGripAreaM2 : -1.0;
    }

    double gripStrain(double forceN)
    {
        if (!std::isfinite(forceN) || forceN < 0.0) return -1.0;
        if (forceN == 0.0) return 0.0;
        double low = 0.0, high = kGripMaxStrain;
        for (int step = 0; step < 20; ++step)
        {
            const double trial = (step == 0) ? high : 0.5 * (low + high);
            const double force = gripForceN(trial);
            if (!(force >= 0.0)) return -1.0;
            if (force < forceN)
            {
                if (step == 0) return -1.0; // beyond admissible maximum force
                low = trial;
            }
            else
            {
                high = trial;
            }
        }
        return 0.5 * (low + high);
    }
}
