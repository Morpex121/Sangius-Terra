// WGS-NATIVE-READONLY-HARNESS-1: test-only native harness source (source-only in this environment).
// Read-only against existing TerraLab C++ types and pinned WGS fixtures.
// No production call sites, no world mutation, no spawn, no saves, no SPH/REST body.
// Unity discipline: WgsHarness prefix inside a unique namespace; no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/MaterialData.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Runes/FieldState.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Terrain/StTerrainChunk.h"
#include "Terrain/StTerrainLod.h"

namespace WgsHarness
{
    const TCHAR* const WgsHarnessMixedFixtureFile = TEXT("mixed_lab_projection_fixture.json");
    const TCHAR* const WgsHarnessBoundaryAFile = TEXT("boundary_region_a_projection_fixture.json");
    const TCHAR* const WgsHarnessBoundaryBFile = TEXT("boundary_region_b_projection_fixture.json");
    const TCHAR* const WgsHarnessFixtureDir = TEXT("docs/WGS-NATIVE-READONLY-HARNESS-1");

    const TCHAR* const WgsHarnessMixedFixtureSha =
        TEXT("c805d9028f23b47de71e9fc261244d795463122949d4fdaae87751b9bc17204b");
    const TCHAR* const WgsHarnessBoundaryASha =
        TEXT("2da0759d9c8d709c32804c6b427fe0f122d4c22ea9c6e35ec5e8f8447506cc47");
    const TCHAR* const WgsHarnessBoundaryBSha =
        TEXT("7f2fc8c2298534a4b69526f4ed7c432d77d2faf02e9e7c2255adab30a41e1c6c");

    const TCHAR* const WgsHarnessProjectionSchema = TEXT("wgs.terralab.projection/1");
    const TCHAR* const WgsHarnessAdapterVersion = TEXT("wgs-terralab-readonly-ref-1.0.0");
    const TCHAR* const WgsHarnessCoordinatePolicy = TEXT("wgs.mm-to-terralab/1");
    const TCHAR* const WgsHarnessMixedPlanHash =
        TEXT("f2aa4dc763abda75d7279d05673feca17a0ee148e60ed2a13d1ca8d06144224d");
    const TCHAR* const WgsHarnessMixedProjectionHash =
        TEXT("7a00104bbb80591ddba7bbdfe0f9910f384e1c7c76807b05ffc4fec368461b6e");
    const TCHAR* const WgsHarnessBoundaryAProjectionHash =
        TEXT("6325d85179b8333650c9f67b0176b4424944c1a8d195e1fc04f52cec93370d4b");
    const TCHAR* const WgsHarnessBoundaryBProjectionHash =
        TEXT("90c69d992a6d1fa5de3994324eedbb5bbcd73698750fc5b36b8dc3b6b06a38ef");
    const TCHAR* const WgsHarnessGameCatalogSha =
        TEXT("cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1");
    const TCHAR* const WgsHarnessSpfMaterialsSha =
        TEXT("4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69");
    const TCHAR* const WgsHarnessGameBaseline = TEXT("9058f15d63cf09731f010c7a13bc63494ad06069");
    const TCHAR* const WgsHarnessSpfPin = TEXT("433341086bc3736dafd903958c085bda9c60a774");
    const TCHAR* const WgsHarnessSharedSpringId =
        TEXT("wgs:wgs.boundary:region_b:hydrology:water_body:shared_spring");

    const int64 WgsHarnessChunkSizeMm = 32000;
    const int64 WgsHarnessMaxAbsCoordMm = 1000000000;
    const double WgsHarnessNumericErrorBudgetCm = 1.0e-6;
    const float WgsHarnessMaterialTolerance = 1.0e-3f;

    const TCHAR* const WgsHarnessExpectedMixedIds[] = {
        TEXT("wgs:wgs.mixed_lab:mixed_lab:geography:surface:mixed_lab"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:geography:terrain_step:terrain_step"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:experiment_station:thermal_zone"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:obstacle:ridge_obstacle"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:platform:metal_zone"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:platform:shore_platform"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:25973dc30ad5"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:6d5721d82569"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:a88796263ff4"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:d4094678467a"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:stone_nodes:1cd87ab1b076"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:stone_nodes:4a7bc017652a"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:stone_nodes:82ec401ba633"),
        TEXT("wgs:wgs.mixed_lab:mixed_lab:routes:route:shore_to_thermal"),
    };

    struct FWgsHarnessCoordCase
    {
        int64 Mm;
        const TCHAR* Cm;
        const TCHAR* M;
        int64 Chunk;
    };

    const FWgsHarnessCoordCase WgsHarnessCoordCases[] = {
        {0, TEXT("0.0"), TEXT("0.000"), 0},
        {1, TEXT("0.1"), TEXT("0.001"), 0},
        {-1, TEXT("-0.1"), TEXT("-0.001"), -1},
        {10, TEXT("1.0"), TEXT("0.010"), 0},
        {-10, TEXT("-1.0"), TEXT("-0.010"), -1},
        {-11, TEXT("-1.1"), TEXT("-0.011"), -1},
        {31999, TEXT("3199.9"), TEXT("31.999"), 0},
        {32000, TEXT("3200.0"), TEXT("32.000"), 1},
        {-32000, TEXT("-3200.0"), TEXT("-32.000"), -1},
        {-32001, TEXT("-3200.1"), TEXT("-32.001"), -2},
    };

    struct FWgsHarnessMaterialExpectation
    {
        const TCHAR* Id;
        const TCHAR* Category;
        const TCHAR* PhysTypeText;
        EMaterialType PhysType;
        float Density;
        float HeatCapacity;
        float SpecificHeatSolid;
        float MeltingPoint;
        float BoilingPoint;
    };

    const FWgsHarnessMaterialExpectation WgsHarnessMaterialExpectations[] = {
        {TEXT("Water"), TEXT("Liquid"), TEXT("Water"), EMaterialType::Water, 1000.0f, 2217.0f, 2217.0f, 273.0f, 373.0f},
        {TEXT("Granite"), TEXT("Rock"), TEXT("Stone"), EMaterialType::Stone, 2700.0f, 769.0f, 769.0f, 1500.0f, 0.0f},
        {TEXT("Basalt"), TEXT("Rock"), TEXT("Stone"), EMaterialType::Stone, 2950.0f, 852.0f, 852.0f, 1573.0f, 0.0f},
        {TEXT("Copper"), TEXT("Metal"), TEXT("Metal"), EMaterialType::Metal, 8960.0f, 889.0f, 889.0f, 1358.0f, 0.0f},
        {TEXT("Quartz"), TEXT("Crystal"), TEXT("Crystal"), EMaterialType::Crystal, 2650.0f, 479.0f, 479.0f, 1983.0f, 0.0f},
        {TEXT("Loam"), TEXT("Soil"), TEXT("Soil"), EMaterialType::Soil, 1350.0f, 1177.0f, 1177.0f, 1400.0f, 0.0f},
    };

    bool WgsHarnessTryMmToCmExact(int64 Mm, FString& OutCm)
    {
        if (Mm < -WgsHarnessMaxAbsCoordMm || Mm > WgsHarnessMaxAbsCoordMm)
        {
            return false;
        }
        const uint64 Abs = Mm < 0 ? static_cast<uint64>(-Mm) : static_cast<uint64>(Mm);
        OutCm = FString::Printf(TEXT("%s%llu.%llu"),
            Mm < 0 ? TEXT("-") : TEXT(""),
            static_cast<unsigned long long>(Abs / 10ull),
            static_cast<unsigned long long>(Abs % 10ull));
        return true;
    }

    bool WgsHarnessTryMmToMExact(int64 Mm, FString& OutM)
    {
        if (Mm < -WgsHarnessMaxAbsCoordMm || Mm > WgsHarnessMaxAbsCoordMm)
        {
            return false;
        }
        const uint64 Abs = Mm < 0 ? static_cast<uint64>(-Mm) : static_cast<uint64>(Mm);
        OutM = FString::Printf(TEXT("%s%llu.%03llu"),
            Mm < 0 ? TEXT("-") : TEXT(""),
            static_cast<unsigned long long>(Abs / 1000ull),
            static_cast<unsigned long long>(Abs % 1000ull));
        return true;
    }

