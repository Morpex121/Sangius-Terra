#pragma once
#include "RuneAggregateSI.h"
#include "../Materials/MaterialProfile.h"

// Pure fixed-source SI field. No movement, ownership, capture or implicit heat.
namespace RuneFieldSI
{
// Bring Finite into scope first so ApplyTemperatureDelta can use it below
using RuneAggregateSI::FVector;
using RuneAggregateSI::Finite;

// Apply a field temperature delta to a material body.
// Delta.Temperature is a rate-of-change (K/s); DtS is the timestep in seconds.
inline bool ApplyTemperatureDelta(FMaterialProfile& Material, const FFieldState& Delta, double DtS, double MassKg)
{
    if (!Finite(DtS) || DtS <= 0 || !Finite(MassKg) || MassKg <= 0) return false;
    Material.ApplyFieldDelta(Delta, static_cast<float>(DtS), static_cast<float>(MassKg));
    return true;
}
struct FProfile
{
 double Mu=0;             // m^3/s^2, positive
 double EpsilonM=0;       // softening length, positive
 double WindowStartM=0;   // positive; below this radius window is one
 double CutoffM=0;        // strictly greater than WindowStartM
 FVector UniformAccelerationMPerS2{};
 bool bUniform=false;
};
inline bool Valid(const FProfile& P)
{
 const bool bValidWindow=Finite(P.WindowStartM)&&P.WindowStartM>0&&
 Finite(P.CutoffM)&&P.CutoffM>P.WindowStartM;
 if (P.bUniform)
 {
  return bValidWindow&&Finite(P.UniformAccelerationMPerS2)&&
   RuneAggregateSI::Dot(P.UniformAccelerationMPerS2,P.UniformAccelerationMPerS2)>0;
 }
 return Finite(P.Mu)&&P.Mu>0&&Finite(P.EpsilonM)&&P.EpsilonM>0&&bValidWindow;
}
struct FSample
{
 double PotentialJPerKg=0;
 FVector AccelerationMPerS2;
};
inline bool Evaluate(const FProfile& P, FVector OffsetM, FSample& Out)
{
 if (!Valid(P)||!Finite(OffsetM)) return false;
 FSample S;
 if (P.bUniform)
 {
  S.PotentialJPerKg=-Dot(P.UniformAccelerationMPerS2,OffsetM);
  S.AccelerationMPerS2=P.UniformAccelerationMPerS2;
  if (!Finite(S.PotentialJPerKg)||!Finite(S.AccelerationMPerS2)) return false;
  Out=S; return true;
 }
 const double R=std::hypot(OffsetM.X,OffsetM.Y,OffsetM.Z);
 if (!Finite(R)) return false;
 if (R>=P.CutoffM) { Out=S; return true; }
 const double D=std::hypot(R,P.EpsilonM);
 if (!Finite(D)||D<=0) return false;
 double W=1, DW=0;
 if (R>P.WindowStartM)
 {
  const double Width=P.CutoffM-P.WindowStartM;
  const double T=(R-P.WindowStartM)/Width, Q=1-T;
  // C2 quintic window, factored near cutoff to avoid cancellation.
  W=Q*Q*Q*(1+3*T+6*T*T);
  DW=-30*T*T*Q*Q/Width;
 }
 const double Base=P.Mu/D;
 S.PotentialJPerKg=-Base*W;
 const double Radial=-Base*(W*(R/D)/D-DW);
 if (R>0) S.AccelerationMPerS2={Radial*(OffsetM.X/R),Radial*(OffsetM.Y/R),Radial*(OffsetM.Z/R)};
 if (!Finite(S.PotentialJPerKg)||!Finite(S.AccelerationMPerS2)||!Finite(Radial)) return false;
 Out=S; return true;
}
// Conservative work at a static profile; excludes activation/parameter work.
inline bool StaticWork(const FProfile& P, double MassKg, FVector FromM, FVector ToM, double& OutJ)
{
 FSample A,B;
 if (!Finite(MassKg)||MassKg<=0||!Evaluate(P,FromM,A)||!Evaluate(P,ToM,B)) return false;
 const double J=MassKg*(A.PotentialJPerKg-B.PotentialJPerKg);
 if (!Finite(J)) return false;
 OutJ=J; return true;
}
// Instantaneous switching at a stationary body: external work = delta potential.
// Activation is negative, deactivation positive; neither is heat or kinetic work.
inline bool SwitchWork(const FProfile& P, double MassKg, FVector OffsetM, bool Activate, double& OutJ)
{
 FSample S;
 if (!Finite(MassKg)||MassKg<=0||!Evaluate(P,OffsetM,S)) return false;
 const double J=MassKg*S.PotentialJPerKg*(Activate?1:-1);
 if (!Finite(J)) return false;
 OutJ=J; return true;
}
struct FReaction
{
 FVector SupportImpulseKgMPerS;
 FVector SupportAngularImpulseKgM2PerS; // about the caller-supplied origin
 double SupportMechanicalWorkJ=0;      // fixed support has zero velocity
};
// Single sampled force interval, not an integrator or exact path-work estimate.
inline bool Reaction(const FProfile& P, double MassKg, FVector OffsetM,
 FVector CenterFromOriginM, double DtS, FReaction& Out)
{
 FSample S;
 if (!Finite(MassKg)||MassKg<=0||!Finite(DtS)||DtS<=0||!Finite(CenterFromOriginM)||!Evaluate(P,OffsetM,S)) return false;
 FReaction R;
 const FVector Force=S.AccelerationMPerS2*MassKg;
 R.SupportImpulseKgMPerS=Force*(-DtS);
 R.SupportAngularImpulseKgM2PerS=RuneAggregateSI::Cross(CenterFromOriginM,R.SupportImpulseKgMPerS);
 if (!Finite(Force)||!Finite(R.SupportImpulseKgMPerS)||!Finite(R.SupportAngularImpulseKgM2PerS)) return false;
 Out=R; return true;
}
}
