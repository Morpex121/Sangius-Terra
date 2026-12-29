// MatterSeparationSoftMaterial.cpp — analytic PK1 and layered composition.
#include "MatterSeparationSoftMaterial.h"

namespace MatterSeparationRd
{
    double GripForceN(double Strain)
    {
        if(!MrFinite(Strain) || Strain<0. || Strain>.5) return -1.;
        if(Strain==0.) return 0.;
        FLayer Layers[3];
        Layers[0].Kind=ELayerKind::ElasticShell;
        Layers[0].Fraction=.2;
        Layers[0].MuPa=Layers[0].LambdaPa=2.e5;
        Layers[1].Fraction=.7;
        Layers[1].MuPa=Layers[1].LambdaPa=1.e6;
        Layers[2].Kind=ELayerKind::ActiveFiber;
        Layers[2].Fraction=.1;
        Layers[2].MuPa=Layers[2].LambdaPa=5.e5;
        Layers[2].FiberK1Pa=2.e5;
        Layers[2].FiberK2=4.;
        constexpr double AreaM2=.003;
        {
            const double Stretch=1.+Strain;
            const double Lateral=1./sqrt(Stretch);
            const double F[3][3]={{Stretch,0.,0.},{0.,Lateral,0.},{0.,0.,Lateral}};
            FSoftResponse Response;
            if(!MrEvaluateLayered(Layers,3,F,Response)) return -1.;
            const auto& P=Response.FirstPiolaPa.M;
            const double Nominal=P[0][0]-.5*(P[1][1]+P[2][2])*Lateral/Stretch;
            return MrFinite(Nominal)?Nominal*AreaM2:-1.;
        }
    }

    double GripStrain(double ForceN)
    {
        if(!MrFinite(ForceN) || ForceN<0.) return -1.;
        if(ForceN==0.) return 0.;
        double Low=0.,High=.5;
        for(int Step=0;Step<20;++Step)
        {
            const double Trial=Step==0?High:.5*(Low+High);
            const double Force=GripForceN(Trial);
            if(!(Force>=0.)) return -1.;
            if(Force<ForceN)
            {
                if(Step==0) return -1.;
                Low=Trial;
            }
            else High=Trial;
        }
        return .5*(Low+High);
    }

