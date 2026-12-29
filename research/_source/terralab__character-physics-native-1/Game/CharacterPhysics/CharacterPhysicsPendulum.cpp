#include "CharacterPhysicsPendulum.h"

namespace CharPhysPendulumDetail
{
	using CharacterPhysicsNative::FPendulumState;
	using CharacterPhysicsNative::FDoublePendulumState;
	using CharacterPhysicsNative::FDoublePendulumDeriv;
	using CharacterPhysicsNative::FDoublePendulumParams;

	double Hypot(double X, double Y)
	{
		return FMath::Sqrt(X * X + Y * Y);
	}

	FPendulumState PendulumRhs(const FPendulumState& Y, double Length, double G)
	{
		FPendulumState Out;
		Out.Theta = Y.Omega;
		Out.Omega = -(G / Length) * FMath::Sin(Y.Theta);
		return Out;
	}

	FDoublePendulumState AddScaled(const FDoublePendulumState& Y, const FDoublePendulumDeriv& D, double Scale)
	{
		FDoublePendulumState Out;
		Out.Theta1 = Y.Theta1 + Scale * D.DTheta1;
		Out.Omega1 = Y.Omega1 + Scale * D.DOmega1;
		Out.Theta2 = Y.Theta2 + Scale * D.DTheta2;
		Out.Omega2 = Y.Omega2 + Scale * D.DOmega2;
		return Out;
	}

	FDoublePendulumState RK4StepDouble(const FDoublePendulumState& Y, const FDoublePendulumParams& P,
		bool bUseLagrangian, double Dt)
	{
		FDoublePendulumDeriv K1 = bUseLagrangian
			? CharacterPhysicsNative::DoublePendulumRhsLagrangian(Y, P)
			: CharacterPhysicsNative::DoublePendulumRhsClosed(Y, P);
		FDoublePendulumDeriv K2 = bUseLagrangian
			? CharacterPhysicsNative::DoublePendulumRhsLagrangian(AddScaled(Y, K1, 0.5 * Dt), P)
			: CharacterPhysicsNative::DoublePendulumRhsClosed(AddScaled(Y, K1, 0.5 * Dt), P);
		FDoublePendulumDeriv K3 = bUseLagrangian
			? CharacterPhysicsNative::DoublePendulumRhsLagrangian(AddScaled(Y, K2, 0.5 * Dt), P)
			: CharacterPhysicsNative::DoublePendulumRhsClosed(AddScaled(Y, K2, 0.5 * Dt), P);
		FDoublePendulumDeriv K4 = bUseLagrangian
			? CharacterPhysicsNative::DoublePendulumRhsLagrangian(AddScaled(Y, K3, Dt), P)
			: CharacterPhysicsNative::DoublePendulumRhsClosed(AddScaled(Y, K3, Dt), P);
		const double C = Dt / 6.0;
		FDoublePendulumState Out;
		Out.Theta1 = Y.Theta1 + C * (K1.DTheta1 + 2.0 * K2.DTheta1 + 2.0 * K3.DTheta1 + K4.DTheta1);
		Out.Omega1 = Y.Omega1 + C * (K1.DOmega1 + 2.0 * K2.DOmega1 + 2.0 * K3.DOmega1 + K4.DOmega1);
		Out.Theta2 = Y.Theta2 + C * (K1.DTheta2 + 2.0 * K2.DTheta2 + 2.0 * K3.DTheta2 + K4.DTheta2);
		Out.Omega2 = Y.Omega2 + C * (K1.DOmega2 + 2.0 * K2.DOmega2 + 2.0 * K3.DOmega2 + K4.DOmega2);
		return Out;
	}

	double MaxStateDiff(const FDoublePendulumState& A, const FDoublePendulumState& B)
	{
		const double D1 = FMath::Abs(A.Theta1 - B.Theta1);
		const double D2 = FMath::Abs(A.Omega1 - B.Omega1);
		const double D3 = FMath::Abs(A.Theta2 - B.Theta2);
		const double D4 = FMath::Abs(A.Omega2 - B.Omega2);
		return FMath::Max(FMath::Max(D1, D2), FMath::Max(D3, D4));
	}

	bool StateFinite(const FPendulumState& S)
	{
		return FMath::IsFinite(S.Theta) && FMath::IsFinite(S.Omega);
	}

	bool StateFinite(const FDoublePendulumState& S)
	{
		return FMath::IsFinite(S.Theta1) && FMath::IsFinite(S.Omega1)
			&& FMath::IsFinite(S.Theta2) && FMath::IsFinite(S.Omega2);
	}
}

