#include "CharacterPhysicsBenchmark.h"
#include "HAL/PlatformTime.h"

namespace CharacterPhysicsNative
{
	namespace CharPhysBenchmarkDetail
	{
		double NextUniform(uint64& State)
		{
			State = State * 6364136223846793005ULL + 1442695040888963407ULL;
			return static_cast<double>(State >> 11) * (1.0 / 9007199254740992.0);
		}
	}

	void CostInit(int32 CharacterCount, TArray<FCostCharacter>& OutChars, uint64 SeedValue)
	{
		OutChars.Reset();
		if (CharacterCount <= 0)
		{
			return;
		}
		OutChars.SetNum(CharacterCount);
		uint64 Rng = SeedValue;
		for (int32 C = 0; C < CharacterCount; ++C)
		{
			FCostCharacter& Ch = OutChars[C];
			for (int32 J = 0; J < MaxLinks; ++J)
			{
				Ch.Q[J] = CharPhysBenchmarkDetail::NextUniform(Rng) * 0.6 - 0.3;
				Ch.Omega[J] = 0.0;
				Ch.QDesired[J] = 0.0;
				Ch.Kp[J] = 80.0 + 10.0 * J;
				Ch.Kd[J] = 8.0 + 1.0 * J;
				Ch.Inertia[J] = 1.5 + 0.2 * J;
			}
			Ch.Z = 0.0;
			Ch.Vz = 0.0;
		}
	}

	void CostStep(TArray<FCostCharacter>& Chars, double Dt)
	{
		for (int32 C = 0; C < Chars.Num(); ++C)
		{
			FCostCharacter& Ch = Chars[C];
			for (int32 J = 0; J < MaxLinks; ++J)
			{
				double Tau = Ch.Kp[J] * (Ch.QDesired[J] - Ch.Q[J]) - Ch.Kd[J] * Ch.Omega[J];
				if (J > 0)
				{
					Tau += 0.1 * (Ch.Omega[J - 1] - Ch.Omega[J]);
				}
				Ch.Omega[J] += (Tau / Ch.Inertia[J]) * Dt;
				Ch.Q[J] += Ch.Omega[J] * Dt;
			}
			Ch.Vz -= G0 * Dt;
			Ch.Z += Ch.Vz * Dt;
			if (Ch.Z < 0.0)
			{
				Ch.Z = 0.0;
				if (Ch.Vz < 0.0) { Ch.Vz = 0.0; }
			}
		}
	}

	void CostSimulate(int32 CharacterCount, int32 Steps, TArray<FCostCharacter>& OutChars, uint64 SeedValue)
	{
		CostInit(CharacterCount, OutChars, SeedValue);
		for (int32 S = 0; S < Steps; ++S)
		{
			CostStep(OutChars, 1.0 / 60.0);
		}
	}

	uint64 CostStateHash(const TArray<FCostCharacter>& Chars)
	{
		uint64 Hash = 14695981039346656037ULL;
		auto MixByte = [&Hash](uint8 Byte)
		{
			Hash ^= static_cast<uint64>(Byte);
			Hash *= 1099511628211ULL;
		};
		auto MixDouble = [&MixByte](double Value)
		{
			uint64 Bits = 0;
			FMemory::Memcpy(&Bits, &Value, sizeof(uint64));
			for (int32 B = 0; B < 8; ++B)
			{
				MixByte(static_cast<uint8>((Bits >> (B * 8)) & 0xFF));
			}
		};
		for (const FCostCharacter& Ch : Chars)
		{
			for (int32 J = 0; J < MaxLinks; ++J) { MixDouble(Ch.Q[J]); }
			for (int32 J = 0; J < MaxLinks; ++J) { MixDouble(Ch.Omega[J]); }
		}
		return Hash;
	}

	FCostMeasurements MeasureCost(int32 CharacterCount, int32 Repeats, int32 Warmup,
		int32 Steps, uint64 SeedValue)
	{
		FCostMeasurements Out;
		Out.CharacterCount = CharacterCount;
		Out.Steps = Steps;
		Out.Repeats = Repeats;
		if (CharacterCount <= 0 || Repeats <= 0 || Steps <= 0)
		{
			Out.bFinite = false;
			return Out;
		}
		TArray<FCostCharacter> WarmChars;
		for (int32 W = 0; W < Warmup; ++W)
		{
			CostSimulate(CharacterCount, Steps, WarmChars, SeedValue);
		}
		TArray<double> SamplesMs;
		SamplesMs.Reserve(Steps * Repeats);
		for (int32 R = 0; R < Repeats; ++R)
		{
			TArray<FCostCharacter> Chars;
			CostInit(CharacterCount, Chars, SeedValue);
			for (int32 S = 0; S < Steps; ++S)
			{
				const double T0 = FPlatformTime::Seconds();
				CostStep(Chars, 1.0 / 60.0);
				const double T1 = FPlatformTime::Seconds();
				const double Ms = (T1 - T0) * 1000.0;
				if (!FMath::IsFinite(Ms)) { Out.bFinite = false; return Out; }
				SamplesMs.Add(Ms);
			}
		}
		SamplesMs.Sort();
		const int32 Count = SamplesMs.Num();
		Out.PerStepSamples = Count;
		Out.PerStepMsP50 = SamplesMs[Count / 2];
		const int32 P95Index = FMath::Min(Count - 1, static_cast<int32>(FMath::CeilToInt(0.95 * static_cast<double>(Count))) - 1);
		Out.PerStepMsP95 = SamplesMs[P95Index];
		Out.EstimatedStateBytes = static_cast<double>(sizeof(FCostCharacter)) * CharacterCount;
		TArray<FCostCharacter> HashChars;
		CostSimulate(CharacterCount, Steps, HashChars, SeedValue);
		Out.StateHash = CostStateHash(HashChars);
		Out.bFinite = FMath::IsFinite(Out.PerStepMsP50) && FMath::IsFinite(Out.PerStepMsP95)
			&& FMath::IsFinite(Out.EstimatedStateBytes);
		return Out;
	}

	double ComputeScalingExponent(double P50OneMs, double P50FiftyMs)
	{
		if (!IsPositiveFinite(P50OneMs) || !IsPositiveFinite(P50FiftyMs))
		{
			return 0.0;
		}
		return FMath::Loge(P50FiftyMs / P50OneMs) / FMath::Loge(50.0);
	}
}
