// WGS-NATIVE-MATERIALIZATION-SANDBOX-1: test-only native sandbox preparation.
// Source-only in this gate (owner slot not granted): NOT compiled, NOT run.
// The tests characterize the existing water API honestly: mass/volume can be
// represented through StTerrain::MakeLakeVolume -> WaterSph::FVolume, but the
// stored state carries only an axis-aligned FBox (no exact disc occupancy),
// no material id and no energy/enthalpy contract. Shape preservation remains
// BLOCKED_SHAPE_CONTRACT until an owner-approved shape-aware API/contract exists.
// No production call sites, no world/save mutation, no SPH step, no WMS writer.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/MaterialData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Runes/WaterSphCore.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Terrain/StTerrainLakePatch.h"

namespace WgsSandbox
{
    const TCHAR* const WgsSandboxFixtureRel =
        TEXT("docs/WGS-NATIVE-READONLY-HARNESS-1/mixed_lab_projection_fixture.json");
    const TCHAR* const WgsSandboxManifestRel =
        TEXT("../tools/wgs/fixtures/exclusions_candidate/mixed_lab.manifest.json");
    const TCHAR* const WgsSandboxWaterFeatureId =
        TEXT("wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone");
    const TCHAR* const WgsSandboxProjectionHash =
        TEXT("7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e");
    const TCHAR* const WgsSandboxPlanHash =
        TEXT("f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d");
    const TCHAR* const WgsSandboxCatalogSha =
        TEXT("cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1");
    const TCHAR* const WgsSandboxWaterRowSha =
        TEXT("6220d36cdf143b34d25ff752262db06565c0e11863e0547804381a2730acc188");
    const TCHAR* const WgsSandboxManifestHash =
        TEXT("3b6a052d06a002aa690896ed7d240c6c84ec2ff814630bdef51dc31089f11fc0");
    const TCHAR* const WgsSandboxProjectionSchema = TEXT("wgs.terralab.projection/1");
    const TCHAR* const WgsSandboxManifestSchema = TEXT("wgs.exclusions.manifest/1");
    const TCHAR* const WgsSandboxGeneratorVersion = TEXT("wgs-ref-1.0.0");

    // Independent hand-authored expectations for the pinned flat fixture.
    const double WgsSandboxExpectedAreaM2 = 7.0685834705770345;
    const double WgsSandboxExpectedVolumeM3 = 3.5342917352885173;
    const double WgsSandboxExpectedMassKg = 3534.2917352885173;
    const double WgsSandboxExpectedAabbAreaM2 = 9.0;
    const double WgsSandboxExpectedAabbMassKg = 4500.0;
    const double WgsSandboxRelativeTolerance = 1.0e-6;
    const double WgsSandboxMaxDepthCm = 100000.0;
    const double WgsSandboxMaxRadiusCm = 100000.0;
    const double WgsSandboxMaxInitialTempK = 10000.0;

    // Test-only call instrumentation: counts entries into MakeLakeVolume/FCore birth.
    int32 WgsSandboxAllocationAttempts = 0;

    struct FWaterSandboxRequest
    {
        FString FeatureId;
        double CenterXCm = 0.0;
        double CenterYCm = 0.0;
        double RadiusCm = 0.0;
        double DepthCm = 0.0;
        double SurfaceZCm = 0.0;
        double InitialTempK = 0.0;
        double SearchMinXCm = 0.0;
        double SearchMinYCm = 0.0;
        double SearchMaxXCm = 0.0;
        double SearchMaxYCm = 0.0;
        FString MaterialId;
        FString CatalogSha;
        FString RowSha;
        FString ProjectionHash;
        FString PlanHash;
    };

    bool WgsSandboxParseObject(const FString& Text, TSharedPtr<FJsonObject>& OutObject)
    {
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
        return FJsonSerializer::Deserialize(Reader, OutObject) && OutObject.IsValid();
    }

    bool WgsSandboxSerializeObject(const TSharedPtr<FJsonObject>& Object, FString& OutText)
    {
        if (!Object.IsValid())
        {
            return false;
        }
        OutText.Reset();
        const TSharedRef<FJsonObject> Ref = Object.ToSharedRef();
        return FJsonSerializer::Serialize(Ref, TJsonWriterFactory<>::Create(&OutText));
    }

    bool WgsSandboxGetObject(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key,
        TSharedPtr<FJsonObject>& OutSub)
    {
        const TSharedPtr<FJsonObject>* Ptr = nullptr;
        if (!Object.IsValid() || !Object->TryGetObjectField(Key, Ptr) || Ptr == nullptr || !Ptr->IsValid())
        {
            return false;
        }
        OutSub = *Ptr;
        return true;
    }

