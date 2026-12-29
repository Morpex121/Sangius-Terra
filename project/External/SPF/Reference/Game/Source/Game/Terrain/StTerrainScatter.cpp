#include "Terrain/StTerrainScatter.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include <cmath>

// GEN-2f: props.csv density * chunk area, rounded with a hash fraction (never a
// blanket floor), placed on a hash-jittered grid and filtered by dominant zone.
namespace StTerrain
{
    static TArray<FString> StTerrainScatterParseCsvLine(const FString& Line)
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

    static uint64 StTerrainScatterMix(uint64 A, uint64 B)
    {
        uint64 H = A * 0x9E3779B97F4A7C15ull + B + 0xD1B54A32D192ED03ull;
        H ^= H >> 30;
        H *= 0xBF58476D1CE4E5B9ull;
        H ^= H >> 27;
        H *= 0x94D049BB133111EBull;
        H ^= H >> 31;
        return H;
    }

    static double StTerrainScatterUnit(uint64 H)
    {
        return static_cast<double>(H >> 11) * (1.0 / 9007199254740992.0);
    }

    // Channel 0..4: 0 = fraction decision, 1/2 = cell jitter, 3 = yaw, 4 = scale.
    static uint64 StTerrainScatterSampleHash(uint64 ChunkKey, int32 RuleIndex,
        uint32 Sample, uint32 Channel)
    {
        const uint64 RuleSalt = static_cast<uint64>(static_cast<uint32>(RuleIndex)) * 0x9E3779B1ull;
        return StTerrainScatterMix(ChunkKey ^ RuleSalt,
            (static_cast<uint64>(Sample) << 8) | static_cast<uint64>(Channel));
    }

