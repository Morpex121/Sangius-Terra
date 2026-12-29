#include "LandscapeAuthorHelper.h"

#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

#if WITH_EDITOR
#include "Landscape.h"
#include "LandscapeProxy.h"
#include "LandscapeComponent.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "StaticParameterSet.h"
#include "Materials/MaterialInterface.h"
#include "LandscapeLayerInfoObject.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "UObject/SavePackage.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "Materials/Material.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "MaterialEditingLibrary.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "UObject/UObjectIterator.h"
#if WITH_EDITOR
#include "MaterialEditingLibrary.h"
#endif
#include "LandscapeInfo.h"
#include "LandscapeEditLayer.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeConfigHelper.h"
#include "LandscapeEdit.h"
#endif

#if WITH_EDITOR
// AUTO-BLEND REWRITE: custom texture-based PBR landscape master (height/slope/dirt
// masks, NO pack LayerBlend/weightmaps/water) so lowlands render our grass reliably.
static UMaterial* BuildAutoBlendLandscapeMaster()
{
	const FString PkgPath = TEXT("/Game/SangiusTerra/Materials/M_Landscape_AutoBlend");
	if (UMaterial* Existing = LoadObject<UMaterial>(nullptr, *PkgPath))
	{
		return Existing; // idempotent
	}
	UPackage* Pkg = CreatePackage(*PkgPath);
	UMaterial* Mat = NewObject<UMaterial>(Pkg, UMaterial::StaticClass(), NAME_None, RF_Public | RF_Standalone);
	Mat->MaterialDomain = MD_Surface;
	// UE5.8: landscape usage is derived on assignment (no bUsedWithLandscape flag).

	auto Expr = [&](UClass* Cls, int32 X, int32 Y) -> UMaterialExpression*
	{
		return UMaterialEditingLibrary::CreateMaterialExpression(Mat, Cls, X, Y);
	};
	auto Conn = [](UMaterialExpression* F, const TCHAR* FP, UMaterialExpression* T, const TCHAR* TP)
	{
		UMaterialEditingLibrary::ConnectMaterialExpressions(F, FP, T, TP);
	};
	auto Scalar = [&](const TCHAR* Name, float Def, int32 X, int32 Y) -> UMaterialExpressionScalarParameter*
	{
		auto* S = Cast<UMaterialExpressionScalarParameter>(Expr(UMaterialExpressionScalarParameter::StaticClass(), X, Y));
		S->ParameterName = FName(Name); S->DefaultValue = Def; S->UpdateParameterGuid(true, true);
		return S;
	};
	auto Tex = [&](const TCHAR* Name, const TCHAR* Path, EMaterialSamplerType ST, int32 X, int32 Y) -> UMaterialExpressionTextureSampleParameter2D*
	{
		auto* T = Cast<UMaterialExpressionTextureSampleParameter2D>(Expr(UMaterialExpressionTextureSampleParameter2D::StaticClass(), X, Y));
		T->ParameterName = FName(Name);
		T->Texture = LoadObject<UTexture2D>(nullptr, Path);
		T->SamplerType = ST;
		return T;
	};

	// UV = WorldPosition.xy * TilingScale
	auto* WP = Expr(UMaterialExpressionWorldPosition::StaticClass(), -1400, 0);
	auto* UVmask = Cast<UMaterialExpressionComponentMask>(Expr(UMaterialExpressionComponentMask::StaticClass(), -1200, 0));
	UVmask->R = true; UVmask->G = true; UVmask->B = false; UVmask->A = false;
	Conn(WP, TEXT(""), UVmask, TEXT(""));
	auto* Tiling = Scalar(TEXT("TilingScale"), 0.01f, -1200, 200);
	auto* UVMul = Cast<UMaterialExpressionMultiply>(Expr(UMaterialExpressionMultiply::StaticClass(), -1000, 0));
	Conn(UVmask, TEXT(""), UVMul, TEXT("A"));
	Conn(Tiling, TEXT(""), UVMul, TEXT("B"));

	// Height mask: saturate((Z - HeightLimit)/HeightFade)
	auto* Zmask = Cast<UMaterialExpressionComponentMask>(Expr(UMaterialExpressionComponentMask::StaticClass(), -1200, -400));
	Zmask->R = false; Zmask->G = false; Zmask->B = true; Zmask->A = false;
	Conn(WP, TEXT(""), Zmask, TEXT(""));
	auto* HeightLimit = Scalar(TEXT("HeightLimit"), 0.f, -1200, -600);
	auto* HSub = Cast<UMaterialExpressionSubtract>(Expr(UMaterialExpressionSubtract::StaticClass(), -1000, -400));
	Conn(Zmask, TEXT(""), HSub, TEXT("A"));
	Conn(HeightLimit, TEXT(""), HSub, TEXT("B"));
	auto* HeightFade = Scalar(TEXT("HeightFade"), 300.f, -1000, -600);
	auto* HDiv = Cast<UMaterialExpressionDivide>(Expr(UMaterialExpressionDivide::StaticClass(), -800, -400));
	Conn(HSub, TEXT(""), HDiv, TEXT("A"));
	Conn(HeightFade, TEXT(""), HDiv, TEXT("B"));
	auto* HMask = Cast<UMaterialExpressionSaturate>(Expr(UMaterialExpressionSaturate::StaticClass(), -600, -400));
	Conn(HDiv, TEXT(""), HMask, TEXT(""));

	// Slope mask: saturate((1 - dot(N,up))/SlopeFade)
	auto* VN = Expr(UMaterialExpressionVertexNormalWS::StaticClass(), -1200, -800);
	auto* Up = Cast<UMaterialExpressionConstant3Vector>(Expr(UMaterialExpressionConstant3Vector::StaticClass(), -1200, -1000));
	Up->Constant = FLinearColor(0, 0, 1);
	auto* Dot = Cast<UMaterialExpressionDotProduct>(Expr(UMaterialExpressionDotProduct::StaticClass(), -1000, -800));
	Conn(VN, TEXT(""), Dot, TEXT("A"));
	Conn(Up, TEXT(""), Dot, TEXT("B"));
	auto* OneMinusDot = Cast<UMaterialExpressionOneMinus>(Expr(UMaterialExpressionOneMinus::StaticClass(), -800, -800));
	Conn(Dot, TEXT(""), OneMinusDot, TEXT(""));
	auto* SlopeFade = Scalar(TEXT("SlopeFade"), 0.3f, -800, -1000);
	auto* SDiv = Cast<UMaterialExpressionDivide>(Expr(UMaterialExpressionDivide::StaticClass(), -600, -800));
	Conn(OneMinusDot, TEXT(""), SDiv, TEXT("A"));
	Conn(SlopeFade, TEXT(""), SDiv, TEXT("B"));
	auto* RockMask = Cast<UMaterialExpressionSaturate>(Expr(UMaterialExpressionSaturate::StaticClass(), -400, -800));
	Conn(SDiv, TEXT(""), RockMask, TEXT(""));

	// Dirt mask = hMask * (1 - rockMask)
	auto* OneMinusRock = Cast<UMaterialExpressionOneMinus>(Expr(UMaterialExpressionOneMinus::StaticClass(), -400, -600));
	Conn(RockMask, TEXT(""), OneMinusRock, TEXT(""));
	auto* DirtMask = Cast<UMaterialExpressionMultiply>(Expr(UMaterialExpressionMultiply::StaticClass(), -200, -500));
	Conn(HMask, TEXT(""), DirtMask, TEXT("A"));
	Conn(OneMinusRock, TEXT(""), DirtMask, TEXT("B"));

	// Texture sets
	auto* GrassBC = Tex(TEXT("GrassBC"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_GrassPlain01_BC.T_GrassPlain01_BC"), SAMPLERTYPE_Color, -800, 400);
	auto* RockBC = Tex(TEXT("RockBC"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_Rocks01_BC.T_Rocks01_BC"), SAMPLERTYPE_Color, -800, 700);
	auto* DirtBC = Tex(TEXT("DirtBC"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_DirtGrassy01_BC.T_DirtGrassy01_BC"), SAMPLERTYPE_Color, -800, 1000);
	auto* GrassN = Tex(TEXT("GrassN"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_GrassPlain01_N.T_GrassPlain01_N"), SAMPLERTYPE_Normal, -800, 1300);
	auto* RockN = Tex(TEXT("RockN"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_Rocks01_N.T_Rocks01_N"), SAMPLERTYPE_Normal, -800, 1600);
	auto* DirtN = Tex(TEXT("DirtN"), TEXT("/Game/TwinmotionMaterials/Materials/Ground/Nature/Textures/T_DirtGrassy01_N.T_DirtGrassy01_N"), SAMPLERTYPE_Normal, -800, 1900);
	for (auto* T : {GrassBC, RockBC, DirtBC, GrassN, RockN, DirtN})
	{
		Conn(UVMul, TEXT(""), T, TEXT("UVs"));
	}

	auto Lerp3 = [&](UMaterialExpression* A, UMaterialExpression* B, UMaterialExpression* Alpha, int32 X, int32 Y) -> UMaterialExpressionLinearInterpolate*
	{
		auto* L = Cast<UMaterialExpressionLinearInterpolate>(Expr(UMaterialExpressionLinearInterpolate::StaticClass(), X, Y));
		Conn(A, TEXT(""), L, TEXT("A"));
		Conn(B, TEXT(""), L, TEXT("B"));
		Conn(Alpha, TEXT(""), L, TEXT("Alpha"));
		return L;
	};
	// BaseColor = lerp(lerp(grass,rock,rockMask), dirt, dirtMask)
	auto* BC1 = Lerp3(GrassBC, RockBC, RockMask, -400, 500);
	auto* BC2 = Lerp3(BC1, DirtBC, DirtMask, -200, 500);
	UMaterialEditingLibrary::ConnectMaterialProperty(BC2, TEXT("RGB"), MP_BaseColor);
	auto* N1 = Lerp3(GrassN, RockN, RockMask, -400, 1400);
	auto* N2 = Lerp3(N1, DirtN, DirtMask, -200, 1400);
	UMaterialEditingLibrary::ConnectMaterialProperty(N2, TEXT("RGB"), MP_Normal);
	auto* R1 = Lerp3(GrassBC, RockBC, RockMask, -400, 2200);
	auto* R2 = Lerp3(R1, DirtBC, DirtMask, -200, 2200);
	UMaterialEditingLibrary::ConnectMaterialProperty(R2, TEXT("R"), MP_Roughness);

	Mat->PostEditChange();
	Pkg->MarkPackageDirty();
	FSavePackageArgs Args;
	UPackage::SavePackage(Pkg, Mat, *FPackageName::LongPackageNameToFilename(PkgPath, FPackageName::GetAssetPackageExtension()), Args);
	return Mat;
}
#endif

void ULandscapeAuthorHelper::ApplyAutoBlendToLandscape(UObject* WorldContextObject, ALandscape* Landscape)
{
#if WITH_EDITOR
	if (!Landscape) { return; }
	if (UMaterial* AutoBlend = BuildAutoBlendLandscapeMaster())
	{
		Landscape->LandscapeMaterial = AutoBlend;
		Landscape->UpdateAllComponentMaterialInstances(true);
		RefreshMaterialInstances(WorldContextObject, AutoBlend);
	}
#endif
}

ALandscape* ULandscapeAuthorHelper::CreatePolygonLandscape(UObject* WorldContextObject, int32 SizeQuads, float Scale, UMaterialInterface* Material)
{
#if WITH_EDITOR
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || SizeQuads <= 0 || Scale <= 0.f)
	{
		return nullptr;
	}

	ALandscape* Landscape = World->SpawnActor<ALandscape>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (!Landscape)
	{
		return nullptr;
	}
	Landscape->LandscapeMaterial = Material;
	Landscape->SetActorScale3D(FVector(Scale));

	// A2 (research): do NOT CreateLayer before Import — with an existing edit layer
	// Import asserts ComponentLayerData != nullptr (LandscapeEdit.cpp:3842). With an
	// EMPTY InImportLayers, Import creates the default concrete edit layer itself.
	// ALandscapeProxy::Import ALWAYS reads both TMaps under the ZERO guid FGuid()
	// (LandscapeEdit.cpp FinalLayerGuid=FGuid()); a non-empty InImportLayers with
	// deprecated guid crashes EditLayer resolve. Key both maps by FGuid(), pass empty view.
	const int32 Quads = FMath::Max(63, (SizeQuads / 63) * 63); // multiple of 63
	const int32 Res = Quads + 1;
	// Height VARIATION (not flat): lowlands stay at 32768 (world Z=0 = ground),
	// a ridge/mountain rises toward one corner so the auto-material height/slope
	// blend yields grass (low) / rock (slope) / dirt (transition) instead of white.
	TArray<uint16> Height;
	Height.Reserve(Res * Res);
	for (int32 Y = 0; Y < Res; ++Y)
	{
		for (int32 X = 0; X < Res; ++X)
		{
			const float FX = (float)X / (Res - 1);
			const float FY = (float)Y / (Res - 1);
			const float DX = FX - 0.78f, DY = FY - 0.78f;
			const float D = FMath::Sqrt(DX * DX + DY * DY);
			float M = FMath::Max(0.f, 1.f - D / 0.40f);
			M = M * M;
			const float Ripple = 0.5f + 0.5f * FMath::Sin(FX * 21.f) * FMath::Sin(FY * 17.f);
			const float H = 32768.f + M * 9000.f + Ripple * 250.f * (1.f - M);
			Height.Add((uint16)FMath::Clamp(H, 0.f, 65535.f));
		}
	}
	TMap<FGuid, TArray<uint16>> HeightData;
	HeightData.Add(FGuid(), MoveTemp(Height));

	// Empty weightmap list is valid; phase C paints catalog textures later.
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> MaterialLayerData;
	MaterialLayerData.Add(FGuid(), TArray<FLandscapeImportLayerInfo>());

	// ComponentSizeQuads = NumSubsections(1) * SubsectionSizeQuads(63).
	Landscape->Import(FGuid::NewGuid(), 0, 0, Quads, Quads, 1, 63,
		HeightData, TEXT(""), MaterialLayerData, ELandscapeImportAlphamapType::Additive,
		TArrayView<const FLandscapeLayer>());

	ULandscapeInfo* Info = Landscape->GetLandscapeInfo();
	if (Info)
	{
		Info->UpdateLayerInfoMap(Landscape);
	}
	// A default painted-grass target layer so the auto-material has a blend slot.
	Landscape->AddTargetLayer(FName(TEXT("Grass")), FLandscapeTargetLayerSettings());

	// C-render: Import creates components but bypasses editor finalize; without
	// material-instance update + registration the landscape renders black.
	// bInInvalidateCombinationMaterials=true: static-switch changes bake into the
	// combination permutation; force-invalidate or the stale combo renders black.
	Landscape->UpdateAllComponentMaterialInstances(true);
	TArray<ULandscapeComponent*> Comps;
	Landscape->GetComponents<ULandscapeComponent>(Comps);
	for (ULandscapeComponent* C : Comps)
	{
		if (C && !C->IsRegistered()) { C->RegisterComponent(); }
	}
	Landscape->PostEditChange();
	// AUTO-BLEND REWRITE: replace the broken pack painted-LayerBlend MI with our
	// custom texture-based height/slope/dirt master (no weightmaps needed). Assign
	// and force-invalidate combination so lowlands render grass, slopes rock.
	if (UMaterial* AutoBlend = BuildAutoBlendLandscapeMaster())
	{
		Landscape->LandscapeMaterial = AutoBlend;
		Landscape->UpdateAllComponentMaterialInstances(true);
		RefreshMaterialInstances(World, AutoBlend);
	}
	else
	{
		RefreshMaterialInstances(World, Material);
	}
	return Landscape;
#else
	return nullptr;
#endif
}

void ULandscapeAuthorHelper::RefreshMaterialInstances(UObject* WorldContextObject, UMaterialInterface* ChangedMaterial)
{
#if WITH_EDITOR
	if (UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(ChangedMaterial))
	{
		// Canonical editor propagation: PostEditChange + UpdateStaticPermutation so
		// stale cached combination shaders / static switches are rebuilt.
		UMaterialEditingLibrary::UpdateMaterialInstance(MIC);
	}
#endif
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	#if WITH_EDITOR
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		It->UpdateAllComponentMaterialInstances(true);
	}
	#endif
	if (ChangedMaterial)
	{
		for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
		{
			UPrimitiveComponent* P = *It;
			if (!P || P->GetWorld() != World) { continue; }
			const int32 Num = P->GetNumMaterials();
			for (int32 i = 0; i < Num; ++i)
			{
				if (P->GetMaterial(i) == ChangedMaterial)
				{
					P->MarkRenderStateDirty();
					break;
				}
			}
		}
	}
}

UTextureRenderTarget2D* ULandscapeAuthorHelper::PaintLandscapeGrass(UObject* WorldContextObject, ALandscape* Landscape)
{
#if WITH_EDITOR
	if (!Landscape) { return nullptr; }
	const FName LayerName(TEXT("Painted_Grass"));

	// Persistent LayerInfo asset so the target layer survives save/reload.
	const FString PkgPath = TEXT("/Game/SangiusTerra/Materials/LayerInfos/LI_Painted_Grass");
	UPackage* Pkg = CreatePackage(*PkgPath);
	ULandscapeLayerInfoObject* LayerInfo = NewObject<ULandscapeLayerInfoObject>(Pkg, ULandscapeLayerInfoObject::StaticClass(), NAME_None, RF_Public | RF_Standalone);
	LayerInfo->SetLayerName(LayerName, false);
	Pkg->MarkPackageDirty();
	FSavePackageArgs SaveArgs;
	UPackage::SavePackage(Pkg, LayerInfo, *FPackageName::LongPackageNameToFilename(PkgPath, FPackageName::GetAssetPackageExtension()), SaveArgs);

	Landscape->AddTargetLayer(LayerName, FLandscapeTargetLayerSettings(LayerInfo));

	// White weightmap = grass everywhere; slope blend still overrides cliffs.
	// The actual Import is done by the caller via Python (the UFUNCTION is not
	// C++-exported): landscape_import_weightmap_from_render_target(RT, name, 0).
	const int32 Res = 2017;
	UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	RT->InitAutoFormat(Res, Res);
	RT->UpdateResource();
	UKismetRenderingLibrary::ClearRenderTarget2D(WorldContextObject, RT, FLinearColor::White);
	return RT;
#else
	return nullptr;
#endif
}

#if WITH_EDITOR
// LOG-48 fix5 (P0-4): unity-blob-safe file-prefixed helpers.
static TSet<FName> AuthorHelperGroundTerrainNames(UMaterialInterface* Material)
{
	TSet<FName> Names;
	if (const UMaterialInstanceConstant* MIC = Cast<UMaterialInstanceConstant>(Material))
	{
		for (const FStaticTerrainLayerWeightParameter& P : MIC->GetEditorOnlyStaticParameters().TerrainLayerWeightParameters)
		{
			Names.Add(P.LayerName);
		}
	}
	return Names;
}

static int32 AuthorHelperGroundDump(ALandscape* Land, const TCHAR* Tag)
{
	int32 Nulls = 0;
	int32 Total = 0;
	TSet<FString> Sigs;
	TArray<ULandscapeComponent*> Comps;
	Land->GetComponents<ULandscapeComponent>(Comps);
	for (const ULandscapeComponent* C : Comps)
	{
		if (!C) { continue; }
		for (const FWeightmapLayerAllocationInfo& A : C->GetWeightmapLayerAllocations())
		{
			++Total;
			if (!A.LayerInfo) { ++Nulls; }
			Sigs.Add(FString::Printf(TEXT("%s@%d/%d"),
				A.LayerInfo ? *A.LayerInfo->GetLayerName().ToString() : TEXT("NULL"),
				(int32)A.WeightmapTextureIndex, (int32)A.WeightmapTextureChannel));
		}
	}
	FString SigStr;
	for (const FString& S : Sigs) { SigStr += S + TEXT(" "); }
	FString TargetStr;
	for (const TPair<FName, FLandscapeTargetLayerSettings>& Pair : Land->GetTargetLayers())
	{
		TargetStr += FString::Printf(TEXT("%s=%s "), *Pair.Key.ToString(),
			Pair.Value.LayerInfoObj ? *Pair.Value.LayerInfoObj->GetLayerName().ToString() : TEXT("NULL"));
	}
	FString TerrainStr;
	for (const FName& N : AuthorHelperGroundTerrainNames(Land->LandscapeMaterial)) { TerrainStr += N.ToString() + TEXT(" "); }
	UE_LOG(LogTemp, Warning, TEXT("POLYGON-GROUND %s: comps=%d allocs=%d nulls=%d sigs=[%s] targets=[%s] terrain=[%s]"),
		Tag, Comps.Num(), Total, Nulls, *SigStr, *TargetStr, *TerrainStr);
	return Nulls;
}

static void AuthorHelperGroundRepair(ALandscape* Land)
{
	ULandscapeInfo* Info = Land->GetLandscapeInfo();
	if (!Info) { return; }
	const TSet<FName> TerrainNames = AuthorHelperGroundTerrainNames(Land->LandscapeMaterial);
	TArray<ULandscapeComponent*> Comps;
	Land->GetComponents<ULandscapeComponent>(Comps);
	int32 Stripped = 0;
	for (ULandscapeComponent* C : Comps)
	{
		if (!C) { continue; }
		C->ForEachLayer([C, &TerrainNames, &Stripped](const FGuid& Guid, FLandscapeLayerComponentData&)
		{
			Stripped += C->GetWeightmapLayerAllocations(Guid).RemoveAllSwap(
				[&TerrainNames](const FWeightmapLayerAllocationInfo& A)
				{ return !A.LayerInfo || !TerrainNames.Contains(A.LayerInfo->GetLayerName()); });
		});
		Stripped += C->GetWeightmapLayerAllocations().RemoveAllSwap(
			[&TerrainNames](const FWeightmapLayerAllocationInfo& A)
			{ return !A.LayerInfo || !TerrainNames.Contains(A.LayerInfo->GetLayerName()); });
	}
	if (TerrainNames.Num() == 0)
	{
		// A simple ground material has no layer blend: leftover target layers would
		// recreate allocations on the next edit-layer flatten, so drop them.
		TArray<FName> TargetNames;
		for (const TPair<FName, FLandscapeTargetLayerSettings>& Pair : Land->GetTargetLayers()) { TargetNames.Add(Pair.Key); }
		for (const FName& N : TargetNames) { Land->RemoveTargetLayer(N, false); }
	}
	Land->UpdateAllComponentMaterialInstances(true);
	for (ULandscapeComponent* C : Comps)
	{
		if (C) { C->MarkRenderStateDirty(); }
	}
	UE_LOG(LogTemp, Warning, TEXT("POLYGON-GROUND: repaired stripped=%d terrainlayers=%d"), Stripped, TerrainNames.Num());
}
#endif

void ULandscapeAuthorHelper::PaintPolygonGround(ALandscape* Landscape)
{
#if WITH_EDITOR
	// LOG-48 fix5 (P0-4, FIX5-DECISIVE): the pack auto-blend renders black through
	// invalid weightmap combinations; the ground carries a simple material with no
	// layer blend. Keep allocations consistent with the material instead of
	// painting a Grass weightmap the simple material never samples.
	if (!Landscape) { return; }
	AuthorHelperGroundDump(Landscape, TEXT("BEFORE-PAINT"));
	AuthorHelperGroundRepair(Landscape);
	AuthorHelperGroundDump(Landscape, TEXT("AFTER-PAINT"));
#else
	(void)Landscape;
#endif
}

bool ULandscapeAuthorHelper::RepairPolygonGroundLayers(ALandscape* Landscape, bool bRepair)
{
#if WITH_EDITOR
	if (!Landscape) { return false; }
	const int32 NullsBefore = AuthorHelperGroundDump(Landscape, TEXT("REPAIR-BEFORE"));
	if (!bRepair) { return NullsBefore == 0; }
	AuthorHelperGroundRepair(Landscape);
	return AuthorHelperGroundDump(Landscape, TEXT("REPAIR-AFTER")) == 0;
#else
	(void)Landscape;
	(void)bRepair;
	return false;
#endif
}