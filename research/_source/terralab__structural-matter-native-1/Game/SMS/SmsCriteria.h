#pragma once

#include "SMS/SmsTypes.h"

#include <algorithm>
#include <cmath>
#include <vector>

// Shared frozen-criteria predicates (SPEC thresholds) used by native automation tests.
// They never weaken a gate; mutation tests call them on deliberately corrupted copies.
namespace SmsNative
{
    inline bool SmsCriteriaAffine(double DispErr, double StressErr, double RigidErr)
    {
        return DispErr <= 1e-10 && StressErr <= 1e-8 && RigidErr <= 1e-12;
    }

    inline bool SmsCriteriaE2(double FinestErr, double CoarsestErr, double Limit)
    {
        return FinestErr <= Limit && FinestErr < CoarsestErr;
    }

    struct FSmsE3SeriesVerdict
    {
        bool bPass = false;
        double SpreadRel = 0.0;
        double MeanDevRel = 0.0;
        bool bThroughAll = false;
        bool bEachWithin10Pct = false;
    };

    inline FSmsE3SeriesVerdict SmsCriteriaE3Series(const std::vector<double>& Ratios, bool bThroughAll)
    {
        FSmsE3SeriesVerdict V;
        V.bThroughAll = bThroughAll;
        if (Ratios.empty())
        {
            return V;
        }
        double Min = Ratios[0], Max = Ratios[0], Sum = 0.0;
        bool bWithin = true;
        for (double R : Ratios)
        {
            Min = std::min(Min, R); Max = std::max(Max, R); Sum += R;
            if (std::fabs(R - 1.0) > 0.10) bWithin = false;
        }
        const double Mean = Sum / static_cast<double>(Ratios.size());
        V.bEachWithin10Pct = bWithin;
        V.SpreadRel = Mean != 0.0 ? (Max - Min) / Mean : 0.0;
        V.MeanDevRel = Mean - 1.0;
        V.bPass = bThroughAll && bWithin && V.SpreadRel <= 0.10;
        return V;
    }

    inline bool SmsCriteriaE4Baseline(int Broken, int Fragments, double EFrac, double ClosureRel,
        double ENumOverE0, double K, double UEl, double EPlast, double EDamp)
    {
        const bool bNonNeg = K >= 0.0 && UEl >= 0.0 && EPlast >= 0.0 && EFrac >= 0.0 && EDamp >= 0.0;
        return Broken > 0 && Fragments >= 2 && EFrac > 0.0 && bNonNeg &&
            ClosureRel <= 1e-3 && std::fabs(ENumOverE0) <= 1e-3;
    }

    inline double SmsResidualToE0(double Drift_J, double E0_J)
    {
        if (!std::isfinite(Drift_J) || !std::isfinite(E0_J) || !(E0_J > 0.0)) return std::numeric_limits<double>::quiet_NaN();
        return Drift_J / E0_J;
    }

    inline const char* SmsClassifyVelocityLedger(double E0_J, double Drift_J,
        int Broken, double MaxStrain, double BreakStrain)
    {
        if (!std::isfinite(SmsResidualToE0(Drift_J, E0_J))) return "INVALID";
        const bool bReached = Broken > 0 || MaxStrain >= BreakStrain;
        return bReached ? "FRACTURE" : "NOT_REACHED";
    }
}
