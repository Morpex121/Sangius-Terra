#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	GAME_API double ClipPositionM(double T, double Amplitude = 0.3, double FrequencyHz = 1.0);
	GAME_API double ClipVelocityMs(double T, double Amplitude = 0.3, double FrequencyHz = 1.0);

	struct FForwardHandoffResult
	{
		double VelocityJumpMs = 0.0;
		double PositionJumpM = 0.0;
		double InitialMomentumErrorKgMs = 0.0;
		double NaiveVelocityJumpMs = 0.0;
		double FinalX = 0.0;
		bool bMutationPositionJumpDetected = false;
		bool bFinite = true;
	};

	GAME_API FForwardHandoffResult TransitionHandoff(double MassKg, double Ts, double Dt,
		double Horizon, bool bNaiveZero = false, double PoseCaptureOffset = 0.0);

	struct FReverseHandoffResult
	{
		double VisualPositionJumpM = 0.0;
		double AuthoritativeMomentumChangeKgMs = 0.0;
		double BlendEndpointErrorM = 0.0;
		double MaxVisualStepM = 0.0;
		bool bMutationJumpDetected = false;
		bool bMutationImpulseDetected = false;
		bool bFinite = true;
	};

	GAME_API FReverseHandoffResult ReverseTransitionHandoff(double MassKg, double XPhys, double VPhys,
		double ClipStartX, double ClipEndX, double BlendTime = 0.1, double Dt = 1.0 / 240.0,
		double InjectVisualImpulse = 0.0, bool bMissingPoseCapture = false);

	// --- S7: local gravity, dash / double-jump ledgers ---
	enum class EImpulseKind : uint8 { Dash, DoubleJump, MagicField, Generic };

	struct FImpulseEventData
	{
		EImpulseKind Kind = EImpulseKind::Generic;
		double MassKg = 0.0;
		FVector3d ImpulseNs = FVector3d::ZeroVector;
		FVector3d DeltaVMs = FVector3d::ZeroVector;
		FVector3d VelocityBeforeMs = FVector3d::ZeroVector;
		FVector3d VelocityAfterMs = FVector3d::ZeroVector;
		double MomentumErrorKgMs = 0.0;
		double EnergyDeltaMeasuredJ = 0.0;
		double EnergyLedgerErrorJ = 0.0;
		bool bHasRecoil = false;
		double RecoilMassKg = 0.0;
		FVector3d RecoilVelocityMs = FVector3d::ZeroVector;
		double RecoilTotalMomentumErrorKgMs = 0.0;
		int32 SourceFieldId = 0;
		bool bExplicitSourceEvent = false;
	};

	struct FImpulseLedger
	{
		TArray<FImpulseEventData> Events;
		void Reset() { Events.Reset(); }
		GAME_API bool Record(EImpulseKind Kind, double MassKg, const FVector3d& ImpulseNs,
			const FVector3d& VelocityBefore, double RecoilMassKg, EFailure& Failure,
			int32 SourceFieldId = 0, bool bExplicitSource = false);
	};

	struct FDashLedgerResult
	{
		int32 DashesAllowed = 0;
		int32 AirJumpsAllowed = 0;
		int32 ThirdRefusedCount = 0;
		double DashMomentumErrorKgMs = 0.0;
		double DashEnergyLedgerErrorJ = 0.0;
		double RecoilTotalMomentumErrorKgMs = 0.0;
		double JumpMomentumErrorKgMs = 0.0;
		bool bStaminaResourcePresent = false;
		bool bFinite = true;
		TArray<FImpulseEventData> Events;
	};

	GAME_API FDashLedgerResult DashDoubleJumpLedger(double MassKg = 70.0, double DashDvMs = 12.0,
		double JumpDvMs = 6.2, double RecoilMassKg = 5.0);

	struct FDashWithoutSourceResult
	{
		double ActualDeltaP = 0.0;
		double LedgerDeltaP = 0.0;
		double MomentumLedgerError = 0.0;
	};

	GAME_API FDashWithoutSourceResult DashWithoutSourceLedger(double MassKg = 70.0, double DashDvMs = 12.0);

	struct FUniformGravityResult
	{
		double MomentumErrorKgMs = 0.0;
		double EnergyRelativeError = 0.0;
		double FinalY = 0.0;
		double FinalV = 0.0;
		bool bFinite = true;
	};

	GAME_API FUniformGravityResult VerletUniformGravity(double MassKg, double G, double Dt,
		double Duration, double V0 = 0.0, double Y0 = 0.0);

	struct FTwoBodyGravityResult
	{
		double ComMomentumDriftKgMs = 0.0;
		double EnergyRelativeDrift = 0.0;
		double FinalSeparationM = 0.0;
		double RelativeAccelError = 0.0;
		bool bFinite = true;
	};

	GAME_API FTwoBodyGravityResult VerletTwoBodyGravity(double M1, double M2, double R0,
		double Dt, double Duration, double G = GravitationalConstant);

	struct FLocalFieldLedgerResult
	{
		double MomentumChangeErrorKgMs = 0.0;
		double LedgerImpulseNs = 0.0;
	};

	GAME_API FLocalFieldLedgerResult LocalFieldLedger(double MassKg = 70.0, double GLocal = 9.81,
		double Dt = 1.e-3, double Duration = 1.0);

	// --- 3D animation<->physics handoff contract ---
	struct FHandoffContract
	{
		double PositionTolM = 1.e-9;
		double VelocityTolMs = 1.e-9;
		double MomentumTolKgMs = 1.e-9;
		double AngularMomentumTolKgM2s = 1.e-9;
	};

	struct FHandoff3DResult
	{
		FAuthoritativeBodyPose Body;
		double PositionJumpM = 0.0;
		double VelocityJumpMs = 0.0;
		double MomentumErrorKgMs = 0.0;
		double AngularMomentumErrorKgM2s = 0.0;
		bool bAccepted = false;
	};

	GAME_API bool HandoffAnimationToPhysics(const FAuthoritativeBodyPose& ClipPose, double MassKg,
		const FVector3d& InverseInertiaDiag, const FHandoffContract& Contract,
		bool bNaiveZeroVelocity, FHandoff3DResult& Out, EFailure& Failure);

	struct FVisualBlend3DResult
	{
		FVector3d VisualPositionM = FVector3d::ZeroVector;
		double VisualPositionJumpM = 0.0;
		double BlendEndpointErrorM = 0.0;
		double AuthoritativeMomentumChangeKgMs = 0.0;
		bool bAuthorityMutated = false;
	};

	GAME_API bool BlendPhysicsToVisual(const FAuthoritativeBodyPose& Authoritative,
		const FVector3d& ClipStartWorldM, const FVector3d& ClipEndWorldM, double MassKg,
		double BlendTime, double Dt, const FVector3d& InjectVisualImpulseNs,
		bool bMissingPoseCapture, FVisualBlend3DResult& Out, EFailure& Failure);

	/** Magic impulse must enter through an explicit field source event; no source id
	 *  or explicit flag rejects without mutating the ledger. */
	struct FMagicFieldImpulse
	{
		int32 SourceFieldId = 0;
		uint32 MaterialToken = 0;
		FVector3d ImpulseNs = FVector3d::ZeroVector;
		bool bExplicitSourceChannel = false;
	};

	GAME_API bool ApplyMagicFieldImpulse(FImpulseLedger& Ledger, double MassKg,
		const FVector3d& VelocityBefore, const FMagicFieldImpulse& Source,
		double RecoilMassKg, FImpulseEventData& OutEvent, EFailure& Failure);
}
