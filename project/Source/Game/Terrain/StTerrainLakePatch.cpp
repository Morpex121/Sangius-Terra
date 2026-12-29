#include "Terrain/StTerrainLakePatch.h"

#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/FieldState.h" // EnvNorm::ReferenceFor - single rho source
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace StTerrain
{
    static void StTerrainLakePatchSplitRow(const FString& Line, TArray<FString>& OutCells)
    {
        Line.ParseIntoArray(OutCells, TEXT(","), false);
        for (FString& Cell : OutCells)
        {
            Cell.TrimStartAndEndInline();
        }
    }

    // "r=60" inside a params cell; same shape as the head_z parse in ZoneHeight.
    static bool StTerrainLakePatchParseRadius(const FString& Params, double& OutRadius, bool& bOutFound)
    {
        bOutFound = false;
        TArray<FString> Parts;
        Params.ParseIntoArray(Parts, TEXT(";"), false);
        for (const FString& Part : Parts)
        {
            FString Key;
            FString Value;
            if (Part.Split(TEXT("="), &Key, &Value))
            {
                Key.TrimStartAndEndInline();
                Value.TrimStartAndEndInline();
                if (Key == TEXT("r"))
                {
                    if (!Value.IsNumeric())
                    {
                        return false;
                    }
                    OutRadius = FCString::Atod(*Value);
                    bOutFound = true;
                }
            }
        }
        return true;
    }

    bool LoadLakeFromWaterCsv(const FString& Path, FLakeDef& Out, FString& OutError)
    {
        Out = FLakeDef();
        OutError.Reset();

        FString Text;
        if (!FFileHelper::LoadFileToString(Text, *Path))
        {
            OutError = FString::Printf(TEXT("water.csv not readable: %s"), *Path);
            return false;
        }

        TArray<FString> Lines;
        Text.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() == 0)
        {
            OutError = TEXT("water.csv is empty");
            return false;
        }

        TArray<FString> Header;
        StTerrainLakePatchSplitRow(Lines[0], Header);
        const int32 IdCol = Header.IndexOfByKey(TEXT("water_id"));
        const int32 KindCol = Header.IndexOfByKey(TEXT("kind"));
        const int32 XCol = Header.IndexOfByKey(TEXT("x_m"));
        const int32 YCol = Header.IndexOfByKey(TEXT("y_m"));
        const int32 ParamsCol = Header.IndexOfByKey(TEXT("params"));
        const int32 SurfaceCol = Header.IndexOfByKey(TEXT("surface_z_m"));
        const int32 BedCol = Header.IndexOfByKey(TEXT("bed_z_m"));
        if (IdCol == INDEX_NONE || KindCol == INDEX_NONE || XCol == INDEX_NONE || YCol == INDEX_NONE
            || SurfaceCol == INDEX_NONE || BedCol == INDEX_NONE)
        {
            OutError = TEXT("water.csv header is missing a required column");
            return false;
        }
        const int32 MaxCol = FMath::Max(FMath::Max(IdCol, KindCol),
            FMath::Max(FMath::Max(FMath::Max(XCol, YCol), SurfaceCol), BedCol));

        int32 SkippedDescriptors = 0;
        int32 ExtraLakes = 0;
        bool bFoundLake = false;
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            if (Lines[LineIndex].TrimStartAndEnd().IsEmpty())
            {
                continue;
            }
            TArray<FString> Row;
            StTerrainLakePatchSplitRow(Lines[LineIndex], Row);
            if (Row.Num() <= MaxCol)
            {
                OutError = FString::Printf(TEXT("water.csv: row %d has too few columns"), LineIndex + 1);
                return false;
            }
            const FString Kind = Row[KindCol];
            if (Kind == TEXT("river") || Kind == TEXT("stream"))
            {
                ++SkippedDescriptors;
                continue;
            }
            if (Kind != TEXT("lake"))
            {
                OutError = FString::Printf(TEXT("water.csv: unknown kind %s"), *Kind);
                return false;
            }

            if (!Row[XCol].IsNumeric() || !Row[YCol].IsNumeric()
                || !Row[SurfaceCol].IsNumeric() || !Row[BedCol].IsNumeric())
            {
                OutError = FString::Printf(TEXT("water.csv: bad lake row for %s"), *Row[IdCol]);
                return false;
            }
            double RadiusM = 0.0;
            bool bRadiusFound = false;
            if (ParamsCol != INDEX_NONE && !Row[ParamsCol].IsEmpty()
                && !StTerrainLakePatchParseRadius(Row[ParamsCol], RadiusM, bRadiusFound))
            {
                OutError = FString::Printf(TEXT("water.csv: bad r for %s"), *Row[IdCol]);
                return false;
            }
            if (!bRadiusFound || !(RadiusM > 0.0))
            {
                OutError = FString::Printf(TEXT("water.csv: lake %s has no usable r= in params"),
                    *Row[IdCol]);
                return false;
            }

            if (bFoundLake)
            {
                ++ExtraLakes; // one REST body in the core: the first lake wins
                continue;
            }
            Out.Id = Row[IdCol];
            Out.CenterXM = FCString::Atod(*Row[XCol]);
            Out.CenterYM = FCString::Atod(*Row[YCol]);
            Out.RadiusM = RadiusM;
            Out.SurfaceZM = FCString::Atod(*Row[SurfaceCol]);
            Out.BedZM = FCString::Atod(*Row[BedCol]);
            bFoundLake = true;
        }

        if (!bFoundLake)
        {
            OutError = TEXT("water.csv: no lake row");
            return false;
        }
        if (SkippedDescriptors > 0 || ExtraLakes > 0)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainLakePatch: core holds ONE water body; lake %s applied, %d descriptor row(s) skipped, %d extra lake(s) skipped."),
                *Out.Id, SkippedDescriptors, ExtraLakes);
        }
        return true;
    }

    WaterSph::FVolume MakeLakeVolume(const FLakeDef& Lake)
    {
        WaterSph::FVolume Volume;
        const double Rho = EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
        Volume.DensityKgM3 = static_cast<float>(Rho);
        Volume.TemperatureK = WaterSph::WaterRefTemperatureK;
    Volume.bWellMixed = false; // local heat cells and lake profile own spatial gradients

        const double DepthM = Lake.SurfaceZM - Lake.BedZM;
        if (!(Lake.RadiusM > 0.0) || !(DepthM > 0.0))
        {
            return Volume; // empty volume, never a clamped one
        }

        // Meters -> centimeters is converted HERE and nowhere else.
        const double CmPerM = 100.0;
        const double RadiusCm = Lake.RadiusM * CmPerM;
        const double CenterXCm = Lake.CenterXM * CmPerM;
        const double CenterYCm = Lake.CenterYM * CmPerM;
        const double BedCm = Lake.BedZM * CmPerM;
        const double SurfaceCm = Lake.SurfaceZM * CmPerM;

        // Honest cylinder volume, double: rho * pi * r^2 * depth.
        const double VolumeM3 = PI * Lake.RadiusM * Lake.RadiusM * DepthM;
        Volume.MassKg = Rho * VolumeM3;
        Volume.SurfaceZCm = static_cast<float>(SurfaceCm);
        Volume.Bounds = FBox(
            FVector(CenterXCm - RadiusCm, CenterYCm - RadiusCm, BedCm),
            FVector(CenterXCm + RadiusCm, CenterYCm + RadiusCm, SurfaceCm));
        return Volume;
    }

    void ApplyLakeToSubsystem(URuneShallowWaterSubsystem& Subsystem, const FLakeDef& Lake)
    {
        const WaterSph::FVolume Volume = MakeLakeVolume(Lake);
        WaterSph::FCore& Core = Subsystem.SphCore();
        Core.Params.RestDensityKgM3 = Volume.DensityKgM3;
        Core.Params.bViscousBed=!FParse::Param(FCommandLine::Get(),TEXT("TerraFreeSlipBed"));
        Core.SetVolume(Volume);
        Core.SetBoundary(Volume.Bounds);
        UE_LOG(LogTemp, Log,
            TEXT("StTerrainLakePatch: lake %s applied as the single REST body (mass %.3f kg, bounds X %.1f..%.1f Y %.1f..%.1f Z %.1f..%.1f cm)."),
            *Lake.Id, Volume.MassKg,
            Volume.Bounds.Min.X, Volume.Bounds.Max.X,
            Volume.Bounds.Min.Y, Volume.Bounds.Max.Y,
            Volume.Bounds.Min.Z, Volume.Bounds.Max.Z);
    }

    int32 WakeLakePatchFromBody(
        URuneShallowWaterSubsystem& Subsystem,
        const FVector& PosCm,
        float SpeedCmS,
        int32 MaxGrains,
        float RadiusCm)
    {
        WaterSph::FCore& Core = Subsystem.SphCore();
        if (!Core.GetVolume().Bounds.IsValid || !Core.GetVolume().Bounds.IsInside(PosCm))
        {
            return 0; // body not in the lake: nothing wakes, nothing splashes
        }
        if (SpeedCmS < Core.Params.WakeBodySpeedCmS)
        {
            return 0; // support-rest below threshold: not a wake source
        }
        Subsystem.WakeOnBody(Subsystem.GetWorld(), PosCm, SpeedCmS);
        if (Core.ParticleCount() > 0)
        {
            return 0; // patch already active: WakeOnBody refreshed it
        }
        return Core.WakeFromVolume(PosCm, RadiusCm, MaxGrains);
    }
}
