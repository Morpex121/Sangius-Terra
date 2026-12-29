// Feature 11 (material-visual-4402): C++ editor authoring. See MaterialVisualAuthor.h
// for the owner decision (Python Material.Expressions protected -> authoring in C++)
// and the headless run path. Derive mirrors generate_material_assets.py matvis_derive
// (v1, real UMaterialData fields only, NO schema change); the surface hash pick reuses
// UMaterialVisualResolver::GetCategoryPool so editor textures and the runtime fallback
// select the SAME Twinmotion/pack surface per id (FNV-1a parity, case-sensitive sort).
// Unity-build discipline (AGENTS §3): MatVisAuth prefix, named namespace, no
// file-scope `using namespace`, qualified enums.

#include "MaterialVisualAuthor.h"
#include "World/LandscapeAuthorHelper.h"

#if WITH_EDITOR

#include "Data/MaterialData.h"
#include "Data/MaterialVisualResolver.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Engine/Texture.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/ConsoleManager.h"
#include "Containers/StringConv.h"

namespace MatVisAuth
{
    static const TCHAR* MatVisAuthVisualDir = TEXT("/Game/SangiusTerra/Materials/Visuals");
    static const TCHAR* MatVisAuthDataDir = TEXT("/Game/SangiusTerra/Data/Materials");

    // FNV-1a 32-bit over UTF-8 — identical to MatVis::MatVisFnv1a32 (resolver) and
    // matvis_hash (Python). Do not "optimize": hash parity is the contract.
    static uint32 MatVisAuthFnv1a32(const FString& Text)
    {
        const auto Utf8 = StringCast<UTF8CHAR>(*Text);
        uint32 Hash = 0x811C9DC5u;
        for (const UTF8CHAR* Byte = Utf8.Get(); *Byte; ++Byte)
        {
            Hash ^= static_cast<uint32>(*Byte);
            Hash *= 0x01000193u;
        }
        return Hash;
    }

    // colorsys.hsv_to_rgb port (Python parity for the Tint jitter).
    static FLinearColor MatVisAuthHsvToRgb(float H, float S, float V)
    {
        if (S <= 0.0f)
        {
            return FLinearColor(V, V, V);
        }
        const float Sector = H * 6.0f;
        const int32 I = static_cast<int32>(Sector) % 6;
        const float F = Sector - FMath::FloorToFloat(Sector);
        const float P = V * (1.0f - S);
        const float Q = V * (1.0f - S * F);
        const float T = V * (1.0f - S * (1.0f - F));
        switch (I)
        {
        case 0: return FLinearColor(V, T, P);
        case 1: return FLinearColor(Q, V, P);
        case 2: return FLinearColor(P, V, T);
        case 3: return FLinearColor(P, Q, V);
        case 4: return FLinearColor(T, P, V);
        default: return FLinearColor(V, P, Q);
        }
    }

    // Category base palette (HSV) — mirror of CATEGORY_PALETTE in the Python
    // generator (design §Derive). Unknown category -> Other (0, 0, 0.6).
    static bool MatVisAuthPaletteHSV(FName Category, float& OutH, float& OutS, float& OutV)
    {
        static const struct FMatVisAuthPaletteEntry
        {
            const TCHAR* Name;
            float H, S, V;
        } MatVisAuthPalette[] = {
            { TEXT("Metal"), 0.58f, 0.06f, 0.72f }, { TEXT("Alloy"), 0.11f, 0.18f, 0.68f },
            { TEXT("MagicAlloy"), 0.75f, 0.25f, 0.70f }, { TEXT("Ore"), 0.09f, 0.22f, 0.52f },
            { TEXT("MagicOre"), 0.60f, 0.25f, 0.55f }, { TEXT("Rock"), 0.08f, 0.12f, 0.55f },
            { TEXT("Soil"), 0.07f, 0.38f, 0.40f }, { TEXT("Wood"), 0.07f, 0.45f, 0.45f },
            { TEXT("Fiber"), 0.10f, 0.25f, 0.60f }, { TEXT("Cloth"), 0.60f, 0.20f, 0.65f },
            { TEXT("Food"), 0.05f, 0.50f, 0.60f }, { TEXT("Liquid"), 0.55f, 0.50f, 0.70f },
            { TEXT("Crystal"), 0.55f, 0.25f, 0.85f }, { TEXT("Gem"), 0.75f, 0.50f, 0.80f },
            { TEXT("Ceramic"), 0.08f, 0.15f, 0.80f }, { TEXT("Alchemical"), 0.45f, 0.50f, 0.75f },
            { TEXT("Flora"), 0.30f, 0.50f, 0.55f }, { TEXT("Creature"), 0.02f, 0.35f, 0.55f },
            { TEXT("Other"), 0.0f, 0.0f, 0.60f },
        };
        for (const FMatVisAuthPaletteEntry& Entry : MatVisAuthPalette)
        {
            if (Category == FName(Entry.Name))
            {
                OutH = Entry.H; OutS = Entry.S; OutV = Entry.V;
                return true;
            }
        }
        OutH = 0.0f; OutS = 0.0f; OutV = 0.60f;
        return false;
    }

