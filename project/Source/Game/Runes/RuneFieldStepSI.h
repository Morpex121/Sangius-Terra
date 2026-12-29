#pragma once
#include "RuneFieldSI.h"
#include <array>

// Bounded physics-step packet evaluator. This is NOT a second integrator.
// The Chaos callback supplies current COM, velocity, mass and actual step dt.
namespace RuneFieldStepSI
{
constexpr unsigned MaxCandidates = 32;
struct FBody
{
 unsigned long long Id=0;
 double MassKg=0;
 RuneAggregateSI::FVector PositionM, VelocityMPerS;
};
struct FPacket
{
 RuneFieldSI::FProfile Profile;
 RuneAggregateSI::FVector CenterM;
 double RemainingS=0;
 unsigned Count=0;
 std::array<FBody,MaxCandidates> Bodies{};
};
struct FResult
{
 unsigned Count=0;
 std::array<RuneAggregateSI::FVector,MaxCandidates> ForceN{};
 RuneAggregateSI::FVector SupportImpulseKgMPerS, SupportAngularImpulseKgM2PerS;
 double BodyPowerW=0;
 double AppliedDtS=0;
};
// Refuse invalid packets transactionally. Expiry at a partial step scales force,
// not Chaos dt; solver remains the only integrator. Work here is sampled F.v*dt,
// not an exact endpoint potential difference or switch-work ledger.
inline bool Evaluate(const FPacket& P, double DtS, FResult& Out)
{
 using namespace RuneAggregateSI;
 if (!RuneFieldSI::Valid(P.Profile)||!Finite(P.CenterM)||!Finite(P.RemainingS)||P.RemainingS<0||
     !Finite(DtS)||DtS<=0||P.Count>MaxCandidates) return false;
 FResult R;
 R.Count=P.Count;
 R.AppliedDtS=std::min(DtS,P.RemainingS);
 const double Fraction=R.AppliedDtS/DtS;
 for (unsigned I=0;I<P.Count;++I)
 {
  const FBody& B=P.Bodies[I];
  if (!B.Id||!Finite(B.MassKg)||B.MassKg<=0||!Finite(B.PositionM)||!Finite(B.VelocityMPerS)) return false;
  for (unsigned J=0;J<I;++J) if (P.Bodies[J].Id==B.Id) return false;
  RuneFieldSI::FSample S;
  if (!RuneFieldSI::Evaluate(P.Profile,B.PositionM-P.CenterM,S)) return false;
  const RuneAggregateSI::FVector F=S.AccelerationMPerS2*(B.MassKg*Fraction);
  if (!Finite(F)) return false;
  R.ForceN[I]=F;
  const RuneAggregateSI::FVector Impulse=F*(-DtS);
  R.SupportImpulseKgMPerS=R.SupportImpulseKgMPerS+Impulse;
  R.SupportAngularImpulseKgM2PerS=R.SupportAngularImpulseKgM2PerS+Cross(P.CenterM,Impulse);
  R.BodyPowerW+=Dot(F,B.VelocityMPerS);
  if (!Finite(R.SupportImpulseKgMPerS)||!Finite(R.SupportAngularImpulseKgM2PerS)||!Finite(R.BodyPowerW)) return false;
 }
 Out=R;
 return true;
}
}
