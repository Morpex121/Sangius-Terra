// SM6 compile gate for the ST visual masters. Production Game.log 2026-11-24
// 15.03.41 (recurring through run-20261124-204856): "Failed to compile Material
// for platform PCD3D_SM6, Default Material will be used in game" — TextureSample
// sampler-type mismatches. All 5286 MI_ST inherit M_ST_Master, so one bad pin
// grayed the whole polygon. DECISIVE FIX: the masters are now TEXTURE-FREE pure
// parameter materials, so the sampler mismatch class is impossible. This test
// pins that: live expressions, connected material-result properties, the full
// parameter contract, ZERO texture expressions, zero recompile errors, and a
// real shader map on the active RHI platform (SM6 in this project).
// Unity-build discipline (AGENTS §3): MasterComp prefix, named namespace, no
// file-scope `using namespace`, qualified enums.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR

#include "MaterialVisualAuthor.h"
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "RHIShaderPlatform.h"
#include "RenderingThread.h"
#include "UObject/UObjectGlobals.h"

namespace MasterComp
{
    static UMaterial* MasterCompLoad(const TCHAR* ObjectPath)
    {
        return Cast<UMaterial>(StaticLoadObject(UMaterial::StaticClass(), nullptr,
            ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn));
    }

    // Texture-free guarantee: a master with ANY texture expression can carry a
    // sampler-type mismatch and fail PCD3D_SM6. The decisive fix removes them all,
    // so assert none remain (this replaces the old sampler-parity check).
    static bool MasterCompIsTextureFree(UMaterial* Master, FString& OutBad)
    {
        for (const TObjectPtr<UMaterialExpression>& Expr : Master->GetExpressions())
        {
            if (const UMaterialExpressionTextureBase* TexExpr = Cast<UMaterialExpressionTextureBase>(Expr.Get()))
            {
                OutBad = FString::Printf(TEXT("texture expression present: %s"), *TexExpr->GetName());
                return false;
            }
        }
        return true;
    }

