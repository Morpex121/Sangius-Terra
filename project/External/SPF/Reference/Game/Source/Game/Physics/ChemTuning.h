#pragma once

#include "PhysicalUnits.h"
#include <cmath>

namespace ChemTuning
{
// LOG-17/F2b: T-пороги — ЯКОРЯ калибровки A (скорость = Arrhenius, не step-per-call).
constexpr float WoodIgnitionTemperatureK = 450.0f;
constexpr float MetalOxidationTemperatureK = 600.0f;
constexpr float MetalOxidationEntropyThreshold = 0.3f;
constexpr float OxidationConductivityLoss = 0.1f;
// Якорное приращение уровня окисления за один fixed-step reaction-path.
constexpr float OxidationLevelStep = 0.001f;
// Fixed-step reaction-path (совпадает с RunePhysicsTuning::FixedStepSeconds).
constexpr float ReactionAnchorStepSeconds = 1.0f / 60.0f;
// Ea-дефолты реакций, Дж/моль (литература): пиролиз/горение 100-150 кДж/моль
// (~120), окисление металлов 100-170 (~150). Per-material Ea — CSV activation_energy.
constexpr float PyrolysisActivationEnergy_Jmol = 120000.0f;
constexpr float OxidationActivationEnergy_Jmol = 150000.0f;
// k(T_anchor) = step/dt: окисление 0.001/(1/60) = 0.06 1/s; горение — одно
// событие за fixed-step: 1/(1/60) = 60 1/s. ОДИН якорь на реакцию (LOG-17).
constexpr float OxidationAnchorRate_PerSecond = OxidationLevelStep / ReactionAnchorStepSeconds;
constexpr float CombustionAnchorRate_PerSecond = 1.0f / ReactionAnchorStepSeconds;
// B1: A ВЫВОДИТСЯ из якоря, а не хранится магическим числом:
// A = k_anchor / exp(-Ea/(R*T_anchor)); см. docs/data/Arrhenius-AEa-table.md.
// R = PhysicalUnits::MolarGasConstant. По построению k(T_anchor) = anchor rate
// (0.06 1/s окисление при 600 K, 60 1/s горение при 450 K). Свойство «ниже 600 K
// окисление строго 0» закреплено FI2-тестом (якорный гейт в ApplyOxidation).
inline const double OxidationPreExponential_PerSecond =
    static_cast<double>(OxidationAnchorRate_PerSecond) /
    std::exp(-static_cast<double>(OxidationActivationEnergy_Jmol) /
        (PhysicalUnits::MolarGasConstant * MetalOxidationTemperatureK));
inline const double CombustionPreExponential_PerSecond =
    static_cast<double>(CombustionAnchorRate_PerSecond) /
    std::exp(-static_cast<double>(PyrolysisActivationEnergy_Jmol) /
        (PhysicalUnits::MolarGasConstant * WoodIgnitionTemperatureK));
// Тепло горения, Дж/кг (древесина ~15 МДж/кг, литература). Выделяется РОВНО
// один раз на потреблённую массу через AddHeatEnergy (UpdateBurning).
constexpr float ExothermicEnergy = 15000000.0f;
constexpr float WoodBurnTemperatureDelta = 25.0f;
constexpr float WoodBurnEntropyDelta = 0.1f;
constexpr float WaterFreezeTemperatureK = 273.15f;
constexpr float StoneCrackTemperatureDelta = -5.0f;
constexpr float StoneCrackEntropyDelta = 0.05f;
constexpr float OxidationEntropyStep = 0.001f;
constexpr float StrongImpulseThresholdNs = 100.0f;
constexpr float DuctilePlasticityThreshold = 0.5f;
constexpr float BrittlePlasticityThreshold = 0.2f;
constexpr float PlasticDeformationPerNs = 0.0001f;
constexpr float LightningMagnetizationStep = 0.1f;

// k = A*exp(-Ea/(R*T)), 1/s. Ea <= 0 или T <= 0 -> 0 (реакция не идёт).
// Имя квалифицировано namespace'ом ChemTuning — unity-блоб безопасен.
inline float ArrheniusRate(double PreExponential_PerSecond, float ActivationEnergy_Jmol, float TemperatureK)
{
    if (ActivationEnergy_Jmol <= 0.0f || TemperatureK <= 0.0f) return 0.0f;
    const double Exponent = -static_cast<double>(ActivationEnergy_Jmol) /
        (PhysicalUnits::MolarGasConstant * static_cast<double>(TemperatureK));
    return static_cast<float>(PreExponential_PerSecond * std::exp(Exponent));
}
}

