#pragma once
#include "CoreMinimal.h"
#include "FieldState.h"

/** Stand-only explicit SI model. No legacy coefficients are interpreted as Joules. */
struct GAME_API FRuneRoomMaterial
{
 double Density = 0, SpecificHeat = 0, Conductivity = 0, Friction = 0, Restitution = 0, FractureJ = 0;
 static FRuneRoomMaterial For(EMaterialType Material);
 bool Valid() const;
};
struct GAME_API FRuneRoomLedger
{
 double InitialJ = 0, ThermalJ = 0, KineticJ = 0, PotentialJ = 0, FractureJ = 0;
 double MagicJ = 0, ExternalJ = 0, LossJ = 0, ResidualJ = 0;
 bool bValid = false;
 bool Reconcile();
};
namespace RuneRoomSI
{
 constexpr double Step = 1.0 / 120.0;
 constexpr double AmbientK = 293.15;
 constexpr double Gravity = 9.81;
 constexpr double CastBudgetJ = 12000;
 GAME_API bool Finite(double Value);
 GAME_API bool VectorFinite(const FVector& Value);
 GAME_API double PairHeat(double Ta, double Tb, double Ca, double Cb, double Conductivity, double AreaM2, double LengthM, double Dt);
 /** Symmetric equal-mass-volume split; last child receives subtraction remainder. */
 GAME_API bool SplitMass(double ParentKg, int32 Count, TArray<double>& OutMasses);
 /** Signed work required to change velocity, including recovery of braking work. */
 GAME_API double ImpulseWork(double MassKg, const FVector& BeforeMs, const FVector& AfterMs);
 /** Independent affected-operation gate; never scale by ambient thermal baseline. */
 GAME_API bool IncrementalEnergyValid(double ResidualJ, double AffectedJ);
}