    // School glow colors — mirror of RuneTokenTrace.cpp RuneTokenSchoolColor /
    // Python SCHOOL_COLORS. Motion/Wind/None have no token color -> neutral gray.
    static FLinearColor MatVisAuthSchoolColor(EElement School)
    {
        switch (School)
        {
        case EElement::Fire:      return FLinearColor(1.00f, 0.35f, 0.10f);
        case EElement::Ice:       return FLinearColor(0.55f, 0.80f, 1.00f);
        case EElement::Life:      return FLinearColor(0.30f, 0.90f, 0.40f);
        case EElement::Death:     return FLinearColor(0.40f, 0.40f, 0.45f);
        case EElement::Gravity:   return FLinearColor(0.50f, 0.30f, 0.70f);
        case EElement::Knowledge: return FLinearColor(0.30f, 0.85f, 0.90f);
        case EElement::Space:     return FLinearColor(0.40f, 0.70f, 1.00f);
        case EElement::Chaos:     return FLinearColor(0.90f, 0.30f, 0.80f);
        case EElement::Order:     return FLinearColor(0.90f, 0.85f, 0.40f);
        case EElement::Time:      return FLinearColor(0.80f, 0.70f, 0.30f);
        case EElement::Illusion:  return FLinearColor(0.85f, 0.60f, 1.00f);
        case EElement::Blood:     return FLinearColor(0.70f, 0.05f, 0.10f);
        case EElement::Nature:    return FLinearColor(0.20f, 0.70f, 0.30f);
        case EElement::Memory:    return FLinearColor(0.60f, 0.80f, 0.90f);
        default:                  return FLinearColor(0.5f, 0.5f, 0.5f);
        }
    }

    // Dominant affinity school (Python matvis_dominant_school: aff1 then aff2,
    // strict >). ImportFromRow inserts aff1 before aff2 and TMap iterates in
    // insertion order, so ties resolve to the first slot exactly like Python.
    static EElement MatVisAuthDominantSchool(const UMaterialData& Data)
    {
        EElement Best = EElement::None;
        float BestValue = -1.0f;
        for (const TPair<EElement, float>& Pair : Data.Affinity)
        {
            if (Pair.Key != EElement::None && Pair.Value > BestValue)
            {
                Best = Pair.Key;
                BestValue = Pair.Value;
            }
        }
        return Best;
    }

    // Per-profile master parameter values (v1 derive, real fields only).
    struct FMatVisAuthDerive
    {
        FLinearColor Tint = FLinearColor::White;
        float Metallic = 0.0f;
        float Roughness = 0.5f;
        float UVScale = 1.0f;
        float NormalStrength = 1.0f;
        float Opacity = 1.0f;
        FLinearColor EmissiveColor = FLinearColor::Black;
        float EmissiveStrength = 0.0f;
        bool bGlass = false;
    };