	bool MrDeterminant(const double M[3][3], double& OutDet)
	{
		OutDet = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1])
			- M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0])
			+ M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
		return MrFinite(OutDet);
	}

	bool MrInverseTranspose(const double M[3][3], double OutInvT[3][3])
	{
		double Det = 0.0;
		if (!MrDeterminant(M, Det) || fabs(Det) < 1e-30) { return false; }
		const double Cof[3][3] = {
			{ (M[1][1] * M[2][2] - M[1][2] * M[2][1]), -(M[1][0] * M[2][2] - M[1][2] * M[2][0]), (M[1][0] * M[2][1] - M[1][1] * M[2][0]) },
			{ -(M[0][1] * M[2][2] - M[0][2] * M[2][1]), (M[0][0] * M[2][2] - M[0][2] * M[2][0]), -(M[0][0] * M[2][1] - M[0][1] * M[2][0]) },
			{ (M[0][1] * M[1][2] - M[0][2] * M[1][1]), -(M[0][0] * M[1][2] - M[0][2] * M[1][0]), (M[0][0] * M[1][1] - M[0][1] * M[1][0]) } };
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j) { OutInvT[i][j] = Cof[i][j] / Det; }
		}
		return true;
	}

	double MrNeoHookeanEnergy(const double F[3][3], double MuPa, double LambdaPa)
	{
		double TrC = 0.0;
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j) { TrC += F[i][j] * F[i][j]; }
		}
		double J = 0.0;
		if (!MrDeterminant(F, J) || J <= 0.0) { return 0.0; }
		const double LnJ = log(J);
		return 0.5 * MuPa * (TrC - 3.0) - MuPa * LnJ + 0.5 * LambdaPa * LnJ * LnJ;
	}

	bool MrNeoHookeanPK1(const double F[3][3], double MuPa, double LambdaPa, double OutP[3][3])
	{
		double J = 0.0;
		double InvT[3][3];
		if (!MrDeterminant(F, J) || J <= 0.0 || !MrInverseTranspose(F, InvT)) { return false; }
		const double LnJ = log(J);
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j)
			{
				OutP[i][j] = MuPa * (F[i][j] - InvT[i][j]) + LambdaPa * LnJ * InvT[i][j];
			}
		}
		return true;
	}

	double MrFiberEnergy(const double F[3][3], const FVec3& FiberDir, double K1Pa, double K2)
	{
		if (!(K1Pa > 0.0) || !(K2 > 0.0)) { return 0.0; }
		double FA[3];
		for (int32_t i = 0; i < 3; ++i)
		{
			FA[i] = F[i][0] * FiberDir.X + F[i][1] * FiberDir.Y + F[i][2] * FiberDir.Z;
		}
		const double I4 = FA[0] * FA[0] + FA[1] * FA[1] + FA[2] * FA[2];
		const double X = I4 - 1.0;
		return (K1Pa / (2.0 * K2)) * (exp(K2 * X * X) - 1.0);
	}

	bool MrFiberPK1(const double F[3][3], const FVec3& FiberDir, double K1Pa, double K2, double OutP[3][3])
	{
		double FA[3];
		for (int32_t i = 0; i < 3; ++i)
		{
			FA[i] = F[i][0] * FiberDir.X + F[i][1] * FiberDir.Y + F[i][2] * FiberDir.Z;
		}
		const double I4 = FA[0] * FA[0] + FA[1] * FA[1] + FA[2] * FA[2];
		const double X = I4 - 1.0;
		const double DW = (K1Pa > 0.0 && K2 > 0.0) ? K1Pa * X * exp(K2 * X * X) : 0.0;
		const double Dir[3] = { FiberDir.X, FiberDir.Y, FiberDir.Z };
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j)
			{
				OutP[i][j] = 2.0 * DW * FA[i] * Dir[j];
			}
		}
		return true;
	}

	bool MrAccumulateLayer(const FLayer& Layer, const double F[3][3], double& InOutEnergy,
		double InOutP[3][3], FSoftResponse& Out)
	{
		if (Layer.Fraction < 0.0 || !(Layer.Fraction <= 1.0 + 1e-12)) { Out.Failure = EFailure::InvalidInput; return false; }
		double Pnh[3][3], Pf[3][3];
		if (!MrNeoHookeanPK1(F, Layer.MuPa, Layer.LambdaPa, Pnh)) { Out.Failure = EFailure::NonFinite; return false; }
		const double Enh = MrNeoHookeanEnergy(F, Layer.MuPa, Layer.LambdaPa);
		const double Ef = MrFiberEnergy(F, Layer.FiberDir, Layer.FiberK1Pa, Layer.FiberK2);
		if (!MrFiberPK1(F, Layer.FiberDir, Layer.FiberK1Pa, Layer.FiberK2, Pf)) { Out.Failure = EFailure::NonFinite; return false; }
		const double W = Layer.Fraction;
		InOutEnergy += W * (Enh + Ef);
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j) { InOutP[i][j] += W * (Pnh[i][j] + Pf[i][j]); }
		}
		return true;
	}

	bool MrEvaluateLayered(const FLayer* Layers, int32_t LayerCount, const double F[3][3], FSoftResponse& Out)
	{
		Out = FSoftResponse{};
		if (!Layers || LayerCount <= 0 || LayerCount > 16) { Out.Failure = EFailure::InvalidInput; return false; }
		double Sum = 0.0;
		for (int32_t i = 0; i < 3; ++i)
		{
			for (int32_t j = 0; j < 3; ++j)
			{
				if (!MrFinite(F[i][j])) { Out.Failure = EFailure::NonFinite; return false; }
				Out.FirstPiolaPa.M[i][j] = 0.0;
			}
		}
		for (int32_t l = 0; l < LayerCount; ++l)
		{
			Sum += Layers[l].Fraction;
			if (!MrAccumulateLayer(Layers[l], F, Out.EnergyDensityJPerM3, Out.FirstPiolaPa.M, Out))
			{
				return false;
			}
		}
		if (fabs(Sum - 1.0) > 1e-9) { Out.Failure = EFailure::InvalidInput; return false; }
		if (!MrDeterminant(F, Out.DetF) || Out.DetF <= 0.0) { Out.Failure = EFailure::NonFinite; return false; }
		// fiber I4 for first fiber layer (diagnostic)
		for (int32_t l = 0; l < LayerCount; ++l)
		{
			if (Layers[l].FiberK1Pa > 0.0)
			{
				const FVec3 A = Layers[l].FiberDir;
				double FA[3];
				for (int32_t i = 0; i < 3; ++i) { FA[i] = F[i][0] * A.X + F[i][1] * A.Y + F[i][2] * A.Z; }
				Out.FiberI4 = FA[0] * FA[0] + FA[1] * FA[1] + FA[2] * FA[2];
				break;
			}
		}
		Out.Failure = EFailure::None;
		return true;
	}
}