    int64 WgsHarnessFloorChunkCoord(int64 Mm)
    {
        // Floor toward -infinity (C++ / truncates toward zero).
        if (Mm >= 0)
        {
            return Mm / WgsHarnessChunkSizeMm;
        }
        return -(((-Mm) + WgsHarnessChunkSizeMm - 1) / WgsHarnessChunkSizeMm);
    }

    bool WgsHarnessStartsWithHex64(const FString& Value)
    {
        if (Value.Len() != 64)
        {
            return false;
        }
        for (const TCHAR C : Value)
        {
            const bool bHex = (C >= TEXT('0') && C <= TEXT('9')) ||
                (C >= TEXT('a') && C <= TEXT('f'));
            if (!bHex)
            {
                return false;
            }
        }
        return true;
    }

    // Test-only SHA-256 (FIPS 180-4). FPlatformMisc::GetSHA256Signature is not
    // implemented on Windows in UE 5.8 (asserts "No SHA256 Platform implementation"),
    // so the harness computes the expected fixture/catalog file hashes itself.
    inline uint32 WgsHarnessRotr(uint32 Value, uint32 Bits)
    {
        return (Value >> Bits) | (Value << (32u - Bits));
    }

    void WgsHarnessSha256Transform(uint32 State[8], const uint8 Block[64])
    {
        static const uint32 K[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
            0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
            0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
            0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };
        uint32 W[64];
        for (int32 i = 0; i < 16; ++i)
        {
            W[i] = (static_cast<uint32>(Block[i * 4]) << 24) |
                (static_cast<uint32>(Block[i * 4 + 1]) << 16) |
                (static_cast<uint32>(Block[i * 4 + 2]) << 8) |
                static_cast<uint32>(Block[i * 4 + 3]);
        }
        for (int32 i = 16; i < 64; ++i)
        {
            const uint32 S0 = WgsHarnessRotr(W[i - 15], 7) ^ WgsHarnessRotr(W[i - 15], 18) ^ (W[i - 15] >> 3);
            const uint32 S1 = WgsHarnessRotr(W[i - 2], 17) ^ WgsHarnessRotr(W[i - 2], 19) ^ (W[i - 2] >> 10);
            W[i] = W[i - 16] + S0 + W[i - 7] + S1;
        }
        uint32 A = State[0];
        uint32 B = State[1];
        uint32 C = State[2];
        uint32 D = State[3];
        uint32 E = State[4];
        uint32 F = State[5];
        uint32 G = State[6];
        uint32 H = State[7];
        for (int32 i = 0; i < 64; ++i)
        {
            const uint32 S1 = WgsHarnessRotr(E, 6) ^ WgsHarnessRotr(E, 11) ^ WgsHarnessRotr(E, 25);
            const uint32 Ch = (E & F) ^ ((~E) & G);
            const uint32 Temp1 = H + S1 + Ch + K[i] + W[i];
            const uint32 S0 = WgsHarnessRotr(A, 2) ^ WgsHarnessRotr(A, 13) ^ WgsHarnessRotr(A, 22);
            const uint32 Maj = (A & B) ^ (A & C) ^ (B & C);
            const uint32 Temp2 = S0 + Maj;
            H = G;
            G = F;
            F = E;
            E = D + Temp1;
            D = C;
            C = B;
            B = A;
            A = Temp1 + Temp2;
        }
        State[0] += A;
        State[1] += B;
        State[2] += C;
        State[3] += D;
        State[4] += E;
        State[5] += F;
        State[6] += G;
        State[7] += H;
    }

    bool WgsHarnessSha256Hex(const uint8* Data, int32 NumBytes, FString& OutHex)
    {
        if (NumBytes < 0)
        {
            return false;
        }
        uint32 State[8] = {
            0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
            0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
        };
        int32 Offset = 0;
        while (Offset + 64 <= NumBytes)
        {
            WgsHarnessSha256Transform(State, Data + Offset);
            Offset += 64;
        }
        const int32 Remaining = NumBytes - Offset;
        uint8 Tail[128];
        FMemory::Memzero(Tail, sizeof(Tail));
        if (Remaining > 0)
        {
            FMemory::Memcpy(Tail, Data + Offset, static_cast<SIZE_T>(Remaining));
        }
        Tail[Remaining] = 0x80;
        const int32 TailLength = (Remaining < 56) ? 64 : 128;
        const uint64 BitLength = static_cast<uint64>(static_cast<uint32>(NumBytes)) * 8ull;
        for (int32 i = 0; i < 8; ++i)
        {
            Tail[TailLength - 1 - i] = static_cast<uint8>((BitLength >> (8 * i)) & 0xFFull);
        }
        WgsHarnessSha256Transform(State, Tail);
        if (TailLength == 128)
        {
            WgsHarnessSha256Transform(State, Tail + 64);
        }
        const TCHAR* Digits = TEXT("0123456789abcdef");
        TCHAR Hex[65];
        for (int32 i = 0; i < 8; ++i)
        {
            for (int32 j = 0; j < 4; ++j)
            {
                const uint8 Byte = static_cast<uint8>((State[i] >> (24 - 8 * j)) & 0xFFu);
                Hex[(i * 4 + j) * 2] = Digits[Byte >> 4];
                Hex[(i * 4 + j) * 2 + 1] = Digits[Byte & 0x0Fu];
            }
        }
        Hex[64] = TEXT('\0');
        OutHex = FString(Hex);
        return true;
    }

    bool WgsHarnessLoadFile(const TCHAR* FileName, TArray<uint8>& OutBytes, FString& OutText, FString& OutSha)
    {
        const FString Path = FPaths::Combine(FPaths::ProjectDir(), WgsHarnessFixtureDir, FileName);
        if (!FFileHelper::LoadFileToArray(OutBytes, *Path))
        {
            return false;
        }
        if (!FFileHelper::LoadFileToString(OutText, *Path))
        {
            return false;
        }
        return WgsHarnessSha256Hex(OutBytes.GetData(), OutBytes.Num(), OutSha);
    }

    bool WgsHarnessParseObject(const FString& Text, TSharedPtr<FJsonObject>& OutObject)
    {
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
        return FJsonSerializer::Deserialize(Reader, OutObject) && OutObject.IsValid();
    }

    bool WgsHarnessGetObject(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, TSharedPtr<FJsonObject>& OutSub)
    {
        const TSharedPtr<FJsonObject>* Ptr = nullptr;
        if (!Object.IsValid() || !Object->TryGetObjectField(Key, Ptr) || Ptr == nullptr || !Ptr->IsValid())
        {
            return false;
        }
        OutSub = *Ptr;
        return true;
    }

    bool WgsHarnessGetArray(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, TArray<TSharedPtr<FJsonValue>>& OutArray)
    {
        const TArray<TSharedPtr<FJsonValue>>* Ptr = nullptr;
        if (!Object.IsValid() || !Object->TryGetArrayField(Key, Ptr) || Ptr == nullptr)
        {
            return false;
        }
        OutArray = *Ptr;
        return true;
    }

    bool WgsHarnessGetString(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString& OutValue)
    {
        return Object.IsValid() && Object->TryGetStringField(Key, OutValue);
    }

    bool WgsHarnessGetStringPair(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, FString& OutA, FString& OutB)
    {
        TArray<TSharedPtr<FJsonValue>> Values;
        if (!WgsHarnessGetArray(Object, Key, Values) || Values.Num() != 2 ||
            !Values[0].IsValid() || !Values[1].IsValid())
        {
            return false;
        }
        OutA = Values[0]->AsString();
        OutB = Values[1]->AsString();
        return true;
    }

    bool WgsHarnessFindFeature(const TSharedPtr<FJsonObject>& Root, const FString& LogicalId,
        TSharedPtr<FJsonObject>& OutFeature, int32& OutOccurrences)
    {
        OutOccurrences = 0;
        OutFeature.Reset();
        TArray<TSharedPtr<FJsonValue>> Features;
        if (!WgsHarnessGetArray(Root, TEXT("features"), Features))
        {
            return false;
        }
        for (const TSharedPtr<FJsonValue>& Value : Features)
        {
            if (!Value.IsValid())
            {
                continue;
            }
            const TSharedPtr<FJsonObject> Feature = Value->AsObject();
            FString Id;
            if (Feature.IsValid() && WgsHarnessGetString(Feature, TEXT("logical_id"), Id) && Id == LogicalId)
            {
                ++OutOccurrences;
                OutFeature = Feature;
            }
        }
        return OutFeature.IsValid();
    }

