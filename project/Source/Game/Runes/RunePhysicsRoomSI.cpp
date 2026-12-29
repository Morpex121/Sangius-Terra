#include "RunePhysicsRoomSI.h"
#include <limits>

bool RuneRoomSI::Finite(double V) { return FMath::IsFinite(V); }
bool RuneRoomSI::VectorFinite(const FVector& V) { return Finite(V.X) && Finite(V.Y) && Finite(V.Z); }
FRuneRoomMaterial FRuneRoomMaterial::For(EMaterialType M)
{
 switch (M)
 {
 case EMaterialType::Wood: return {650, 1700, 0.15, 0.55, 0.20, 180};
 case EMaterialType::Stone: return {2600, 790, 2.0, 0.70, 0.12, 500};
 case EMaterialType::Metal: return {7850, 490, 45, 0.40, 0.30, 1400};
 case EMaterialType::Water: return {1000, 4184, 0.60, 0.10, 0.02, 80};
 default: return {};
 }
}
bool FRuneRoomMaterial::Valid() const
{
 return RuneRoomSI::Finite(Density) && Density > 0 && RuneRoomSI::Finite(SpecificHeat) && SpecificHeat > 0 &&
 RuneRoomSI::Finite(Conductivity) && Conductivity >= 0 && RuneRoomSI::Finite(Friction) && Friction >= 0 &&
 RuneRoomSI::Finite(Restitution) && Restitution >= 0 && Restitution <= 1 && RuneRoomSI::Finite(FractureJ) && FractureJ > 0;
}
bool FRuneRoomLedger::Reconcile()
{
 const double Values[] = {InitialJ,ThermalJ,KineticJ,PotentialJ,FractureJ,MagicJ,ExternalJ,LossJ};
 bValid = true;
 for (double V : Values) bValid &= RuneRoomSI::Finite(V);
 ResidualJ = ThermalJ + KineticJ + PotentialJ + FractureJ + LossJ - InitialJ - MagicJ - ExternalJ;
 bValid &= RuneRoomSI::Finite(ResidualJ) && FMath::Abs(ResidualJ) <= 0.01 + 1.e-9 * FMath::Abs(InitialJ);
 return bValid;
}
double RuneRoomSI::PairHeat(double Ta, double Tb, double Ca, double Cb, double K, double A, double L, double Dt)
{
 const double Values[] = {Ta,Tb,Ca,Cb,K,A,L,Dt};
 for (double V : Values) if (!Finite(V)) return std::numeric_limits<double>::quiet_NaN();
 if (Ta < 0 || Tb < 0 || Ca <= 0 || Cb <= 0 || K < 0 || A <= 0 || L <= 0 || Dt <= 0) return std::numeric_limits<double>::quiet_NaN();
 const double Equal = (Ta-Tb)/(1/Ca+1/Cb);
 return FMath::Clamp(K*A/L*(Ta-Tb)*Dt, -FMath::Abs(Equal), FMath::Abs(Equal));
}
bool RuneRoomSI::SplitMass(double M, int32 N, TArray<double>& Out)
{
 Out.Reset();
 if (!Finite(M) || M <= 0 || N < 2 || N > 32) return false;
 double Remaining = M;
 for (int32 I=0; I<N; ++I) { const double Child = I==N-1 ? Remaining : M/N; if (Child <= 0) { Out.Reset(); return false; } Out.Add(Child); Remaining -= Child; }
 return FMath::Abs(Remaining) <= 1.e-10*M;
}
double RuneRoomSI::ImpulseWork(double M, const FVector& A, const FVector& B) { return 0.5*M*(B.SizeSquared()-A.SizeSquared()); }

bool RuneRoomSI::IncrementalEnergyValid(double ResidualJ, double AffectedJ)
{
 return Finite(ResidualJ) && Finite(AffectedJ) && AffectedJ >= 0 &&
 FMath::Abs(ResidualJ) <= 0.01 + 1.e-7 * FMath::Max(1.0, AffectedJ);
}