    static FMatVisAuthDerive MatVisAuthDeriveProfile(const UMaterialData& Data,
        const TMap<FName, FName>& IdCategories)
    {
        FMatVisAuthDerive Out;
        const FName Category = Data.Category;
        const FString Id = Data.MaterialId.ToString();
        const uint32 Hash = MatVisAuthFnv1a32(Id);
        const float R0 = static_cast<float>(Hash & 0xFFFFu) / 65535.0f;
        const float R1 = static_cast<float>((Hash >> 16) & 0xFFFFu) / 65535.0f;
        const float R2 = static_cast<float>((MatVisAuthFnv1a32(Id + TEXT("#uv")) >> 8) & 0xFFFFu) / 65535.0f;
        Out.bGlass = UMaterialVisualResolver::IsGlassCategory(Category);

        // Tint: category palette + hash HSV jitter.
        float BaseH, BaseS, BaseV;
        MatVisAuthPaletteHSV(Category, BaseH, BaseS, BaseV);
        float JitterH = FMath::Fmod(BaseH + (R0 - 0.5f) * 0.06f, 1.0f);
        if (JitterH < 0.0f) { JitterH += 1.0f; }
        Out.Tint = MatVisAuthHsvToRgb(JitterH,
            FMath::Min(1.0f, BaseS * (0.85f + 0.3f * R1)),
            FMath::Min(1.0f, BaseV * (0.85f + 0.3f * R2)));
        const FLinearColor SchoolColor = MatVisAuthSchoolColor(MatVisAuthDominantSchool(Data));
        // Ores tint by Gangue (its category palette); MagicOre/MagicAlloy by school.
        if (Category == FName(TEXT("Ore")))
        {
            if (const FName* GangueCategory = IdCategories.Find(Data.Gangue))
            {
                float GH, GS, GV;
                if (MatVisAuthPaletteHSV(*GangueCategory, GH, GS, GV))
                {
                    const FLinearColor GangueRgb = MatVisAuthHsvToRgb(GH, GS, GV);
                    Out.Tint = FLinearColor(
                        0.5f * Out.Tint.R + 0.5f * GangueRgb.R,
                        0.5f * Out.Tint.G + 0.5f * GangueRgb.G,
                        0.5f * Out.Tint.B + 0.5f * GangueRgb.B);
                }
            }
        }
        if (Category == FName(TEXT("MagicOre")) || Category == FName(TEXT("MagicAlloy")))
        {
            Out.Tint = FLinearColor(
                0.5f * Out.Tint.R + 0.5f * SchoolColor.R,
                0.5f * Out.Tint.G + 0.5f * SchoolColor.G,
                0.5f * Out.Tint.B + 0.5f * SchoolColor.B);
        }

        // Metallic: PhysicalType Metal or metal category; else elec/100 (CSV
        // relative scale: Copper=100, Iron=17).
        if (Data.PhysicalType == EMaterialType::Metal || Category == FName(TEXT("Metal"))
            || Category == FName(TEXT("Alloy")) || Category == FName(TEXT("MagicAlloy")))
        {
            Out.Metallic = 1.0f;
        }
        else
        {
            Out.Metallic = FMath::Clamp(Data.ElectricalConductivity / 100.0f, 0.0f, 1.0f);
        }

        // Roughness = 0.35 + Porosity*0.6 (clamp); glass categories fixed (design).
        if (Category == FName(TEXT("Crystal")) || Category == FName(TEXT("Gem")))
        {
            Out.Roughness = 0.10f;
        }
        else if (Category == FName(TEXT("Liquid")))
        {
            Out.Roughness = 0.05f;
        }
        else if (Category == FName(TEXT("Ceramic")))
        {
            Out.Roughness = 0.30f;
        }
        else if (Category == FName(TEXT("Alchemical")))
        {
            Out.Roughness = 0.15f;
        }
        else
        {
            Out.Roughness = FMath::Clamp(0.35f + Data.Porosity * 0.6f, 0.05f, 0.95f);
        }
        Out.Roughness = FMath::Clamp(Out.Roughness + (R1 - 0.5f) * 0.06f, 0.02f, 1.0f);

        // Emissive: MagicOre/MagicAlloy weak school glow x MagicalConductivity;
        // Alchemical glass glow. Runtime incandescence drives EmissiveStrength via MID.
        if (Category == FName(TEXT("MagicOre")) || Category == FName(TEXT("MagicAlloy")))
        {
            Out.EmissiveColor = SchoolColor;
            Out.EmissiveStrength = FMath::Min(Data.MagicalConductivity, 2.0f) * 0.5f;
        }
        else if (Category == FName(TEXT("Alchemical")))
        {
            Out.EmissiveColor = Out.Tint;
            Out.EmissiveStrength = 0.25f + 0.25f * R0;
        }

        float UVBase = 1.0f;
        if (Category == FName(TEXT("Soil"))) { UVBase = 1.5f; }
        else if (Category == FName(TEXT("Fiber")) || Category == FName(TEXT("Cloth"))) { UVBase = 2.0f; }
        else if (Category == FName(TEXT("Rock")) || Category == FName(TEXT("Ore"))) { UVBase = 1.2f; }
        Out.UVScale = UVBase * (0.85f + 0.3f * R2);
        Out.NormalStrength = Out.bGlass ? 0.35f : 0.8f + 0.4f * R0;

        Out.Opacity = 1.0f;
        if (Category == FName(TEXT("Liquid"))) { Out.Opacity = 0.55f; }
        else if (Category == FName(TEXT("Crystal"))) { Out.Opacity = 0.45f; }
        else if (Category == FName(TEXT("Gem"))) { Out.Opacity = 0.50f; }
        else if (Category == FName(TEXT("Ceramic"))) { Out.Opacity = 0.90f; }
        else if (Category == FName(TEXT("Alchemical"))) { Out.Opacity = 0.65f; }
        if (Category != FName(TEXT("Ceramic")))
        {
            Out.Opacity = FMath::Clamp(Out.Opacity + (R1 - 0.5f) * 0.15f, 0.1f, 1.0f);
        }
        return Out;
    }

    static UObject* MatVisAuthLoadQuiet(UClass* Class, const FString& ObjectPath)
    {
        return StaticLoadObject(Class, nullptr, *ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn);
    }

