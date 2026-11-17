#pragma once

namespace ChemTuning
{
constexpr float WoodIgnitionTemperatureK = 450.0f;
constexpr float MetalOxidationTemperatureK = 600.0f;
constexpr float MetalOxidationEntropyThreshold = 0.3f;
constexpr float OxidationConductivityLoss = 0.1f;
constexpr float OxidationLevelStep = 0.001f;
constexpr float ExothermicEnergy = 1000.0f;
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
}

