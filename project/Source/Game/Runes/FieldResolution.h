#pragma once

#include "CoreMinimal.h"
#include "SliceGeometry.h"
#include "Materials/MaterialProfile.h"

// FIELD-RES-1: разрешение следует за вариацией поля, не за геометрией.
// Полный охват -> объёмный равномерный депозит (sigma=0, без делений);
// частичный -> деление по границе поля, керф=0 (поле не удаляет массу).
// Чистая математика: без UObject/физики/рендера, как SliceGeometry.
namespace FieldResolution
{
enum class ECoverage : uint8
{
    Full,
    Partial,
    Outside
};

// d=|C_body-P_field|, r_b - радиус описанной сферы тела, R_f - радиус поля.
// FULL: d+r_b<=R_f; OUTSIDE: d-r_b>=R_f; иначе PARTIAL.
GAME_API ECoverage ClassifyCoverage(FVector BodyCenterCm, float BodyRadiusCm,
    FVector FieldCenterCm, float FieldRadiusCm);

// Шаг разрешения границы поля (delta) и порог VFX-tier для мелких частей.
constexpr float BoundaryResolutionCm = 1.f;
constexpr float VfxTierMaxSizeCm = 3.f;
constexpr float SplitEnergyVariationEps = 0.05f;

struct FSplitPlan
{
    bool bSplit = false;
    int32 Planes = 0;      // k = clamp(ceil(s/delta), 1, 4)
    float SagittaCm = 0.f; // s = r_b^2 / (2*R_f)
    FVector PlanePointCm = FVector::ZeroVector;
    FVector PlaneNormal = FVector::UpVector; // от центра поля к центру тела
};

// Граница поля аппроксимируется касательной плоскостью к сфере поля в полюсе,
// обращённом к телу; кривизна в пределах сагитты s разрешается k плоскостями.
// Деление обязательно при пересечении фазового перехода, иначе при dq/q>5%.
GAME_API FSplitPlan PlanBoundarySplit(FVector BodyCenterCm, float BodyRadiusCm,
    FVector FieldCenterCm, float FieldRadiusCm, bool bPhaseCrossing, float DeltaQOverQ);

// Пересекает ли депозит Q (Дж, знак любой) на массе MassKg плато плавления/кипения.
GAME_API bool CrossesPhaseTransition(const FMaterialProfile& Profile, double MassKg, double QJ);

struct FFieldPiece
{
    SliceGeometry::FConvexPoly Poly;
    double VolumeCm3 = 0.0;
    double MassKg = 0.0;
    double QJ = 0.0;      // депозит поля в эту часть
    double EnergyJ = 0.0; // E_i = E_src*m_i/m_src + Q_i
    bool bInField = false;
    bool bVfxTier = false; // наименьший габарит < 3 см: только VFX, не физическое тело
};

struct FFieldSplitLedger
{
    double MSrcKg = 0.0;
    double MPiecesKg = 0.0;
    double QFieldJ = 0.0;
    double QInJ = 0.0;
    double QOutJ = 0.0;
    double KerfCm = 0.0; // поле не удаляет массу: всегда 0
    int32 PieceCount = 0;
};

// Деление тела по границе поля через ClipByPlane с керфом 0.
// Частей <= k+1. Без деления (bSplit=false) - одно целое тело.
GAME_API bool SplitByFieldBoundary(const SliceGeometry::FConvexPoly& BodyPoly,
    const FSplitPlan& Plan, double RhoKgm3, double ESrcJ, double QFieldJ,
    TArray<FFieldPiece>& OutPieces, FFieldSplitLedger& OutLedger);
}