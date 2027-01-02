#pragma once
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialHeatDebitContract.h"

namespace TerraHeatPair
{
    // One game-thread transaction. Source heat from a reaction may be nonzero.
    // Compute both targets before touching either profile or consuming progress.
    inline float Base(const FMaterialProfile& P,float Kg)
    {
        return P.InternalEnergy_J<=0 && P.Temperature_K>0 ?
            Kg*P.EnthalpyJPerKgAtTemperature(P.Temperature_K) : P.InternalEnergy_J;
    }
    inline bool Apply(FMaterialProfile& A,float KgA,float QA,FMaterialProfile& B,float KgB,float QB,
        MaterialHeatDebitContract::EModel Model=MaterialHeatDebitContract::GActiveModel)
    {
        if(&A==&B || !(KgA>0 && KgB>0) || !FMath::IsFinite(KgA) || !FMath::IsFinite(KgB) ||
           !FMath::IsFinite(QA) || !FMath::IsFinite(QB)) return false;
        const float EA=Base(A,KgA),EB=Base(B,KgB);
        if(!FMath::IsFinite(EA+QA) || !FMath::IsFinite(EB+QB)) return false;
        const auto DA=MaterialHeatDebitContract::Apply(EA,QA,Model);
        const auto DB=MaterialHeatDebitContract::Apply(EB,QB,Model);
        if(DA.bRejected || DB.bRejected) return false;
        // Reuse the production enthalpy/phase/solid fraction conversion. Stage
        // changes in copies so even a failed postcondition cannot split a pair.
        FMaterialProfile Left=A,Right=B;
        Left.AddHeatEnergy(QA,KgA);
        Right.AddHeatEnergy(QB,KgB);
        if(Left.InternalEnergy_J!=DA.NewEnergyJ || Right.InternalEnergy_J!=DB.NewEnergyJ ||
           !FMath::IsFinite(Left.Temperature_K) || !FMath::IsFinite(Right.Temperature_K)) return false;
        A=MoveTemp(Left);
        B=MoveTemp(Right);
        return true;
    }
}
