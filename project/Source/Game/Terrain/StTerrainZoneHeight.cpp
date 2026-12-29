#include "Terrain/StTerrainZoneHeight.h"

#include "Terrain/StTerrainChunk.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <cmath>
#include <limits>

// GEN-2e: zone-driven height core. Formulation constants (not zone data):
// mountain = smooth bell on the disc (1-u^2)^2 scaled by peak_m, its noise is
// 2% of amp_m inside the bell; other land zones are base_m + 25% of amp_m noise.
// Water zones with blend 0 replace the land height inside their shape.
namespace StTerrain
{
    static TArray<FString> StTerrainZoneHeightSplitLine(const FString& Line)
    {
        TArray<FString> Out;
        FString Cur;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (C == TEXT(',')) { Out.Add(Cur); Cur.Empty(); }
            else { Cur += C; }
        }
        Out.Add(Cur);
        return Out;
    }

    static bool StTerrainZoneHeightReadTable(const FString& Path, TArray<FString>& OutHeader,
        TArray<TArray<FString>>& OutRows, const TArray<FString>& KnownColumns, FString& OutError,
        const TCHAR* Label)
    {
        OutHeader.Reset();
        OutRows.Reset();
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            OutError = FString::Printf(TEXT("%s has no data rows"), *Path);
            return false;
        }
        OutHeader = StTerrainZoneHeightSplitLine(Lines[0]);
        for (FString& Cell : OutHeader)
        {
            Cell.TrimStartAndEndInline();
            if (!KnownColumns.Contains(Cell))
            {
                OutError = FString::Printf(TEXT("%s: unknown column %s"), Label, *Cell);
                return false;
            }
        }
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            TArray<FString> Cells = StTerrainZoneHeightSplitLine(Lines[LineIndex]);
            for (FString& Cell : Cells)
            {
                Cell.TrimStartAndEndInline();
            }
            if (Cells.Num() != OutHeader.Num())
            {
                OutError = FString::Printf(TEXT("%s line %d: %d cells, expected %d"),
                    Label, LineIndex + 1, Cells.Num(), OutHeader.Num());
                return false;
            }
            OutRows.Add(MoveTemp(Cells));
        }
        if (OutRows.Num() == 0)
        {
            OutError = FString::Printf(TEXT("%s yielded no rows"), Label);
            return false;
        }
        return true;
    }

    bool LoadHeightRulesCsv(const FString& Path, TArray<FHeightRule>& Out, FString& OutError)
    {
        Out.Reset();
        OutError.Reset();
        TArray<FString> Header;
        TArray<TArray<FString>> Rows;
        if (!StTerrainZoneHeightReadTable(Path, Header, Rows,
            { TEXT("zone_id"), TEXT("base_m"), TEXT("amp_m"), TEXT("peak_m") }, OutError,
            TEXT("height_rules.csv")))
        {
            return false;
        }
        const int32 IdCol = Header.IndexOfByKey(TEXT("zone_id"));
        const int32 BaseCol = Header.IndexOfByKey(TEXT("base_m"));
        const int32 AmpCol = Header.IndexOfByKey(TEXT("amp_m"));
        const int32 PeakCol = Header.IndexOfByKey(TEXT("peak_m"));
        if (IdCol == INDEX_NONE || BaseCol == INDEX_NONE || AmpCol == INDEX_NONE
            || PeakCol == INDEX_NONE)
        {
            OutError = TEXT("height_rules.csv header is missing a required column");
            return false;
        }
        for (const TArray<FString>& Row : Rows)
        {
            FHeightRule Rule;
            Rule.ZoneId = Row[IdCol];
            if (Rule.ZoneId.IsEmpty() || !Row[BaseCol].IsNumeric()
                || !Row[AmpCol].IsNumeric() || !Row[PeakCol].IsNumeric())
            {
                OutError = FString::Printf(TEXT("height_rules.csv: bad row for zone %s"),
                    *Rule.ZoneId);
                return false;
            }
            Rule.BaseM = FCString::Atof(*Row[BaseCol]);
            Rule.AmpM = FCString::Atof(*Row[AmpCol]);
            Rule.PeakM = FCString::Atof(*Row[PeakCol]);
            Out.Add(MoveTemp(Rule));
        }
        return true;
    }

    static bool StTerrainZoneHeightParseHeadZ(const FString& Params, double& OutHead, bool& bOutFound)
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
                if (Key == TEXT("head_z"))
                {
                    if (!Value.IsNumeric())
                    {
                        return false;
                    }
                    OutHead = FCString::Atod(*Value);
                    bOutFound = true;
                }
            }
        }
        return true;
    }

    bool LoadWaterCsv(const FString& Path, TArray<FWaterBedRule>& Out, FString& OutError)
    {
        Out.Reset();
        OutError.Reset();
        TArray<FString> Header;
        TArray<TArray<FString>> Rows;
        if (!StTerrainZoneHeightReadTable(Path, Header, Rows,
            { TEXT("water_id"), TEXT("kind"), TEXT("x_m"), TEXT("y_m"), TEXT("params"),
              TEXT("surface_z_m"), TEXT("bed_z_m") }, OutError, TEXT("water.csv")))
        {
            return false;
        }
        const int32 IdCol = Header.IndexOfByKey(TEXT("water_id"));
        const int32 KindCol = Header.IndexOfByKey(TEXT("kind"));
        const int32 ParamsCol = Header.IndexOfByKey(TEXT("params"));
        const int32 SurfaceCol = Header.IndexOfByKey(TEXT("surface_z_m"));
        const int32 BedCol = Header.IndexOfByKey(TEXT("bed_z_m"));
        if (IdCol == INDEX_NONE || KindCol == INDEX_NONE || SurfaceCol == INDEX_NONE
            || BedCol == INDEX_NONE)
        {
            OutError = TEXT("water.csv header is missing a required column");
            return false;
        }
        for (const TArray<FString>& Row : Rows)
        {
            FWaterBedRule Bed;
            Bed.ZoneId = Row[IdCol];
            Bed.Kind = Row[KindCol];
            if (Bed.ZoneId.IsEmpty() || Bed.Kind.IsEmpty()
                || !Row[SurfaceCol].IsNumeric() || !Row[BedCol].IsNumeric())
            {
                OutError = FString::Printf(TEXT("water.csv: bad row for %s"), *Bed.ZoneId);
                return false;
            }
            if (Bed.Kind != TEXT("lake") && Bed.Kind != TEXT("river") && Bed.Kind != TEXT("stream"))
            {
                OutError = FString::Printf(TEXT("water.csv: unknown kind %s"), *Bed.Kind);
                return false;
            }
            Bed.SurfaceZM = FCString::Atod(*Row[SurfaceCol]);
            Bed.BedZM = FCString::Atod(*Row[BedCol]);
            Bed.HeadZM = Bed.SurfaceZM;
            if (ParamsCol != INDEX_NONE && !Row[ParamsCol].IsEmpty())
            {
                double Head = 0.0;
                bool bFound = false;
                if (!StTerrainZoneHeightParseHeadZ(Row[ParamsCol], Head, bFound))
                {
                    OutError = FString::Printf(TEXT("water.csv: bad head_z for %s"), *Bed.ZoneId);
                    return false;
                }
                if (bFound)
                {
                    Bed.HeadZM = Head;
                }
            }
            Out.Add(MoveTemp(Bed));
        }
        return true;
    }

    bool LoadZoneBlendsCsv(const FString& Path, TMap<FString, float>& Out, FString& OutError)
    {
        Out.Reset();
        OutError.Reset();
        TArray<FString> Header;
        TArray<TArray<FString>> Rows;
        if (!StTerrainZoneHeightReadTable(Path, Header, Rows,
            { TEXT("zone_id"), TEXT("shape"), TEXT("params"), TEXT("material_name"),
              TEXT("phase"), TEXT("temp_K"), TEXT("priority"), TEXT("blend_m") },
            OutError, TEXT("zones.csv")))
        {
            return false;
        }
        const int32 IdCol = Header.IndexOfByKey(TEXT("zone_id"));
        const int32 BlendCol = Header.IndexOfByKey(TEXT("blend_m"));
        if (IdCol == INDEX_NONE || BlendCol == INDEX_NONE)
        {
            OutError = TEXT("zones.csv header has no blend_m column");
            return false;
        }
        for (const TArray<FString>& Row : Rows)
        {
            if (Row[IdCol].IsEmpty() || !Row[BlendCol].IsNumeric())
            {
                OutError = FString::Printf(TEXT("zones.csv: bad blend_m for zone %s"),
                    *Row[IdCol]);
                return false;
            }
            Out.Add(Row[IdCol], FCString::Atof(*Row[BlendCol]));
        }
        return true;
    }

    static const FHeightRule* StTerrainZoneHeightFindRule(const FZoneHeightCtx& Ctx,
        const FString& ZoneId)
    {
        for (const FHeightRule& Rule : Ctx.Rules)
        {
            if (Rule.ZoneId == ZoneId)
            {
                return &Rule;
            }
        }
        return nullptr;
    }

    static int32 StTerrainZoneHeightFindZoneIndex(const FZoneHeightCtx& Ctx, const FString& ZoneId)
    {
        if (Ctx.Zones == nullptr)
        {
            return INDEX_NONE;
        }
        for (int32 i = 0; i < Ctx.Zones->Num(); ++i)
        {
            if ((*Ctx.Zones)[i].Id == ZoneId)
            {
                return i;
            }
        }
        return INDEX_NONE;
    }

    static int32 StTerrainZoneHeightFindBedIndex(const FZoneHeightCtx& Ctx, const FString& ZoneId)
    {
        for (int32 i = 0; i < Ctx.Beds.Num(); ++i)
        {
            if (Ctx.Beds[i].ZoneId == ZoneId)
            {
                return i;
            }
        }
        return INDEX_NONE;
    }

    bool LoadZoneHeightCtx(const FString& WorldDir, TArray<FZoneDef>& ZonesStorage,
        FZoneHeightCtx& Out, FString& OutError)
    {
        Out = FZoneHeightCtx();
        OutError.Reset();
        if (!LoadZonesFromCsv(FPaths::Combine(WorldDir, TEXT("zones.csv")), ZonesStorage, OutError))
        {
            return false;
        }
        if (!LoadHeightRulesCsv(FPaths::Combine(WorldDir, TEXT("height_rules.csv")),
            Out.Rules, OutError))
        {
            return false;
        }
        if (!LoadWaterCsv(FPaths::Combine(WorldDir, TEXT("water.csv")), Out.Beds, OutError))
        {
            return false;
        }
        if (!LoadZoneBlendsCsv(FPaths::Combine(WorldDir, TEXT("zones.csv")),
            Out.BlendByZone, OutError))
        {
            return false;
        }
        Out.Zones = &ZonesStorage;
        for (const FZoneDef& Zone : ZonesStorage)
        {
            if (StTerrainZoneHeightFindRule(Out, Zone.Id) == nullptr)
            {
                OutError = FString::Printf(TEXT("no height rule for zone %s"), *Zone.Id);
                return false;
            }
        }
        for (const FHeightRule& Rule : Out.Rules)
        {
            if (StTerrainZoneHeightFindZoneIndex(Out, Rule.ZoneId) == INDEX_NONE)
            {
                OutError = FString::Printf(TEXT("height rule for unknown zone %s"), *Rule.ZoneId);
                return false;
            }
        }
        for (const FWaterBedRule& Bed : Out.Beds)
        {
            const int32 Index = StTerrainZoneHeightFindZoneIndex(Out, Bed.ZoneId);
            if (Index == INDEX_NONE)
            {
                OutError = FString::Printf(TEXT("water bed for unknown zone %s"), *Bed.ZoneId);
                return false;
            }
            const FZoneDef& Zone = ZonesStorage[Index];
            const bool bLake = Bed.Kind == TEXT("lake");
            if (bLake != (Zone.Shape == TEXT("disc")))
            {
                OutError = FString::Printf(TEXT("water %s kind %s does not match zone shape %s"),
                    *Bed.ZoneId, *Bed.Kind, *Zone.Shape);
                return false;
            }
        }
        return true;
    }

    static double StTerrainZoneHeightBlendWeight(const FZoneHeightCtx& Ctx,
        const FZoneDef& Zone, double XM, double YM)
    {
        if (!StTerrainZonesContainsPoint(Zone, XM, YM))
        {
            return 0.0;
        }
        const float* Found = Ctx.BlendByZone.Find(Zone.Id);
        const double Blend = Found != nullptr ? static_cast<double>(*Found) : 0.0;
        if (Blend <= 0.0)
        {
            return 1.0;
        }
        const double DepthInside = -StTerrainZonesDistanceToEdge(Zone, XM, YM);
        double T = DepthInside / Blend;
        T = FMath::Min(FMath::Max(T, 0.0), 1.0);
        return T * T * (3.0 - 2.0 * T);
    }

    // Lateral distance to the polyline and the arclength fraction of its nearest
    // point (0 at the head, 1 at the mouth).
    static double StTerrainZoneHeightPolylineQuery(const FZoneDef& Zone, double XM, double YM,
        double& OutT)
    {
        OutT = 0.0;
        const int32 Count = Zone.Params.Num();
        if (Count < 5 || (Count - 1) % 2 != 0)
        {
            return std::numeric_limits<double>::max();
        }
        const int32 PointCount = (Count - 1) / 2;
        double Total = 0.0;
        for (int32 i = 0; i + 1 < PointCount; ++i)
        {
            Total += std::hypot(Zone.Params[2 * i + 2] - Zone.Params[2 * i],
                Zone.Params[2 * i + 3] - Zone.Params[2 * i + 1]);
        }
        if (Total <= 0.0)
        {
            return std::numeric_limits<double>::max();
        }
        double Best = std::numeric_limits<double>::max();
        double Walked = 0.0;
        for (int32 i = 0; i + 1 < PointCount; ++i)
        {
            const double Ax = Zone.Params[2 * i];
            const double Ay = Zone.Params[2 * i + 1];
            const double Bx = Zone.Params[2 * i + 2];
            const double By = Zone.Params[2 * i + 3];
            const double Length = std::hypot(Bx - Ax, By - Ay);
            if (Length <= 0.0)
            {
                continue;
            }
            double T = ((XM - Ax) * (Bx - Ax) + (YM - Ay) * (By - Ay)) / (Length * Length);
            T = FMath::Min(FMath::Max(T, 0.0), 1.0);
            const double D = std::hypot(XM - (Ax + T * (Bx - Ax)), YM - (Ay + T * (By - Ay)));
            if (D < Best)
            {
                Best = D;
                OutT = (Walked + T * Length) / Total;
            }
            Walked += Length;
        }
        return Best;
    }

    static double StTerrainZoneHeightNoise(const FZoneHeightCtx& Ctx, double XM, double YM)
    {
        return static_cast<double>(HeightCm(Ctx.Seed,
            static_cast<float>(XM * 100.0), static_cast<float>(YM * 100.0)));
    }

    static double StTerrainZoneHeightRuleHeightM(const FZoneHeightCtx& Ctx, const FZoneDef& Zone,
        const FHeightRule& Rule, double XM, double YM)
    {
        const double Noise = StTerrainZoneHeightNoise(Ctx, XM, YM);
        if (Zone.Shape == TEXT("disc") && Rule.PeakM != 0.0f)
        {
            const double U = std::hypot(XM - Zone.Params[0], YM - Zone.Params[1])
                / FMath::Max(Zone.Params[2], 1e-9);
            const double W = U >= 1.0 ? 0.0 : (1.0 - U * U);
            const double Bell = W * W;
            return Rule.PeakM * Bell + 0.02 * Rule.AmpM * Noise * Bell;
        }
        return Rule.BaseM + 0.25 * Rule.AmpM * Noise;
    }

    static double StTerrainZoneHeightLandM(const FZoneHeightCtx& Ctx, double XM, double YM)
    {
        if (Ctx.Zones == nullptr)
        {
            return 0.0;
        }
        int32 MaxPriority = -1;
        for (const FZoneDef& Zone : *Ctx.Zones)
        {
            if (StTerrainZonesContainsPoint(Zone, XM, YM) && Zone.Priority > MaxPriority)
            {
                MaxPriority = Zone.Priority;
            }
        }
        if (MaxPriority < 0)
        {
            return 0.0;
        }
        double Sum = 0.0;
        for (const FZoneDef& Zone : *Ctx.Zones)
        {
            if (Zone.Priority != MaxPriority || Zone.MaterialName == TEXT("Water"))
            {
                continue;
            }
            const double Weight = StTerrainZoneHeightBlendWeight(Ctx, Zone, XM, YM);
            if (Weight <= 0.0)
            {
                continue;
            }
            const FHeightRule* Rule = StTerrainZoneHeightFindRule(Ctx, Zone.Id);
            if (Rule == nullptr)
            {
                continue;
            }
            Sum += Weight * StTerrainZoneHeightRuleHeightM(Ctx, Zone, *Rule, XM, YM);
        }
        return Sum;
    }

    double ZoneSurfaceM(const FZoneHeightCtx& Ctx, int32 BedIndex, double XM, double YM)
    {
        if (BedIndex < 0 || BedIndex >= Ctx.Beds.Num())
        {
            return 0.0;
        }
        const FWaterBedRule& Bed = Ctx.Beds[BedIndex];
        if (Bed.Kind == TEXT("lake"))
        {
            return Bed.SurfaceZM;
        }
        const int32 ZoneIndex = StTerrainZoneHeightFindZoneIndex(Ctx, Bed.ZoneId);
        if (ZoneIndex == INDEX_NONE)
        {
            return Bed.SurfaceZM;
        }
        double T = 0.0;
        StTerrainZoneHeightPolylineQuery((*Ctx.Zones)[ZoneIndex], XM, YM, T);
        return Bed.HeadZM + (Bed.SurfaceZM - Bed.HeadZM) * T;
    }

    double ZoneHeightM(const FZoneHeightCtx& Ctx, double XM, double YM)
    {
        double Height = StTerrainZoneHeightLandM(Ctx, XM, YM);
        for (int32 BedIndex = 0; BedIndex < Ctx.Beds.Num(); ++BedIndex)
        {
            const FWaterBedRule& Bed = Ctx.Beds[BedIndex];
            const int32 ZoneIndex = StTerrainZoneHeightFindZoneIndex(Ctx, Bed.ZoneId);
            if (ZoneIndex == INDEX_NONE)
            {
                continue;
            }
            const FZoneDef& Zone = (*Ctx.Zones)[ZoneIndex];
            const double Weight = StTerrainZoneHeightBlendWeight(Ctx, Zone, XM, YM);
            if (Weight <= 0.0)
            {
                continue;
            }
            const double Depth = Bed.BedZM - Bed.SurfaceZM;
            double BedHeight = 0.0;
            if (Bed.Kind == TEXT("lake"))
            {
                const double U = std::hypot(XM - Zone.Params[0], YM - Zone.Params[1])
                    / FMath::Max(Zone.Params[2], 1e-9);
                const double Bowl = U >= 1.0 ? 0.0 : (1.0 - U * U);
                BedHeight = Bed.SurfaceZM + Depth * Bowl;
            }
            else
            {
                double T = 0.0;
                const double Dist = StTerrainZoneHeightPolylineQuery(Zone, XM, YM, T);
                const double HalfWidth = Zone.Params.Last() / 2.0;
                const double U = HalfWidth > 0.0 ? Dist / HalfWidth : 1.0;
                const double Channel = U >= 1.0 ? 0.0 : (1.0 - U * U);
                const double Surface = Bed.HeadZM + (Bed.SurfaceZM - Bed.HeadZM) * T;
                BedHeight = Surface + Depth * Channel;
            }
            Height = Height * (1.0 - Weight) + BedHeight * Weight;
        }
        return Height;
    }

    uint64 ZoneHeightRasterHash(const FZoneHeightCtx& Ctx, double StepM)
    {
        constexpr uint64 StTerrainZoneHeightFnvOffset = 14695981039346656037ull;
        constexpr uint64 StTerrainZoneHeightFnvPrime = 1099511628211ull;
        const double R = StTerrainZonesWorldRadiusM;
        if (StepM <= 0.0)
        {
            return StTerrainZoneHeightFnvOffset;
        }
        const int32 Steps = static_cast<int32>(std::llround(2.0 * R / StepM));
        uint64 Hash = StTerrainZoneHeightFnvOffset;
        for (int32 Iy = 0; Iy <= Steps; ++Iy)
        {
            const double Y = -R + Iy * StepM;
            for (int32 Ix = 0; Ix <= Steps; ++Ix)
            {
                const double X = -R + Ix * StepM;
                if (X * X + Y * Y > R * R + 1e-9)
                {
                    continue;
                }
                const int32 Millimetres = static_cast<int32>(std::llround(ZoneHeightM(Ctx, X, Y) * 1000.0));
                const uint32 Value = static_cast<uint32>(Millimetres);
                for (int32 Shift = 0; Shift < 32; Shift += 8)
                {
                    Hash ^= static_cast<uint64>((Value >> Shift) & 0xFFu);
                    Hash *= StTerrainZoneHeightFnvPrime;
                }
            }
        }
        return Hash;
    }
}