    static bool MasterCompPropertyConnected(UMaterial* Master, EMaterialProperty Property)
    {
        const FExpressionInput* Input = Master->GetExpressionInputForProperty(Property);
        return Input && Input->Expression != nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMasterMaterialCompilesTest, "Game.Data.MasterMaterialCompiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMasterMaterialCompilesTest::RunTest(const FString& Parameters)
{
    // AuthorMasters is idempotent AND repairs a saved master that is not texture-free
    // (the old texture-bearing masters failed PCD3D_SM6 and are rebuilt + resaved).
    TestTrue(TEXT("AuthorMasters succeeds (rebuilds invalid masters)"),
        UMaterialVisualAuthor::AuthorMasters());

    UMaterial* Opaque = MasterComp::MasterCompLoad(
        TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Master.M_ST_Master"));
    UMaterial* Glass = MasterComp::MasterCompLoad(
        TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Glass.M_ST_Glass"));
    TestNotNull(TEXT("M_ST_Master exists"), Opaque);
    TestNotNull(TEXT("M_ST_Glass exists"), Glass);
    if (!Opaque || !Glass)
    {
        return false;
    }

    TestTrue(TEXT("M_ST_Master has expressions"), Opaque->GetExpressions().Num() > 0);
    TestTrue(TEXT("M_ST_Glass has expressions"), Glass->GetExpressions().Num() > 0);

    // Material result node wiring: every driven property has a live source.
    // Normal/AO are intentionally unconnected (engine defaults) on the texture-free
    // master, so they are not asserted here.
    for (const EMaterialProperty Property : { MP_BaseColor, MP_Metallic,
        MP_Roughness, MP_EmissiveColor })
    {
        TestTrue(FString::Printf(TEXT("M_ST_Master property %d connected"), static_cast<int32>(Property)),
            MasterComp::MasterCompPropertyConnected(Opaque, Property));
    }
    for (const EMaterialProperty Property : { MP_BaseColor, MP_Opacity, MP_Metallic,
        MP_Roughness, MP_EmissiveColor })
    {
        TestTrue(FString::Printf(TEXT("M_ST_Glass property %d connected"), static_cast<int32>(Property)),
            MasterComp::MasterCompPropertyConnected(Glass, Property));
    }

    // Parameter contract present (Tint mandatory; glass adds Opacity).
    {
        TArray<FName> OpaqueScalars, OpaqueVectors, GlassScalars, GlassVectors;
        UMaterialEditingLibrary::GetScalarParameterNames(Opaque, OpaqueScalars);
        UMaterialEditingLibrary::GetVectorParameterNames(Opaque, OpaqueVectors);
        UMaterialEditingLibrary::GetScalarParameterNames(Glass, GlassScalars);
        UMaterialEditingLibrary::GetVectorParameterNames(Glass, GlassVectors);
        TestTrue(TEXT("M_ST_Master exposes Tint"), OpaqueVectors.Contains(FName(TEXT("Tint"))));
        TestTrue(TEXT("M_ST_Master exposes EmissiveColor"), OpaqueVectors.Contains(FName(TEXT("EmissiveColor"))));
        for (const TCHAR* Scalar : { TEXT("Metallic"), TEXT("Roughness"), TEXT("EmissiveStrength") })
        {
            TestTrue(FString::Printf(TEXT("M_ST_Master exposes %s"), Scalar),
                OpaqueScalars.Contains(FName(Scalar)));
        }
        TestTrue(TEXT("M_ST_Glass exposes Opacity"), GlassScalars.Contains(FName(TEXT("Opacity"))));
        TestTrue(TEXT("M_ST_Glass exposes Tint"), GlassVectors.Contains(FName(TEXT("Tint"))));
    }

    // The SM6 regression itself: masters must be texture-free (no sampler nodes).
    FString OpaqueBad, GlassBad;
    const bool bOpaqueTextureFree = MasterComp::MasterCompIsTextureFree(Opaque, OpaqueBad);
    const bool bGlassTextureFree = MasterComp::MasterCompIsTextureFree(Glass, GlassBad);
    TestTrue(FString::Printf(TEXT("M_ST_Master texture-free (SM6 gate): %s"),
        bOpaqueTextureFree ? TEXT("ok") : *OpaqueBad), bOpaqueTextureFree);
    TestTrue(FString::Printf(TEXT("M_ST_Glass texture-free (SM6 gate): %s"),
        bGlassTextureFree ? TEXT("ok") : *GlassBad), bGlassTextureFree);

    // Synchronous translation errors — the class that killed PCD3D_SM6.
    const TArray<FString> OpaqueErrors = UMaterialEditingLibrary::RecompileMaterial(Opaque);
    const TArray<FString> GlassErrors = UMaterialEditingLibrary::RecompileMaterial(Glass);
    TestEqual(TEXT("M_ST_Master recompile has 0 errors"), OpaqueErrors.Num(), 0);
    TestEqual(TEXT("M_ST_Glass recompile has 0 errors"), GlassErrors.Num(), 0);
    if (OpaqueErrors.Num() > 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("MasterComp: M_ST_Master compile error: %s"), *OpaqueErrors[0]);
    }
    if (GlassErrors.Num() > 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("MasterComp: M_ST_Glass compile error: %s"), *GlassErrors[0]);
    }

    // Bounded wait for the async shader maps (simple graph, DDC-warm: seconds),
    // then prove a shader map exists on the active RHI platform — a material
    // that failed platform compile has none and renders Default Material.
    // Shader-map readiness needs a real RHI; in nullrhi automation shaders never
    // compile, so only assert it when rendering is available. The 0-translation-error
    // check above is the real compile gate and passes in headless.
    if (FApp::CanEverRender())
    {
        const double Deadline = FPlatformTime::Seconds() + 60.0;
        while ((Opaque->IsCompiling() || Glass->IsCompiling()) && FPlatformTime::Seconds() < Deadline)
        {
            FlushRenderingCommands();
            FPlatformProcess::Sleep(0.1f);
        }
        TestFalse(TEXT("M_ST_Master shader map ready on active RHI platform (no compile error)"),
            Opaque->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform));
        TestFalse(TEXT("M_ST_Glass shader map ready on active RHI platform (no compile error)"),
            Glass->IsCompilingOrHadCompileError(GMaxRHIShaderPlatform));
    }
    return true;
}

#endif // WITH_EDITOR