namespace CharacterPhysicsNative
{
	FPendulumState RK4StepPendulum(const FPendulumState& In, double Length, double G, double Dt)
	{
		const FPendulumState K1 = CharPhysPendulumDetail::PendulumRhs(In, Length, G);
		FPendulumState Y2; Y2.Theta = In.Theta + 0.5 * Dt * K1.Theta; Y2.Omega = In.Omega + 0.5 * Dt * K1.Omega;
		const FPendulumState K2 = CharPhysPendulumDetail::PendulumRhs(Y2, Length, G);
		FPendulumState Y3; Y3.Theta = In.Theta + 0.5 * Dt * K2.Theta; Y3.Omega = In.Omega + 0.5 * Dt * K2.Omega;
		const FPendulumState K3 = CharPhysPendulumDetail::PendulumRhs(Y3, Length, G);
		FPendulumState Y4; Y4.Theta = In.Theta + Dt * K3.Theta; Y4.Omega = In.Omega + Dt * K3.Omega;
		const FPendulumState K4 = CharPhysPendulumDetail::PendulumRhs(Y4, Length, G);
		FPendulumState Out;
		Out.Theta = In.Theta + (Dt / 6.0) * (K1.Theta + 2.0 * K2.Theta + 2.0 * K3.Theta + K4.Theta);
		Out.Omega = In.Omega + (Dt / 6.0) * (K1.Omega + 2.0 * K2.Omega + 2.0 * K3.Omega + K4.Omega);
		return Out;
	}

	double PendulumEnergyJ(const FPendulumState& State, double MassKg, double Length, double G)
	{
		const double Speed = Length * State.Omega;
		return 0.5 * MassKg * Speed * Speed - MassKg * G * Length * FMath::Cos(State.Theta);
	}