    static FString MatVisAuthObjPath(const FString& PackagePath)
    {
        FString Left, Name;
        PackagePath.Split(TEXT("/"), &Left, &Name, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
        return PackagePath + TEXT(".") + Name;
    }

    // Read the hash-picked surface's ACTUAL texture overrides (mirror of Python
    // matvis_surface_textures): walk the MI parent chain (max 8 hops), classify by
    // the texture asset's own name suffix — texture stems do NOT match MI names.
    static void MatVisAuthSurfaceTextures(UMaterialInterface* Surface, UTexture*& OutBaseColor, UTexture*& OutNormal)
    {
        UMaterialInterface* Current = Surface;
        for (int32 Hop = 0; Hop < 8 && Current; ++Hop)
        {
            UMaterialInstance* Instance = Cast<UMaterialInstance>(Current);
            if (!Instance)
            {
                break;
            }
            for (const FTextureParameterValue& Entry : Instance->TextureParameterValues)
            {
                UTexture* Texture = Entry.ParameterValue;
                if (!Texture)
                {
                    continue;
                }
                const FString Name = Texture->GetName().ToUpper();
                if (!OutBaseColor && (Name.EndsWith(TEXT("_BC")) || Name.EndsWith(TEXT("_BCO")) || Name.EndsWith(TEXT("_COLOR"))))
                {
                    OutBaseColor = Texture;
                }
                else if (!OutNormal && (Name.EndsWith(TEXT("_N")) || Name.EndsWith(TEXT("_NORMAL"))))
                {
                    OutNormal = Texture;
                }
            }
            if (OutBaseColor && OutNormal)
            {
                break;
            }
            Current = Instance->Parent;
        }
    }

    // Pack texture sets ALREADY in Content (mirror of WOOD_SETS/ROCK_SETS/METAL_SETS
    // in the Python generator) — fallback when the surface exposes no readable
    // overrides. Missing assets load quiet and are simply not set (master defaults).
    static void MatVisAuthPackTextures(FName Category, uint32 Hash,
        UTexture*& InOutBaseColor, UTexture*& InOutNormal, UTexture*& InOutORM)
    {
        FString BaseStem, NormalStem, ORMStem;
        if (Category == FName(TEXT("Wood")))
        {
            const int32 Index = 1 + static_cast<int32>(Hash % 9u);
            const FString Stem = FString::Printf(TEXT("/Game/Materials_TreeBark/Textures/TreeBark_%02d/T_TreeBark_%02d"), Index, Index);
            BaseStem = Stem + TEXT("_basecolor");
            NormalStem = Stem + TEXT("_normal");
            ORMStem = Stem + TEXT("_ORMH");
        }
        else if (Category == FName(TEXT("Rock")) || Category == FName(TEXT("Ore")) || Category == FName(TEXT("MagicOre")))
        {
            const int32 Index = 1 + static_cast<int32>(Hash % 7u);
            const FString Stem = FString::Printf(TEXT("/Game/Rock_Collection_04/Meshes/Rock_%02d/Textures/T_Rock_%02d"), Index, Index);
            BaseStem = Stem + TEXT("_A");
            NormalStem = Stem + TEXT("_N");
            ORMStem = Stem + TEXT("_ORM");
        }
        else if (Category == FName(TEXT("Metal")) || Category == FName(TEXT("Alloy")) || Category == FName(TEXT("MagicAlloy")))
        {
            static const TCHAR* MatVisAuthMetalNames[] = {
                TEXT("Galvanize"), TEXT("Gold"), TEXT("HammaredIron"), TEXT("Metal2"), TEXT("MetalCable"),
                TEXT("MetalCorrosion"), TEXT("MetalCorrugated"), TEXT("MetalFloor"), TEXT("MetalGrid"), TEXT("Metal")
            };
            const FString Stem = FString(TEXT("/Game/MetalMat/Textures/T_"))
                + MatVisAuthMetalNames[Hash % UE_ARRAY_COUNT(MatVisAuthMetalNames)];
            BaseStem = Stem + TEXT("_Base_Color");
            NormalStem = Stem + TEXT("_Normal");
        }
        else
        {
            return;
        }
        if (!InOutBaseColor && !BaseStem.IsEmpty())
        {
            InOutBaseColor = Cast<UTexture>(MatVisAuthLoadQuiet(UTexture::StaticClass(), MatVisAuthObjPath(BaseStem)));
        }
        if (!InOutNormal && !NormalStem.IsEmpty())
        {
            InOutNormal = Cast<UTexture>(MatVisAuthLoadQuiet(UTexture::StaticClass(), MatVisAuthObjPath(NormalStem)));
        }
        if (!InOutORM && !ORMStem.IsEmpty())
        {
            InOutORM = Cast<UTexture>(MatVisAuthLoadQuiet(UTexture::StaticClass(), MatVisAuthObjPath(ORMStem)));
        }
    }

    static bool MatVisAuthSaveAsset(UObject* Asset)
    {
        UPackage* Package = Asset->GetPackage();
        Package->MarkPackageDirty();
        const FString Filename = FPackageName::LongPackageNameToFilename(
            Package->GetName(), FPackageName::GetAssetPackageExtension());
        FSavePackageArgs SaveArgs;
        if (!UPackage::SavePackage(Package, Asset, *Filename, SaveArgs))
        {
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: failed to save %s"), *Package->GetName());
            return false;
        }
        return true;
    }

    static void MatVisAuthRegisterAsset(UObject* Asset)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        Module.Get().AssetCreated(Asset);
    }

