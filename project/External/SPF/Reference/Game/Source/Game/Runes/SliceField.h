#pragma once

#include "CoreMinimal.h"
#include "Runes/SliceGeometry.h"

// SLICE-3: heterogeneous material field feeding BOTH the mass integrator and the
// cap raster (one sampler). Pure math: no UObject, no physics, no render.
// Lengths cm, mass kg, rho kg/m^3, cp J/(kg*K), L J/kg, energy J, g cm/s^2.
namespace SliceField
{
struct FMaterialField
{
    FName Family; // Wood / Soil / Metal / Stone; single entry = uniform fast path
    TArray<SliceGeometry::FCompositionEntry> Entries; // <=4
    FVector Axis = FVector::UpVector;
    FVector Origin = FVector::ZeroVector;
    float ScaleCm = 5.f;
    float SkinCm = 1.f;
    int32 Seed = 0;
};

// Entry index at LocalPos. Metal needs Poly for distance-to-surface; without it
// the pure-metal entry (last) is returned.
GAME_API int32 SampleField(const FMaterialField& Field, FVector LocalPos,
    const SliceGeometry::FConvexPoly* Poly = nullptr);

struct FMassProps
{
    double VolumeCm3 = 0.0;   // exact tetrahedra
    double MassKg = 0.0;      // rho_eff * V_exact
    double RhoEff = 0.0;      // kg/m^3, volume-fraction weighted
    double CpEff = 0.0;       // J/(kg*K), MASS-weighted: w_j = f_j rho_j / rho_eff
    double LEff = 0.0;        // J/kg, MASS-weighted
    FVector CGeo = FVector::ZeroVector;
    FVector CMass = FVector::ZeroVector;
    FVector DeltaC = FVector::ZeroVector; // 0 EXACTLY for a uniform field
    double LCharCm = 0.0;     // V_exact / A_surf
    FVector InertiaDiag = FVector::ZeroVector; // kg*cm^2 about CMass (diag only)
    TArray<double> VolumeFractions; // f_j
    TArray<double> MassFractions;   // w_j
    int32 SampleCells = 0;
    bool bConverged = false;  // s_int/2 changed rho and |DeltaC| by < 0.5%
};

// Exact nested-convex-region integration for Wood/Soil/Metal; exact declared
// fractions for Stone; uniform fast path for single entry.
GAME_API bool ComputeMassProps(const SliceGeometry::FConvexPoly& Poly,
    const FMaterialField& Field, FMassProps& Out);

// Verification-only adaptive lattice quadrature with Nyquist guard:
// refuses (returns false + logs Warning) if s_int > ScaleCm / 2.
GAME_API bool VerifyMassPropsQuadrature(const SliceGeometry::FConvexPoly& Poly,
    const FMaterialField& Field, FMassProps& Out, int32 CellsPerAxis = 16);

// Kerf is independent of voxel size: kappa(R) = 1cm / (1 + 0.15 sqrt(R)).
GAME_API double KerfWidthCm(float R);

struct FKerfSplit
{
    double KerfCm = 0.0;
    double VKerfCm3 = 0.0;
    double MSpoilKg = 0.0;
    double MChipKg = 0.0;   // rho * s^3, chip is a cube of side s
    double MDustKg = 0.0;   // ledger-only, never simulated
    int32 ChipCount = 0;    // clamp(floor(m_spoil/m_chip), 1, KerfMaxChips(R))
};
GAME_API int32 KerfMaxChips(float R);
GAME_API FKerfSplit ComputeKerf(double CutAreaCm2, float R, float CellSizeCm, double RhoEffKgm3);

// Convex slab = cap polygon extruded by KerfCm along N (centered on the plane).
GAME_API bool KerfSlab(const TArray<FVector>& CapPolygon, FVector N, double KerfCm,
    SliceGeometry::FConvexPoly& OutSlab);

// Height law: v^2 = 2 g dh; load = k_imp m v^2 = 2 k_imp m g dh.
GAME_API double ImpactLoad(double KImp, double MassKg, double GravityCmS2, double DropCm);
GAME_API double CriticalHeightCm(double Threshold, double KImp, double MassKg, double GravityCmS2);
GAME_API double DropHeightForSpeedCm(double SpeedCmS, double GravityCmS2);
GAME_API double PotentialEnergyJ(double MassKg, double GravityCmS2, double ZCm, double ZRefCm);

// Exact submerged volume/centroid via the SAME plane clipper (WaterN points up).
GAME_API bool SubmergedProps(const SliceGeometry::FConvexPoly& Poly, FVector WaterP, FVector WaterN,
    double& OutVSubCm3, FVector& OutCSub);

// Cap raster with an explicit basis so physics and visual share cell coordinates.
GAME_API void CapBasis(FVector N, FVector& OutT, FVector& OutB);
GAME_API FVector CapCellCenter(FVector P, FVector T, FVector B, float s, FIntPoint Cell);
GAME_API TArray<SliceGeometry::FCapCell> RasterizeCapField(const TArray<FVector>& CapPolygon,
    FVector P, FVector N, float s, const FMaterialField& Field,
    const SliceGeometry::FConvexPoly& Piece, int32 MaxCells = 512);

// Uniform-composition raster: quota_j = round(f_j N) + largest remainder (sum = N),
// assignment = seeded Fisher-Yates over the multiset. Exact fractions at any N.
GAME_API TArray<SliceGeometry::FCapCell> RasterizeCapStratified(const TArray<FVector>& CapPolygon,
    FVector P, FVector N, float s, int32 Seed, const TArray<SliceGeometry::FCompositionEntry>& Comp,
    int32 MaxCells = 512);
}