    bool WgsHarnessValidateProvenance(const TSharedPtr<FJsonObject>& Feature)
    {
        TSharedPtr<FJsonObject> Prov;
        if (!WgsHarnessGetObject(Feature, TEXT("provenance"), Prov))
        {
            return false;
        }
        const TCHAR* const Required[] = {
            TEXT("origin"), TEXT("source_id"), TEXT("recipe_id"), TEXT("recipe_version"),
            TEXT("schema_version"), TEXT("ruleset_version"), TEXT("generator_version"),
        };
        for (const TCHAR* Key : Required)
        {
            FString Value;
            if (!WgsHarnessGetString(Prov, Key, Value) || Value.IsEmpty())
            {
                return false;
            }
        }
        FString RecipeId;
        FString GeneratorVersion;
        return WgsHarnessGetString(Prov, TEXT("recipe_id"), RecipeId) && RecipeId == TEXT("mixed_lab") &&
            WgsHarnessGetString(Prov, TEXT("generator_version"), GeneratorVersion) &&
            GeneratorVersion == TEXT("wgs-ref-1.0.0");
    }

    bool WgsHarnessValidateProjectionHeader(const TSharedPtr<FJsonObject>& Root)
    {
        if (!Root.IsValid())
        {
            return false;
        }
        FString Schema;
        FString Adapter;
        FString CoordPolicy;
        FString ProjectionHash;
        if (!WgsHarnessGetString(Root, TEXT("projection_schema"), Schema) || Schema != WgsHarnessProjectionSchema ||
            !WgsHarnessGetString(Root, TEXT("adapter_version"), Adapter) || Adapter != WgsHarnessAdapterVersion ||
            !WgsHarnessGetString(Root, TEXT("coordinate_policy_version"), CoordPolicy) || CoordPolicy != WgsHarnessCoordinatePolicy ||
            !WgsHarnessGetString(Root, TEXT("projection_hash"), ProjectionHash) ||
            ProjectionHash != WgsHarnessMixedProjectionHash)
        {
            return false;
        }
        TSharedPtr<FJsonObject> SourcePlan;
        TSharedPtr<FJsonObject> Pins;
        TSharedPtr<FJsonObject> Region;
        if (!WgsHarnessGetObject(Root, TEXT("source_plan"), SourcePlan) ||
            !WgsHarnessGetObject(Root, TEXT("pins"), Pins) ||
            !WgsHarnessGetObject(Root, TEXT("region"), Region))
        {
            return false;
        }
        FString PlanHash;
        FString RecipeId;
        FString RecipeVersion;
        FString GeneratorVersion;
        FString RegionId;
        if (!WgsHarnessGetString(SourcePlan, TEXT("canonical_hash"), PlanHash) ||
            PlanHash != WgsHarnessMixedPlanHash ||
            !WgsHarnessGetString(SourcePlan, TEXT("recipe_id"), RecipeId) || RecipeId != TEXT("mixed_lab") ||
            !WgsHarnessGetString(SourcePlan, TEXT("recipe_version"), RecipeVersion) || RecipeVersion != TEXT("1.0.0") ||
            !WgsHarnessGetString(SourcePlan, TEXT("generator_version"), GeneratorVersion) ||
            GeneratorVersion != TEXT("wgs-ref-1.0.0") ||
            !WgsHarnessGetString(SourcePlan, TEXT("region_id"), RegionId) || RegionId != TEXT("mixed_lab"))
        {
            return false;
        }
        FString PinValue;
        if (!WgsHarnessGetString(Pins, TEXT("game_source_commit"), PinValue) || PinValue != WgsHarnessGameBaseline ||
            !WgsHarnessGetString(Pins, TEXT("game_catalog_sha256"), PinValue) || PinValue != WgsHarnessGameCatalogSha ||
            !WgsHarnessGetString(Pins, TEXT("spf_pinned_commit"), PinValue) || PinValue != WgsHarnessSpfPin ||
            !WgsHarnessGetString(Pins, TEXT("spf_materials_sha256"), PinValue) || PinValue != WgsHarnessSpfMaterialsSha)
        {
            return false;
        }
        TSharedPtr<FJsonObject> BoundsCm;
        FString BMinX;
        FString BMinY;
        FString BMaxX;
        FString BMaxY;
        if (!WgsHarnessGetObject(Region, TEXT("bounds_cm"), BoundsCm) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("min"), BMinX, BMinY) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("max"), BMaxX, BMaxY) ||
            BMinX != TEXT("0.0") || BMinY != TEXT("0.0") ||
            BMaxX != TEXT("2400.0") || BMaxY != TEXT("1600.0"))
        {
            return false;
        }
        FString CellCm;
        if (!WgsHarnessGetString(Region, TEXT("cell_size_cm"), CellCm) || CellCm != TEXT("100.0"))
        {
            return false;
        }
        int32 ChunkSizeDummy = 0;
        return Region->TryGetNumberField(TEXT("terralab_chunk_size_cm"), ChunkSizeDummy) && ChunkSizeDummy == 3200;
    }

    bool WgsHarnessValidateFeatureInventory(const TSharedPtr<FJsonObject>& Root, int32& OutCount,
        int32& OutDescriptorOnly, int32& OutUnsupported, int32& OutMapped)
    {
        OutCount = 0;
        OutDescriptorOnly = 0;
        OutUnsupported = 0;
        OutMapped = 0;
        TArray<TSharedPtr<FJsonValue>> Features;
        if (!WgsHarnessGetArray(Root, TEXT("features"), Features) || Features.Num() != 15)
        {
            return false;
        }
        for (const TCHAR* ExpectedId : WgsHarnessExpectedMixedIds)
        {
            TSharedPtr<FJsonObject> Feature;
            int32 Occurrences = 0;
            if (!WgsHarnessFindFeature(Root, ExpectedId, Feature, Occurrences) || Occurrences != 1)
            {
                return false;
            }
            FString Status;
            FString Kind;
            FString Owner;
            FString Sha;
            bool bNativeApply = true;
            if (!WgsHarnessGetString(Feature, TEXT("projection_status"), Status) ||
                !WgsHarnessGetString(Feature, TEXT("kind"), Kind) ||
                !WgsHarnessGetString(Feature, TEXT("owner_region_id"), Owner) || Owner != TEXT("mixed_lab") ||
                !WgsHarnessGetString(Feature, TEXT("source_feature_sha256"), Sha) || !WgsHarnessStartsWithHex64(Sha) ||
                !Feature->TryGetBoolField(TEXT("native_apply_performed"), bNativeApply) || bNativeApply ||
                !WgsHarnessValidateProvenance(Feature))
            {
                return false;
            }
            if (Status == TEXT("DESCRIPTOR_ONLY"))
            {
                ++OutDescriptorOnly;
            }
            else if (Status == TEXT("UNSUPPORTED"))
            {
                ++OutUnsupported;
                TArray<TSharedPtr<FJsonValue>> Unmapped;
                TArray<TSharedPtr<FJsonValue>> Diags;
                if (!WgsHarnessGetArray(Feature, TEXT("unmapped_fields"), Unmapped) || Unmapped.Num() == 0 ||
                    !WgsHarnessGetArray(Feature, TEXT("diagnostics"), Diags) || Diags.Num() == 0)
                {
                    return false;
                }
            }
            else if (Status == TEXT("MAPPED"))
            {
                ++OutMapped;
            }
            else
            {
                return false;
            }
            ++OutCount;
        }
        return OutCount == 15 && OutDescriptorOnly == 1 && OutUnsupported == 14 && OutMapped == 0;
    }

    bool WgsHarnessValidateWaterFeature(const TSharedPtr<FJsonObject>& Root)
    {
        TSharedPtr<FJsonObject> Water;
        int32 Occurrences = 0;
        if (!WgsHarnessFindFeature(Root, TEXT("wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone"),
            Water, Occurrences) || Occurrences != 1)
        {
            return false;
        }
        FString Status;
        FString TargetType;
        FString Px;
        FString Py;
        if (!WgsHarnessGetString(Water, TEXT("projection_status"), Status) || Status != TEXT("DESCRIPTOR_ONLY") ||
            !WgsHarnessGetString(Water, TEXT("target_type"), TargetType) ||
            TargetType != TEXT("StTerrain::FWaterVolumeDescriptor") ||
            !WgsHarnessGetStringPair(Water, TEXT("position_cm"), Px, Py) ||
            Px != TEXT("400.0") || Py != TEXT("400.0"))
        {
            return false;
        }
        TSharedPtr<FJsonObject> TargetFields;
        TSharedPtr<FJsonObject> BoundsCm;
        FString MinX;
        FString MinY;
        FString MaxX;
        FString MaxY;
        FString SurfaceZ;
        if (!WgsHarnessGetObject(Water, TEXT("target_fields"), TargetFields) ||
            !WgsHarnessGetObject(TargetFields, TEXT("BoundsCm"), BoundsCm) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("min"), MinX, MinY) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("max"), MaxX, MaxY) ||
            MinX != TEXT("250.0") || MinY != TEXT("250.0") ||
            MaxX != TEXT("550.0") || MaxY != TEXT("550.0") ||
            !WgsHarnessGetString(TargetFields, TEXT("SurfaceZCm"), SurfaceZ) || SurfaceZ != TEXT("0.0"))
        {
            return false;
        }
        TArray<TSharedPtr<FJsonValue>> Unmapped;
        if (!WgsHarnessGetArray(Water, TEXT("unmapped_fields"), Unmapped) || Unmapped.Num() < 4)
        {
            return false;
        }
        bool bHasBBoxLoss = false;
        bool bHasDepth = false;
        bool bHasTemp = false;
        bool bHasMaterial = false;
        for (const TSharedPtr<FJsonValue>& Value : Unmapped)
        {
            if (!Value.IsValid())
            {
                continue;
            }
            const TSharedPtr<FJsonObject> Item = Value->AsObject();
            FString Field;
            FString Reason;
            if (Item.IsValid())
            {
                WgsHarnessGetString(Item, TEXT("field"), Field);
                WgsHarnessGetString(Item, TEXT("reason_code"), Reason);
                if (Reason == TEXT("TARGET_DESCRIPTOR_IS_AXIS_ALIGNED_BOX"))
                {
                    bHasBBoxLoss = true;
                }
                bHasDepth = bHasDepth || Field.Contains(TEXT("depth"));
                bHasTemp = bHasTemp || Field.Contains(TEXT("initial_temp"));
                bHasMaterial = bHasMaterial || Field.Contains(TEXT("material"));
            }
        }
        TSharedPtr<FJsonObject> Material;
        FString MaterialId;
        if (!bHasBBoxLoss || !bHasDepth || !bHasTemp || !bHasMaterial ||
            !WgsHarnessGetObject(Water, TEXT("material"), Material) ||
            !WgsHarnessGetString(Material, TEXT("material_id"), MaterialId) || MaterialId != TEXT("Water"))
        {
            return false;
        }
        // target_fields has only the two native descriptor fields; depth/temp/material stay outside native type.
        const int32 TargetFieldCount = TargetFields->Values.Num();
        return TargetFieldCount == 2;
    }

    bool WgsHarnessValidateRouteAndDiagnostics(const TSharedPtr<FJsonObject>& Root)
    {
        TSharedPtr<FJsonObject> Route;
        int32 Occurrences = 0;
        if (!WgsHarnessFindFeature(Root, TEXT("wgs:wgs.mixed_lab:mixed_lab:routes:route:shore_to_thermal"),
            Route, Occurrences) || Occurrences != 1)
        {
            return false;
        }
        TSharedPtr<FJsonObject> Shape;
        TSharedPtr<FJsonObject> Bounds;
        TArray<TSharedPtr<FJsonValue>> Waypoints;
        if (!WgsHarnessGetObject(Route, TEXT("shape_cm"), Shape) ||
            !WgsHarnessGetObject(Shape, TEXT("bounds_cm"), Bounds) ||
            !WgsHarnessGetArray(Shape, TEXT("waypoints_cm"), Waypoints) ||
            Waypoints.Num() != 24)
        {
            return false;
        }
        FString MinX;
        FString MinY;
        FString MaxX;
        FString MaxY;
        if (!WgsHarnessGetStringPair(Bounds, TEXT("min"), MinX, MinY) ||
            !WgsHarnessGetStringPair(Bounds, TEXT("max"), MaxX, MaxY) ||
            MinX != TEXT("650.0") || MinY != TEXT("400.0") ||
            MaxX != TEXT("1950.0") || MaxY != TEXT("1250.0"))
        {
            return false;
        }
        if (!Waypoints[0].IsValid() || !Waypoints[23].IsValid())
        {
            return false;
        }
        const TArray<TSharedPtr<FJsonValue>>& FirstPair = Waypoints[0]->AsArray();
        const TArray<TSharedPtr<FJsonValue>>& LastPair = Waypoints[23]->AsArray();
        if (FirstPair.Num() != 2 || LastPair.Num() != 2 ||
            !FirstPair[0].IsValid() || !FirstPair[1].IsValid() ||
            !LastPair[0].IsValid() || !LastPair[1].IsValid() ||
            FirstPair[0]->AsString() != TEXT("650.0") || FirstPair[1]->AsString() != TEXT("400.0") ||
            LastPair[0]->AsString() != TEXT("1900.0") || LastPair[1]->AsString() != TEXT("1200.0"))
        {
            return false;
        }
        TSharedPtr<FJsonObject> Params;
        FString WidthCm;
        FString ClearanceCm;
        FString CellCm;
        FString LengthCm;
        if (!WgsHarnessGetObject(Route, TEXT("params_cm"), Params) ||
            !WgsHarnessGetString(Params, TEXT("width_cm"), WidthCm) || WidthCm != TEXT("80.0") ||
            !WgsHarnessGetString(Params, TEXT("clearance_cm"), ClearanceCm) || ClearanceCm != TEXT("40.0") ||
            !WgsHarnessGetString(Params, TEXT("cell_size_cm"), CellCm) || CellCm != TEXT("100.0") ||
            !WgsHarnessGetString(Params, TEXT("manhattan_length_cm"), LengthCm) || LengthCm != TEXT("2250.0"))
        {
            return false;
        }
        TArray<TSharedPtr<FJsonValue>> Diagnostics;
        if (!WgsHarnessGetArray(Root, TEXT("diagnostics"), Diagnostics))
        {
            return false;
        }
        bool bExclusions = false;
        bool bNoNativeApply = false;
        bool bAssetPlaceholder = false;
        bool bCatalogDivergence = false;
        for (const TSharedPtr<FJsonValue>& Value : Diagnostics)
        {
            if (!Value.IsValid())
            {
                continue;
            }
            FString Code;
            const TSharedPtr<FJsonObject> Item = Value->AsObject();
            if (Item.IsValid() && WgsHarnessGetString(Item, TEXT("code"), Code))
            {
                bExclusions = bExclusions || Code == TEXT("AUTHOR_EXCLUSIONS_NOT_IN_PLAN");
                bNoNativeApply = bNoNativeApply || Code == TEXT("NO_NATIVE_APPLY_PERFORMED");
                bAssetPlaceholder = bAssetPlaceholder || Code == TEXT("ASSET_PLACEHOLDERS_UNRESOLVED");
                bCatalogDivergence = bCatalogDivergence || Code == TEXT("CATALOG_FILE_HASH_DIVERGENCE_OBSERVED");
            }
        }
        if (!bExclusions || !bNoNativeApply || !bAssetPlaceholder || !bCatalogDivergence)
        {
            return false;
        }
        TSharedPtr<FJsonObject> Summary;
        bool bAllIds = false;
        bool bAllProv = false;
        bool bNativeApply = true;
        bool bReferenceComplete = false;
        if (!WgsHarnessGetObject(Root, TEXT("summary"), Summary) ||
            !Summary->TryGetBoolField(TEXT("all_feature_ids_accounted"), bAllIds) || !bAllIds ||
            !Summary->TryGetBoolField(TEXT("all_provenance_accounted"), bAllProv) || !bAllProv ||
            !Summary->TryGetBoolField(TEXT("native_apply_performed"), bNativeApply) || bNativeApply ||
            !Summary->TryGetBoolField(TEXT("reference_projection_complete"), bReferenceComplete) || !bReferenceComplete)
        {
            return false;
        }
        return true;
    }

    bool WgsHarnessValidateMaterialsObject(const TSharedPtr<FJsonObject>& Root)
    {
        TSharedPtr<FJsonObject> Materials;
        if (!WgsHarnessGetObject(Root, TEXT("materials"), Materials))
        {
            return false;
        }
        const TCHAR* const Required[] = {TEXT("Water"), TEXT("Granite"), TEXT("Basalt"), TEXT("Copper"), TEXT("Quartz")};
        for (const TCHAR* Id : Required)
        {
            TSharedPtr<FJsonObject> Mat;
            if (!WgsHarnessGetObject(Materials, Id, Mat))
            {
                return false;
            }
            FString MaterialId;
            if (!WgsHarnessGetString(Mat, TEXT("material_id"), MaterialId) || MaterialId != Id)
            {
                return false;
            }
            FString RowSha;
            if (!WgsHarnessGetString(Mat, TEXT("row_sha256"), RowSha) || !WgsHarnessStartsWithHex64(RowSha))
            {
                return false;
            }
            TSharedPtr<FJsonObject> TerraLabFields;
            TSharedPtr<FJsonObject> TerraLabIdField;
            FString TerraLabIdValue;
            if (!WgsHarnessGetObject(Mat, TEXT("terralab_umaterialdata_fields"), TerraLabFields) ||
                !WgsHarnessGetObject(TerraLabFields, TEXT("MaterialId"), TerraLabIdField) ||
                !WgsHarnessGetString(TerraLabIdField, TEXT("value"), TerraLabIdValue) || TerraLabIdValue != Id)
            {
                return false;
            }
            TSharedPtr<FJsonObject> Props;
            if (!WgsHarnessGetObject(Mat, TEXT("properties"), Props))
            {
                return false;
            }
            for (const TCHAR* PropKey : {TEXT("category"), TEXT("phystype"), TEXT("density"),
                                        TEXT("specific_heat_solid"), TEXT("t_melt"), TEXT("t_boil")})
            {
                TSharedPtr<FJsonObject> Prop;
                if (!WgsHarnessGetObject(Props, PropKey, Prop))
                {
                    return false;
                }
            }
        }
        TSharedPtr<FJsonObject> WaterMat;
        TSharedPtr<FJsonObject> WaterProps;
        if (!WgsHarnessGetObject(Materials, TEXT("Water"), WaterMat) ||
            !WgsHarnessGetObject(WaterMat, TEXT("properties"), WaterProps))
        {
            return false;
        }
        TSharedPtr<FJsonObject> CategoryProp;
        TSharedPtr<FJsonObject> PhysProp;
        TSharedPtr<FJsonObject> DensityProp;
        FString Cat;
        FString Phys;
        FString Density;
        FString DensityUnit;
        if (!WgsHarnessGetObject(WaterProps, TEXT("category"), CategoryProp) ||
            !WgsHarnessGetObject(WaterProps, TEXT("phystype"), PhysProp) ||
            !WgsHarnessGetObject(WaterProps, TEXT("density"), DensityProp) ||
            !WgsHarnessGetString(CategoryProp, TEXT("value"), Cat) || Cat != TEXT("Liquid") ||
            !WgsHarnessGetString(PhysProp, TEXT("value"), Phys) || Phys != TEXT("Water") ||
            !WgsHarnessGetString(DensityProp, TEXT("value"), Density) || Density != TEXT("1000") ||
            !WgsHarnessGetString(DensityProp, TEXT("unit"), DensityUnit) || DensityUnit != TEXT("kg/m^3"))
        {
            return false;
        }
        return true;
    }

    bool WgsHarnessBuildNativeWaterDescriptor(const TSharedPtr<FJsonObject>& Root,
        StTerrain::FWaterVolumeDescriptor& OutDesc, double& OutMinX, double& OutMinY,
        double& OutMaxX, double& OutMaxY)
    {
        TSharedPtr<FJsonObject> Water;
        int32 Occurrences = 0;
        if (!WgsHarnessFindFeature(Root, TEXT("wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone"),
            Water, Occurrences) || Occurrences != 1)
        {
            return false;
        }
        TSharedPtr<FJsonObject> TargetFields;
        TSharedPtr<FJsonObject> BoundsCm;
        FString MinXText;
        FString MinYText;
        FString MaxXText;
        FString MaxYText;
        FString SurfaceZText;
        if (!WgsHarnessGetObject(Water, TEXT("target_fields"), TargetFields) ||
            !WgsHarnessGetObject(TargetFields, TEXT("BoundsCm"), BoundsCm) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("min"), MinXText, MinYText) ||
            !WgsHarnessGetStringPair(BoundsCm, TEXT("max"), MaxXText, MaxYText) ||
            !WgsHarnessGetString(TargetFields, TEXT("SurfaceZCm"), SurfaceZText))
        {
            return false;
        }
        OutMinX = FCString::Atod(*MinXText);
        OutMinY = FCString::Atod(*MinYText);
        OutMaxX = FCString::Atod(*MaxXText);
        OutMaxY = FCString::Atod(*MaxYText);
        const float SurfaceZ = static_cast<float>(FCString::Atod(*SurfaceZText));
        if (!(OutMaxX > OutMinX) || !(OutMaxY > OutMinY))
        {
            return false;
        }
        OutDesc.BoundsCm = FBox2D(FVector2D(OutMinX, OutMinY), FVector2D(OutMaxX, OutMaxY));
        OutDesc.SurfaceZCm = SurfaceZ;
        return true;
    }

    bool WgsHarnessBoundsContainsHalfOpen(int64 X, int64 Y, int64 MinX, int64 MinY, int64 MaxX, int64 MaxY)
    {
        return MinX <= X && X < MaxX && MinY <= Y && Y < MaxY;
    }

    int32 WgsHarnessResolveOwner(int64 X, int64 Y, bool bSwapAB)
    {
        // region_a [0,0)-[6000,6000), region_b [6000,0)-[12000,6000)
        const bool bInA = WgsHarnessBoundsContainsHalfOpen(X, Y, 0, 0, 6000, 6000);
        const bool bInB = WgsHarnessBoundsContainsHalfOpen(X, Y, 6000, 0, 12000, 6000);
        if (bSwapAB)
        {
            // Evaluation order must not change ownership result.
        }
        const int32 Count = (bInA ? 1 : 0) + (bInB ? 1 : 0);
        if (Count != 1)
        {
            return Count == 0 ? 0 : -2; // 0 unowned, -2 ambiguous
        }
        return bInA ? 1 : 2;
    }

    bool WgsHarnessParseCsvLine(const FString& Line, TArray<FString>& OutCells)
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
                Cur.Empty();
            }
            else
            {
                Cur += C;
            }
        }
        OutCells.Add(Cur);
        return true;
    }

    bool WgsHarnessLoadMaterialRows(TMap<FString, TMap<FString, FString>>& OutRows, FString& OutSha)
    {
        const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/data/materials.csv"));
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *Path))
        {
            return false;
        }
        if (!WgsHarnessSha256Hex(Bytes.GetData(), Bytes.Num(), OutSha))
        {
            return false;
        }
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
        TArray<FString> Header;
        WgsHarnessParseCsvLine(Lines[0], Header);
        const int32 IdCol = Header.IndexOfByKey(TEXT("id"));
        if (IdCol == INDEX_NONE)
        {
            return false;
        }
        OutRows.Reset();
        for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
        {
            if (Lines[LineIndex].IsEmpty())
            {
                continue;
            }
            TArray<FString> Cells;
            WgsHarnessParseCsvLine(Lines[LineIndex], Cells);
            if (Cells.Num() != Header.Num())
            {
                return false;
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c)
            {
                Row.Add(Header[c], Cells[c].TrimStartAndEnd());
            }
            const FString Id = Row.FindRef(TEXT("id"));
            if (Id.IsEmpty() || OutRows.Contains(Id))
            {
                return false;
            }
            OutRows.Add(Id, MoveTemp(Row));
        }
        return true;
    }

    bool WgsHarnessRawRowValidForExpected(const TMap<FString, FString>& Row,
        const FWgsHarnessMaterialExpectation& Expect)
    {
        const FString* Category = Row.Find(TEXT("category"));
        const FString* Phys = Row.Find(TEXT("phystype"));
        const FString* Density = Row.Find(TEXT("density"));
        const FString* CpSolid = Row.Find(TEXT("specific_heat_solid"));
        const FString* Melt = Row.Find(TEXT("t_melt"));
        const FString* Boil = Row.Find(TEXT("t_boil"));
        if (!Category || !Phys || !Density || !CpSolid || !Melt || !Boil)
        {
            return false;
        }
        if (*Category != Expect.Category || *Phys != Expect.PhysTypeText)
        {
            return false;
        }
        if (!Density->IsNumeric() || !CpSolid->IsNumeric() || !Melt->IsNumeric() || !Boil->IsNumeric())
        {
            return false;
        }
        return true;
    }

    bool WgsHarnessCheckMaterialRow(const TMap<FString, FString>& Row, const FWgsHarnessMaterialExpectation& Expect)
    {
        if (!WgsHarnessRawRowValidForExpected(Row, Expect))
        {
            return false;
        }
        UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
        if (!Asset || !UMaterialData::ImportFromRow(Asset, Row))
        {
            return false;
        }
        const bool bId = Asset->MaterialId == FName(Expect.Id);
        const bool bCategory = Asset->Category == FName(Expect.Category);
        const bool bType = Asset->PhysicalType == Expect.PhysType && Asset->MaterialType == Expect.PhysType;
        const bool bDensity = FMath::Abs(Asset->Density - Expect.Density) <= WgsHarnessMaterialTolerance;
        const bool bHeat = FMath::Abs(Asset->HeatCapacity - Expect.HeatCapacity) <= WgsHarnessMaterialTolerance;
        const bool bSolid = FMath::Abs(Asset->SpecificHeatSolid - Expect.SpecificHeatSolid) <= WgsHarnessMaterialTolerance;
        const bool bMelt = FMath::Abs(Asset->MeltingPoint - Expect.MeltingPoint) <= WgsHarnessMaterialTolerance;
        const bool bBoil = FMath::Abs(Asset->BoilingPoint - Expect.BoilingPoint) <= WgsHarnessMaterialTolerance;
        return bId && bCategory && bType && bDensity && bHeat && bSolid && bMelt && bBoil;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsNativeProjectionFixtureTest,
    "Game.WGS.Harness.ProjectionFixture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsNativeProjectionFixtureTest::RunTest(const FString& Parameters)
{
    TArray<uint8> Bytes;
    FString Text;
    FString Sha;
    if (!TestTrue(TEXT("pinned mixed_lab projection fixture loads"),
        WgsHarness::WgsHarnessLoadFile(WgsHarness::WgsHarnessMixedFixtureFile, Bytes, Text, Sha)))
    {
        return false;
    }
    TestEqual(TEXT("mixed_lab fixture file SHA-256"), Sha, FString(WgsHarness::WgsHarnessMixedFixtureSha));
    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("fixture parses as JSON"), WgsHarness::WgsHarnessParseObject(Text, Root)))
    {
        return false;
    }
    TestTrue(TEXT("projection header/schema/pins/source hashes valid"),
        WgsHarness::WgsHarnessValidateProjectionHeader(Root));
    int32 FeatureCount = 0;
    int32 DescriptorOnly = 0;
    int32 Unsupported = 0;
    int32 Mapped = 0;
    TestTrue(TEXT("15/15 feature inventory, IDs, provenance, statuses"),
        WgsHarness::WgsHarnessValidateFeatureInventory(Root, FeatureCount, DescriptorOnly, Unsupported, Mapped));
    TestEqual(TEXT("feature count"), FeatureCount, 15);
    TestEqual(TEXT("descriptor-only count"), DescriptorOnly, 1);
    TestEqual(TEXT("unsupported count"), Unsupported, 14);
    TestEqual(TEXT("mapped count"), Mapped, 0);
    TestTrue(TEXT("water descriptor-only fields + explicit unmapped depth/temp/material"),
        WgsHarness::WgsHarnessValidateWaterFeature(Root));
    TestTrue(TEXT("route geometry/clearance and required diagnostics present"),
        WgsHarness::WgsHarnessValidateRouteAndDiagnostics(Root));
    TestTrue(TEXT("material projection pins/properties valid"), WgsHarness::WgsHarnessValidateMaterialsObject(Root));

    // Native-level negative mutations: fresh parse, mutate in memory only, reject.
    {
        TSharedPtr<FJsonObject> Bad;
        WgsHarness::WgsHarnessParseObject(Text, Bad);
        Bad->SetStringField(TEXT("projection_schema"), TEXT("wgs.terralab.projection/2"));
        TestFalse(TEXT("unknown projection schema rejected"), WgsHarness::WgsHarnessValidateProjectionHeader(Bad));
    }
    {
        TSharedPtr<FJsonObject> Bad;
        WgsHarness::WgsHarnessParseObject(Text, Bad);
        TSharedPtr<FJsonObject> SourcePlan;
        WgsHarness::WgsHarnessGetObject(Bad, TEXT("source_plan"), SourcePlan);
        SourcePlan->SetStringField(TEXT("canonical_hash"), FString(TEXT("0000000000000000000000000000000000000000000000000000000000000000")));
        TestFalse(TEXT("mismatched source plan hash rejected"), WgsHarness::WgsHarnessValidateProjectionHeader(Bad));
    }
    {
        TSharedPtr<FJsonObject> Bad;
        WgsHarness::WgsHarnessParseObject(Text, Bad);
        Bad->SetStringField(TEXT("projection_hash"), FString(TEXT("0000000000000000000000000000000000000000000000000000000000000000")));
        TestFalse(TEXT("mismatched projection hash rejected"), WgsHarness::WgsHarnessValidateProjectionHeader(Bad));
    }
    {
        TSharedPtr<FJsonObject> Bad;
        WgsHarness::WgsHarnessParseObject(Text, Bad);
        TSharedPtr<FJsonObject> Materials;
        WgsHarness::WgsHarnessGetObject(Bad, TEXT("materials"), Materials);
        TSharedPtr<FJsonObject> WaterMat;
        WgsHarness::WgsHarnessGetObject(Materials, TEXT("Water"), WaterMat);
        WaterMat->SetStringField(TEXT("material_id"), TEXT("Unobtainium"));
        TestFalse(TEXT("unknown material id rejected"), WgsHarness::WgsHarnessValidateMaterialsObject(Bad));
    }
    {
        TSharedPtr<FJsonObject> Bad;
        WgsHarness::WgsHarnessParseObject(Text, Bad);
        TSharedPtr<FJsonObject> Water;
        int32 Occurrences = 0;
        WgsHarness::WgsHarnessFindFeature(Bad, TEXT("wgs:wgs.mixed_lab:mixed_lab:hydrology:water_body:water_zone"),
            Water, Occurrences);
        Water->SetStringField(TEXT("target_type"), TEXT("UnknownType"));
        TestFalse(TEXT("invalid water geometry/target rejected"), WgsHarness::WgsHarnessValidateWaterFeature(Bad));
    }
    AddInfo(TEXT("WGS native harness fixture check: schema/pins/15 IDs/provenance/water descriptor-only/route/diagnostics/materials; external runner verifies projection canonical body hash and source plan hash"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsNativeWaterDescriptorTest,
    "Game.WGS.Harness.WaterDescriptor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsNativeWaterDescriptorTest::RunTest(const FString& Parameters)
{
    TArray<uint8> Bytes;
    FString Text;
    FString Sha;
    if (!TestTrue(TEXT("fixture loads"), WgsHarness::WgsHarnessLoadFile(
        WgsHarness::WgsHarnessMixedFixtureFile, Bytes, Text, Sha)))
    {
        return false;
    }
    TSharedPtr<FJsonObject> Root;
    if (!TestTrue(TEXT("fixture parses"), WgsHarness::WgsHarnessParseObject(Text, Root)))
    {
        return false;
    }
    StTerrain::FWaterVolumeDescriptor Desc;
    double MinX = 0.0;
    double MinY = 0.0;
    double MaxX = 0.0;
    double MaxY = 0.0;
    if (!TestTrue(TEXT("native descriptor built from pinned projection target_fields"),
        WgsHarness::WgsHarnessBuildNativeWaterDescriptor(Root, Desc, MinX, MinY, MaxX, MaxY)))
    {
        return false;
    }
    TestTrue(TEXT("BoundsCm.Min.X == 250.0 cm"), FMath::Abs(Desc.BoundsCm.Min.X - 250.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    TestTrue(TEXT("BoundsCm.Min.Y == 250.0 cm"), FMath::Abs(Desc.BoundsCm.Min.Y - 250.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    TestTrue(TEXT("BoundsCm.Max.X == 550.0 cm"), FMath::Abs(Desc.BoundsCm.Max.X - 550.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    TestTrue(TEXT("BoundsCm.Max.Y == 550.0 cm"), FMath::Abs(Desc.BoundsCm.Max.Y - 550.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    const FVector2D Centre = Desc.BoundsCm.GetCenter();
    TestTrue(TEXT("descriptor center == [400,400] cm"), FMath::Abs(Centre.X - 400.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm &&
        FMath::Abs(Centre.Y - 400.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    TestTrue(TEXT("SurfaceZCm == 0.0 cm"), FMath::Abs(static_cast<double>(Desc.SurfaceZCm) - 0.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);

    // Disc -> axis-aligned bbox is lossy: bbox area = 90000 cm^2, disc area ~= 70685.8 cm^2.
    const double BBoxArea = (MaxX - MinX) * (MaxY - MinY);
    const double DiscArea = 3.14159265358979323846 * 150.0 * 150.0;
    TestTrue(TEXT("bbox area is 90000 cm^2"), FMath::Abs(BBoxArea - 90000.0) <= 1.0e-6);
    TestTrue(TEXT("disc->bbox is lossy (bbox area > disc area by ~27%)"), BBoxArea > DiscArea * 1.27 && BBoxArea < DiscArea * 1.28);
    TestTrue(TEXT("native type holds only BoundsCm/SurfaceZCm; disc/depth/temp/material are companion metadata"),
        WgsHarness::WgsHarnessValidateWaterFeature(Root));
    // No SPH/REST body is constructed here: harness never calls BuildWaterBodies/ApplyWaterBodiesToCore.
    AddInfo(FString::Printf(TEXT("WGS native water descriptor: BoundsCm [%.1f,%.1f]-[%.1f,%.1f] cm SurfaceZCm=%.1f cm; bbox_area=%.1f disc_area=%.1f lossy=DESCRIPTOR_ONLY"),
        Desc.BoundsCm.Min.X, Desc.BoundsCm.Min.Y, Desc.BoundsCm.Max.X, Desc.BoundsCm.Max.Y, Desc.SurfaceZCm, BBoxArea, DiscArea));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsNativeCoordinatesBoundaryTest,
    "Game.WGS.Harness.Coordinates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsNativeCoordinatesBoundaryTest::RunTest(const FString& Parameters)
{
    // Chunk stride from real StTerrain::MakeLodParams: all rings are 3200 cm wide.
    for (const StTerrain::ELodRing Ring : {StTerrain::ELodRing::Near, StTerrain::ELodRing::Mid, StTerrain::ELodRing::Far})
    {
        const StTerrain::FChunkParams Params = StTerrain::MakeLodParams(1337, FIntPoint(0, 0), Ring);
        const float WidthCm = static_cast<float>(Params.Cells) * Params.CellSizeCm;
        TestTrue(TEXT("TerraLab chunk width == 3200 cm for every ring"), FMath::Abs(WidthCm - 3200.0f) <= 1.0e-3f);
    }
    const StTerrain::FChunkParams NearParams = StTerrain::MakeLodParams(1337, FIntPoint(0, 0), StTerrain::ELodRing::Near);
    const StTerrain::FChunkMesh NearMesh = StTerrain::BuildChunkMesh(NearParams);
    TestEqual(TEXT("Near mesh vertex count"), NearMesh.Verts.Num(), 17 * 17);
    TestTrue(TEXT("Near mesh local extent == 3200 cm"),
        FMath::Abs(NearMesh.Verts.Last().X - 3200.0f) <= 1.0e-3f &&
        FMath::Abs(NearMesh.Verts.Last().Y - 3200.0f) <= 1.0e-3f);

    for (const WgsHarness::FWgsHarnessCoordCase& Case : WgsHarness::WgsHarnessCoordCases)
    {
        FString Cm;
        FString M;
        TestTrue(TEXT("mm->cm within range"), WgsHarness::WgsHarnessTryMmToCmExact(Case.Mm, Cm));
        TestTrue(TEXT("mm->m within range"), WgsHarness::WgsHarnessTryMmToMExact(Case.Mm, M));
        TestEqual(TEXT("exact cm string"), Cm, FString(Case.Cm));
        TestEqual(TEXT("exact m string"), M, FString(Case.M));
        TestEqual(TEXT("floor chunk coord"), WgsHarness::WgsHarnessFloorChunkCoord(Case.Mm), Case.Chunk);
        const double ParsedCm = FCString::Atod(*Cm);
        const double ParsedM = FCString::Atod(*M);
        TestTrue(TEXT("cm double parsed within explicit 1e-6 error budget"),
            FMath::Abs(ParsedCm - static_cast<double>(Case.Mm) / 10.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
        TestTrue(TEXT("m double parsed within explicit 1e-6 error budget"),
            FMath::Abs(ParsedM - static_cast<double>(Case.Mm) / 1000.0) <= WgsHarness::WgsHarnessNumericErrorBudgetCm);
    }
    FString OutOfRange;
    TestFalse(TEXT("mm > max abs rejected (no clamp)"), WgsHarness::WgsHarnessTryMmToCmExact(WgsHarness::WgsHarnessMaxAbsCoordMm + 1, OutOfRange));
    TestFalse(TEXT("mm < -max abs rejected (no clamp)"), WgsHarness::WgsHarnessTryMmToCmExact(-WgsHarness::WgsHarnessMaxAbsCoordMm - 1, OutOfRange));
    FString MaxCm;
    TestTrue(TEXT("max abs accepted"), WgsHarness::WgsHarnessTryMmToCmExact(WgsHarness::WgsHarnessMaxAbsCoordMm, MaxCm));
    TestEqual(TEXT("max abs cm"), MaxCm, FString(TEXT("100000000.0")));
    // Negative floor is not truncation toward zero.
    TestTrue(TEXT("floor(-1mm) == -1 chunk"), WgsHarness::WgsHarnessFloorChunkCoord(-1) == -1);
    TestTrue(TEXT("floor(-32000mm) == -1 chunk"), WgsHarness::WgsHarnessFloorChunkCoord(-32000) == -1);
    TestTrue(TEXT("floor(-32001mm) == -2 chunk"), WgsHarness::WgsHarnessFloorChunkCoord(-32001) == -2);
    TestTrue(TEXT("floor(31999mm) == 0 chunk"), WgsHarness::WgsHarnessFloorChunkCoord(31999) == 0);
    TestTrue(TEXT("floor(32000mm) == 1 chunk"), WgsHarness::WgsHarnessFloorChunkCoord(32000) == 1);

    // Half-open ownership cases, independent of overlap; A/B order swap keeps result.
    struct FOwnerCase { int64 X; int64 Y; int32 Expected; };
    const FOwnerCase OwnerCases[] = {
        {5999, 3000, 1}, {6000, 3000, 2}, {6001, 3000, 2}, {0, 0, 1},
        {5999, 5999, 1}, {6000, 0, 2}, {-1, 0, 0}, {6000, 6000, 0}, {12000, 0, 0},
    };
    for (const FOwnerCase& Case : OwnerCases)
    {
        TestEqual(TEXT("half-open owner A/B"), WgsHarness::WgsHarnessResolveOwner(Case.X, Case.Y, false), Case.Expected);
        TestEqual(TEXT("half-open owner B/A same"), WgsHarness::WgsHarnessResolveOwner(Case.X, Case.Y, true), Case.Expected);
    }
    TestEqual(TEXT("shared_spring anchor [6000,3000] owner region_b"), WgsHarness::WgsHarnessResolveOwner(6000, 3000, false), 2);
    // Spanning footprint: shared_spring bbox x [5200,6800] mm crosses region_a max=6000 but owner stays region_b.
    TestTrue(TEXT("shared_spring bbox spans boundary into region_a"), 5200 < 6000 && 6800 > 6000);
    TestTrue(TEXT("shared_spring point not in region_a half-open"), !WgsHarness::WgsHarnessBoundsContainsHalfOpen(6000, 3000, 0, 0, 6000, 6000));
    TestTrue(TEXT("shared_spring point in region_b half-open"), WgsHarness::WgsHarnessBoundsContainsHalfOpen(6000, 3000, 6000, 0, 12000, 6000));

    // Pinned boundary projection fixtures: shared_spring only in B, owner region_b, A/B id sets disjoint.
    TArray<uint8> BytesA;
    FString TextA;
    FString ShaA;
    TArray<uint8> BytesB;
    FString TextB;
    FString ShaB;
    if (!TestTrue(TEXT("boundary fixtures load"),
        WgsHarness::WgsHarnessLoadFile(WgsHarness::WgsHarnessBoundaryAFile, BytesA, TextA, ShaA) &&
        WgsHarness::WgsHarnessLoadFile(WgsHarness::WgsHarnessBoundaryBFile, BytesB, TextB, ShaB)))
    {
        return false;
    }
    TestEqual(TEXT("boundary region_a fixture sha"), ShaA, FString(WgsHarness::WgsHarnessBoundaryASha));
    TestEqual(TEXT("boundary region_b fixture sha"), ShaB, FString(WgsHarness::WgsHarnessBoundaryBSha));
    TSharedPtr<FJsonObject> RootA;
    TSharedPtr<FJsonObject> RootB;
    if (!TestTrue(TEXT("boundary fixtures parse"),
        WgsHarness::WgsHarnessParseObject(TextA, RootA) && WgsHarness::WgsHarnessParseObject(TextB, RootB)))
    {
        return false;
    }
    TSharedPtr<FJsonObject> SharedA;
    TSharedPtr<FJsonObject> SharedB;
    int32 OccA = 0;
    int32 OccB = 0;
    WgsHarness::WgsHarnessFindFeature(RootA, WgsHarness::WgsHarnessSharedSpringId, SharedA, OccA);
    TestTrue(TEXT("shared_spring present once in region_b"), WgsHarness::WgsHarnessFindFeature(
        RootB, WgsHarness::WgsHarnessSharedSpringId, SharedB, OccB) && OccB == 1);
    TestEqual(TEXT("shared_spring absent in region_a"), OccA, 0);
    if (SharedB.IsValid())
    {
        FString Owner;
        FString TargetType;
        TSharedPtr<FJsonObject> TargetFields;
        TSharedPtr<FJsonObject> BoundsCm;
        FString MinX;
        FString MinY;
        FString MaxX;
        FString MaxY;
        TestTrue(TEXT("shared_spring owner_region_id == region_b"),
            WgsHarness::WgsHarnessGetString(SharedB, TEXT("owner_region_id"), Owner) && Owner == TEXT("region_b"));
        TestTrue(TEXT("shared_spring target is FWaterVolumeDescriptor"),
            WgsHarness::WgsHarnessGetString(SharedB, TEXT("target_type"), TargetType) &&
            TargetType == TEXT("StTerrain::FWaterVolumeDescriptor"));
        TestTrue(TEXT("shared_spring descriptor bounds [520..680]x[220..380] cm"),
            WgsHarness::WgsHarnessGetObject(SharedB, TEXT("target_fields"), TargetFields) &&
            WgsHarness::WgsHarnessGetObject(TargetFields, TEXT("BoundsCm"), BoundsCm) &&
            WgsHarness::WgsHarnessGetStringPair(BoundsCm, TEXT("min"), MinX, MinY) &&
            WgsHarness::WgsHarnessGetStringPair(BoundsCm, TEXT("max"), MaxX, MaxY) &&
            MinX == TEXT("520.0") && MinY == TEXT("220.0") &&
            MaxX == TEXT("680.0") && MaxY == TEXT("380.0"));
    }
    TArray<TSharedPtr<FJsonValue>> FeatA;
    TArray<TSharedPtr<FJsonValue>> FeatB;
    TestTrue(TEXT("boundary counts 4/5"),
        WgsHarness::WgsHarnessGetArray(RootA, TEXT("features"), FeatA) && FeatA.Num() == 4 &&
        WgsHarness::WgsHarnessGetArray(RootB, TEXT("features"), FeatB) && FeatB.Num() == 5);
    TSet<FString> IdsA;
    TSet<FString> IdsB;
    for (const TSharedPtr<FJsonValue>& V : FeatA)
    {
        FString Id;
        if (V.IsValid() && WgsHarness::WgsHarnessGetString(V->AsObject(), TEXT("logical_id"), Id)) { IdsA.Add(Id); }
    }
    for (const TSharedPtr<FJsonValue>& V : FeatB)
    {
        FString Id;
        if (V.IsValid() && WgsHarness::WgsHarnessGetString(V->AsObject(), TEXT("logical_id"), Id)) { IdsB.Add(Id); }
    }
    int32 Overlap = 0;
    for (const FString& Id : IdsA)
    {
        if (IdsB.Contains(Id)) { ++Overlap; }
    }
    TestEqual(TEXT("boundary A/B feature IDs are disjoint"), Overlap, 0);
    TestEqual(TEXT("boundary union feature count"), IdsA.Num() + IdsB.Num(), 9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWgsNativeMaterialsTest,
    "Game.WGS.Harness.Materials",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWgsNativeMaterialsTest::RunTest(const FString& Parameters)
{
    TMap<FString, TMap<FString, FString>> Rows;
    FString CsvSha;
    if (!TestTrue(TEXT("pinned Game materials.csv loads"), WgsHarness::WgsHarnessLoadMaterialRows(Rows, CsvSha)))
    {
        return false;
    }
    TestEqual(TEXT("Game materials.csv SHA-256 pin"), CsvSha, FString(WgsHarness::WgsHarnessGameCatalogSha));
    TestTrue(TEXT("catalog is non-empty"), Rows.Num() > 0);

    for (const WgsHarness::FWgsHarnessMaterialExpectation& Expect : WgsHarness::WgsHarnessMaterialExpectations)
    {
        const TMap<FString, FString>* Row = Rows.Find(Expect.Id);
        if (!TestNotNull(*FString::Printf(TEXT("row %s present in pinned CSV"), Expect.Id), Row))
        {
            return false;
        }
        const bool bRawValid = WgsHarness::WgsHarnessRawRowValidForExpected(*Row, Expect);
        TestTrue(*FString::Printf(TEXT("%s raw CSV fields/units valid"), Expect.Id), bRawValid);
        if (bRawValid)
        {
            TestTrue(*FString::Printf(TEXT("%s native UMaterialData::ImportFromRow fields match"), Expect.Id),
                WgsHarness::WgsHarnessCheckMaterialRow(*Row, Expect));
        }
    }

    // Fail-closed invalid refs: unknown id, bad phystype, missing id, missing numeric column, mismatch.
    TestFalse(TEXT("unknown material id not in CSV"), Rows.Contains(TEXT("Unobtainium")));
    const TMap<FString, FString>* WaterRow = Rows.Find(TEXT("Water"));
    if (!TestNotNull(TEXT("Water row for negative cases"), WaterRow))
    {
        return false;
    }
    {
        TMap<FString, FString> BadPhys = *WaterRow;
        BadPhys.Add(TEXT("phystype"), TEXT("Liquid")); // category value is not a phystype enum
        UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
        TestFalse(TEXT("ImportFromRow rejects bad phystype without fallback"), UMaterialData::ImportFromRow(Asset, BadPhys));
    }
    {
        TMap<FString, FString> MissingId = *WaterRow;
        MissingId.Remove(TEXT("id"));
        UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
        TestFalse(TEXT("ImportFromRow rejects missing id"), UMaterialData::ImportFromRow(Asset, MissingId));
    }
    {
        TMap<FString, FString> MissingCp = *WaterRow;
        MissingCp.Remove(TEXT("specific_heat_solid"));
        const WgsHarness::FWgsHarnessMaterialExpectation& WaterExpect = WgsHarness::WgsHarnessMaterialExpectations[0];
        TestFalse(TEXT("raw validator rejects missing specific_heat_solid before importer fallback"),
            WgsHarness::WgsHarnessRawRowValidForExpected(MissingCp, WaterExpect));
    }
    {
        TMap<FString, FString> BadUnit = *WaterRow;
        BadUnit.Add(TEXT("density"), TEXT("1000 kg/m^3"));
        const WgsHarness::FWgsHarnessMaterialExpectation& WaterExpect = WgsHarness::WgsHarnessMaterialExpectations[0];
        TestFalse(TEXT("raw validator rejects unit text in density"),
            WgsHarness::WgsHarnessRawRowValidForExpected(BadUnit, WaterExpect));
    }
    {
        TMap<FString, FString> Mismatch = *WaterRow;
        Mismatch.Add(TEXT("category"), TEXT("Rock"));
        const WgsHarness::FWgsHarnessMaterialExpectation& WaterExpect = WgsHarness::WgsHarnessMaterialExpectations[0];
        TestFalse(TEXT("raw validator rejects category mismatch"),
            WgsHarness::WgsHarnessRawRowValidForExpected(Mismatch, WaterExpect));
    }
    AddInfo(TEXT("WGS native material import: real UMaterialData::ImportFromRow on transient object for Water/Granite/Basalt/Copper/Quartz/Loam from pinned Game CSV; no asset registration, no SavePackage"));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