    // Parameter contract (Tint is mandatory — char/incandescence MIDs set it).
    // TEXTURE-FREE guarantee (run-20261124-204856 decisive fix): the masters carry
    // NO texture parameters and NO texture expressions, so the recurring SM6
    // sampler-type mismatch ("sampler 6 != texture-required 0", Default Material
    // gray for all 5286 MI_ST) is impossible by construction. An old on-disk master
    // that still has texture nodes/params fails this contract, so the repair gate
    // (MatVisAuthAuthorMaster) rebuilds and resaves it regardless of the old names.
    static bool MatVisAuthMasterHasContract(UMaterial* Master, bool bGlass)
    {
        // Inspect expressions directly: GetScalarParameterNames can be stale right
        // after RecompileMaterial, so read ParameterName off the expression objects.
        TArray<FName> Scalars, Vectors;
        bool bHasTexture = false;
        for (const TObjectPtr<UMaterialExpression>& Expr : Master->GetExpressions())
        {
            if (const UMaterialExpressionScalarParameter* SP = Cast<UMaterialExpressionScalarParameter>(Expr.Get()))
            {
                Scalars.Add(SP->ParameterName);
            }
            else if (const UMaterialExpressionVectorParameter* VP = Cast<UMaterialExpressionVectorParameter>(Expr.Get()))
            {
                Vectors.Add(VP->ParameterName);
            }
            else if (Cast<UMaterialExpressionTextureBase>(Expr.Get()))
            {
                bHasTexture = true;
            }
        }
        bool bOk = Master->BlendMode == (bGlass ? BLEND_Translucent : BLEND_Opaque)
            && !bHasTexture
            && Vectors.Contains(FName(TEXT("Tint")))
            && Vectors.Contains(FName(TEXT("EmissiveColor")))
            && Scalars.Contains(FName(TEXT("Metallic")))
            && Scalars.Contains(FName(TEXT("Roughness")))
            && Scalars.Contains(FName(TEXT("EmissiveStrength")));
        if (bGlass)
        {
            bOk = bOk && Scalars.Contains(FName(TEXT("Opacity")));
        }
        if (!bOk)
        {
            FString ScalarList, VectorList;
            for (const FName& N : Scalars) { ScalarList += N.ToString() + TEXT(","); }
            for (const FName& N : Vectors) { VectorList += N.ToString() + TEXT(","); }
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: contract diag blend=%d hasTexture=%d scalars=[%s] vectors=[%s] exprCount=%d"),
                static_cast<int32>(Master->BlendMode), bHasTexture ? 1 : 0, *ScalarList, *VectorList, Master->GetExpressions().Num());
        }
        return bOk;
    }

    // TEXTURE-FREE master graph (decisive SM6 fix, run-20261124-204856): a pure
    // parameter material that guarantees PCD3D_SM6 compile. Tint -> BaseColor;
    // Metallic/Roughness scalars; EmissiveColor * EmissiveStrength -> EmissiveColor
    // (runtime incandescence hook); glass adds Opacity -> Opacity (Translucent).
    // Normal/AO are left unconnected (engine defaults). NO TextureSample nodes, so
    // the sampler-type mismatch class cannot occur. Per-material surface textures
    // remain MI_ST overrides (a later refinement); the master must compile first.
    static bool MatVisAuthBuildMasterGraph(UMaterial* Material, bool bGlass)
    {
        bool bOk = true;
        // ConnectMaterialExpressions matches the SHORTENED graph pin names; the
        // Multiply A/B pins address as-is. These wrappers localize any failure.
        auto MatVisAuthConnect = [&](UMaterialExpression* From, const TCHAR* FromPin, UMaterialExpression* To, const TCHAR* ToPin) -> bool
        {
            const bool bConnected = UMaterialEditingLibrary::ConnectMaterialExpressions(From, FromPin, To, ToPin);
            if (!bConnected)
            {
                UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: connect failed %s[%s] -> %s[%s]"),
                    From ? *From->GetClass()->GetName() : TEXT("null"), FromPin,
                    To ? *To->GetClass()->GetName() : TEXT("null"), ToPin);
            }
            return bConnected;
        };
        auto MatVisAuthConnectProperty = [&](UMaterialExpression* From, const TCHAR* FromPin, EMaterialProperty Property) -> bool
        {
            const bool bConnected = UMaterialEditingLibrary::ConnectMaterialProperty(From, FromPin, Property);
            if (!bConnected)
            {
                UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: property connect failed %s[%s] -> EMaterialProperty %d"),
                    From ? *From->GetClass()->GetName() : TEXT("null"), FromPin, static_cast<int32>(Property));
            }
            return bConnected;
        };
        auto MatVisAuthScalar = [&](const TCHAR* Name, float Default, int32 X, int32 Y) -> UMaterialExpressionScalarParameter*
        {
            UMaterialExpressionScalarParameter* Expr = Cast<UMaterialExpressionScalarParameter>(
                UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionScalarParameter::StaticClass(), X, Y));
            if (!Expr) { bOk = false; return nullptr; }
            Expr->ParameterName = FName(Name);
            Expr->DefaultValue = Default;
            Expr->UpdateParameterGuid(true, true);
            return Expr;
        };
        auto MatVisAuthVector = [&](const TCHAR* Name, const FLinearColor& Default, int32 X, int32 Y) -> UMaterialExpressionVectorParameter*
        {
            UMaterialExpressionVectorParameter* Expr = Cast<UMaterialExpressionVectorParameter>(
                UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionVectorParameter::StaticClass(), X, Y));
            if (!Expr) { bOk = false; return nullptr; }
            Expr->ParameterName = FName(Name);
            Expr->DefaultValue = Default;
            Expr->UpdateParameterGuid(true, true);
            return Expr;
        };
        auto MatVisAuthMul = [&](UMaterialExpression* A, UMaterialExpression* B, int32 X, int32 Y) -> UMaterialExpressionMultiply*
        {
            UMaterialExpressionMultiply* Expr = Cast<UMaterialExpressionMultiply>(
                UMaterialEditingLibrary::CreateMaterialExpression(Material, UMaterialExpressionMultiply::StaticClass(), X, Y));
            if (!Expr) { bOk = false; return nullptr; }
            bOk &= MatVisAuthConnect(A, TEXT(""), Expr, TEXT("A"));
            bOk &= MatVisAuthConnect(B, TEXT(""), Expr, TEXT("B"));
            return Expr;
        };

        // BaseColor = Tint (mandatory char/incandescence overlay hook).
        UMaterialExpressionVectorParameter* Tint = MatVisAuthVector(TEXT("Tint"), FLinearColor::White, -500, -320);
        bOk &= MatVisAuthConnectProperty(Tint, TEXT(""), MP_BaseColor);
        UMaterialExpressionScalarParameter* Metallic = MatVisAuthScalar(TEXT("Metallic"), 0.0f, -260, 20);
        bOk &= MatVisAuthConnectProperty(Metallic, TEXT(""), MP_Metallic);
        UMaterialExpressionScalarParameter* Roughness = MatVisAuthScalar(TEXT("Roughness"), bGlass ? 0.1f : 0.5f, -260, -60);
        bOk &= MatVisAuthConnectProperty(Roughness, TEXT(""), MP_Roughness);

        // Emissive = EmissiveColor * EmissiveStrength (runtime incandescence hook).
        UMaterialExpressionVectorParameter* EColor = MatVisAuthVector(TEXT("EmissiveColor"), FLinearColor::Black, -500, 560);
        UMaterialExpressionScalarParameter* EStrength = MatVisAuthScalar(TEXT("EmissiveStrength"), 0.0f, -500, 680);
        UMaterialExpressionMultiply* EMul = MatVisAuthMul(EColor, EStrength, -260, 600);
        bOk &= MatVisAuthConnectProperty(EMul, TEXT(""), MP_EmissiveColor);

        if (bGlass)
        {
            // Translucent: Opacity parameter (Liquid/Crystal/Gem/Ceramic/Alchemical).
            UMaterialExpressionScalarParameter* Opacity = MatVisAuthScalar(TEXT("Opacity"), 0.6f, -260, -140);
            bOk &= MatVisAuthConnectProperty(Opacity, TEXT(""), MP_Opacity);
        }
        if (!bOk)
        {
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: master graph wiring failed (%s)"), *Material->GetName());
        }
        return bOk;
    }

    // Idempotent master authoring: existing master with the full contract is left
    // untouched; missing/incomplete master is (re)built, compiled and saved.
    static UMaterial* MatVisAuthAuthorMaster(const TCHAR* AssetName, bool bGlass)
    {
        const FString PackageName = FString(MatVisAuthVisualDir) + TEXT("/") + AssetName;
        const FString ObjectPath = PackageName + TEXT(".") + AssetName;
        UMaterial* Master = Cast<UMaterial>(MatVisAuthLoadQuiet(UMaterial::StaticClass(), ObjectPath));
        if (Master && MatVisAuthMasterHasContract(Master, bGlass))
        {
            return Master;
        }
        if (!Master)
        {
            UPackage* Package = CreatePackage(*PackageName);
            Master = NewObject<UMaterial>(Package, FName(AssetName), RF_Public | RF_Standalone);
            MatVisAuthRegisterAsset(Master);
        }
        else
        {
            UE_LOG(LogTemp, Log, TEXT("MatVisAuth: %s contract invalid (missing params or not texture-free), rebuilding"), AssetName);
            // DeleteAllMaterialExpressions left stale nodes; delete each expression explicitly.
            TArray<UMaterialExpression*> OldExprs;
            for (const TObjectPtr<UMaterialExpression>& Expr : Master->GetExpressions())
            {
                OldExprs.Add(Expr);
            }
            for (UMaterialExpression* Expr : OldExprs)
            {
                if (Expr) { UMaterialEditingLibrary::DeleteMaterialExpression(Master, Expr); }
            }
        }
        Master->BlendMode = bGlass ? BLEND_Translucent : BLEND_Opaque;
        if (!MatVisAuthBuildMasterGraph(Master, bGlass))
        {
            return nullptr;
        }
        const TArray<FString> Errors = UMaterialEditingLibrary::RecompileMaterial(Master);
        if (Errors.Num() > 0)
        {
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: %s compile failed: %s"), AssetName, *Errors[0]);
            return nullptr;
        }
        UE_LOG(LogTemp, Log, TEXT("MatVisAuth: %s compile OK (%d expressions, 0 translation errors)"),
            AssetName, Master->GetExpressions().Num());
        if (!MatVisAuthMasterHasContract(Master, bGlass))
        {
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: %s missing parameter contract after compile"), AssetName);
            return nullptr;
        }
        UMaterialEditingLibrary::LayoutMaterialExpressions(Master);
        if (!MatVisAuthSaveAsset(Master))
        {
            return nullptr;
        }
        UE_LOG(LogTemp, Log, TEXT("MatVisAuth: master authored %s"), AssetName);
        return Master;
    }

    struct FMatVisAuthCounts
    {
        int32 Created = 0;
        int32 Updated = 0;
        int32 Skipped = 0;
        int32 Failed = 0;
        int32 Total = 0;
        TArray<FString> FailedIds;
    };

    static void MatVisAuthWriteReport(const FMatVisAuthCounts& Counts)
    {
        const TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
        Report->SetNumberField(TEXT("created"), Counts.Created);
        Report->SetNumberField(TEXT("updated"), Counts.Updated);
        Report->SetNumberField(TEXT("skipped"), Counts.Skipped);
        Report->SetNumberField(TEXT("failed"), Counts.Failed);
        Report->SetNumberField(TEXT("total"), Counts.Total);
        Report->SetStringField(TEXT("author"), TEXT("UMaterialVisualAuthor (C++)"));
        TArray<TSharedPtr<FJsonValue>> FailedIds;
        for (const FString& Id : Counts.FailedIds)
        {
            FailedIds.Add(MakeShared<FJsonValueString>(Id));
        }
        Report->SetArrayField(TEXT("failed_ids"), FailedIds);
        FString Serialized;
        FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Serialized));
        const FString ReportPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/data/materials-visual-report.json"));
        FFileHelper::SaveStringToFile(Serialized, *ReportPath);
    }

    // Generation pass. OnlyIds == nullptr -> all UMaterialData (the headless
    // utility run); otherwise the requested sample (automation test). Idempotent:
    // an existing MI_ST_<Id> with the correct parent is skipped.
    static bool MatVisAuthRun(const TArray<FName>* OnlyIds, FMatVisAuthCounts& OutCounts)
    {
        UMaterial* OpaqueMaster = MatVisAuthAuthorMaster(TEXT("M_ST_Master"), false);
        UMaterial* GlassMaster = MatVisAuthAuthorMaster(TEXT("M_ST_Glass"), true);
        if (!OpaqueMaster || !GlassMaster)
        {
            UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: master authoring failed, generation aborted"));
            return false;
        }

        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        IAssetRegistry& Registry = Module.Get();
        if (!Registry.IsSearchAllAssets())
        {
            Registry.SearchAllAssets(true);
        }
        Registry.WaitForCompletion();

        // id -> Category for every data asset (registry tag; Category is
        // BlueprintReadOnly so it is tagged). Needed in full for Gangue routing.
        FARFilter DataFilter;
        DataFilter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
        DataFilter.PackagePaths.Add(FName(MatVisAuthDataDir));
        DataFilter.bRecursivePaths = true;
        TArray<FAssetData> DataAssets;
        Registry.GetAssets(DataFilter, DataAssets);
        TMap<FName, FName> IdCategories;
        for (const FAssetData& AssetData : DataAssets)
        {
            FName Category = AssetData.GetTagValueRef<FName>(TEXT("Category"));
            if (Category.IsNone())
            {
                if (const UMaterialData* Data = Cast<UMaterialData>(AssetData.GetAsset()))
                {
                    Category = Data->Category;
                }
            }
            IdCategories.Add(AssetData.AssetName, Category);
        }

        // Existing MI_ST index (same discipline as the resolver/generator).
        FARFilter VisualFilter;
        VisualFilter.ClassPaths.Add(UMaterialInstanceConstant::StaticClass()->GetClassPathName());
        VisualFilter.PackagePaths.Add(FName(MatVisAuthVisualDir));
        VisualFilter.bRecursivePaths = true;
        TArray<FAssetData> VisualAssets;
        Registry.GetAssets(VisualFilter, VisualAssets);
        TMap<FName, FString> ExistingByName;
        for (const FAssetData& AssetData : VisualAssets)
        {
            if (AssetData.AssetName.ToString().StartsWith(TEXT("MI_ST_")))
            {
                ExistingByName.Add(AssetData.AssetName,
                    AssetData.PackageName.ToString() + TEXT(".") + AssetData.AssetName.ToString());
            }
        }

        TSet<FName> IdFilter;
        if (OnlyIds)
        {
            IdFilter.Append(*OnlyIds);
        }
        // Resolver pools: the SAME merged Twinmotion+pack, case-sensitive sorted
        // order the runtime fallback hash-picks from (parity by construction).
        UMaterialVisualResolver& Resolver = UMaterialVisualResolver::Get();
        Resolver.ClearCache();

        for (const FAssetData& AssetData : DataAssets)
        {
            const FName Id = AssetData.AssetName;
            if (OnlyIds && !IdFilter.Contains(Id))
            {
                continue;
            }
            ++OutCounts.Total;
            const UMaterialData* Data = Cast<UMaterialData>(AssetData.GetAsset());
            if (!Data)
            {
                ++OutCounts.Failed;
                OutCounts.FailedIds.Add(Id.ToString());
                UE_LOG(LogTemp, Warning, TEXT("MatVisAuth: cannot load data asset %s"), *Id.ToString());
                continue;
            }
            const FMatVisAuthDerive Derive = MatVisAuthDeriveProfile(*Data, IdCategories);
            UMaterial* Parent = Derive.bGlass ? GlassMaster : OpaqueMaster;
            const FName VisualName = FName(TEXT("MI_ST_") + Id.ToString());
            UMaterialInstanceConstant* Instance = nullptr;
            if (const FString* ExistingPath = ExistingByName.Find(VisualName))
            {
                Instance = Cast<UMaterialInstanceConstant>(
                    MatVisAuthLoadQuiet(UMaterialInstanceConstant::StaticClass(), *ExistingPath));
                if (Instance && Instance->Parent == Parent)
                {
                    ++OutCounts.Skipped;
                    continue;
                }
            }
            const bool bCreated = (Instance == nullptr);
            if (bCreated)
            {
                const FString PackageName = FString(MatVisAuthVisualDir) + TEXT("/") + VisualName.ToString();
                UPackage* Package = CreatePackage(*PackageName);
                Instance = NewObject<UMaterialInstanceConstant>(Package, VisualName, RF_Public | RF_Standalone);
                Instance->SetParentEditorOnly(Parent);
                MatVisAuthRegisterAsset(Instance);
            }
            else
            {
                Instance->SetParentEditorOnly(Parent);
            }
            // Direct editor-only setters; ONE UpdateMaterialInstance at the end
            // (the library setters each trigger a full PostEditChange — heavy at 5286).
            auto MatVisAuthSetScalar = [&](const TCHAR* Name, float Value)
            {
                Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(FName(Name)), Value);
            };
            auto MatVisAuthSetVector = [&](const TCHAR* Name, const FLinearColor& Value)
            {
                Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(FName(Name)), Value);
            };
            MatVisAuthSetVector(TEXT("Tint"), Derive.Tint);
            MatVisAuthSetScalar(TEXT("Roughness"), Derive.Roughness);
            MatVisAuthSetScalar(TEXT("UVScale"), Derive.UVScale);
            MatVisAuthSetScalar(TEXT("NormalStrength"), Derive.NormalStrength);
            MatVisAuthSetVector(TEXT("EmissiveColor"), Derive.EmissiveColor);
            MatVisAuthSetScalar(TEXT("EmissiveStrength"), Derive.EmissiveStrength);
            if (Derive.bGlass)
            {
                MatVisAuthSetScalar(TEXT("Opacity"), Derive.Opacity);
                MatVisAuthSetScalar(TEXT("Metallic"), 0.0f);
            }
            else
            {
                MatVisAuthSetScalar(TEXT("Metallic"), Derive.Metallic);
                // Primary: the hash-picked pool surface's own textures; fallback:
                // pack sets; else neutral master defaults (Python parity: a partial
                // surface result is NOT supplemented).
                UTexture* BaseColor = nullptr;
                UTexture* Normal = nullptr;
                UTexture* ORM = nullptr;
                const uint32 Hash = MatVisAuthFnv1a32(Id.ToString());
                const TArray<FString>& Pool = Resolver.GetCategoryPool(Data->Category);
                if (Pool.Num() > 0)
                {
                    const int32 Index = static_cast<int32>(Hash % static_cast<uint32>(Pool.Num()));
                    UMaterialInterface* Surface = Cast<UMaterialInterface>(
                        MatVisAuthLoadQuiet(UMaterialInterface::StaticClass(), Pool[Index]));
                    MatVisAuthSurfaceTextures(Surface, BaseColor, Normal);
                }
                if (!BaseColor && !Normal)
                {
                    MatVisAuthPackTextures(Data->Category, Hash, BaseColor, Normal, ORM);
                }
                if (BaseColor)
                {
                    Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(FName(TEXT("BaseColorTexture"))), BaseColor);
                }
                if (Normal)
                {
                    Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(FName(TEXT("NormalTexture"))), Normal);
                }
                if (ORM)
                {
                    Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(FName(TEXT("ORMTexture"))), ORM);
                }
            }
            UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
            // Durable refresh: PostEditChange propagates to dependent components;
            // landscape/primitive pass runs when a world context is available.
            ULandscapeAuthorHelper::RefreshMaterialInstances(nullptr, Instance);
            if (!MatVisAuthSaveAsset(Instance))
            {
                ++OutCounts.Failed;
                OutCounts.FailedIds.Add(Id.ToString());
                continue;
            }
            if (bCreated) { ++OutCounts.Created; } else { ++OutCounts.Updated; }
            if ((OutCounts.Created + OutCounts.Updated) % 250 == 0)
            {
                UE_LOG(LogTemp, Log, TEXT("MatVisAuth: %d/%d instances authored"),
                    OutCounts.Created + OutCounts.Updated, OutCounts.Total);
            }
        }
        MatVisAuthWriteReport(OutCounts);
        UE_LOG(LogTemp, Log, TEXT("MatVisAuth: created=%d updated=%d skipped=%d failed=%d total=%d"),
            OutCounts.Created, OutCounts.Updated, OutCounts.Skipped, OutCounts.Failed, OutCounts.Total);
        return true;
    }
}

