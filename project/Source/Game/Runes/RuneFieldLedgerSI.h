#pragma once
#include "RuneFieldStepSI.h"

namespace RuneFieldStepSI
{
// Endpoint energy accounting, not a second motion integrator. Positive path
// work is work on bodies; positive switching work is external delta potential.
struct FLedger
{
 double PathWorkJ=0, SwitchingWorkJ=0, SampledForceWorkJ=0;
 unsigned long long LastPositionClosures=0;
};
class FLedgerTracker
{
 FPacket Previous;
 unsigned long long Generation=0;
 bool Active=false;
 FLedger Total;
public:
 const FLedger& Get() const { return Total; }
 // A removed object has no safe current COM: close at last observed position
 // and expose that limitation explicitly, rather than dereferencing a stale body.
 bool Observe(const FPacket& Current, unsigned long long NewGeneration,
              bool Enabled, double SampledWorkJ)
 {
  FResult Validation;
  if (!Evaluate(Current,1,Validation)||!RuneAggregateSI::Finite(SampledWorkJ)) return false;
  if (Active&&Enabled&&Generation==NewGeneration&&
      (Current.Profile.Mu!=Previous.Profile.Mu||Current.Profile.EpsilonM!=Previous.Profile.EpsilonM||
       Current.Profile.WindowStartM!=Previous.Profile.WindowStartM||Current.Profile.CutoffM!=Previous.Profile.CutoffM||
       Current.CenterM.X!=Previous.CenterM.X||Current.CenterM.Y!=Previous.CenterM.Y||Current.CenterM.Z!=Previous.CenterM.Z)) return false;
  FLedger Next=Total;
  Next.SampledForceWorkJ+=SampledWorkJ;
  const bool Continuing=Active&&Enabled&&Generation==NewGeneration;
  if (Active)
  {
   for (unsigned I=0;I<Previous.Count;++I)
   {
    const auto& Old=Previous.Bodies[I];
    const FBody* Now=nullptr;
    for (unsigned J=0;J<Current.Count;++J)
     if (Current.Bodies[J].Id==Old.Id) Now=&Current.Bodies[J];
    if (Now&&Now->MassKg!=Old.MassKg) return false;
    const auto Position=Now?Now->PositionM:Old.PositionM;
    double Work=0;
    if (!RuneFieldSI::StaticWork(Previous.Profile,Old.MassKg,
        Old.PositionM-Previous.CenterM,Position-Previous.CenterM,Work)) return false;
    Next.PathWorkJ+=Work;
    if (!Continuing||!Now)
    {
     if (!RuneFieldSI::SwitchWork(Previous.Profile,Old.MassKg,
         Position-Previous.CenterM,false,Work)) return false;
     Next.SwitchingWorkJ+=Work;
     if (!Now) ++Next.LastPositionClosures;
    }
   }
  }
  if (Enabled)
   for (unsigned I=0;I<Current.Count;++I)
   {
    const auto& Body=Current.Bodies[I];
    bool Existed=false;
    if (Continuing) for (unsigned J=0;J<Previous.Count;++J)
     if (Previous.Bodies[J].Id==Body.Id) Existed=true;
    if (!Existed)
    {
     double Work=0;
     if (!RuneFieldSI::SwitchWork(Current.Profile,Body.MassKg,
         Body.PositionM-Current.CenterM,true,Work)) return false;
     Next.SwitchingWorkJ+=Work;
    }
   }
  if (!RuneAggregateSI::Finite(Next.PathWorkJ)||!RuneAggregateSI::Finite(Next.SwitchingWorkJ)||
      !RuneAggregateSI::Finite(Next.SampledForceWorkJ)) return false;
  Previous=Current; Generation=NewGeneration; Active=Enabled; Total=Next;
  return true;
 }
};
}
