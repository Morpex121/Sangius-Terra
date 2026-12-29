#include "Terrain/StTerrainZones.h"

#include "Data/MaterialData.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <cmath>
#include <limits>

// GEN-2c: parity with Game/docs/data/world/check_world.py — same shapes, same
// epsilon slack, same raster traversal and FNV-1a byte order.
namespace StTerrain
{
    static TArray<FString> StTerrainZonesParseCsvLine(const FString& Line)
    {
        TArray<FString> Out;
        FString Cur;
        bool bInQuotes = false;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (bInQuotes)
            {
                if (C == TEXT('"'))
                {
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"')) { Cur += TEXT('"'); ++i; }
                    else { bInQuotes = false; }
                }
                else { Cur += C; }
            }
            else if (C == TEXT('"')) { bInQuotes = true; }
            else if (C == TEXT(',')) { Out.Add(Cur); Cur.Empty(); }
            else { Cur += C; }
        }
        Out.Add(Cur);
        return Out;
    }

    static void StTerrainZonesParseParams(const FString& Text, TMap<FString, FString>& Out)
    {
        TArray<FString> Parts;
        Text.ParseIntoArray(Parts, TEXT(";"), false);
        for (const FString& Part : Parts)
        {
            FString Key;
            FString Value;
            if (Part.Split(TEXT("="), &Key, &Value))
            {
                Out.Add(Key.TrimStartAndEnd(), Value.TrimStartAndEnd());
            }
        }
    }

    static double StTerrainZonesPolylineDistance(const FZoneDef& Zone, double X, double Y)
    {
        const int32 Count = Zone.Params.Num();
        if (Count < 5 || (Count - 1) % 2 != 0)
        {
            return std::numeric_limits<double>::max();
        }
        const int32 PointCount = (Count - 1) / 2;
        double Best = std::numeric_limits<double>::max();
        for (int32 i = 0; i + 1 < PointCount; ++i)
        {
            const double Ax = Zone.Params[2 * i];
            const double Ay = Zone.Params[2 * i + 1];
            const double Bx = Zone.Params[2 * i + 2];
            const double By = Zone.Params[2 * i + 3];
            const double Length = std::hypot(Bx - Ax, By - Ay);
            if (Length == 0.0)
            {
                continue;
            }
            double T = ((X - Ax) * (Bx - Ax) + (Y - Ay) * (By - Ay)) / (Length * Length);
            T = FMath::Min(FMath::Max(T, 0.0), 1.0);
            const double D = std::hypot(X - (Ax + T * (Bx - Ax)), Y - (Ay + T * (By - Ay)));
            Best = FMath::Min(Best, D);
        }
        return Best;
    }

    bool StTerrainZonesContainsPoint(const FZoneDef& Zone, double XM, double YM)
    {
        if (Zone.Shape == TEXT("disc"))
        {
            if (Zone.Params.Num() < 3)
            {
                return false;
            }
            const double Cx = Zone.Params[0];
            const double Cy = Zone.Params[1];
            const double R = Zone.Params[2];
            return (XM - Cx) * (XM - Cx) + (YM - Cy) * (YM - Cy) <= R * R + 1e-9;
        }
        if (Zone.Shape == TEXT("sector"))
        {
            if (Zone.Params.Num() < 4)
            {
                return false;
            }
            const double A0 = Zone.Params[0];
            const double A1 = Zone.Params[1];
            const double R0 = Zone.Params[2];
            const double R1 = Zone.Params[3];
            const double D = std::hypot(XM, YM);
            if (D < R0 - 1e-9 || D > R1 + 1e-9)
            {
                return false;
            }
            // Same azimuth convention as the validator: atan2(x, y), 0..360.
            const double StTerrainZonesRadToDeg = 180.0 / 3.14159265358979323846;
            double Ang = std::fmod(std::atan2(XM, YM) * StTerrainZonesRadToDeg, 360.0);
            if (Ang < 0.0)
            {
                Ang += 360.0;
            }
            if (A0 <= A1)
            {
                return A0 - 1e-9 <= Ang && Ang <= A1 + 1e-9;
            }
            return Ang >= A0 - 1e-9 || Ang <= A1 + 1e-9;
        }
        if (Zone.Shape == TEXT("polyline"))
        {
            if (Zone.Params.Num() < 5)
            {
                return false;
            }
            const double HalfWidth = Zone.Params.Last() / 2.0;
            return StTerrainZonesPolylineDistance(Zone, XM, YM) <= HalfWidth + 1e-9;
        }
        return false;
    }

    double StTerrainZonesDistanceToEdge(const FZoneDef& Zone, double XM, double YM)
    {
        if (Zone.Shape == TEXT("disc") && Zone.Params.Num() >= 3)
        {
            return std::hypot(XM - Zone.Params[0], YM - Zone.Params[1]) - Zone.Params[2];
        }
        if (Zone.Shape == TEXT("polyline") && Zone.Params.Num() >= 5)
        {
            return StTerrainZonesPolylineDistance(Zone, XM, YM) - Zone.Params.Last() / 2.0;
        }
        return 1.0e12;
    }

    int32 DominantZoneIndex(const TArray<FZoneDef>& Zones, double XM, double YM)
    {
        const double R = StTerrainZonesWorldRadiusM;
        if (XM * XM + YM * YM > R * R + 1e-9)
        {
            return -1;
        }
        int32 Best = -1;
        int32 BestPriority = 0;
        for (int32 i = 0; i < Zones.Num(); ++i)
        {
            if (!StTerrainZonesContainsPoint(Zones[i], XM, YM))
            {
                continue;
            }
            if (Best < 0 || Zones[i].Priority > BestPriority)
            {
                Best = i;
                BestPriority = Zones[i].Priority;
            }
        }
        return Best;
    }

    uint64 RasterHashFnv64(const TArray<FZoneDef>& Zones, double StepM)
    {
        constexpr uint64 StTerrainZonesFnvOffset = 14695981039346656037ull;
        constexpr uint64 StTerrainZonesFnvPrime = 1099511628211ull;
        const double R = StTerrainZonesWorldRadiusM;
        if (StepM <= 0.0)
        {
            return StTerrainZonesFnvOffset;
        }
        const int32 Steps = static_cast<int32>(std::llround(2.0 * R / StepM));
        uint64 Hash = StTerrainZonesFnvOffset;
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
                const int32 Index = DominantZoneIndex(Zones, X, Y);
                const uint32 Value = Index < 0 ? 0xFFFFFFFFu : static_cast<uint32>(Index);
                for (int32 Shift = 0; Shift < 32; Shift += 8)
                {
                    Hash ^= static_cast<uint64>((Value >> Shift) & 0xFFu);
                    Hash *= StTerrainZonesFnvPrime;
                }
            }
        }
        return Hash;
    }

    bool StTerrainZonesMaterialNameExists(const FString& MaterialName)
    {
        if (MaterialName.IsEmpty())
        {
            return false;
        }
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            return false;
        }
        const TArray<FString> Header = StTerrainZonesParseCsvLine(Lines[0]);
        const int32 IdCol = Header.IndexOfByKey(TEXT("id"));
        if (IdCol == INDEX_NONE)
        {
            return false;
        }
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            const TArray<FString> Cells = StTerrainZonesParseCsvLine(Lines[i]);
            if (Cells.Num() != Header.Num() || Cells[IdCol] != MaterialName)
            {
                continue;
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c)
            {
                Row.Add(Header[c], Cells[c]);
            }
            UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
            return IsValid(Asset) && UMaterialData::ImportFromRow(Asset, Row);
        }
        return false;
    }

    bool ZoneMaterialExists(const FZoneDef& Zone)
    {
        return StTerrainZonesMaterialNameExists(Zone.MaterialName);
    }

    bool LoadZonesFromCsv(const FString& Path, TArray<FZoneDef>& Out, FString& OutError)
    {
        Out.Reset();
        OutError.Reset();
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
        const TArray<FString> Header = StTerrainZonesParseCsvLine(Lines[0]);
        const int32 IdCol = Header.IndexOfByKey(TEXT("zone_id"));
        const int32 ShapeCol = Header.IndexOfByKey(TEXT("shape"));
        const int32 ParamsCol = Header.IndexOfByKey(TEXT("params"));
        const int32 MaterialCol = Header.IndexOfByKey(TEXT("material_name"));
        const int32 PhaseCol = Header.IndexOfByKey(TEXT("phase"));
        const int32 TempCol = Header.IndexOfByKey(TEXT("temp_K"));
        const int32 PriorityCol = Header.IndexOfByKey(TEXT("priority"));
        if (IdCol == INDEX_NONE || ShapeCol == INDEX_NONE || ParamsCol == INDEX_NONE
            || MaterialCol == INDEX_NONE || PhaseCol == INDEX_NONE
            || TempCol == INDEX_NONE || PriorityCol == INDEX_NONE)
        {
            OutError = TEXT("zones.csv header is missing a required column");
            return false;
        }
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            const TArray<FString> Cells = StTerrainZonesParseCsvLine(Lines[LineIndex]);
            if (Cells.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("line %d: %d cells, expected %d"),
                    LineIndex + 1, Cells.Num(), Header.Num());
                return false;
            }
            FZoneDef Zone;
            Zone.Id = Cells[IdCol].TrimStartAndEnd();
            Zone.Shape = Cells[ShapeCol].TrimStartAndEnd();
            Zone.MaterialName = Cells[MaterialCol].TrimStartAndEnd();
            Zone.Phase = Cells[PhaseCol].TrimStartAndEnd();
            const FString PriorityText = Cells[PriorityCol].TrimStartAndEnd();
            const FString TempText = Cells[TempCol].TrimStartAndEnd();
            if (!PriorityText.IsNumeric() || !TempText.IsNumeric())
            {
                OutError = FString::Printf(TEXT("zone %s: bad priority/temp_K"), *Zone.Id);
                return false;
            }
            Zone.Priority = FCString::Atoi(*PriorityText);
            Zone.TempK = FCString::Atof(*TempText);

            TMap<FString, FString> Params;
            StTerrainZonesParseParams(Cells[ParamsCol], Params);
            auto StTerrainZonesParam = [&Params](const TCHAR* Key, double& OutValue) -> bool
            {
                const FString* Found = Params.Find(FString(Key));
                if (!Found || Found->IsEmpty())
                {
                    return false;
                }
                OutValue = FCString::Atod(**Found);
                return true;
            };

            if (Zone.Shape == TEXT("disc"))
            {
                double Cx = 0.0;
                double Cy = 0.0;
                double R = 0.0;
                if (!StTerrainZonesParam(TEXT("cx"), Cx)
                    || !StTerrainZonesParam(TEXT("cy"), Cy)
                    || !StTerrainZonesParam(TEXT("r"), R))
                {
                    OutError = FString::Printf(TEXT("zone %s: disc needs r,cx,cy"), *Zone.Id);
                    return false;
                }
                Zone.Params = { Cx, Cy, R };
            }
            else if (Zone.Shape == TEXT("sector"))
            {
                double A0 = 0.0;
                double A1 = 0.0;
                double R0 = 0.0;
                double R1 = 0.0;
                if (!StTerrainZonesParam(TEXT("a0"), A0)
                    || !StTerrainZonesParam(TEXT("a1"), A1)
                    || !StTerrainZonesParam(TEXT("r0"), R0)
                    || !StTerrainZonesParam(TEXT("r1"), R1))
                {
                    OutError = FString::Printf(TEXT("zone %s: sector needs a0,a1,r0,r1"), *Zone.Id);
                    return false;
                }
                Zone.Params = { A0, A1, R0, R1 };
            }
            else if (Zone.Shape == TEXT("polyline"))
            {
                const FString* Points = Params.Find(TEXT("pts"));
                double Width = 0.0;
                if (!Points || Points->IsEmpty() || !StTerrainZonesParam(TEXT("w"), Width))
                {
                    OutError = FString::Printf(TEXT("zone %s: polyline needs pts,w"), *Zone.Id);
                    return false;
                }
                TArray<FString> PointTexts;
                Points->ParseIntoArray(PointTexts, TEXT("|"), true);
                if (PointTexts.Num() < 2)
                {
                    OutError = FString::Printf(TEXT("zone %s: polyline needs >=2 points"), *Zone.Id);
                    return false;
                }
                for (const FString& PointText : PointTexts)
                {
                    FString XText;
                    FString YText;
                    if (!PointText.Split(TEXT(":"), &XText, &YText)
                        || !XText.IsNumeric() || !YText.IsNumeric())
                    {
                        OutError = FString::Printf(TEXT("zone %s: bad point %s"),
                            *Zone.Id, *PointText);
                        return false;
                    }
                    Zone.Params.Add(FCString::Atod(*XText));
                    Zone.Params.Add(FCString::Atod(*YText));
                }
                Zone.Params.Add(Width);
            }
            else
            {
                OutError = FString::Printf(TEXT("zone %s: unknown shape %s"),
                    *Zone.Id, *Zone.Shape);
                return false;
            }
            Out.Add(MoveTemp(Zone));
        }
        if (Out.Num() == 0)
        {
            OutError = TEXT("zones.csv yielded no zones");
            return false;
        }
        return true;
    }
}
