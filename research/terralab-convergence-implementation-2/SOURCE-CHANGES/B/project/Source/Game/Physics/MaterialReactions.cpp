#include "MaterialReactions.h"
#include "Materials/MaterialConductivityContract.h"
#include "Materials/MaterialHeatDebitContract.h"
#include "ChemTuning.h"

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
        // IMP-01B candidate: whether the stored EC is mutated at all depends on the active
        // contract model (legacy: yes, exactly as before; canon: EC stays the baseline).
        Material.ElectricalConductivity =
            MaterialConductivityContract::StoredConductivityAfterIncrement(
                Material.ElectricalConductivity, Increment);
    }

    static MaterialHeatDebitContract::ECommitStatus ApplyContactReactionImpl(
        FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds, float AirA, float AirB,
        const MaterialHeatDebitContract::FTxnKey* Key, uint64_t ExpectedRevision, bool bCheckRevision,
        bool& bOutApplied)
    {
        bOutApplied = false;
        FMaterialReaction Reaction;
        if (!TryReact(A, B, Temperature, Entropy, Reaction)) return MaterialHeatDebitContract::ECommitStatus::Refused;
        if (DeltaSeconds <= 0.f) return MaterialHeatDebitContract::ECommitStatus::Refused;

        // LOG-17: термически активируемая (экзотермическая) реакция интегрируется
        // по времени: progress += k(T)*dt на теле-топливе, bounded [0,1], не более
        // ОДНОГО события за вызов. Атермические события (растрескивание,
        // намагничивание) применяются сразу, как раньше.
        FMaterialProfile* FiredFuel = nullptr;
        if (Reaction.bIsExothermic)
        {
            FMaterialProfile& Fuel = A.bCharsWhenHeated ? A : B;
            const float Air=A.bCharsWhenHeated ? AirA : AirB;
            if(!(Air>0.f && Air<=1.f)) return MaterialHeatDebitContract::ECommitStatus::Refused;
            DeltaSeconds*=Air;
            const float Ea = Fuel.ActivationEnergy_Jmol > 0.f
                ? Fuel.ActivationEnergy_Jmol : ChemTuning::PyrolysisActivationEnergy_Jmol;
            const float Rate = ChemTuning::ArrheniusRate(ChemTuning::CombustionPreExponential_PerSecond, Ea, Temperature);
            Fuel.ContactReactionProgress = FMath::Min(Fuel.ContactReactionProgress + Rate * DeltaSeconds, 1.f);
            // Допуск на float-округление накопления (половинные шаги и т.п.).
            if (Fuel.ContactReactionProgress + 1e-5f < 1.f) return MaterialHeatDebitContract::ECommitStatus::Refused;
            // IMP-04B/IMP2-01B: do not consume the fired event until the pair commits.
            FiredFuel = &Fuel;
        }

        // Реакционное тепло — ровно один раз на событие/потреблённую массу,
        // через энтальпию: AddHeatEnergy
        // синхронно переводит InternalEnergy_J и перевыводит Temperature_K/Phase.
        const float SafeMassA = FMath::Max(MassKgA, SMALL_NUMBER);
        const float HA0 = A.EnthalpyJPerKgAtTemperature(A.Temperature_K);
        const float HA1 = A.EnthalpyJPerKgAtTemperature(A.Temperature_K + Reaction.TemperatureDelta);
        const float DeltaA = SafeMassA * (HA1 - HA0);

        const float SafeMassB = FMath::Max(MassKgB, SMALL_NUMBER);
        const float HB0 = B.EnthalpyJPerKgAtTemperature(B.Temperature_K);
        const float HB1 = B.EnthalpyJPerKgAtTemperature(B.Temperature_K + Reaction.TemperatureDelta);
        const float DeltaB = SafeMassB * (HB1 - HB0);

        // IMP2-01B: validate BOTH sides and commit the pair in ONE ledger transaction.
        // Base = exactly what ApplyCommittedEnergy will write (same lazy-initialisation rule as
        // AddHeatEnergy): no lazy fallback when T <= 0. A refusal of either side leaves BOTH
        // profiles byte-identical, records one refusal event, and is never reported as heat.
        const float BaseA = MaterialHeatDebitContract::DebitBaseEnergy(
            A.InternalEnergy_J, (A.Temperature_K > 0.f) ? SafeMassA * HA0 : A.InternalEnergy_J);
        const float BaseB = MaterialHeatDebitContract::DebitBaseEnergy(
            B.InternalEnergy_J, (B.Temperature_K > 0.f) ? SafeMassB * HB0 : B.InternalEnergy_J);
        // IMP2-04B (P0-1): two-phase commit. The receipt is only valid once the effect is written.
        // 1) reserve (Pending) -> 2) write the body -> 3) FinalizeApplied. A replay of a Pending
        // key re-drives the effect (EffectMatchesEnergy avoids a double write); an abort frees the key.
        if (!Key)
        {
            // Untagged path (real production callers): no receipt, atomic as before.
            const MaterialHeatDebitContract::FPairCommit Commit =
                MaterialHeatDebitContract::CommitPairAtomic(BaseA, DeltaA, BaseB, DeltaB,
                    MaterialHeatDebitContract::GActiveModel,
                    MaterialHeatDebitContract::ProcessRecord(), nullptr);
            if (Commit.Status != MaterialHeatDebitContract::ECommitStatus::Committed)
            {
                return Commit.Status;
            }
            if (FiredFuel) FiredFuel->ContactReactionProgress = 0.f;
            A.ApplyCommittedEnergy(Commit.NewEnergyA, SafeMassA);
            B.ApplyCommittedEnergy(Commit.NewEnergyB, SafeMassB);
            bOutApplied = true;
            return Commit.Status;
        }
        MaterialHeatDebitContract::FReservation Res;
        const MaterialHeatDebitContract::ECommitStatus Reserved =
            MaterialHeatDebitContract::ReservePairAtomic(BaseA, DeltaA, BaseB, DeltaB,
                MaterialHeatDebitContract::GActiveModel,
                MaterialHeatDebitContract::ProcessRecord(), *Key, Res, ExpectedRevision, bCheckRevision);
        if (Reserved == MaterialHeatDebitContract::ECommitStatus::Duplicate)
        {
            return Reserved; // already applied with the same payload: no second write
        }
        if (Reserved == MaterialHeatDebitContract::ECommitStatus::Conflict ||
            Reserved == MaterialHeatDebitContract::ECommitStatus::StaleRevision ||
            Reserved == MaterialHeatDebitContract::ECommitStatus::Refused ||
            Reserved != MaterialHeatDebitContract::ECommitStatus::Pending)
        {
            return Reserved; // refused/stale/conflict: no write, progress preserved
        }
        // Pending (fresh or re-driven after a crash before the write): write only what is missing.
        if (FiredFuel) FiredFuel->ContactReactionProgress = 0.f;
        if (!MaterialHeatDebitContract::EffectMatchesEnergy(A.InternalEnergy_J, Res, false))
            A.ApplyCommittedEnergy(Res.NewEnergyA, SafeMassA);
        if (!MaterialHeatDebitContract::EffectMatchesEnergy(B.InternalEnergy_J, Res, true))
            B.ApplyCommittedEnergy(Res.NewEnergyB, SafeMassB);
        if (!MaterialHeatDebitContract::FinalizeApplied(*Key))
        {
            return MaterialHeatDebitContract::ECommitStatus::Refused; // receipt not confirmed
        }
        bOutApplied = true;
        return MaterialHeatDebitContract::ECommitStatus::Committed;
    }

    bool ApplyContactReaction(FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds, float AirA, float AirB)
    {
        bool bApplied = false;
        const MaterialHeatDebitContract::ECommitStatus Status = ApplyContactReactionImpl(
            A, B, Temperature, Entropy, MassKgA, MassKgB, DeltaSeconds, AirA, AirB,
            nullptr, 0, false, bApplied);
        return Status == MaterialHeatDebitContract::ECommitStatus::Committed && bApplied;
    }

    MaterialHeatDebitContract::ECommitStatus ApplyContactReactionTxn(
        FMaterialProfile& A, FMaterialProfile& B, float Temperature, float Entropy,
        float MassKgA, float MassKgB, float DeltaSeconds,
        const MaterialHeatDebitContract::FTxnKey& Key, uint64_t ExpectedRevision,
        bool bCheckRevision, float AirA, float AirB)
    {
        bool bApplied = false;
        return ApplyContactReactionImpl(A, B, Temperature, Entropy, MassKgA, MassKgB, DeltaSeconds,
            AirA, AirB, &Key, ExpectedRevision, bCheckRevision, bApplied);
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