    bool WgsSandboxGetArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key,
        TArray<TSharedPtr<FJsonValue>>& OutArray)
    {
        const TArray<TSharedPtr<FJsonValue>>* Ptr = nullptr;
        if (!Object.IsValid() || !Object->TryGetArrayField(Key, Ptr) || Ptr == nullptr)
        {
            return false;
        }
        OutArray = *Ptr;
        return true;
    }

    bool WgsSandboxGetString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString& OutValue)
    {
        return Object.IsValid() && Object->TryGetStringField(Key, OutValue);
    }

    bool WgsSandboxGetStringPair(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key,
        FString& OutA, FString& OutB)
    {
        TArray<TSharedPtr<FJsonValue>> Values;
        if (!WgsSandboxGetArray(Object, Key, Values) || Values.Num() != 2 ||
            !Values[0].IsValid() || !Values[1].IsValid())
        {
            return false;
        }
        OutA = Values[0]->AsString();
        OutB = Values[1]->AsString();
        return true;
    }

    bool WgsSandboxTryFiniteNumber(const FString& Text, double& Out)
    {
        if (Text.IsEmpty() || !Text.IsNumeric())
        {
            return false;
        }
        const double Value = FCString::Atod(*Text);
        if (!FMath::IsFinite(Value))
        {
            return false;
        }
        Out = Value;
        return true;
    }

    bool WgsSandboxFindFeature(const TSharedPtr<FJsonObject>& Root, const FString& LogicalId,
        TSharedPtr<FJsonObject>& OutFeature, int32& OutOccurrences, TSharedPtr<FJsonValue>& OutValue)
    {
        OutOccurrences = 0;
        OutFeature.Reset();
        OutValue.Reset();
        TArray<TSharedPtr<FJsonValue>> Features;
        if (!WgsSandboxGetArray(Root, TEXT("features"), Features))
        {
            return false;
        }
        for (const TSharedPtr<FJsonValue>& Value : Features)
        {
            if (!Value.IsValid())
            {
                return false;
            }
            const TSharedPtr<FJsonObject> Feature = Value->AsObject();
            FString Id;
            if (Feature.IsValid() && WgsSandboxGetString(Feature, TEXT("logical_id"), Id) && Id == LogicalId)
            {
                ++OutOccurrences;
                OutFeature = Feature;
                OutValue = Value;
            }
        }
        return OutFeature.IsValid();
    }

    bool WgsSandboxParseCsvLine(const FString& Line, TArray<FString>& OutCells)
    {
        OutCells.Reset();
        FString Cur;
        bool bInQuotes = false;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (bInQuotes)
            {
                if (C == TEXT('"'))
                {
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"'))
                    {
                        Cur += TEXT('"');
                        ++i;
                    }
                    else
                    {
                        bInQuotes = false;
                    }
                }
                else
                {
                    Cur += C;
                }
            }
            else if (C == TEXT('"'))
            {
                bInQuotes = true;
            }
            else if (C == TEXT(','))
            {
                OutCells.Add(Cur);
                Cur.Reset();
            }
            else
            {
                Cur += C;
            }
        }
        OutCells.Add(Cur);
        return !bInQuotes;
    }

    bool WgsSandboxLoadWaterRow(TMap<FString, FString>& OutRow, FString& OutError)
    {
        const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/data/materials.csv"));
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("materials.csv not readable: %s"), *Path);
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            OutError = TEXT("materials.csv has no data rows");
            return false;
        }
        TArray<FString> Header;
        if (!WgsSandboxParseCsvLine(Lines[0], Header))
        {
            OutError = TEXT("materials.csv header parse failed");
            return false;
        }
        const int32 IdCol = Header.IndexOfByKey(TEXT("id"));
        if (IdCol == INDEX_NONE)
        {
            OutError = TEXT("materials.csv has no id column");
            return false;
        }
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            if (Lines[LineIndex].IsEmpty())
            {
                continue;
            }
            TArray<FString> Cells;
            if (!WgsSandboxParseCsvLine(Lines[LineIndex], Cells) || Cells.Num() != Header.Num())
            {
                OutError = TEXT("materials.csv row/header width mismatch");
                return false;
            }
            if (Cells[IdCol].TrimStartAndEnd() != TEXT("Water"))
            {
                continue;
            }
            OutRow.Reset();
            for (int32 c = 0; c < Header.Num(); ++c)
            {
                OutRow.Add(Header[c], Cells[c].TrimStartAndEnd());
            }
            return true;
        }
        OutError = TEXT("Water row not found in materials.csv");
        return false;
    }

    bool WgsSandboxIsRectIntersectingDisc(double CenterXMm, double CenterYMm, double RadiusMm,
        double MinX, double MinY, double MaxX, double MaxY, double ClearanceMm)
    {
        const double ClosestX = FMath::Clamp(CenterXMm, MinX, MaxX);
        const double ClosestY = FMath::Clamp(CenterYMm, MinY, MaxY);
        const double Dx = CenterXMm - ClosestX;
        const double Dy = CenterYMm - ClosestY;
        const double Limit = RadiusMm + ClearanceMm;
        return Dx * Dx + Dy * Dy <= Limit * Limit;
    }

    bool WgsSandboxCheckManifestAndExclusions(const FString& ManifestText,
        const FWaterSandboxRequest& Request, FString& OutError)
    {
        TSharedPtr<FJsonObject> Root;
        if (!WgsSandboxParseObject(ManifestText, Root))
        {
            OutError = TEXT("manifest JSON does not parse");
            return false;
        }
        FString Schema;
        FString Status;
        FString Hash;
        FString SourcePlanHash;
        TSharedPtr<FJsonObject> Source;
        if (!WgsSandboxGetString(Root, TEXT("manifest_schema"), Schema) || Schema != WgsSandboxManifestSchema ||
            !WgsSandboxGetString(Root, TEXT("status"), Status) || Status != TEXT("CANDIDATE_NOT_RATIFIED") ||
            !WgsSandboxGetString(Root, TEXT("manifest_hash"), Hash) || Hash != WgsSandboxManifestHash ||
            !WgsSandboxGetObject(Root, TEXT("source"), Source) ||
            !WgsSandboxGetString(Source, TEXT("plan_canonical_hash"), SourcePlanHash) ||
            SourcePlanHash != WgsSandboxPlanHash)
        {
            OutError = TEXT("manifest schema/status/hash/source pin mismatch");
            return false;
        }
        TArray<TSharedPtr<FJsonValue>> Exclusions;
        if (!WgsSandboxGetArray(Root, TEXT("exclusions"), Exclusions))
        {
            OutError = TEXT("manifest exclusions array missing");
            return false;
        }
        const double CenterXMm = Request.CenterXCm * 10.0;
        const double CenterYMm = Request.CenterYCm * 10.0;
        const double RadiusMm = Request.RadiusCm * 10.0;
        for (const TSharedPtr<FJsonValue>& Value : Exclusions)
        {
            if (!Value.IsValid() || !Value->AsObject().IsValid())
            {
                OutError = TEXT("manifest exclusion item invalid");
                return false;
            }
            const TSharedPtr<FJsonObject> Exclusion = Value->AsObject();
            TSharedPtr<FJsonObject> Shape;
            FString ShapeKind;
            FString Id;
            if (!WgsSandboxGetString(Exclusion, TEXT("id"), Id) || Id.IsEmpty() ||
                !WgsSandboxGetObject(Exclusion, TEXT("shape"), Shape) ||
                !WgsSandboxGetString(Shape, TEXT("kind"), ShapeKind))
            {
                OutError = TEXT("manifest exclusion id/shape missing");
                return false;
            }
            double ClearanceMm = 0.0;
            if (!Exclusion->TryGetNumberField(TEXT("clearance_mm"), ClearanceMm) || ClearanceMm < 0.0)
            {
                OutError = TEXT("manifest exclusion clearance invalid");
                return false;
            }
            const double Clr = ClearanceMm;
            if (ShapeKind == TEXT("rect"))
            {
                // Candidate manifest rect stores min/max directly on shape (mm ints).
                TArray<TSharedPtr<FJsonValue>> MinVals;
                TArray<TSharedPtr<FJsonValue>> MaxVals;
                if (!WgsSandboxGetArray(Shape, TEXT("min"), MinVals) || MinVals.Num() != 2 ||
                    !WgsSandboxGetArray(Shape, TEXT("max"), MaxVals) || MaxVals.Num() != 2)
                {
                    OutError = TEXT("manifest rect min/max invalid");
                    return false;
                }
                const double MinX = MinVals[0]->AsNumber();
                const double MinY = MinVals[1]->AsNumber();
                const double MaxX = MaxVals[0]->AsNumber();
                const double MaxY = MaxVals[1]->AsNumber();
                if (WgsSandboxIsRectIntersectingDisc(CenterXMm, CenterYMm, RadiusMm,
                    MinX, MinY, MaxX, MaxY, Clr))
                {
                    OutError = FString::Printf(TEXT("water disc intersects exclusion %s"), *Id);
                    return false;
                }
            }
            else if (ShapeKind == TEXT("disc"))
            {
                double Rx = 0.0, Ry = 0.0, Radius = 0.0;
                TArray<TSharedPtr<FJsonValue>> CenterVals;
                if (!WgsSandboxGetArray(Shape, TEXT("center"), CenterVals) || CenterVals.Num() != 2 ||
                    !Shape->TryGetNumberField(TEXT("radius_mm"), Radius) || Radius <= 0.0)
                {
                    OutError = TEXT("manifest disc center/radius invalid");
                    return false;
                }
                Rx = CenterVals[0]->AsNumber();
                Ry = CenterVals[1]->AsNumber();
                const double Dx = CenterXMm - Rx;
                const double Dy = CenterYMm - Ry;
                const double Limit = Radius + RadiusMm + Clr;
                if (Dx * Dx + Dy * Dy <= Limit * Limit)
                {
                    OutError = FString::Printf(TEXT("water disc intersects exclusion %s"), *Id);
                    return false;
                }
            }
            else
            {
                OutError = FString::Printf(TEXT("unsupported exclusion shape kind %s"), *ShapeKind);
                return false;
            }
        }
        return true;
    }

    bool WgsSandboxTryParseWaterRequest(const FString& ProjectionText, const FString& ManifestText,
        FWaterSandboxRequest& Out, FString& OutError)
    {
        TSharedPtr<FJsonObject> Root;
        if (!WgsSandboxParseObject(ProjectionText, Root))
        {
            OutError = TEXT("projection fixture JSON does not parse");
            return false;
        }
        FString Schema;
        FString ProjectionHash;
        TSharedPtr<FJsonObject> SourcePlan;
        TSharedPtr<FJsonObject> Pins;
        FString PlanHash;
        if (!WgsSandboxGetString(Root, TEXT("projection_schema"), Schema) || Schema != WgsSandboxProjectionSchema ||
            !WgsSandboxGetString(Root, TEXT("projection_hash"), ProjectionHash) ||
            ProjectionHash != WgsSandboxProjectionHash ||
            !WgsSandboxGetObject(Root, TEXT("source_plan"), SourcePlan) ||
            !WgsSandboxGetString(SourcePlan, TEXT("canonical_hash"), PlanHash) ||
            PlanHash != WgsSandboxPlanHash ||
            !WgsSandboxGetObject(Root, TEXT("pins"), Pins))
        {
            OutError = TEXT("projection header/source plan pin mismatch");
            return false;
        }
        FString PinValue;
        if (!WgsSandboxGetString(Pins, TEXT("game_catalog_sha256"), PinValue) || PinValue != WgsSandboxCatalogSha ||
            !WgsSandboxGetString(SourcePlan, TEXT("generator_version"), PinValue) ||
            PinValue != WgsSandboxGeneratorVersion)
        {
            OutError = TEXT("projection material/generator pin mismatch");
            return false;
        }
        TArray<TSharedPtr<FJsonValue>> Features;
        if (!WgsSandboxGetArray(Root, TEXT("features"), Features) || Features.Num() != 15)
        {
            OutError = TEXT("projection feature inventory is not 15");
            return false;
        }
        TSet<FString> FeatureIds;
        for (const TSharedPtr<FJsonValue>& Value : Features)
        {
            if (!Value.IsValid() || !Value->AsObject().IsValid())
            {
                OutError = TEXT("projection feature item invalid");
                return false;
            }
            FString Id;
            if (!WgsSandboxGetString(Value->AsObject(), TEXT("logical_id"), Id) || Id.IsEmpty() ||
                FeatureIds.Contains(Id))
            {
                OutError = TEXT("duplicate/invalid feature identity");
                return false;
            }
            FeatureIds.Add(Id);
        }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occurrences = 0;
        if (!WgsSandboxFindFeature(Root, WgsSandboxWaterFeatureId, Water, Occurrences, WaterValue) ||
            Occurrences != 1)
        {
            OutError = TEXT("water feature must occur exactly once");
            return false;
        }
        FString Kind;
        FString Status;
        FString TargetType;
        TSharedPtr<FJsonObject> Shape;
        TSharedPtr<FJsonObject> Params;
        TSharedPtr<FJsonObject> Material;
        TSharedPtr<FJsonObject> TargetFields;
        TSharedPtr<FJsonObject> BoundsCm;
        if (!WgsSandboxGetString(Water, TEXT("kind"), Kind) || Kind != TEXT("water_body") ||
            !WgsSandboxGetString(Water, TEXT("projection_status"), Status) || Status != TEXT("DESCRIPTOR_ONLY") ||
            !WgsSandboxGetString(Water, TEXT("target_type"), TargetType) ||
            TargetType != TEXT("StTerrain::FWaterVolumeDescriptor") ||
            !WgsSandboxGetObject(Water, TEXT("shape_cm"), Shape) ||
            !WgsSandboxGetObject(Water, TEXT("params_cm"), Params) ||
            !WgsSandboxGetObject(Water, TEXT("material"), Material) ||
            !WgsSandboxGetObject(Water, TEXT("target_fields"), TargetFields) ||
            !WgsSandboxGetObject(TargetFields, TEXT("BoundsCm"), BoundsCm))
        {
            OutError = TEXT("water feature descriptor shape/status/target invalid");
            return false;
        }
        FString ShapeKind;
        FString CenterXText, CenterYText, RadiusCmText, DepthCmText;
        FString SearchMinXText, SearchMinYText, SearchMaxXText, SearchMaxYText, SurfaceZText;
        FString MaterialId, CatalogSha, RowSha;
        if (!WgsSandboxGetString(Shape, TEXT("kind"), ShapeKind) || ShapeKind != TEXT("disc") ||
            !WgsSandboxGetStringPair(Shape, TEXT("center_cm"), CenterXText, CenterYText) ||
            !WgsSandboxGetString(Shape, TEXT("radius_cm"), RadiusCmText) ||
            !WgsSandboxGetString(Params, TEXT("depth_cm"), DepthCmText) ||
            !WgsSandboxGetString(Material, TEXT("material_id"), MaterialId) || MaterialId != TEXT("Water") ||
            !WgsSandboxGetString(Material, TEXT("catalog_sha256"), CatalogSha) || CatalogSha != WgsSandboxCatalogSha ||
            !WgsSandboxGetString(Material, TEXT("row_sha256"), RowSha) || RowSha != WgsSandboxWaterRowSha ||
            !WgsSandboxGetStringPair(BoundsCm, TEXT("min"), SearchMinXText, SearchMinYText) ||
            !WgsSandboxGetStringPair(BoundsCm, TEXT("max"), SearchMaxXText, SearchMaxYText) ||
            !WgsSandboxGetString(TargetFields, TEXT("SurfaceZCm"), SurfaceZText))
        {
            OutError = TEXT("water shape/material/descriptor fields invalid");
            return false;
        }
        double CenterX = 0.0, CenterY = 0.0, RadiusCm = 0.0, DepthCm = 0.0;
        double SearchMinX = 0.0, SearchMinY = 0.0, SearchMaxX = 0.0, SearchMaxY = 0.0, SurfaceZ = 0.0;
        if (!WgsSandboxTryFiniteNumber(CenterXText, CenterX) ||
            !WgsSandboxTryFiniteNumber(CenterYText, CenterY) ||
            !WgsSandboxTryFiniteNumber(RadiusCmText, RadiusCm) || !(RadiusCm > 0.0) ||
            RadiusCm > WgsSandboxMaxRadiusCm ||
            !WgsSandboxTryFiniteNumber(DepthCmText, DepthCm) || !(DepthCm > 0.0) ||
            DepthCm > WgsSandboxMaxDepthCm ||
            !WgsSandboxTryFiniteNumber(SearchMinXText, SearchMinX) ||
            !WgsSandboxTryFiniteNumber(SearchMinYText, SearchMinY) ||
            !WgsSandboxTryFiniteNumber(SearchMaxXText, SearchMaxX) ||
            !WgsSandboxTryFiniteNumber(SearchMaxYText, SearchMaxY) ||
            !WgsSandboxTryFiniteNumber(SurfaceZText, SurfaceZ))
        {
            OutError = TEXT("water center/radius/depth/bounds numeric guard failed");
            return false;
        }
        double InitialTempK = 0.0;
        if (!Params->TryGetNumberField(TEXT("initial_temp_k"), InitialTempK) ||
            !FMath::IsFinite(InitialTempK) || !(InitialTempK > 0.0) ||
            InitialTempK > WgsSandboxMaxInitialTempK)
        {
            OutError = TEXT("water initial_temp_k invalid or wrong unit");
            return false;
        }
        const double Tolerance = WgsSandboxRelativeTolerance * FMath::Max(1.0, FMath::Max(RadiusCm, DepthCm));
        if (!FMath::IsNearlyEqual(CenterX - RadiusCm, SearchMinX, Tolerance) ||
            !FMath::IsNearlyEqual(CenterY - RadiusCm, SearchMinY, Tolerance) ||
            !FMath::IsNearlyEqual(CenterX + RadiusCm, SearchMaxX, Tolerance) ||
            !FMath::IsNearlyEqual(CenterY + RadiusCm, SearchMaxY, Tolerance))
        {
            OutError = TEXT("descriptor search bounds do not match exact disc");
            return false;
        }
        TSharedPtr<FJsonObject> MaterialProps;
        TSharedPtr<FJsonObject> DensityProp;
        FString DensityValue, DensityUnit;
        if (!WgsSandboxGetObject(Material, TEXT("properties"), MaterialProps) ||
            !WgsSandboxGetObject(MaterialProps, TEXT("density"), DensityProp) ||
            !WgsSandboxGetString(DensityProp, TEXT("value"), DensityValue) || DensityValue != TEXT("1000") ||
            !WgsSandboxGetString(DensityProp, TEXT("unit"), DensityUnit) || DensityUnit != TEXT("kg/m^3"))
        {
            OutError = TEXT("water material density unit/pin mismatch");
            return false;
        }
        Out.FeatureId = WgsSandboxWaterFeatureId;
        Out.CenterXCm = CenterX;
        Out.CenterYCm = CenterY;
        Out.RadiusCm = RadiusCm;
        Out.DepthCm = DepthCm;
        Out.SurfaceZCm = SurfaceZ;
        Out.InitialTempK = InitialTempK;
        Out.SearchMinXCm = SearchMinX;
        Out.SearchMinYCm = SearchMinY;
        Out.SearchMaxXCm = SearchMaxX;
        Out.SearchMaxYCm = SearchMaxY;
        Out.MaterialId = MaterialId;
        Out.CatalogSha = CatalogSha;
        Out.RowSha = RowSha;
        Out.ProjectionHash = ProjectionHash;
        Out.PlanHash = PlanHash;
        // Manifest/exclusion validation runs on the fully parsed request.
        if (!WgsSandboxCheckManifestAndExclusions(ManifestText, Out, OutError))
        {
            return false;
        }
        return true;
    }

    bool WgsSandboxTryCreateWaterCore(const FWaterSandboxRequest& Request, WaterSph::FCore& OutCore,
        FString& OutError)
    {
        if (Request.FeatureId != WgsSandboxWaterFeatureId || Request.MaterialId != TEXT("Water") ||
            !(Request.RadiusCm > 0.0) || !(Request.DepthCm > 0.0) ||
            !FMath::IsFinite(Request.InitialTempK) || !(Request.InitialTempK > 0.0))
        {
            OutError = TEXT("invalid water request before native create");
            return false;
        }
        StTerrain::FLakeDef Lake;
        Lake.Id = Request.FeatureId;
        Lake.CenterXM = Request.CenterXCm / 100.0;
        Lake.CenterYM = Request.CenterYCm / 100.0;
        Lake.RadiusM = Request.RadiusCm / 100.0;
        Lake.SurfaceZM = Request.SurfaceZCm / 100.0;
        Lake.BedZM = (Request.SurfaceZCm - Request.DepthCm) / 100.0;
        ++WgsSandboxAllocationAttempts;
        const WaterSph::FVolume Volume = StTerrain::MakeLakeVolume(Lake);
        if (!(Volume.MassKg > 0.0) || !Volume.Bounds.IsValid)
        {
            OutError = TEXT("MakeLakeVolume returned empty/invalid volume");
            return false;
        }
        OutCore.Params.RestDensityKgM3 = Volume.DensityKgM3;
        OutCore.SetVolume(Volume);
        OutCore.SetBoundary(Volume.Bounds);
        if (OutCore.ParticleCount() != 0)
        {
            OutError = TEXT("REST birth must not create particles");
            return false;
        }
        return true;
    }

    // Local test-only duplicate guard; explicitly NOT a WMS/runtime idempotency claim.
    bool WgsSandboxTryCreateWaterCoreOnce(const FWaterSandboxRequest& Request, const FString& RequestKey,
        TSet<FString>& SeenRequestKeys, WaterSph::FCore& OutCore, FString& OutError)
    {
        if (SeenRequestKeys.Contains(RequestKey))
        {
            OutError = TEXT("DUPLICATE_REQUEST_LOCAL_TEST_GUARD_NO_CREATE");
            return false;
        }
        SeenRequestKeys.Add(RequestKey);
        return WgsSandboxTryCreateWaterCore(Request, OutCore, OutError);
    }

    bool WgsSandboxLoadFixtureText(FString& OutProjection, FString& OutManifest, FString& OutError)
    {
        const FString FixturePath = FPaths::Combine(FPaths::ProjectDir(), WgsSandboxFixtureRel);
        if (!FFileHelper::LoadFileToString(OutProjection, *FixturePath))
        {
            OutError = FString::Printf(TEXT("projection fixture not readable: %s"), *FixturePath);
            return false;
        }
        const FString ManifestPath = FPaths::ConvertRelativePathToFull(
            FPaths::Combine(FPaths::ProjectDir(), WgsSandboxManifestRel));
        if (!FFileHelper::LoadFileToString(OutManifest, *ManifestPath))
        {
            OutError = FString::Printf(TEXT("exclusion manifest not readable: %s"), *ManifestPath);
            return false;
        }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsSandboxWaterFixtureMaterialTest,
    "Game.WGS.Sandbox.WaterFixtureMaterialPin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsSandboxWaterFixtureMaterialTest::RunTest(const FString& Parameters)
{
    using namespace WgsSandbox;
    FString ProjectionText, ManifestText, Error;
    if (!TestTrue(TEXT("pinned fixture/manifest readable"),
        WgsSandboxLoadFixtureText(ProjectionText, ManifestText, Error)))
    {
        AddError(Error);
        return false;
    }
    FWaterSandboxRequest Request;
    if (!TestTrue(TEXT("pinned water fixture+manifest parsed/guarded"),
        WgsSandboxTryParseWaterRequest(ProjectionText, ManifestText, Request, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("source feature id"), Request.FeatureId, FString(WgsSandboxWaterFeatureId));
    TestTrue(TEXT("disc center (400,400) cm"), FMath::IsNearlyEqual(Request.CenterXCm, 400.0, 1.0e-6) &&
        FMath::IsNearlyEqual(Request.CenterYCm, 400.0, 1.0e-6));
    TestTrue(TEXT("disc radius 150 cm"), FMath::IsNearlyEqual(Request.RadiusCm, 150.0, 1.0e-6));
    TestTrue(TEXT("depth 50 cm"), FMath::IsNearlyEqual(Request.DepthCm, 50.0, 1.0e-6));
    TestTrue(TEXT("surface 0 cm"), FMath::IsNearlyEqual(Request.SurfaceZCm, 0.0, 1.0e-6));
    TestTrue(TEXT("initial temp 283 K from fixture"), FMath::IsNearlyEqual(Request.InitialTempK, 283.0, 1.0e-6));
    TestEqual(TEXT("plan canonical hash pin"), Request.PlanHash, FString(WgsSandboxPlanHash));
    TestEqual(TEXT("projection hash pin"), Request.ProjectionHash, FString(WgsSandboxProjectionHash));
    TestEqual(TEXT("catalog sha pin"), Request.CatalogSha, FString(WgsSandboxCatalogSha));

    TMap<FString, FString> Row;
    if (!TestTrue(TEXT("pinned Game CSV Water row loads"), WgsSandboxLoadWaterRow(Row, Error)))
    {
        AddError(Error);
        return false;
    }
    UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
    if (!TestTrue(TEXT("real UMaterialData::ImportFromRow on transient Water row"),
        Asset != nullptr && UMaterialData::ImportFromRow(Asset, Row)))
    {
        return false;
    }
    TestEqual(TEXT("MaterialId == Water"), Asset->MaterialId, FName(TEXT("Water")));
    TestEqual(TEXT("Category == Liquid"), Asset->Category, FName(TEXT("Liquid")));
    TestTrue(TEXT("PhysicalType == Water"), Asset->PhysicalType == EMaterialType::Water &&
        Asset->MaterialType == EMaterialType::Water);
    TestTrue(TEXT("Density == 1000 kg/m^3"), FMath::IsNearlyEqual(Asset->Density, 1000.0f, 1.0e-3f));
    TestTrue(TEXT("SpecificHeatSolid == 2217 J/(kg*K)"),
        FMath::IsNearlyEqual(Asset->SpecificHeatSolid, 2217.0f, 1.0e-3f));
    TestTrue(TEXT("MeltingPoint == 273 K"), FMath::IsNearlyEqual(Asset->MeltingPoint, 273.0f, 1.0e-3f));
    TestTrue(TEXT("BoilingPoint == 373 K"), FMath::IsNearlyEqual(Asset->BoilingPoint, 373.0f, 1.0e-3f));
    AddInfo(TEXT("WGS sandbox fixture/material: transient UMaterialData::ImportFromRow Water from pinned Game CSV; catalog authority NOT RESOLVED; no asset registration/save."));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsSandboxWaterNativeCapabilityProbeTest,
    "Game.WGS.Sandbox.WaterNativeCapabilityProbe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsSandboxWaterNativeCapabilityProbeTest::RunTest(const FString& Parameters)
{
    using namespace WgsSandbox;
    FString ProjectionText, ManifestText, Error;
    if (!TestTrue(TEXT("pinned fixture/manifest readable"),
        WgsSandboxLoadFixtureText(ProjectionText, ManifestText, Error)))
    {
        AddError(Error);
        return false;
    }
    FWaterSandboxRequest Request;
    if (!TestTrue(TEXT("request parses"),
        WgsSandboxTryParseWaterRequest(ProjectionText, ManifestText, Request, Error)))
    {
        AddError(Error);
        return false;
    }
    WgsSandboxAllocationAttempts = 0;
    TSet<FString> Seen;
    WaterSph::FCore Core;
    if (!TestTrue(TEXT("native MakeLakeVolume/FCore.SetVolume birth path executes"),
        WgsSandboxTryCreateWaterCoreOnce(Request, TEXT("probe-water"), Seen, Core, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("one test-only API allocation attempt"), WgsSandboxAllocationAttempts, 1);
    const WaterSph::FVolume& Volume = Core.GetVolume();
    const double ExpectedArea = PI * FMath::Square(Request.RadiusCm / 100.0);
    const double ExpectedVolume = ExpectedArea * (Request.DepthCm / 100.0);
    const double ExpectedMass = ExpectedVolume * 1000.0;
    TestTrue(TEXT("independent expected area equals pinned flat fixture"),
        FMath::IsNearlyEqual(ExpectedArea, WgsSandboxExpectedAreaM2, 1.0e-9));
    TestTrue(TEXT("independent expected volume equals pinned flat fixture"),
        FMath::IsNearlyEqual(ExpectedVolume, WgsSandboxExpectedVolumeM3, 1.0e-9));
    TestTrue(TEXT("API mass matches rho*pi*r^2*depth within declared rel tolerance"),
        FMath::IsNearlyEqual(Volume.MassKg, WgsSandboxExpectedMassKg,
            WgsSandboxRelativeTolerance * WgsSandboxExpectedMassKg));
    TestTrue(TEXT("API density equals pinned Water catalog density"),
        FMath::IsNearlyEqual(Volume.DensityKgM3, 1000.0f, 1.0e-3f));
    TestEqual(TEXT("REST birth creates zero particles"), Core.ParticleCount(), 0);
    TestTrue(TEXT("core boundary mirrors stored bounds"), Core.HasBoundary() &&
        Core.GetBoundary().Equals(Volume.Bounds, 1.0e-3f));
    TestTrue(TEXT("stored volume is an AABB from bed to surface"),
        Volume.Bounds.Min.Equals(FVector(250.0, 250.0, -50.0), 1.0e-3f) &&
        Volume.Bounds.Max.Equals(FVector(550.0, 550.0, 0.0), 1.0e-3f));
    // Honest capability characterization: MakeLakeVolume hardcodes reference
    // temperature 293.15 K, not the fixture's initial_temp_k=283 K.
    TestTrue(TEXT("MakeLakeVolume uses WaterRefTemperatureK, not fixture 283 K"),
        FMath::IsNearlyEqual(Volume.TemperatureK, WaterSph::WaterRefTemperatureK, 1.0e-4) &&
        !FMath::IsNearlyEqual(Volume.TemperatureK, Request.InitialTempK, 1.0e-2));
    // The stored FVolume only has an FBox; a point outside the disc is still
    // inside the stored AABB, so exact disc occupancy is NOT representable/readable.
    const FVector OutsideDiscCorner(255.0, 255.0, -25.0);
    const double RadialCm = FVector2D(OutsideDiscCorner.X - Request.CenterXCm,
        OutsideDiscCorner.Y - Request.CenterYCm).Size();
    TestTrue(TEXT("AABB corner is outside disc radius"), RadialCm > Request.RadiusCm);
    TestTrue(TEXT("stored FVolume.Bounds contains corner outside disc (shape gap)"),
        Volume.Bounds.IsInside(OutsideDiscCorner));
    AddInfo(TEXT("WATER_SHAPE_CONTRACT_BLOCKER: FVolume stores AABB Bounds+MassKg only; no exact disc occupancy/shape field; MakeLakeVolume hardcodes T=WaterRefTemperatureK(293.15) != fixture 283 K; no material id/enthalpy field in FVolume. Mass is observable; shape/thermal/material-state contract remains BLOCKED_SHAPE_CONTRACT."));
    // Cleanup on success; no transient left in test-local core.
    Core.SetVolume(WaterSph::FVolume());
    Core.SetBoundary(FBox(ForceInit));
    TestTrue(TEXT("cleanup reset core mass/time"), Core.GetVolume().MassKg == 0.0 &&
        Core.ParticleCount() == 0 && !Core.HasBoundary());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsSandboxWaterGuardsAndIdempotencyTest,
    "Game.WGS.Sandbox.WaterRequestGuardsAndIdempotency",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsSandboxWaterGuardsAndIdempotencyTest::RunTest(const FString& Parameters)
{
    using namespace WgsSandbox;
    FString ProjectionText, ManifestText, Error;
    if (!TestTrue(TEXT("pinned fixture/manifest readable"),
        WgsSandboxLoadFixtureText(ProjectionText, ManifestText, Error)))
    {
        AddError(Error);
        return false;
    }
    FWaterSandboxRequest Request;
    if (!TestTrue(TEXT("valid fixture parses"),
        WgsSandboxTryParseWaterRequest(ProjectionText, ManifestText, Request, Error)))
    {
        AddError(Error);
        return false;
    }

    // Fresh context determinism + same-context local duplicate guard.
    WgsSandboxAllocationAttempts = 0;
    TSet<FString> Seen;
    const FString RequestKey = Request.ProjectionHash + TEXT("|") + Request.FeatureId + TEXT("|") + Request.MaterialId;
    WaterSph::FCore Core;
    if (!TestTrue(TEXT("first create succeeds"),
        WgsSandboxTryCreateWaterCoreOnce(Request, RequestKey, Seen, Core, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("first create allocation count"), WgsSandboxAllocationAttempts, 1);
    const double FirstMass = Core.GetVolume().MassKg;
    const double FirstTemp = Core.GetVolume().TemperatureK;
    const FBox FirstBounds = Core.GetVolume().Bounds;
    WaterSph::FCore DuplicateCore;
    const bool bDuplicateCreated = WgsSandboxTryCreateWaterCoreOnce(Request, RequestKey, Seen, DuplicateCore, Error);
    TestFalse(TEXT("same request in same test context does not duplicate create"), bDuplicateCreated);
    TestEqual(TEXT("duplicate guard does not allocate"), WgsSandboxAllocationAttempts, 1);
    TestEqual(TEXT("duplicate core remains empty"), DuplicateCore.GetVolume().MassKg, 0.0);
    TestTrue(TEXT("duplicate error identifies local test-only guard"),
        Error.Contains(TEXT("DUPLICATE_REQUEST_LOCAL_TEST_GUARD_NO_CREATE")));
    Core.SetVolume(WaterSph::FVolume());
    Core.SetBoundary(FBox(ForceInit));

    TSet<FString> FreshSeen;
    WaterSph::FCore FreshCore;
    if (!TestTrue(TEXT("fresh context repeat succeeds"),
        WgsSandboxTryCreateWaterCoreOnce(Request, RequestKey, FreshSeen, FreshCore, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("fresh repeat allocation count"), WgsSandboxAllocationAttempts, 2);
    TestTrue(TEXT("fresh repeat mass matches within tolerance"),
        FMath::IsNearlyEqual(FreshCore.GetVolume().MassKg, FirstMass,
            WgsSandboxRelativeTolerance * FMath::Max(1.0, FirstMass)));
    TestTrue(TEXT("fresh repeat temperature matches"),
        FMath::IsNearlyEqual(FreshCore.GetVolume().TemperatureK, FirstTemp, 1.0e-6));
    TestTrue(TEXT("fresh repeat bounds match"),
        FreshCore.GetVolume().Bounds.Equals(FirstBounds, 1.0e-3f));
    FreshCore.SetVolume(WaterSph::FVolume());
    FreshCore.SetBoundary(FBox(ForceInit));

    // Negative cases must reject in the test-only helper before any native allocation.
    auto ExpectRejected = [this](const FString& Label, const FString& ProjText, const FString& ManText)
    {
        const int32 Before = WgsSandboxAllocationAttempts;
        FWaterSandboxRequest BadReq;
        FString BadError;
        const bool bOk = WgsSandboxTryParseWaterRequest(ProjText, ManText, BadReq, BadError);
        TestFalse(*FString::Printf(TEXT("%s rejected"), *Label), bOk);
        TestEqual(*FString::Printf(TEXT("%s allocation attempts unchanged"), *Label),
            WgsSandboxAllocationAttempts, Before);
        if (bOk)
        {
            WaterSph::FCore BadCore;
            TestFalse(TEXT("rejection helper never allocates"), WgsSandboxTryCreateWaterCore(BadReq, BadCore, BadError));
        }
    };

    ExpectRejected(TEXT("malformed JSON"), TEXT("{not-json"), ManifestText);

    FString Serialized;
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        Bad->SetStringField(TEXT("projection_hash"), FString(TEXT("0000000000000000000000000000000000000000000000000000000000000000")));
        TestTrue(TEXT("tampered projection serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(TEXT("tampered projection hash"), Serialized, ManifestText);
    }
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occ = 0;
        WgsSandboxFindFeature(Bad, WgsSandboxWaterFeatureId, Water, Occ, WaterValue);
        TSharedPtr<FJsonObject> Material;
        WgsSandboxGetObject(Water, TEXT("material"), Material);
        Material->SetStringField(TEXT("material_id"), TEXT("Lava"));
        TestTrue(TEXT("wrong material serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(TEXT("invalid material id"), Serialized, ManifestText);
    }
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occ = 0;
        WgsSandboxFindFeature(Bad, WgsSandboxWaterFeatureId, Water, Occ, WaterValue);
        TSharedPtr<FJsonObject> Shape;
        WgsSandboxGetObject(Water, TEXT("shape_cm"), Shape);
        Shape->SetStringField(TEXT("kind"), TEXT("box"));
        TestTrue(TEXT("lossy shape serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(TEXT("lossy/unknown shape"), Serialized, ManifestText);
    }
    for (const TCHAR* BadDepth : {TEXT("0.0"), TEXT("-1.0"), TEXT("NaN"), TEXT("inf")})
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occ = 0;
        WgsSandboxFindFeature(Bad, WgsSandboxWaterFeatureId, Water, Occ, WaterValue);
        TSharedPtr<FJsonObject> Params;
        WgsSandboxGetObject(Water, TEXT("params_cm"), Params);
        Params->SetStringField(TEXT("depth_cm"), BadDepth);
        TestTrue(TEXT("bad depth serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(*FString::Printf(TEXT("malformed depth %s"), BadDepth), Serialized, ManifestText);
    }
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occ = 0;
        WgsSandboxFindFeature(Bad, WgsSandboxWaterFeatureId, Water, Occ, WaterValue);
        TSharedPtr<FJsonObject> Params;
        WgsSandboxGetObject(Water, TEXT("params_cm"), Params);
        Params->SetStringField(TEXT("initial_temp_k"), TEXT("293 K"));
        TestTrue(TEXT("wrong temp unit serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(TEXT("wrong temperature unit"), Serialized, ManifestText);
    }
    {
        TSharedPtr<FJsonObject> Bad;
        if (!WgsSandboxParseObject(ProjectionText, Bad)) { return false; }
        TSharedPtr<FJsonObject> Water;
        TSharedPtr<FJsonValue> WaterValue;
        int32 Occ = 0;
        WgsSandboxFindFeature(Bad, WgsSandboxWaterFeatureId, Water, Occ, WaterValue);
        TArray<TSharedPtr<FJsonValue>> Features;
        WgsSandboxGetArray(Bad, TEXT("features"), Features);
        Features.Add(WaterValue);
        Bad->SetArrayField(TEXT("features"), Features);
        TestTrue(TEXT("duplicate feature serializes"), WgsSandboxSerializeObject(Bad, Serialized));
        ExpectRejected(TEXT("duplicate feature identity"), Serialized, ManifestText);
    }
    {
        FString BadManifest = ManifestText.Replace(WgsSandboxManifestHash,
            TEXT("0000000000000000000000000000000000000000000000000000000000000000"));
        ExpectRejected(TEXT("tampered manifest hash"), ProjectionText, BadManifest);
    }
    {
        const FString ConflictManifest = FString::Printf(
            TEXT("{\"manifest_schema\":\"%s\",\"status\":\"CANDIDATE_NOT_RATIFIED\",")
            TEXT("\"manifest_hash\":\"%s\",\"source\":{\"plan_canonical_hash\":\"%s\"},")
            TEXT("\"exclusions\":[{\"id\":\"water_conflict\",\"clearance_mm\":0,")
            TEXT("\"shape\":{\"kind\":\"rect\",\"min\":[3500,3500],\"max\":[4500,4500]}}]}"),
            WgsSandboxManifestSchema, WgsSandboxManifestHash, WgsSandboxPlanHash);
        ExpectRejected(TEXT("geometry/exclusion conflict"), ProjectionText, ConflictManifest);
    }
    AddInfo(TEXT("WGS sandbox negative guards: all negatives rejected before allocation; local duplicate guard is test-only and NOT WMS proof."));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