bool UMaterialVisualAuthor::AuthorMasters()
{
    UMaterial* Opaque = MatVisAuth::MatVisAuthAuthorMaster(TEXT("M_ST_Master"), false);
    UMaterial* Glass = MatVisAuth::MatVisAuthAuthorMaster(TEXT("M_ST_Glass"), true);
    return Opaque != nullptr && Glass != nullptr;
}

int32 UMaterialVisualAuthor::GenerateVisuals()
{
    MatVisAuth::FMatVisAuthCounts Counts;
    if (!MatVisAuth::MatVisAuthRun(nullptr, Counts))
    {
        return -1;
    }
    return Counts.Failed > 0 ? -1 : Counts.Created + Counts.Updated;
}

int32 UMaterialVisualAuthor::GenerateVisualsForIds(const TArray<FName>& MaterialIds)
{
    MatVisAuth::FMatVisAuthCounts Counts;
    if (!MatVisAuth::MatVisAuthRun(&MaterialIds, Counts))
    {
        return -1;
    }
    return Counts.Failed > 0 ? -1 : Counts.Created + Counts.Updated;
}

// In-editor console entry points (headless path is -run=pythonscript calling the
// UFUNCTIONs via generate_material_assets.py --author-masters --visuals).
static FAutoConsoleCommand MatVisAuthAuthorCmd(
    TEXT("ST.MaterialVisuals.AuthorMasters"),
    TEXT("Feature 11: author M_ST_Master/M_ST_Glass masters (idempotent)."),
    FConsoleCommandDelegate::CreateLambda([]() { UMaterialVisualAuthor::AuthorMasters(); }));
static FAutoConsoleCommand MatVisAuthGenerateCmd(
    TEXT("ST.MaterialVisuals.Generate"),
    TEXT("Feature 11: generate MI_ST_<Id> for every UMaterialData (idempotent)."),
    FConsoleCommandDelegate::CreateLambda([]() { UMaterialVisualAuthor::GenerateVisuals(); }));

#endif // WITH_EDITOR