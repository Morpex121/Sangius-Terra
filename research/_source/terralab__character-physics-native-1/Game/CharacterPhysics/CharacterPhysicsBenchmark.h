#pragma once

#include "CharacterPhysicsTypes.h"

namespace CharacterPhysicsNative
{
	struct FCostCharacter
	{
		double Q[MaxLinks] = {};
		double Omega[MaxLinks] = {};
		double QDesired[MaxLinks] = {};
		double Kp[MaxLinks] = {};
		double Kd[MaxLinks] = {};
		double Inertia[MaxLinks] = {};
		double Z = 0.0;
		double Vz = 0.0;
	};

	/** S9 offline cost model (8-link PD chain + ground clamp), deterministic 64-bit seed.
	 *  CPU timing is host benchmark source only, never UE/GPU frame-budget evidence. */
	struct FCostMeasurements
	{
		int32 CharacterCount = 0;
		int32 Steps = 0;
		int32 Repeats = 0;
		int32 PerStepSamples = 0;
		double PerStepMsP50 = 0.0;
		double PerStepMsP95 = 0.0;
		double EstimatedStateBytes = 0.0;
		uint64 StateHash = 0;
		bool bFinite = true;
	};

	GAME_API void CostInit(int32 CharacterCount, TArray<FCostCharacter>& OutChars, uint64 SeedValue = Seed);
	GAME_API void CostStep(TArray<FCostCharacter>& Chars, double Dt = 1.0 / 60.0);
	GAME_API void CostSimulate(int32 CharacterCount, int32 Steps, TArray<FCostCharacter>& OutChars,
		uint64 SeedValue = Seed);
	GAME_API uint64 CostStateHash(const TArray<FCostCharacter>& Chars);
	GAME_API FCostMeasurements MeasureCost(int32 CharacterCount, int32 Repeats = 7,
		int32 Warmup = 1, int32 Steps = 300, uint64 SeedValue = Seed);
	GAME_API double ComputeScalingExponent(double P50OneMs, double P50FiftyMs);
}
