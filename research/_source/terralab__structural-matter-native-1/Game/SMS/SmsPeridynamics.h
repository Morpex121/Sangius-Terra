#pragma once

#include "SMS/SmsLattice.h"
#include "SMS/SmsTypes.h"

#include <utility>
#include <vector>

namespace SmsNative
{
    struct FSmsPdMesh
    {
        std::vector<FVec2> Nodes;
        std::vector<int> Bi;
        std::vector<int> Bj;
        std::vector<double> Volume;
        double Dx = 0.0;
        double Delta = 0.0;
        double CellArea = 0.0;
    };

    FSmsPdMesh SmsBuildPdStrip(double Lx, double Ly, double Dx, double Delta, double Thickness);
    void SmsPdHorizonBonds(const std::vector<FVec2>& Nodes, double A, double HorizonFactor,
        std::vector<std::pair<int, int>>& OutBonds);

    struct FSmsPdAffineResult
    {
        bool bOk = false;
        int NNodes = 0;
        int NBonds = 0;
        int NBondsPerCell = 0;
        int NFreeNodes = 0;
        double K_Nm = 0.0;
        FSmsLatticeConstants Constants;
        double DispRelError = 0.0;
        double FreeForceResidualRel = 0.0;
        std::array<double, 3> StressVirial = {{0.0, 0.0, 0.0}};
        std::array<double, 3> StressAnalytic = {{0.0, 0.0, 0.0}};
        double StressRelError = 0.0;
        double RigidMotionStressRel = 0.0;
    };
    FSmsPdAffineResult SmsPdAffinePatch(double A = 0.02, int Nx = 14, int Ny = 12,
        double E = 30.0e9, double HorizonFactor = 3.0, double Thickness = 1.0);
    std::vector<FSmsBeamRow> SmsPdCantilever(const std::vector<double>& Spacings,
        double L = 0.5, double H = 0.05, double P = 1000.0, double E = 30.0e9,
        double HorizonFactor = 3.0, double Thickness = 1.0);

    // State-based linear PD affine check (HIGH-05): exposes the preserved FAIL.
    std::vector<FVec2> SmsStateBasedForce(const std::vector<FVec2>& X,
        const std::vector<int>& Bi, const std::vector<int>& Bj, const std::vector<double>& V,
        double K2, double Mu, const std::vector<FVec2>& U);

    struct FSmsStateBasedCheck
    {
        bool bOk = false;
        double URelErr = 0.0;
        double SxxLocal = 0.0;
        double SxxVirial = 0.0;
        double SyyVirial = 0.0;
        double ForceBalanceFreeRel = 0.0;
        double RigidMotionForceRel = 0.0;
        double TotalInternalForceRel = 0.0;
        int CgIters = 0;
        double RelRes = 0.0;
        bool bAffinePass = false;
        ESmsStatus Status = ESmsStatus::Blocked;
    };
    FSmsStateBasedCheck SmsRunStateBasedAffineCheck();
}