    bool LoadScatterRulesCsv(const FString& Path, TArray<FScatterRule>& Out, FString& OutError)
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
        const TArray<FString> Header = StTerrainScatterParseCsvLine(Lines[0]);
        const int32 ZoneCol = Header.IndexOfByKey(TEXT("zone_id"));
        const int32 KindCol = Header.IndexOfByKey(TEXT("kind"));
        const int32 DensityCol = Header.IndexOfByKey(TEXT("density_per_ha"));
        const int32 PoolCol = Header.IndexOfByKey(TEXT("pool"));
        const int32 ScaleMinCol = Header.IndexOfByKey(TEXT("scale_min"));
        const int32 ScaleMaxCol = Header.IndexOfByKey(TEXT("scale_max"));
        if (ZoneCol == INDEX_NONE || KindCol == INDEX_NONE || DensityCol == INDEX_NONE
            || PoolCol == INDEX_NONE || ScaleMinCol == INDEX_NONE || ScaleMaxCol == INDEX_NONE)
        {
            OutError = TEXT("props.csv header is missing a required column");
            return false;
        }
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            const TArray<FString> Cells = StTerrainScatterParseCsvLine(Lines[LineIndex]);
            if (Cells.Num() == 1 && Cells[0].TrimStartAndEnd().IsEmpty())
            {
                continue;
            }
            if (Cells.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("props line %d: %d cells, expected %d"),
                    LineIndex + 1, Cells.Num(), Header.Num());
                return false;
            }
            FScatterRule Rule;
            Rule.ZoneId = Cells[ZoneCol].TrimStartAndEnd();
            Rule.Kind = Cells[KindCol].TrimStartAndEnd();
            const FString DensityText = Cells[DensityCol].TrimStartAndEnd();
            const FString ScaleMinText = Cells[ScaleMinCol].TrimStartAndEnd();
            const FString ScaleMaxText = Cells[ScaleMaxCol].TrimStartAndEnd();
            if (Rule.ZoneId.IsEmpty() || Rule.Kind.IsEmpty())
            {
                OutError = FString::Printf(TEXT("props line %d: empty zone_id/kind"), LineIndex + 1);
                return false;
            }
            if (!DensityText.IsNumeric() || !ScaleMinText.IsNumeric() || !ScaleMaxText.IsNumeric())
            {
                OutError = FString::Printf(TEXT("props line %d: bad density/scale"), LineIndex + 1);
                return false;
            }
            Rule.Pool = Cells[PoolCol].TrimStartAndEnd();
            Rule.DensityPerHa = FCString::Atod(*DensityText);
            Rule.ScaleMin = FCString::Atof(*ScaleMinText);
            Rule.ScaleMax = FCString::Atof(*ScaleMaxText);
            if (Rule.DensityPerHa < 0.0 || Rule.ScaleMin <= 0.0f || Rule.ScaleMin > Rule.ScaleMax)
            {
                OutError = FString::Printf(TEXT("props line %d: density/scale out of range"), LineIndex + 1);
                return false;
            }
            Out.Add(MoveTemp(Rule));
        }
        if (Out.Num() == 0)
        {
            OutError = TEXT("props.csv yielded no rules");
            return false;
        }
        return true;
    }

    float ScatterRingMultiplier(const FString& Kind, ELodRing Ring)
    {
        if (Ring == ELodRing::Outside)
        {
            return 0.0f;
        }
        if (Kind == TEXT("tree"))
        {
            if (Ring == ELodRing::Near) { return 1.0f; }
            if (Ring == ELodRing::Mid) { return 1.0f; }
            return 0.125f; // Far: sparse impostor layer only
        }
        if (Kind == TEXT("grass"))
        {
            if (Ring == ELodRing::Near) { return 1.0f; }
            if (Ring == ELodRing::Mid) { return 0.25f; }
            return 0.0f;
        }
        return 1.0f; // rock/boulder/reed/unknown stand in every ring at full density
    }

    void BuildScatterForChunk(int32 Seed, FIntPoint Coord, ELodRing Ring,
        const TArray<FZoneDef>& Zones, const TArray<FScatterRule>& Rules,
        TArray<FScatterInstance>& Out)
    {
        Out.Reset();
        if (Ring == ELodRing::Outside || Zones.Num() == 0 || Rules.Num() == 0)
        {
            return;
        }
        const double OriginX = static_cast<double>(Coord.X) * StTerrainScatterChunkM;
        const double OriginY = static_cast<double>(Coord.Y) * StTerrainScatterChunkM;
        const uint64 CoordKey = (static_cast<uint64>(static_cast<uint32>(Coord.X)) << 32)
            | static_cast<uint64>(static_cast<uint32>(Coord.Y));
        const uint64 ChunkKey = StTerrainScatterMix(
            static_cast<uint64>(static_cast<uint32>(Seed)) ^ 0x51ED270B7F4A7C15ull, CoordKey);

        for (int32 RuleIdx = 0; RuleIdx < Rules.Num(); ++RuleIdx)
        {
            const FScatterRule& Rule = Rules[RuleIdx];
            const float Mult = ScatterRingMultiplier(Rule.Kind, Ring);
            if (Mult <= 0.0f)
            {
                continue;
            }
            int32 RuleZone = INDEX_NONE;
            for (int32 ZoneIdx = 0; ZoneIdx < Zones.Num(); ++ZoneIdx)
            {
                if (Zones[ZoneIdx].Id == Rule.ZoneId)
                {
                    RuleZone = ZoneIdx;
                    break;
                }
            }
            if (RuleZone == INDEX_NONE)
            {
                continue;
            }
            const double Expected = Rule.DensityPerHa * StTerrainScatterChunkAreaHa
                * static_cast<double>(Mult);
            if (Expected <= 0.0)
            {
                continue;
            }
            const double BaseD = std::floor(Expected);
            int32 Count = static_cast<int32>(BaseD);
            if (StTerrainScatterUnit(StTerrainScatterSampleHash(ChunkKey, RuleIdx, 0x00FFFFFFu, 0))
                < Expected - BaseD)
            {
                ++Count;
            }
            if (Count <= 0)
            {
                continue;
            }
            const bool bLiquidForbidden = Rule.Kind == TEXT("tree") || Rule.Kind == TEXT("grass");
            const int32 Side = static_cast<int32>(std::ceil(std::sqrt(static_cast<double>(Count))));
            for (int32 Sample = 0; Sample < Count; ++Sample)
            {
                const int32 CellX = Sample % Side;
                const int32 CellY = Sample / Side;
                const double U = StTerrainScatterUnit(
                    StTerrainScatterSampleHash(ChunkKey, RuleIdx, static_cast<uint32>(Sample), 1));
                const double V = StTerrainScatterUnit(
                    StTerrainScatterSampleHash(ChunkKey, RuleIdx, static_cast<uint32>(Sample), 2));
                const double X = OriginX + (CellX + U) / Side * StTerrainScatterChunkM;
                const double Y = OriginY + (CellY + V) / Side * StTerrainScatterChunkM;
                const int32 ZoneIdx = DominantZoneIndex(Zones, X, Y);
                if (ZoneIdx != RuleZone)
                {
                    continue;
                }
                if (bLiquidForbidden && Zones[ZoneIdx].Phase == TEXT("Liquid"))
                {
                    continue;
                }
                FScatterInstance Inst;
                Inst.PosM = FVector2D(static_cast<float>(X), static_cast<float>(Y));
                Inst.YawDeg = static_cast<float>(360.0 * StTerrainScatterUnit(
                    StTerrainScatterSampleHash(ChunkKey, RuleIdx, static_cast<uint32>(Sample), 3)));
                Inst.Scale = Rule.ScaleMin + (Rule.ScaleMax - Rule.ScaleMin)
                    * static_cast<float>(StTerrainScatterUnit(
                        StTerrainScatterSampleHash(ChunkKey, RuleIdx, static_cast<uint32>(Sample), 4)));
                Inst.RuleIndex = RuleIdx;
                Inst.ZoneIndex = ZoneIdx;
                Out.Add(Inst);
            }
        }
    }

    FScatterBudgetStats CountScatterBudget(int32 Seed, const TArray<FZoneDef>& Zones,
        const TArray<FScatterRule>& Rules)
    {
        FScatterBudgetStats Stats;
        TArray<FScatterInstance> Instances;
        constexpr int32 Half = 17; // covers the 512 m disc (16 chunks = 512 m)
        for (int32 Cy = -Half; Cy <= Half; ++Cy)
        {
            for (int32 Cx = -Half; Cx <= Half; ++Cx)
            {
                const FIntPoint Coord(Cx, Cy);
                const ELodRing Ring = ClassifyChunk(Coord);
                if (Ring == ELodRing::Outside)
                {
                    continue;
                }
                BuildScatterForChunk(Seed, Coord, Ring, Zones, Rules, Instances);
                for (const FScatterInstance& Inst : Instances)
                {
                    const FString& Kind = Rules[Inst.RuleIndex].Kind;
                    ++Stats.TotalInstances;
                    if (Kind == TEXT("tree"))
                    {
                        if (Ring == ELodRing::Near) { ++Stats.TreeNear; }
                        else if (Ring == ELodRing::Mid) { ++Stats.TreeMid; }
                        else { ++Stats.TreeFar; }
                    }
                    else if (Kind == TEXT("grass"))
                    {
                        if (Ring == ELodRing::Near) { ++Stats.GrassNear; }
                        else if (Ring == ELodRing::Mid) { ++Stats.GrassMid; }
                        else { ++Stats.GrassFar; }
                    }
                    else if (Kind == TEXT("rock") || Kind == TEXT("boulder"))
                    {
                        if (Ring == ELodRing::Near) { ++Stats.RockNear; }
                        else if (Ring == ELodRing::Mid) { ++Stats.RockMid; }
                        else { ++Stats.RockFar; }
                    }
                    else
                    {
                        ++Stats.Other;
                    }
                }
            }
        }
        auto StTerrainScatterOverage = [](int32 Total, int32 Cap)
        {
            return Total > Cap ? Total - Cap : 0;
        };
        Stats.DroppedByBudget =
            StTerrainScatterOverage(Stats.TreeNear, StTerrainScatterTreeNearMax)
            + StTerrainScatterOverage(Stats.TreeMid + Stats.TreeFar, StTerrainScatterTreeMidFarMax)
            + StTerrainScatterOverage(Stats.GrassNear + Stats.GrassMid + Stats.GrassFar,
                StTerrainScatterGrassMax)
            + StTerrainScatterOverage(Stats.RockNear + Stats.RockMid + Stats.RockFar,
                StTerrainScatterRockMax);
        if (Stats.DroppedByBudget > 0)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("Scatter budget exceeded: treeNear=%d (max %d) treeMidFar=%d (max %d) grass=%d (max %d) rock=%d (max %d) dropped=%d"),
                Stats.TreeNear, StTerrainScatterTreeNearMax,
                Stats.TreeMid + Stats.TreeFar, StTerrainScatterTreeMidFarMax,
                Stats.GrassNear + Stats.GrassMid + Stats.GrassFar, StTerrainScatterGrassMax,
                Stats.RockNear + Stats.RockMid + Stats.RockFar, StTerrainScatterRockMax,
                Stats.DroppedByBudget);
        }
        return Stats;
    }

    uint64 HashScatter(const TArray<FScatterInstance>& Instances)
    {
        constexpr uint64 StTerrainScatterFnvOffset = 14695981039346656037ull;
        constexpr uint64 StTerrainScatterFnvPrime = 1099511628211ull;
        uint64 Hash = StTerrainScatterFnvOffset;
        auto StTerrainScatterHashBytes = [&Hash](const void* Data, int32 NumBytes)
        {
            const uint8* Bytes = static_cast<const uint8*>(Data);
            for (int32 i = 0; i < NumBytes; ++i)
            {
                Hash ^= static_cast<uint64>(Bytes[i]);
                Hash *= StTerrainScatterFnvPrime;
            }
        };
        const int32 Count = Instances.Num();
        StTerrainScatterHashBytes(&Count, 4);
        for (const FScatterInstance& Inst : Instances)
        {
            const float Px = Inst.PosM.X;
            const float Py = Inst.PosM.Y;
            StTerrainScatterHashBytes(&Inst.RuleIndex, 4);
            StTerrainScatterHashBytes(&Inst.ZoneIndex, 4);
            StTerrainScatterHashBytes(&Inst.YawDeg, 4);
            StTerrainScatterHashBytes(&Inst.Scale, 4);
            StTerrainScatterHashBytes(&Px, 4);
            StTerrainScatterHashBytes(&Py, 4);
        }
        return Hash;
    }
}