	FPendulumState SimulatePendulumScalar(double Theta0, double Omega0, double Length,
		double G, double Dt, double Duration)
	{
		FPendulumState State; State.Theta = Theta0; State.Omega = Omega0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			State = RK4StepPendulum(State, Length, G, Dt);
		}
		return State;
	}

	bool RunPendulumScenario(FPendulumSummary& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		const double L = 0.8, M = 1.5, G = G0;
		const double Theta0Lin = 0.02, Dt = 1.e-3, Duration = 5.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		const double OmegaNatural = FMath::Sqrt(G / L);
		FPendulumState Lin; Lin.Theta = Theta0Lin; Lin.Omega = 0.0;
		double MaxErrLin = 0.0;
		double ZeroT = -1.0;
		for (int32 I = 0; I <= Steps; ++I)
		{
			const double T = I * Dt;
			MaxErrLin = FMath::Max(MaxErrLin, FMath::Abs(Lin.Theta - Theta0Lin * FMath::Cos(OmegaNatural * T)));
			if (I < Steps)
			{
				const FPendulumState Next = RK4StepPendulum(Lin, L, G, Dt);
				if (ZeroT < 0.0 && Lin.Theta >= 0.0 && Next.Theta < 0.0)
				{
					ZeroT = T + Dt * (Lin.Theta / (Lin.Theta - Next.Theta));
				}
				Lin = Next;
			}
		}
		const double PeriodAnalytic = 2.0 * Pi * FMath::Sqrt(L / G);
		const double PeriodMeasured = ZeroT >= 0.0 ? 4.0 * ZeroT : 0.0;
		const double PeriodRel = ZeroT >= 0.0 ? FMath::Abs(PeriodMeasured - PeriodAnalytic) / PeriodAnalytic : 1.0;

		const double Theta0Nl = 1.2;
		FPendulumState Nl; Nl.Theta = Theta0Nl; Nl.Omega = 0.0;
		const double E0 = PendulumEnergyJ(Nl, M, L, G);
		double MaxEnergyDrift = 0.0;
		for (int32 I = 0; I <= Steps; ++I)
		{
			MaxEnergyDrift = FMath::Max(MaxEnergyDrift, FMath::Abs(PendulumEnergyJ(Nl, M, L, G) - E0));
			if (I < Steps)
			{
				Nl = RK4StepPendulum(Nl, L, G, Dt);
			}
		}

		const double DtHighRes = 1.e-5;
		const int32 Stride = FMath::RoundToInt(Dt / DtHighRes);
		FPendulumState NlCompare; NlCompare.Theta = Theta0Nl; NlCompare.Omega = 0.0;
		FPendulumState HighRes; HighRes.Theta = Theta0Nl; HighRes.Omega = 0.0;
		double MaxErrHighRes = 0.0;
		for (int32 I = 0; I <= Steps; ++I)
		{
			MaxErrHighRes = FMath::Max(MaxErrHighRes, FMath::Abs(NlCompare.Theta - HighRes.Theta));
			if (I < Steps)
			{
				NlCompare = RK4StepPendulum(NlCompare, L, G, Dt);
				for (int32 Sub = 0; Sub < Stride; ++Sub)
				{
					HighRes = RK4StepPendulum(HighRes, L, G, DtHighRes);
				}
			}
		}

		Out.MaxAbsThetaErrorLinearRad = MaxErrLin;
		Out.PeriodRelError = PeriodRel;
		Out.NonlinearEnergyRelativeDrift = MaxEnergyDrift / FMath::Abs(E0);
		Out.NonlinearStateErrorHighResRad = MaxErrHighRes;
		Out.PeriodMeasuredS = PeriodMeasured;
		Out.PeriodAnalyticS = PeriodAnalytic;
		Out.E0J = E0;
		Out.bFinite = FMath::IsFinite(Out.MaxAbsThetaErrorLinearRad)
			&& FMath::IsFinite(Out.PeriodRelError)
			&& FMath::IsFinite(Out.NonlinearEnergyRelativeDrift)
			&& FMath::IsFinite(Out.NonlinearStateErrorHighResRad);
		if (!Out.bFinite)
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		return true;
	}

	FDoublePendulumDeriv DoublePendulumRhsClosed(const FDoublePendulumState& Y, const FDoublePendulumParams& P)
	{
		const double T1 = Y.Theta1, W1 = Y.Omega1, T2 = Y.Theta2, W2 = Y.Omega2;
		const double D = T1 - T2;
		const double Den = 2.0 * P.M1 + P.M2 - P.M2 * FMath::Cos(2.0 * D);
		FDoublePendulumDeriv Out;
		Out.DTheta1 = W1;
		Out.DOmega1 = (
			-P.G * (2.0 * P.M1 + P.M2) * FMath::Sin(T1)
			- P.M2 * P.G * FMath::Sin(T1 - 2.0 * T2)
			- 2.0 * FMath::Sin(D) * P.M2 * (W2 * W2 * P.L2 + W1 * W1 * P.L1 * FMath::Cos(D))
		) / (P.L1 * Den);
		Out.DTheta2 = W2;
		Out.DOmega2 = (
			2.0 * FMath::Sin(D)
			* (W1 * W1 * P.L1 * (P.M1 + P.M2) + P.G * (P.M1 + P.M2) * FMath::Cos(T1)
				+ W2 * W2 * P.L2 * P.M2 * FMath::Cos(D))
		) / (P.L2 * Den);
		return Out;
	}

	FDoublePendulumDeriv DoublePendulumRhsLagrangian(const FDoublePendulumState& Y, const FDoublePendulumParams& P)
	{
		const double T1 = Y.Theta1, W1 = Y.Omega1, T2 = Y.Theta2, W2 = Y.Omega2;
		const double D = T1 - T2;
		const double C = FMath::Cos(D);
		const double S = FMath::Sin(D);
		const double M11 = (P.M1 + P.M2) * P.L1 * P.L1;
		const double M12 = P.M2 * P.L1 * P.L2 * C;
		const double M22 = P.M2 * P.L2 * P.L2;
		const double RHS1 = -P.M2 * P.L1 * P.L2 * S * W2 * W2 - (P.M1 + P.M2) * P.G * P.L1 * FMath::Sin(T1);
		const double RHS2 = P.M2 * P.L1 * P.L2 * S * W1 * W1 - P.M2 * P.G * P.L2 * FMath::Sin(T2);
		const double Det = M11 * M22 - M12 * M12;
		FDoublePendulumDeriv Out;
		Out.DTheta1 = W1;
		Out.DOmega1 = (RHS1 * M22 - M12 * RHS2) / Det;
		Out.DTheta2 = W2;
		Out.DOmega2 = (M11 * RHS2 - M12 * RHS1) / Det;
		return Out;
	}

	FDoublePendulumState DoublePendulumRK4Step(const FDoublePendulumState& Y,
		const FDoublePendulumParams& P, bool bUseLagrangian, double Dt)
	{
		return CharPhysPendulumDetail::RK4StepDouble(Y, P, bUseLagrangian, Dt);
	}

	double DoublePendulumEnergyJ(const FDoublePendulumState& Y, const FDoublePendulumParams& P)
	{
		const double T1 = Y.Theta1, W1 = Y.Omega1, T2 = Y.Theta2, W2 = Y.Omega2;
		const double Kinetic = 0.5 * (P.M1 + P.M2) * P.L1 * P.L1 * W1 * W1
			+ 0.5 * P.M2 * P.L2 * P.L2 * W2 * W2
			+ P.M2 * P.L1 * P.L2 * W1 * W2 * FMath::Cos(T1 - T2);
		const double Potential = -(P.M1 + P.M2) * P.G * P.L1 * FMath::Cos(T1)
			- P.M2 * P.G * P.L2 * FMath::Cos(T2);
		return Kinetic + Potential;
	}

	FPlanarPoint DoublePendulumTipM(const FDoublePendulumState& Y, double L1, double L2)
	{
		FPlanarPoint Out;
		Out.X = L1 * FMath::Sin(Y.Theta1) + L2 * FMath::Sin(Y.Theta2);
		Out.Y = -L1 * FMath::Cos(Y.Theta1) - L2 * FMath::Cos(Y.Theta2);
		return Out;
	}

	FDoublePendulumState SimulateDoublePendulum(const FDoublePendulumState& Y0,
		const FDoublePendulumParams& P, bool bUseLagrangian, double Dt, double Duration)
	{
		FDoublePendulumState Y = Y0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			Y = DoublePendulumRK4Step(Y, P, bUseLagrangian, Dt);
		}
		return Y;
	}

	bool RunDoublePendulumScenario(FDoublePendulumSummary& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		FDoublePendulumParams P;
		FDoublePendulumState Y0; Y0.Theta1 = 1.1; Y0.Omega1 = 0.0; Y0.Theta2 = 0.4; Y0.Omega2 = 0.0;
		const double Dt = 1.e-3, Duration = 3.0;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		FDoublePendulumState Closed = Y0, Lagr = Y0;
		const double E0 = DoublePendulumEnergyJ(Y0, P);
		double MaxErrLagr = 0.0, MaxErrHighRes = 0.0, MaxEnergyDrift = 0.0;
		const double DtHighRes = 1.e-5;
		const int32 Stride = FMath::RoundToInt(Dt / DtHighRes);
		FDoublePendulumState HighRes = Y0;
		for (int32 I = 0; I <= Steps; ++I)
		{
			MaxErrLagr = FMath::Max(MaxErrLagr, CharPhysPendulumDetail::MaxStateDiff(Closed, Lagr));
			MaxErrHighRes = FMath::Max(MaxErrHighRes, CharPhysPendulumDetail::MaxStateDiff(Closed, HighRes));
			MaxEnergyDrift = FMath::Max(MaxEnergyDrift, FMath::Abs(DoublePendulumEnergyJ(Closed, P) - E0));
			if (I < Steps)
			{
				Closed = DoublePendulumRK4Step(Closed, P, false, Dt);
				Lagr = DoublePendulumRK4Step(Lagr, P, true, Dt);
				for (int32 Sub = 0; Sub < Stride; ++Sub)
				{
					HighRes = DoublePendulumRK4Step(HighRes, P, false, DtHighRes);
				}
			}
		}
		Out.StateErrorClosedVsLagrangianRad = MaxErrLagr;
		Out.StateErrorVsHighResRad = MaxErrHighRes;
		Out.EnergyRelativeDrift = MaxEnergyDrift / FMath::Max(1.e-12, FMath::Abs(E0));
		Out.bFinite = FMath::IsFinite(Out.StateErrorClosedVsLagrangianRad)
			&& FMath::IsFinite(Out.StateErrorVsHighResRad)
			&& FMath::IsFinite(Out.EnergyRelativeDrift);
		if (!Out.bFinite)
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		return true;
	}

	FPlanarPoint StaticLimbTorquesNm(double Theta1, double Theta2, double M1, double M2,
		double L1, double L2, double G)
	{
		FPlanarPoint Out;
		Out.X = (M1 + M2) * G * L1 * FMath::Cos(Theta1);
		Out.Y = M2 * G * L2 * FMath::Cos(Theta2);
		return Out;
	}

	FStaticLimbResult SimulateStaticLimb(double Theta1Des, double Theta2Des, double M1,
		double M2, double L1, double L2, double G, double Dt, double Duration,
		double InitialOffset1, double InitialOffset2)
	{
		FStaticLimbResult Out;
		double T1 = Theta1Des + InitialOffset1;
		double T2 = Theta2Des + InitialOffset2;
		double W1 = 0.0, W2 = 0.0;
		const double M11 = (M1 + M2) * L1 * L1;
		const double M12Base = M2 * L1 * L2;
		const double M22 = M2 * L2 * L2;
		const double Kp1 = 900.0 * M11;
		const double Kd1 = 60.0 * M11;
		const double Kp2 = 900.0 * M22;
		const double Kd2 = 60.0 * M22;
		const int32 Steps = FMath::RoundToInt(Duration / Dt);
		double MaxErr = 0.0;
		for (int32 I = 0; I < Steps; ++I)
		{
			const double C = FMath::Cos(T1 - T2);
			const double S = FMath::Sin(T1 - T2);
			const double M12 = M12Base * C;
			const double H1 = M2 * L1 * L2 * S * W2 * W2 + (M1 + M2) * G * L1 * FMath::Cos(T1);
			const double H2 = -M2 * L1 * L2 * S * W1 * W1 + M2 * G * L2 * FMath::Cos(T2);
			const double Tau1 = (M1 + M2) * G * L1 * FMath::Cos(Theta1Des) + Kp1 * (Theta1Des - T1) - Kd1 * W1;
			const double Tau2 = M2 * G * L2 * FMath::Cos(Theta2Des) + Kp2 * (Theta2Des - T2) - Kd2 * W2;
			const double R1 = Tau1 - H1;
			const double R2 = Tau2 - H2;
			const double Det = M11 * M22 - M12 * M12;
			const double A1 = (R1 * M22 - M12 * R2) / Det;
			const double A2 = (M11 * R2 - M12 * R1) / Det;
			W1 += A1 * Dt;
			W2 += A2 * Dt;
			T1 += W1 * Dt;
			T2 += W2 * Dt;
			MaxErr = FMath::Max(MaxErr, FMath::Max(FMath::Abs(T1 - Theta1Des), FMath::Abs(T2 - Theta2Des)));
		}
		Out.Theta1 = T1; Out.Theta2 = T2; Out.Omega1 = W1; Out.Omega2 = W2;
		Out.MaxAngleErrorRad = MaxErr;
		Out.Tau1FinalNm = (M1 + M2) * G * L1 * FMath::Cos(Theta1Des) + Kp1 * (Theta1Des - T1) - Kd1 * W1;
		Out.Tau2FinalNm = M2 * G * L2 * FMath::Cos(Theta2Des) + Kp2 * (Theta2Des - T2) - Kd2 * W2;
		Out.bFinite = FMath::IsFinite(T1) && FMath::IsFinite(T2) && FMath::IsFinite(W1) && FMath::IsFinite(W2)
			&& FMath::IsFinite(Out.Tau1FinalNm) && FMath::IsFinite(Out.Tau2FinalNm);
		return Out;
	}

	FIK2LinkResult AnalyticIK2Link(double X, double Y, double L1, double L2, double ElbowSign)
	{
		FIK2LinkResult Out;
		const double R = CharPhysPendulumDetail::Hypot(X, Y);
		const double RMin = FMath::Abs(L1 - L2);
		const double RMax = L1 + L2;
		const double Eps = 1.e-12;
		Out.bSingular = (FMath::Abs(R - RMin) < 1.e-9) || (FMath::Abs(R - RMax) < 1.e-9);
		Out.bReachable = (R >= RMin - Eps) && (R <= RMax + Eps);
		if (R < Eps)
		{
			Out.bReachable = true;
			Out.bClamped = false;
			Out.bSingular = true;
			Out.REffM = 0.0;
			Out.Theta1Rad = 0.0;
			Out.Theta2Rad = L1 >= L2 ? Pi : -Pi;
			Out.XEffM = 0.0;
			Out.YEffM = 0.0;
			return Out;
		}
		double REff = R;
		if (R > RMax) { REff = RMax; Out.bClamped = true; }
		else if (R < RMin) { REff = RMin; Out.bClamped = true; }
		double Cos2 = (REff * REff - L1 * L1 - L2 * L2) / (2.0 * L1 * L2);
		Cos2 = FMath::Clamp(Cos2, -1.0, 1.0);
		const double T2Mag = FMath::Acos(Cos2);
		const double Theta2 = ElbowSign * T2Mag;
		const double UX = X / R, UY = Y / R;
		const double K1 = L1 + L2 * FMath::Cos(Theta2);
		const double K2 = L2 * FMath::Sin(Theta2);
		const double Theta1 = FMath::Atan2(UY, UX) - FMath::Atan2(K2, K1);
		Out.REffM = REff; Out.Theta1Rad = Theta1; Out.Theta2Rad = Theta2;
		Out.XEffM = L1 * FMath::Cos(Theta1) + L2 * FMath::Cos(Theta1 + Theta2);
		Out.YEffM = L1 * FMath::Sin(Theta1) + L2 * FMath::Sin(Theta1 + Theta2);
		return Out;
	}

	bool RunTwoLinkScenario(FTwoLinkSummary& Out, EFailure& Failure)
	{
		FDoublePendulumSummary DSummary;
		if (!RunDoublePendulumScenario(DSummary, Failure))
		{
			return false;
		}
		Out.StateErrorClosedVsLagrangianRad = DSummary.StateErrorClosedVsLagrangianRad;
		Out.StateErrorVsHighResRad = DSummary.StateErrorVsHighResRad;
		Out.EnergyRelativeDrift = DSummary.EnergyRelativeDrift;

		const double SM1 = 2.0, SM2 = 1.5, SL1 = 0.4, SL2 = 0.35;
		const double Th1Des = -0.35, Th2Des = 0.6;
		const FStaticLimbResult Static = SimulateStaticLimb(Th1Des, Th2Des, SM1, SM2, SL1, SL2, G0,
			1.0 / 240.0, 2.0, 0.15, -0.10);
		const FPlanarPoint TauAn = StaticLimbTorquesNm(Th1Des, Th2Des, SM1, SM2, SL1, SL2, G0);
		Out.StaticHoldTorqueErrorShoulderNm = FMath::Abs(Static.Tau1FinalNm - TauAn.X);
		Out.StaticHoldTorqueErrorElbowNm = FMath::Abs(Static.Tau2FinalNm - TauAn.Y);
		Out.StaticHoldAngleErrorRad = FMath::Max(FMath::Abs(Static.Theta1 - Th1Des), FMath::Abs(Static.Theta2 - Th2Des));

		const double Targets[8][2] = {
			{0.3, 0.2}, {-0.2, 0.4}, {0.0, 0.5}, {0.1, -0.3},
			{SL1 + SL2, 0.0}, {0.6, 0.3}, {0.9, 0.0}, {0.01, 0.0}
		};
		double MaxReachErr = 0.0;
		double MaxClampErr = 0.0;
		bool bSingularAny = false;
		int32 ClampedCount = 0;
		for (int32 I = 0; I < 8; ++I)
		{
			const double X = Targets[I][0], Y = Targets[I][1];
			const double R = CharPhysPendulumDetail::Hypot(X, Y);
			const FIK2LinkResult Res = AnalyticIK2Link(X, Y, SL1, SL2);
			if (Res.bSingular) { bSingularAny = true; }
			if (Res.bClamped) { ++ClampedCount; }
			if (Res.bReachable && !Res.bClamped)
			{
				const double Err = CharPhysPendulumDetail::Hypot(Res.XEffM - X, Res.YEffM - Y);
				MaxReachErr = FMath::Max(MaxReachErr, Err);
			}
			if (Res.bClamped)
			{
				const double REff = CharPhysPendulumDetail::Hypot(Res.XEffM, Res.YEffM);
				const double ExpectedEff = FMath::Min(FMath::Max(R, FMath::Abs(SL1 - SL2)), SL1 + SL2);
				MaxClampErr = FMath::Max(MaxClampErr, FMath::Abs(REff - ExpectedEff));
			}
		}
		if (ClampedCount != 2)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		Out.IKReachableMaxPositionErrorM = MaxReachErr;
		Out.IKUnreachableClampedResidualErrorM = MaxClampErr;
		Out.bIKSingularFlagged = bSingularAny;
		Out.bFinite = DSummary.bFinite && Static.bFinite
			&& FMath::IsFinite(Out.StaticHoldTorqueErrorShoulderNm)
			&& FMath::IsFinite(Out.StaticHoldTorqueErrorElbowNm)
			&& FMath::IsFinite(Out.StaticHoldAngleErrorRad)
			&& FMath::IsFinite(Out.IKReachableMaxPositionErrorM)
			&& FMath::IsFinite(Out.IKUnreachableClampedResidualErrorM);
		if (!Out.bFinite)
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		return true;
	}
}
