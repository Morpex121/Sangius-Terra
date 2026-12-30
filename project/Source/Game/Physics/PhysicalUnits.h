#pragma once

#include "CoreMinimal.h"
#include "Physics/ThermalRadiation.h"

// Single home of SI <-> UE dimensional conversions and physical constants.
// UE uses centimetres at the boundary; internal physics is SI (metres, kg, s).
// Linear quantities scale by CmPerM; area/energy/torque by CmPerM^2; volume by
// CmPerM^3. Physical constants are not tunable world rules (see WorldRulesData).
namespace PhysicalUnits
{
	constexpr double CmPerM = 100.0;
	constexpr double MPerCm = 1.0 / CmPerM;
	constexpr double Cm2PerM2 = CmPerM * CmPerM;
	constexpr double Cm3PerM3 = CmPerM * CmPerM * CmPerM;

	constexpr double MToCm(double M) { return M * CmPerM; }
	constexpr double CmToM(double Cm) { return Cm * MPerCm; }
	constexpr double ForceToUE(double Newton) { return Newton * CmPerM; }
	constexpr double ForceToSI(double UEForce) { return UEForce * MPerCm; }
	constexpr double EnergyToUE(double Joule) { return Joule * Cm2PerM2; }
	constexpr double EnergyToSI(double UEEnergy) { return UEEnergy / Cm2PerM2; }
	constexpr double TorqueToUE(double NewtonMeter) { return NewtonMeter * Cm2PerM2; }
	constexpr double ImpulseToUE(double NewtonSecond) { return NewtonSecond * CmPerM; }
	constexpr double ImpulseToSI(double UEImpulse) { return UEImpulse * MPerCm; }
	constexpr double VolumeM3ToCm3(double M3) { return M3 * Cm3PerM3; }
	constexpr double VolumeCm3ToM3(double Cm3) { return Cm3 / Cm3PerM3; }

	// Physical constants (SI). Not balance parameters.
	// Planet surface gravity is Earth-like (owner decision LOG 2026-11-20).
	// UE centimetre defaults (CharacterMovement -980 cm/s^2) are NOT derived from it.
	constexpr double StandardGravity = 9.81;                     // m/s^2
	constexpr double GravitationalConstant = 6.67430e-11;        // m^3 kg^-1 s^-2
	constexpr double SpeedOfLight = 299792458.0;                 // m/s
	// StefanBoltzmann and BlackBodyFluxWm2 are shared with the standalone thermal kernels.
	constexpr double VacuumPermittivity = 8.854e-12;             // F/m (game-scale value)
	constexpr double MolarGasConstant = 8.314462618;             // J mol^-1 K^-1
}