#include "MaterialReactions.h"
#include "ChemTuning.h"
#include "Materials/MaterialConductivityContract.h"
#include "Materials/TerraHeatPair.h"
static_assert(ChemTuning::OxidationConductivityLoss==MaterialConductivityContract::OxidationConductivityLoss);

namespace MaterialReactions
{
    void ApplyOxidation(FMaterialProfile& Material, float Temperature, float Entropy, float DeltaSeconds)
    {
        // T/entropy пороги — якоря калибровки A (LOG-17); скорость = Arrhenius.
        if (!Material.bCanOxidize || DeltaSeconds <= 0.f ||
            Temperature <= ChemTuning::MetalOxidationTemperatureK ||
            Entropy <= ChemTuning::MetalOxidationEntropyThreshold)
        {
            return;
        }
        const float Ea = Material.ActivationEnergy_Jmol > 0.f
            ? Material.ActivationEnergy_Jmol : ChemTuning::OxidationActivationEnergy_Jmol;
        const float Rate = ChemTuning::ArrheniusRate(ChemTuning::OxidationPreExponential_PerSecond, Ea, Temperature);
        const float Previous = Material.OxidationLevel;
        // Bounded integration: уровень не превышает 1, приращение = k(T)*dt.
        const float Increment = FMath::Min(Rate * DeltaSeconds, 1.f - Previous);
        if (Increment <= 0.f) return;
        Material.OxidationLevel = Previous + Increment;
        Material.ElectricalConductivity=MaterialConductivityContract::StoredConductivityAfterIncrement(
            Material.ElectricalConductivity,Increment);
    }

    bool ApplyContactReaction(FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds, float AirA, float AirB)
    {
        FMaterialReaction Reaction;
        if (!TryReact(A, B, Temperature, Entropy, Reaction)) return false;
        if (DeltaSeconds <= 0.f) return false;

        // LOG-17: термически активируемая (экзотермическая) реакция интегрируется
        // по времени: progress += k(T)*dt на теле-топливе, bounded [0,1], не более
        // ОДНОГО события за вызов. Атермические события (растрескивание,
        // намагничивание) применяются сразу, как раньше.
        FMaterialProfile* Fired=nullptr;
        if (Reaction.bIsExothermic)
        {
            FMaterialProfile& Fuel = A.bCharsWhenHeated ? A : B;
            const float Air=A.bCharsWhenHeated ? AirA : AirB;
            if(!(Air>0.f && Air<=1.f)) return false;
            DeltaSeconds*=Air;
            const float Ea = Fuel.ActivationEnergy_Jmol > 0.f
                ? Fuel.ActivationEnergy_Jmol : ChemTuning::PyrolysisActivationEnergy_Jmol;
            const float Rate = ChemTuning::ArrheniusRate(ChemTuning::CombustionPreExponential_PerSecond, Ea, Temperature);
            const float Progress=FMath::Min(Fuel.ContactReactionProgress+Rate*DeltaSeconds,1.f);
            // Допуск на float-округление накопления (половинные шаги и т.п.).
            if (Progress+1e-5f<1.f) { Fuel.ContactReactionProgress=Progress; return false; }
            Fired=&Fuel;
        }

        // Реакционное тепло — ровно один раз на событие/потреблённую массу,
        // через энтальпию: AddHeatEnergy
        // синхронно переводит InternalEnergy_J и перевыводит Temperature_K/Phase.
        const float SafeMassA = FMath::Max(MassKgA, SMALL_NUMBER);
        const float HA0 = A.EnthalpyJPerKgAtTemperature(A.Temperature_K);
        const float HA1 = A.EnthalpyJPerKgAtTemperature(A.Temperature_K + Reaction.TemperatureDelta);
        const float HeatA=SafeMassA*(HA1-HA0);

        const float SafeMassB = FMath::Max(MassKgB, SMALL_NUMBER);
        const float HB0 = B.EnthalpyJPerKgAtTemperature(B.Temperature_K);
        const float HB1 = B.EnthalpyJPerKgAtTemperature(B.Temperature_K + Reaction.TemperatureDelta);
        if(!TerraHeatPair::Apply(A,SafeMassA,HeatA,B,SafeMassB,SafeMassB*(HB1-HB0))) return false;
        if(Fired) Fired->ContactReactionProgress=0.f;
        return true;
    }

    const TArray<FMaterialReaction>& GetTable()
    {
        static const TArray<FMaterialReaction> Table = {
            {EMaterialPhase::Solid, EMaterialPhase::Gas, ChemTuning::WoodIgnitionTemperatureK, 0.0f,
             FName(TEXT("Ash")), ChemTuning::WoodBurnTemperatureDelta, ChemTuning::WoodBurnEntropyDelta, true},
            {EMaterialPhase::Solid, EMaterialPhase::Liquid, ChemTuning::WaterFreezeTemperatureK, 0.0f,
             FName(TEXT("CrackedStone")), ChemTuning::StoneCrackTemperatureDelta, ChemTuning::StoneCrackEntropyDelta, false},
            {EMaterialPhase::Solid, EMaterialPhase::Plasma, 0.0f, 0.0f,
             FName(TEXT("MagnetizedMetal")), 0.0f, 0.0f, false}
        };
        return Table;
    }

    bool TryReact(const FMaterialProfile& A, const FMaterialProfile& B,
        float Temperature, float Entropy, FMaterialReaction& Out)
    {
        // Топливо с пиролизом + газовая (окислительная) среда -> горение.
        if (((A.bCharsWhenHeated && B.Phase == EMaterialPhase::Gas) ||
             (B.bCharsWhenHeated && A.Phase == EMaterialPhase::Gas)) &&
            Temperature >= ChemTuning::WoodIgnitionTemperatureK)
        {
            Out = GetTable()[0];
            return true;
        }
        // Хрупкое тело + замерзающая жидкость -> растрескивание.
        if (((A.bCracksWhenFrozen && B.bIsFreezable) ||
             (B.bCracksWhenFrozen && A.bIsFreezable)) &&
            Temperature <= ChemTuning::WaterFreezeTemperatureK)
        {
            Out = GetTable()[1];
            return true;
        }
        // Окисляемый металл + разряд молнии -> намагничивание. "Lightning" —
        // псевдоматериал-событие, у него нет фабрики/свойств.
        if (A.bCanOxidize && B.MaterialName == FName(TEXT("Lightning")))
        {
            Out = GetTable()[2];
            return true;
        }
        if (Entropy < 0.0f) return false;
        return false;
    }
}
