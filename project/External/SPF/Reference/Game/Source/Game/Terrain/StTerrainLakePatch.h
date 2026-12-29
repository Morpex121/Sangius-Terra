// GEN-2h: the lake from water.csv as ONE REST SPH body, woken locally by a
// moving body. water.csv is in METERS; the SPH core is in CENTIMETERS - the
// only unit conversion lives in MakeLakeVolume. The core holds one body
// (SetVolume/SetBoundary); river/stream rows stay descriptors (counted skip).
// Unity discipline: every helper in this zone carries the StTerrain prefix.
#pragma once

#include "CoreMinimal.h"

#include "Runes/WaterSphCore.h"

class URuneShallowWaterSubsystem;

namespace StTerrain
{
    // One lake row of water.csv, kept in the CSV units (meters).
    struct FLakeDef
    {
        FString Id;
        double CenterXM = 0.0;
        double CenterYM = 0.0;
        double RadiusM = 0.0;
        double SurfaceZM = 0.0;
        double BedZM = 0.0;
    };

    // Reads the kind=lake row (params r=...). Non-lake rows (river/stream) are
    // counted and logged at Warning: they are descriptors only while the core
    // holds a single body. A second lake row is a Warning too (first wins).
    // Unknown kinds or a missing lake row are load errors, never silent skips.
    bool LoadLakeFromWaterCsv(const FString& Path, FLakeDef& Out, FString& OutError);

    // CSV meters -> core centimeters. Mass is the honest CYLINDER volume
    // rho * pi * r^2 * (surface - bed) as a double; rho is the material catalog
    // row (EnvNorm::ReferenceFor(Water)), T = WaterRefTemperatureK.
    // Invalid geometry (r <= 0 or depth <= 0) yields an empty volume (mass 0).
    WaterSph::FVolume MakeLakeVolume(const FLakeDef& Lake);

    // Applies the lake as THE single REST body of the facade's core:
    // SetVolume + SetBoundary, catalog rest density. No grains are spawned.
    void ApplyLakeToSubsystem(URuneShallowWaterSubsystem& Subsystem, const FLakeDef& Lake);

    // Body-wake of the lake: only a body above the core's WakeBodySpeedCmS and
    // inside the applied lake bounds arms the facade wake (LOG-47 window + splash
    // VFX) and spawns a LOCAL ACTIVE patch out of the REST volume
    // (lattice grains, m = rho0*dx^3 via WakeFromVolume). A far body wakes
    // nothing. Returns grains spawned (0 when no patch was created).
    int32 WakeLakePatchFromBody(
        URuneShallowWaterSubsystem& Subsystem,
        const FVector& PosCm,
        float SpeedCmS,
        int32 MaxGrains,
        float RadiusCm = 300.f);
}
