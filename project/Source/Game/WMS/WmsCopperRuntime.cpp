#include "WMS/WmsCopperRuntime.h"
#include "TimerManager.h"
#include "WMS/WmsDryPlan.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Chaos/Framework/PhysicsSolverBase.h"
#include "PBDRigidsSolver.h"
#include "WMS/WmsCopperBridge.h"
#include "WMS/ActivationRead.h"
#include "Async/Async.h"
#include "WMS/wms_envelope.h"
#include "WMS/wms_json.h"

#include "Engine/World.h"
#include "Physics/EMNetworkSubsystem.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/SliceRouter.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/SliceGeometry.h"
#include "Runes/SliceField.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Levels/ZoneBodyPersistence.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

DEFINE_LOG_CATEGORY_STATIC(LogWmsCopper, Log, All);

namespace
{
const TCHAR* kCopperRootId = TEXT("TT5_Copper");
const int32 kMaxPendingRequests = 16;

TAutoConsoleVariable<int32> CVarWmsCopperRuntime(
    TEXT("ST.Wms.CopperRuntime"), 0,
    TEXT("WMS-01C scoped copper runtime opt-in (0=legacy AM-02 default, 1=WMS-owned copper zone)."),
    ECVF_Default);
TAutoConsoleVariable<FString> CVarWmsCopperRoot(
    TEXT("ST.Wms.CopperRoot"), TEXT(""),
    TEXT("WMS-01C scoped copper storage root (default Saved/WmsCopper)."),
    ECVF_Default);
TAutoConsoleVariable<FString> CVarWmsCopperWorld(
    TEXT("ST.Wms.CopperWorld"), TEXT("L_TerraLab"),
    TEXT("WMS-01C storage world_id."),
    ECVF_Default);

bool IsCopperId(const FString& Id)
{
    return Id == kCopperRootId || Id.StartsWith(FString(kCopperRootId) + TEXT("."));
}

FString RoleToString(EZoneBodyRole R)
{
    switch (R)
    {
    case EZoneBodyRole::Source: return TEXT("Source");
    case EZoneBodyRole::Side: return TEXT("Side");
    case EZoneBodyRole::Chip: return TEXT("Chip");
    case EZoneBodyRole::Dust: return TEXT("Dust");
    case EZoneBodyRole::Tombstone: return TEXT("Tombstone");
    default: return TEXT("Source");
    }
}
EZoneBodyRole StringToRole(const std::string& S)
{
    if (S == "Source") return EZoneBodyRole::Source;
    if (S == "Side") return EZoneBodyRole::Side;
    if (S == "Chip") return EZoneBodyRole::Chip;
    if (S == "Dust") return EZoneBodyRole::Dust;
    return EZoneBodyRole::Tombstone;
}
bool IsFiniteVec(const FVector& V) { return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z); }
bool IsFiniteQuat(const FQuat& Q) { return FMath::IsFinite(Q.X) && FMath::IsFinite(Q.Y) && FMath::IsFinite(Q.Z) && FMath::IsFinite(Q.W); }

void AppendFString(FString& Out, const FString& S)
{
    Out += S;
    Out += TEXT("|");
}
void AppendFloatBits(FString& Out, float V)
{
    uint32 Bits = 0; FMemory::Memcpy(&Bits, &V, sizeof(Bits));
    Out += FString::Printf(TEXT("%08x|"), Bits);
}
void AppendDoubleBits(FString& Out, double V)
{
    uint64 Bits = 0; FMemory::Memcpy(&Bits, &V, sizeof(Bits));
    Out += FString::Printf(TEXT("%016llx|"), (unsigned long long)Bits);
}
void AppendVecBits(FString& Out, const FVector& V)
{
    AppendDoubleBits(Out, V.X); AppendDoubleBits(Out, V.Y); AppendDoubleBits(Out, V.Z);
}
void AppendQuatBits(FString& Out, const FQuat& Q)
{
    AppendDoubleBits(Out, Q.X); AppendDoubleBits(Out, Q.Y); AppendDoubleBits(Out, Q.Z); AppendDoubleBits(Out, Q.W);
}

FString BuildSnapshotFingerprint(const TArray<FWmsCopperBody>& Bodies)
{
    FString Out; Out.Reserve(8192);
    for (const FWmsCopperBody& B : Bodies)
    {
        AppendFString(Out, B.BodyId); AppendFString(Out, B.ParentId);
        Out += FString::Printf(TEXT("%d|"), B.CutOrdinal);
        AppendFString(Out, B.Role); AppendFString(Out, B.MaterialId);
        AppendVecBits(Out, B.WorldXf.GetLocation()); AppendQuatBits(Out, B.WorldXf.GetRotation().GetNormalized());
        AppendVecBits(Out, B.WorldXf.GetScale3D());
        AppendVecBits(Out, B.LinearVelocityCmS); AppendVecBits(Out, B.AngularVelocityRadS);
        AppendDoubleBits(Out, B.MassKg); AppendDoubleBits(Out, B.InternalEnergyJ);
        AppendFloatBits(Out, B.SolidFraction); AppendFloatBits(Out, B.StoredCharge); AppendFloatBits(Out, B.Humidity);
        AppendFloatBits(Out, B.TemperatureK); AppendFloatBits(Out, B.SurfaceTemperatureK); AppendFloatBits(Out, B.CoreTemperatureK);
        AppendFloatBits(Out, B.OxidationLevel); AppendFloatBits(Out, B.MagnetizationLevel); AppendFloatBits(Out, B.ElectricalConductivity);
        Out += FString::Printf(TEXT("%d|%d|"), B.bIsBurning ? 1 : 0, B.bThermalNodesInitialized ? 1 : 0);
        AppendFloatBits(Out, B.RemainingFuelSeconds); AppendFloatBits(Out, B.FuelTotalSeconds); AppendFloatBits(Out, B.AmbientK);
        Out += FString::Printf(TEXT("%d|%d|"), B.bThermalTarget ? 1 : 0, B.bCatalogBody ? 1 : 0);
        TArray<FName> Keys; B.MagicInjectionJBySource.GetKeys(Keys);
        Keys.Sort([](const FName& A, const FName& BName) { return A.ToString() < BName.ToString(); });
        for (const FName& K : Keys)
        {
            AppendFString(Out, K.ToString()); AppendFloatBits(Out, B.MagicInjectionJBySource.FindChecked(K));
        }
        Out += FString::Printf(TEXT("parts=%d;fields=%d|"), B.Parts.Num(), B.Fields.Num());
        for (const FWmsCopperPart& P : B.Parts)
        {
            AppendFString(Out, P.MaterialId.ToString()); AppendDoubleBits(Out, P.FillFraction);
            for (const FVector& V : P.V) AppendVecBits(Out, V);
            for (int32 Ix : P.I) Out += FString::Printf(TEXT("%d,"), Ix);
            for (uint8 S : P.TriSlot) Out += FString::Printf(TEXT("%u,"), S);
            Out += TEXT(";");
        }
        for (const FWmsCopperField& F : B.Fields)
        {
            AppendFString(Out, F.Family.ToString()); AppendVecBits(Out, F.Axis); AppendVecBits(Out, F.Origin);
            AppendFloatBits(Out, F.SkinCm); AppendFloatBits(Out, F.ScaleCm); Out += FString::Printf(TEXT("%d;"), F.Seed);
            for (const FWmsCopperFieldEntry& E : F.Entries)
            {
                AppendFString(Out, E.CatalogId.ToString()); AppendFloatBits(Out, E.Fraction);
                AppendFloatBits(Out, E.Rho); AppendFloatBits(Out, E.Cp); AppendFloatBits(Out, E.L);
            }
        }
    }
    return FString::Printf(TEXT("%s:%08x"), *Out, GetTypeHash(Out));
}

bool ValidateSnapshotBody(const FWmsCopperBody& B, FString& Err,const wms::FrameFamily& Family=wms::FrameFamily::Copper)
{
    const FString RootName=UTF8_TO_TCHAR(wms::SchemaFor(Family).root);
    if (B.BodyId!=RootName && !B.BodyId.StartsWith(RootName+TEXT(".")))
    { Err=TEXT("invalid snapshot body id"); return false; }
    if (B.Role==TEXT("Chip") && (B.Parts.Num()!=1 || B.Fields.Num()!=1 || B.Parts[0].FillFraction!=1.f))
    { Err=TEXT("UNSUPPORTED_CHIP_GEOMETRY"); return false; }
    if (!FMath::IsFinite(B.MassKg) || B.MassKg < 0.0 || !FMath::IsFinite(B.InternalEnergyJ) || B.InternalEnergyJ < 0.0) { Err = TEXT("nonfinite/negative mass or energy"); return false; }
    if (!FMath::IsFinite(B.SolidFraction) || B.SolidFraction < 0.f || B.SolidFraction > 1.f) { Err = TEXT("invalid solid fraction"); return false; }
    if (!FMath::IsFinite(B.Humidity) || B.Humidity < 0.f || B.Humidity > 1.f) { Err = TEXT("invalid humidity"); return false; }
    if (!IsFiniteVec(B.WorldXf.GetLocation()) || !IsFiniteQuat(B.WorldXf.GetRotation()) || !IsFiniteVec(B.LinearVelocityCmS) || !IsFiniteVec(B.AngularVelocityRadS)) { Err = TEXT("nonfinite transform/velocity"); return false; }
    if (!(B.WorldXf.GetScale3D().X > 0.0 && B.WorldXf.GetScale3D().Y > 0.0 && B.WorldXf.GetScale3D().Z > 0.0)) { Err = TEXT("nonpositive transform scale"); return false; }
    if (!FMath::IsFinite(B.StoredCharge) || !FMath::IsFinite(B.TemperatureK) || B.TemperatureK < 0.f || !FMath::IsFinite(B.SurfaceTemperatureK) || B.SurfaceTemperatureK < 0.f || !FMath::IsFinite(B.CoreTemperatureK) || B.CoreTemperatureK < 0.f) { Err = TEXT("nonfinite temperature/charge"); return false; }
    if (!FMath::IsFinite(B.OxidationLevel) || B.OxidationLevel < 0.f || !FMath::IsFinite(B.MagnetizationLevel) || !FMath::IsFinite(B.ElectricalConductivity) || B.ElectricalConductivity < 0.f) { Err = TEXT("invalid material scalars"); return false; }
    if (!FMath::IsFinite(B.RemainingFuelSeconds) || B.RemainingFuelSeconds < 0.f || !FMath::IsFinite(B.FuelTotalSeconds) || B.FuelTotalSeconds < 0.f || !FMath::IsFinite(B.AmbientK) || B.AmbientK < 0.f) { Err = TEXT("invalid fuel/ambient"); return false; }
    for (const auto& KV : B.MagicInjectionJBySource) { if (!FMath::IsFinite(KV.Value)) { Err = TEXT("nonfinite magic injection"); return false; } }
    const bool bLive = (B.Role == TEXT("Source") || B.Role == TEXT("Side") || B.Role == TEXT("Chip"));
    if (bLive)
    {
        if (B.Parts.Num() == 0 || B.Parts.Num() != B.Fields.Num()) { Err = TEXT("live body missing/mismatched parts/fields"); return false; }
        for (int32 i = 0; i < B.Parts.Num(); ++i)
        {
            const FWmsCopperPart& P = B.Parts[i];
            const FWmsCopperField& F = B.Fields[i];
            if (P.MaterialId.IsNone() || !(P.FillFraction > 0.0 && P.FillFraction <= 1.0) || P.V.Num() < 4 || P.I.Num() < 12 || (P.I.Num() % 3) != 0) { Err = TEXT("invalid part geometry"); return false; }
            for (const FVector& V : P.V) if (!IsFiniteVec(V)) { Err = TEXT("nonfinite vertex"); return false; }
            for (int32 Ix : P.I) if (!P.V.IsValidIndex(Ix)) { Err = TEXT("invalid index"); return false; }
            if (F.Family.IsNone() || F.Entries.Num() < 1 || F.Entries.Num() > 4) { Err = TEXT("invalid field"); return false; }
            if (!IsFiniteVec(F.Axis) || !IsFiniteVec(F.Origin) || !FMath::IsFinite(F.SkinCm) || !FMath::IsFinite(F.ScaleCm) || F.ScaleCm <= 0.f) { Err = TEXT("invalid field vec/scale"); return false; }
            for (const auto& E : F.Entries) if (E.CatalogId.IsNone() || !FMath::IsFinite(E.Fraction) || E.Fraction < 0.f || E.Fraction > 1.f || !FMath::IsFinite(E.Rho) || E.Rho <= 0.f || !FMath::IsFinite(E.Cp) || E.Cp < 0.f || !FMath::IsFinite(E.L) || E.L < 0.f) { Err = TEXT("invalid field entry"); return false; }
        }
    }
    else
    {
        if (B.Parts.Num() != 0 || B.Fields.Num() != 0) { Err = TEXT("dead body has geometry"); return false; }
    }
    return true;
}

void SetPresenceValue(wms::JValue& Obj, const char* Key, double Value)
{
    wms::JValue P = wms::JValue::MakeObject();
    P.Set("status", wms::JValue::MakeString("VALUE"));
    P.Set("value", wms::JValue::MakeDouble(Value));
    Obj.Set(Key, std::move(P));
}
void SetPresenceMapValue(wms::JValue& Obj, const char* Key, const TMap<FName, float>& Map)
{
    wms::JValue P = wms::JValue::MakeObject();
    P.Set("status", wms::JValue::MakeString("VALUE"));
    wms::JValue M = wms::JValue::MakeObject();
    for (const auto& KV : Map) M.Set(TCHAR_TO_UTF8(*KV.Key.ToString()), wms::JValue::MakeDouble(static_cast<double>(KV.Value)));
    P.Set("value", std::move(M));
    Obj.Set(Key, std::move(P));
}
void SetPresenceStatus(wms::JValue& Obj, const char* Key, const char* Status, const char* Reason)
{
    wms::JValue P = wms::JValue::MakeObject();
    P.Set("status", wms::JValue::MakeString(Status));
    P.Set("reason_code", wms::JValue::MakeString(Reason));
    Obj.Set(Key, std::move(P));
}
wms::JValue VecJson(const FVector& V)
{
    wms::JValue A = wms::JValue::MakeArray();
    A.arr.push_back(wms::JValue::MakeDouble(V.X));
    A.arr.push_back(wms::JValue::MakeDouble(V.Y));
    A.arr.push_back(wms::JValue::MakeDouble(V.Z));
    return A;
}

wms::JValue BodyToJson(const FWmsCopperBody& B)
{
    wms::JValue O = wms::JValue::MakeObject();
    O.Set("body_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*B.BodyId)));
    if (B.ParentId.IsEmpty()) O.Set("parent_id", wms::JValue::MakeNull());
    else O.Set("parent_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*B.ParentId)));
    O.Set("cut_ordinal", wms::JValue::MakeInt(B.CutOrdinal));
    O.Set("role", wms::JValue::MakeString(TCHAR_TO_UTF8(*B.Role)));
    O.Set("material_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*B.MaterialId)));
    wms::JValue T = wms::JValue::MakeObject();
    T.Set("location_cm", VecJson(B.WorldXf.GetLocation()));
    wms::JValue Q = wms::JValue::MakeArray();
    const FQuat Quat = B.WorldXf.GetRotation();
    Q.arr.push_back(wms::JValue::MakeDouble(Quat.X)); Q.arr.push_back(wms::JValue::MakeDouble(Quat.Y));
    Q.arr.push_back(wms::JValue::MakeDouble(Quat.Z)); Q.arr.push_back(wms::JValue::MakeDouble(Quat.W));
    T.Set("rotation_quat", std::move(Q));
    T.Set("scale", VecJson(B.WorldXf.GetScale3D()));
    O.Set("transform", std::move(T));
    O.Set("linear_velocity_cm_s", VecJson(B.LinearVelocityCmS));
    O.Set("angular_velocity_rad_s", VecJson(B.AngularVelocityRadS));
    O.Set("mass_kg", wms::JValue::MakeDouble(B.MassKg));
    O.Set("internal_energy_j", wms::JValue::MakeDouble(B.InternalEnergyJ));
    O.Set("solid_fraction", wms::JValue::MakeDouble(B.SolidFraction));
    wms::JValue St = wms::JValue::MakeObject();
    St.Set("stored_charge", wms::JValue::MakeDouble(B.StoredCharge));
    const bool bLive = (B.Role == TEXT("Source") || B.Role == TEXT("Side") || B.Role == TEXT("Chip"));
    if (bLive)
    {
        SetPresenceValue(St, "humidity", B.Humidity);
        SetPresenceMapValue(St, "magic_injection_j_by_source", B.MagicInjectionJBySource);
        SetPresenceStatus(St, "em_fields", "UNSUPPORTED", "NO_PER_BODY_EM_FIELD_STATE_IN_CURRENT_PROVIDER");
    }
    else
    {
        SetPresenceStatus(St, "humidity", "NOT_APPLICABLE", "TOMBSTONE_OR_DUST_NO_LIVE_BODY");
        SetPresenceStatus(St, "magic_injection_j_by_source", "NOT_APPLICABLE", "TOMBSTONE_OR_DUST_NO_LIVE_BODY");
        SetPresenceStatus(St, "em_fields", "NOT_APPLICABLE", "TOMBSTONE_OR_DUST_NO_LIVE_BODY");
    }
    St.Set("temperature_k", wms::JValue::MakeDouble(B.TemperatureK));
    St.Set("surface_temperature_k", wms::JValue::MakeDouble(B.SurfaceTemperatureK));
    St.Set("core_temperature_k", wms::JValue::MakeDouble(B.CoreTemperatureK));
    O.Set("state", std::move(St));
    O.Set("oxidation_level", wms::JValue::MakeDouble(B.OxidationLevel));
    O.Set("magnetization_level", wms::JValue::MakeDouble(B.MagnetizationLevel));
    O.Set("electrical_conductivity", wms::JValue::MakeDouble(B.ElectricalConductivity));
    O.Set("is_burning", wms::JValue::MakeBool(B.bIsBurning));
    O.Set("remaining_fuel_seconds", wms::JValue::MakeDouble(B.RemainingFuelSeconds));
    O.Set("fuel_total_seconds", wms::JValue::MakeDouble(B.FuelTotalSeconds));
    O.Set("thermal_nodes_initialized", wms::JValue::MakeBool(B.bThermalNodesInitialized));
    O.Set("ambient_k", wms::JValue::MakeDouble(B.AmbientK));
    O.Set("thermal_target", wms::JValue::MakeBool(B.bThermalTarget));
    O.Set("catalog_body", wms::JValue::MakeBool(B.bCatalogBody));
    wms::JValue Parts = wms::JValue::MakeArray();
    for (const FWmsCopperPart& P : B.Parts)
    {
        wms::JValue PO = wms::JValue::MakeObject();
        PO.Set("material_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*P.MaterialId.ToString())));
        PO.Set("fill_fraction", wms::JValue::MakeDouble(P.FillFraction));
        wms::JValue Vs = wms::JValue::MakeArray();
        for (const FVector& V : P.V) Vs.arr.push_back(VecJson(V));
        PO.Set("vertices", std::move(Vs));
        wms::JValue Is = wms::JValue::MakeArray();
        for (int32 Ix : P.I) Is.arr.push_back(wms::JValue::MakeInt(Ix));
        PO.Set("indices", std::move(Is));
        wms::JValue Ts = wms::JValue::MakeArray();
        for (uint8 S : P.TriSlot) Ts.arr.push_back(wms::JValue::MakeInt(S));
        PO.Set("tri_slot", std::move(Ts));
        Parts.arr.push_back(std::move(PO));
    }
    O.Set("parts", std::move(Parts));
    wms::JValue Fields = wms::JValue::MakeArray();
    for (const FWmsCopperField& F : B.Fields)
    {
        wms::JValue FO = wms::JValue::MakeObject();
        FO.Set("family", wms::JValue::MakeString(TCHAR_TO_UTF8(*F.Family.ToString())));
        FO.Set("axis", VecJson(F.Axis));
        FO.Set("origin", VecJson(F.Origin));
        FO.Set("skin_cm", wms::JValue::MakeDouble(F.SkinCm));
        FO.Set("seed", wms::JValue::MakeInt(F.Seed));
        FO.Set("scale_cm", wms::JValue::MakeDouble(F.ScaleCm));
        wms::JValue Es = wms::JValue::MakeArray();
        for (const auto& E : F.Entries)
        {
            wms::JValue EO = wms::JValue::MakeObject();
            EO.Set("catalog_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*E.CatalogId.ToString())));
            EO.Set("fraction", wms::JValue::MakeDouble(E.Fraction));
            EO.Set("rho", wms::JValue::MakeDouble(E.Rho));
            EO.Set("cp", wms::JValue::MakeDouble(E.Cp));
            EO.Set("l", wms::JValue::MakeDouble(E.L));
            Es.arr.push_back(std::move(EO));
        }
        FO.Set("entries", std::move(Es));
        Fields.arr.push_back(std::move(FO));
    }
    O.Set("fields", std::move(Fields));
    return O;
}

bool BuildEnvelopeRaw(const TArray<FWmsCopperBody>& Bodies, const FString& WorldId, const FString& ZoneId,
                      int64 Epoch, const FString& TxId, const FString& Kind, int64 BaseRev, int64 Rev, int64 Fence,
                      std::string& OutRaw, std::string& OutError,const wms::FrameFamily& Family=wms::FrameFamily::Copper)
{
    wms::JValue Doc = wms::JValue::MakeObject();
    Doc.Set("envelope_version", wms::JValue::MakeString("1.1"));
    const auto Schema=wms::SchemaFor(Family);
    Doc.Set("identity_namespace", wms::JValue::MakeString(Schema.identity));
    Doc.Set("world_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*WorldId)));
    Doc.Set("zone_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*ZoneId)));
    Doc.Set("epoch", wms::JValue::MakeInt(Epoch));
    wms::JValue Tx = wms::JValue::MakeObject();
    Tx.Set("transaction_id", wms::JValue::MakeString(TCHAR_TO_UTF8(*TxId)));
    Tx.Set("kind", wms::JValue::MakeString(TCHAR_TO_UTF8(*Kind)));
    Tx.Set("base_revision", wms::JValue::MakeInt(BaseRev));
    Tx.Set("revision", wms::JValue::MakeInt(Rev));
    Tx.Set("snapshot_fence", wms::JValue::MakeInt(Fence));
    Doc.Set("transaction", std::move(Tx));
    wms::JValue Prov = wms::JValue::MakeObject();
    Prov.Set("provider_type", wms::JValue::MakeString(Schema.provider));
    Prov.Set("provider_version", wms::JValue::MakeString("1.1"));
    Doc.Set("provider", std::move(Prov));
    wms::JValue Gen = wms::JValue::MakeObject();
    if (const auto* Plan=WmsDry::Find(TCHAR_TO_UTF8(*WorldId)); Family==wms::FrameFamily::Copper && Plan)
        Gen=WmsDry::Generator(*Plan);
    else {
    Gen.Set("applicability", wms::JValue::MakeString("NOT_APPLICABLE"));
    Gen.Set("reason_code", wms::JValue::MakeString(Family==wms::FrameFamily::Copper?"COPPER_RUNTIME_STATE_AUTHORITATIVE":"ZONE_RUNTIME_STATE_AUTHORITATIVE"));
    }
    Doc.Set("generator", std::move(Gen));
    wms::JValue Payload = wms::JValue::MakeObject();
    Payload.Set("payload_schema_version", wms::JValue::MakeString("1.1"));
    Payload.Set("root_body_id", wms::JValue::MakeString(Schema.root));
    wms::JValue BodyArr = wms::JValue::MakeArray();
    for (const FWmsCopperBody& B : Bodies) BodyArr.arr.push_back(BodyToJson(B));
    Payload.Set("bodies", std::move(BodyArr));
    Doc.Set("payload", std::move(Payload));
    wms::JValue Integ = wms::JValue::MakeObject();
    Integ.Set("checksum_algorithm", wms::JValue::MakeString("SHA-256"));
    Integ.Set("canonicalization", wms::JValue::MakeString("WMS-CANONICAL-JSON-1.1"));
    Integ.Set("checksum_boundary", wms::JValue::MakeString("envelope_without_integrity"));
    Integ.Set("checksum", wms::JValue::MakeString(wms::EffectiveChecksum(Doc)));
    Doc.Set("integrity", std::move(Integ));
    OutRaw = wms::CanonicalJson(Doc);
    wms::ParsedEnvelope Env; wms::ValidationResult VR;
    wms::EnvelopeValidationContext Ctx;
    Ctx.expected_world_id = TCHAR_TO_UTF8(*WorldId);
    Ctx.expected_zone_id = TCHAR_TO_UTF8(*ZoneId);
    Ctx.expected_namespace = Schema.identity;
    Ctx.family=Family;
    if (!wms::ParseAndValidateEnvelope(OutRaw, Env, VR, Ctx)) {
        OutError = std::string("envelope validation failed: ") + VR.code + " " + VR.detail;
        return false;
    }
    OutRaw = Env.canonical_complete;
    return true;
}

bool GetStr(const wms::JValue& O, const char* K, std::string& Out)
{
    const wms::JValue* V = O.Find(K); if (!V || V->type != wms::JValue::Type::String) return false;
    Out = V->str; return true;
}
bool WmsGetNum(const wms::JValue& O, const char* K, double& Out)
{
    const wms::JValue* V = O.Find(K); if (!V || V->type != wms::JValue::Type::Number) return false;
    Out = V->number_is_int ? static_cast<double>(V->number_int) : V->number_double; return true;
}
bool GetBool(const wms::JValue& O, const char* K, bool& Out)
{
    const wms::JValue* V = O.Find(K); if (!V || V->type != wms::JValue::Type::Bool) return false;
    Out = V->boolean; return true;
}
bool GetVec(const wms::JValue& O, const char* K, FVector& Out)
{
    const wms::JValue* V = O.Find(K); if (!V || V->type != wms::JValue::Type::Array || V->arr.size() != 3) return false;
    double X, Y, Z;
    auto N = [](const wms::JValue& J, double& D) { if (J.type != wms::JValue::Type::Number) return false; D = J.number_is_int ? static_cast<double>(J.number_int) : J.number_double; return true; };
    if (!N(V->arr[0], X) || !N(V->arr[1], Y) || !N(V->arr[2], Z)) return false;
    Out = FVector(X, Y, Z); return true;
}
bool DecodeBodies(const wms::JValue& Doc, TArray<FWmsCopperBody>& Out, std::string& Err)
{
    Out.Reset();
    const wms::JValue* Payload = Doc.Find("payload"); if (!Payload) { Err = "payload missing"; return false; }
    const wms::JValue* Bodies = Payload->Find("bodies"); if (!Bodies || Bodies->type != wms::JValue::Type::Array) { Err = "bodies missing"; return false; }
    for (const wms::JValue& BJ : Bodies->arr)
    {
        FWmsCopperBody B;
        std::string S; double D = 0; bool Bl = false;
        if (!GetStr(BJ, "body_id", S)) { Err = "body_id"; return false; } B.BodyId = UTF8_TO_TCHAR(S.c_str());
        const wms::JValue* PJ = BJ.Find("parent_id");
        if (!PJ) { Err = "parent_id"; return false; }
        if (PJ->type == wms::JValue::Type::String) B.ParentId = UTF8_TO_TCHAR(PJ->str.c_str());
        if (!WmsGetNum(BJ, "cut_ordinal", D)) { Err = "cut_ordinal"; return false; } B.CutOrdinal = static_cast<int32>(D);
        if (!GetStr(BJ, "role", S)) { Err = "role"; return false; } B.Role = UTF8_TO_TCHAR(S.c_str());
        if (!GetStr(BJ, "material_id", S)) { Err = "material_id"; return false; } B.MaterialId = UTF8_TO_TCHAR(S.c_str());
        const wms::JValue* TJ = BJ.Find("transform"); if (!TJ) { Err = "transform"; return false; }
        FVector Loc; if (!GetVec(*TJ, "location_cm", Loc)) { Err = "location"; return false; }
        const wms::JValue* QJ = TJ->Find("rotation_quat"); if (!QJ || QJ->arr.size() != 4) { Err = "quat"; return false; }
        auto N = [](const wms::JValue& J, double& O) { if (J.type != wms::JValue::Type::Number) return false; O = J.number_is_int ? static_cast<double>(J.number_int) : J.number_double; return true; };
        double QX, QY, QZ, QW; if (!N(QJ->arr[0], QX) || !N(QJ->arr[1], QY) || !N(QJ->arr[2], QZ) || !N(QJ->arr[3], QW)) { Err = "quat num"; return false; }
        FVector Scale; if (!GetVec(*TJ, "scale", Scale)) { Err = "scale"; return false; }
        B.WorldXf = FTransform(FQuat(QX, QY, QZ, QW), Loc, Scale);
        if (!GetVec(BJ, "linear_velocity_cm_s", B.LinearVelocityCmS)) { Err = "linear_velocity"; return false; }
        if (!GetVec(BJ, "angular_velocity_rad_s", B.AngularVelocityRadS)) { Err = "angular_velocity"; return false; }
        if (!WmsGetNum(BJ, "mass_kg", D)) { Err = "mass"; return false; } B.MassKg = D;
        if (!WmsGetNum(BJ, "internal_energy_j", D)) { Err = "energy"; return false; } B.InternalEnergyJ = D;
        if (!WmsGetNum(BJ, "solid_fraction", D)) { Err = "solid"; return false; } B.SolidFraction = static_cast<float>(D);
        const wms::JValue* St = BJ.Find("state"); if (!St) { Err = "state"; return false; }
        if (!WmsGetNum(*St, "stored_charge", D)) { Err = "stored_charge"; return false; } B.StoredCharge = static_cast<float>(D);
        if (!WmsGetNum(*St, "temperature_k", D)) { Err = "temperature"; return false; } B.TemperatureK = static_cast<float>(D);
        if (!WmsGetNum(*St, "surface_temperature_k", D)) { Err = "surface_temperature"; return false; } B.SurfaceTemperatureK = static_cast<float>(D);
        if (!WmsGetNum(*St, "core_temperature_k", D)) { Err = "core_temperature"; return false; } B.CoreTemperatureK = static_cast<float>(D);
        const wms::JValue* H = St->Find("humidity");
        if (H && H->Find("status") && H->Find("status")->str == "VALUE" && H->Find("value")) B.Humidity = static_cast<float>(H->Find("value")->number_double);
        const wms::JValue* MJ = St->Find("magic_injection_j_by_source");
        if (MJ && MJ->Find("status") && MJ->Find("status")->str == "VALUE") {
            const wms::JValue* MV = MJ->Find("value");
            if (MV && MV->type == wms::JValue::Type::Object) {
                for (const auto& KV : MV->obj) B.MagicInjectionJBySource.Add(FName(UTF8_TO_TCHAR(KV.first.c_str())), static_cast<float>(KV.second.number_is_int ? static_cast<double>(KV.second.number_int) : KV.second.number_double));
            }
        }
        if (!WmsGetNum(BJ, "oxidation_level", D)) { Err = "oxidation"; return false; } B.OxidationLevel = static_cast<float>(D);
        if (!WmsGetNum(BJ, "magnetization_level", D)) { Err = "magnetization"; return false; } B.MagnetizationLevel = static_cast<float>(D);
        if (!WmsGetNum(BJ, "electrical_conductivity", D)) { Err = "conductivity"; return false; } B.ElectricalConductivity = static_cast<float>(D);
        if (!GetBool(BJ, "is_burning", Bl)) { Err = "is_burning"; return false; } B.bIsBurning = Bl;
        if (!WmsGetNum(BJ, "remaining_fuel_seconds", D)) { Err = "remaining_fuel"; return false; } B.RemainingFuelSeconds = static_cast<float>(D);
        if (!WmsGetNum(BJ, "fuel_total_seconds", D)) { Err = "fuel_total"; return false; } B.FuelTotalSeconds = static_cast<float>(D);
        if (!GetBool(BJ, "thermal_nodes_initialized", Bl)) { Err = "thermal_nodes"; return false; } B.bThermalNodesInitialized = Bl;
        if (!WmsGetNum(BJ, "ambient_k", D)) { Err = "ambient"; return false; } B.AmbientK = static_cast<float>(D);
        if (!GetBool(BJ, "thermal_target", Bl)) { Err = "thermal_target"; return false; } B.bThermalTarget = Bl;
        if (!GetBool(BJ, "catalog_body", Bl)) { Err = "catalog_body"; return false; } B.bCatalogBody = Bl;
        const wms::JValue* Parts = BJ.Find("parts"); const wms::JValue* Fields = BJ.Find("fields");
        if (!Parts || !Fields || Parts->type != wms::JValue::Type::Array || Fields->type != wms::JValue::Type::Array) { Err = "parts/fields"; return false; }
        for (const wms::JValue& PJ2 : Parts->arr)
        {
            FWmsCopperPart P;
            if (!GetStr(PJ2, "material_id", S)) { Err = "part mat"; return false; } P.MaterialId = FName(UTF8_TO_TCHAR(S.c_str()));
            if (!WmsGetNum(PJ2, "fill_fraction", D)) { Err = "part fill"; return false; } P.FillFraction = D;
            const wms::JValue* VJ = PJ2.Find("vertices"); if (!VJ || VJ->type != wms::JValue::Type::Array) { Err = "vertices"; return false; }
            for (const wms::JValue& VV : VJ->arr) { if (VV.type != wms::JValue::Type::Array || VV.arr.size() != 3) { Err = "vertex"; return false; } double X,Y,Z; auto NV=[](const wms::JValue& J,double& O){if(J.type!=wms::JValue::Type::Number)return false;O=J.number_is_int?static_cast<double>(J.number_int):J.number_double;return true;}; if(!NV(VV.arr[0],X)||!NV(VV.arr[1],Y)||!NV(VV.arr[2],Z)){Err="vertex num";return false;} P.V.Add(FVector(X,Y,Z)); }
            const wms::JValue* IJ = PJ2.Find("indices"); if (!IJ || IJ->type != wms::JValue::Type::Array) { Err = "indices"; return false; }
            for (const wms::JValue& IV : IJ->arr) { if (IV.type != wms::JValue::Type::Number) { Err = "index"; return false; } P.I.Add(static_cast<int32>(IV.number_is_int ? IV.number_int : 0)); }
            const wms::JValue* TSJ = PJ2.Find("tri_slot"); if (TSJ && TSJ->type == wms::JValue::Type::Array) for (const wms::JValue& TV : TSJ->arr) P.TriSlot.Add(static_cast<uint8>(TV.number_is_int ? TV.number_int : 0));
            B.Parts.Add(MoveTemp(P));
        }
        for (const wms::JValue& FJ : Fields->arr)
        {
            FWmsCopperField F;
            if (!GetStr(FJ, "family", S)) { Err = "field family"; return false; } F.Family = FName(UTF8_TO_TCHAR(S.c_str()));
            if (!GetVec(FJ, "axis", F.Axis) || !GetVec(FJ, "origin", F.Origin)) { Err = "field vec"; return false; }
            if (!WmsGetNum(FJ, "skin_cm", D)) { Err = "skin"; return false; } F.SkinCm = static_cast<float>(D);
            if (!WmsGetNum(FJ, "scale_cm", D)) { Err = "scale"; return false; } F.ScaleCm = static_cast<float>(D);
            if (!WmsGetNum(FJ, "seed", D)) { Err = "seed"; return false; } F.Seed = static_cast<int32>(D);
            const wms::JValue* EJs = FJ.Find("entries"); if (!EJs || EJs->type != wms::JValue::Type::Array) { Err = "entries"; return false; }
            for (const wms::JValue& E : EJs->arr)
            {
                FWmsCopperFieldEntry Ent;
                if (!GetStr(E, "catalog_id", S)) { Err = "catalog"; return false; } Ent.CatalogId = FName(UTF8_TO_TCHAR(S.c_str()));
                if (!WmsGetNum(E, "fraction", D)) { Err = "frac"; return false; } Ent.Fraction = static_cast<float>(D);
                if (!WmsGetNum(E, "rho", D)) { Err = "rho"; return false; } Ent.Rho = static_cast<float>(D);
                if (!WmsGetNum(E, "cp", D)) { Err = "cp"; return false; } Ent.Cp = static_cast<float>(D);
                if (!WmsGetNum(E, "l", D)) { Err = "l"; return false; } Ent.L = static_cast<float>(D);
                F.Entries.Add(Ent);
            }
            B.Fields.Add(MoveTemp(F));
        }
        FString VErr;
        if (!ValidateSnapshotBody(B, VErr)) { Err = TCHAR_TO_UTF8(*VErr); return false; }
        Out.Add(MoveTemp(B));
    }
    Out.Sort([](const FWmsCopperBody& A, const FWmsCopperBody& B) { return A.BodyId < B.BodyId; });
    return true;
}

// ---------------- async worker ----------------
enum class EWmsJobKind : uint8 { Activation, Commit, Handoff, Restore, ReleaseLease };
struct FWmsCompletion
{
    EWmsJobKind Kind = EWmsJobKind::Activation;
    uint64 Token = 0;
    uint64 Session = 0;
    bool bOk = false;
    FString Error;
    wms::OpenResult Open;
    wms::CommitResult Commit;
    wms::Receipt Receipt;
    int64 MetaEpoch = 1;
    int64 MetaRevision = 0;
    int64 MetaFence = 0;
    FString Checksum;
    std::shared_ptr<wms::HandoffLease> Lease;
    std::shared_ptr<wms::SessionLease> SessionLease;
    TArray<FWmsCopperBody> Bodies;
    int32 ThreadId = 0;
    int32 WorkerOps = 0;
    uint64 CanonicalBytes = 0;
    uint64 RawBytes = 0;
    // Completions carry a session serial, never a world pointer.
};
}

class FWmsWorker
{
public:
    FWmsWorker() = default;
    ~FWmsWorker() { Stop(); }

    void Start()
    {
        if (Thread.joinable()) return;
        StopFlag.store(false);
        Thread = std::thread([this]() { Run(); });
    }
    void Stop()
    {
        {
            std::lock_guard<std::mutex> Lk(QMutex);
            StopFlag.store(true);
            QCond.notify_all();
        }
        if (Thread.joinable()) Thread.join();
    }
    void Enqueue(std::function<void()> Job)
    {
        {
            std::lock_guard<std::mutex> Lk(QMutex);
            Jobs.push_back(std::move(Job));
        }
        QCond.notify_all();
    }
    void Post(FWmsCompletion&& C)
    {
        std::lock_guard<std::mutex> Lk(CMutex);
        Completed.push_back(std::move(C));
    }
    std::vector<FWmsCompletion> Take()
    {
        std::vector<FWmsCompletion> Out;
        std::lock_guard<std::mutex> Lk(CMutex);
        Out.swap(Completed);
        return Out;
    }
    int32 PendingJobs()
    {
        std::lock_guard<std::mutex> Lk(QMutex);
        return static_cast<int32>(Jobs.size()) + (Busy ? 1 : 0);
    }
private:
    void Run()
    {
        for (;;)
        {
            std::function<void()> Job;
            {
                std::unique_lock<std::mutex> Lk(QMutex);
                Busy = false;
                QCond.wait(Lk, [this]() { return StopFlag.load() || !Jobs.empty(); });
                if (Jobs.empty() && StopFlag.load()) break;
                Job = std::move(Jobs.front()); Jobs.pop_front();
                Busy = true;
            }
            if (Job) Job();
            {
                std::lock_guard<std::mutex> Lk(QMutex);
                Busy = false;
                if (Jobs.empty() && StopFlag.load()) break;
            }
        }
    }
    // No UObject retains or is accessed by a worker job.
    std::thread Thread;
    std::mutex QMutex;
    std::condition_variable QCond;
    std::deque<std::function<void()>> Jobs;
    std::mutex CMutex;
    std::vector<FWmsCompletion> Completed;
    std::atomic<bool> StopFlag{ false };
    bool Busy = false;
};

#if WITH_DEV_AUTOMATION_TESTS
bool WmsTestBuildEnvelopeRaw(const TArray<FWmsCopperBody>& Bodies, const FString& WorldId, const FString& ZoneId,
                             int64 Epoch, const FString& TxId, const FString& Kind, int64 BaseRev, int64 Rev, int64 Fence,
                             std::string& OutRaw, std::string& OutError)
{
    return BuildEnvelopeRaw(Bodies, WorldId, ZoneId, Epoch, TxId, Kind, BaseRev, Rev, Fence, OutRaw, OutError);
}
#endif

// ---------------- subsystem ----------------
void UWmsCopperRuntimeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
}
void UWmsCopperRuntimeSubsystem::Deinitialize()
{
    ShutdownRuntime(GetWorld());
    Super::Deinitialize();
}
UWmsCopperRuntimeSubsystem* UWmsCopperRuntimeSubsystem::Get(const UWorld* World)
{
    return World ? World->GetSubsystem<UWmsCopperRuntimeSubsystem>() : nullptr;
}
static const FZoneBodyRecord& WmsRecordRef(const FZoneBodyRecord& Row) { return Row; }
static const FZoneBodyRecord& WmsRecordRef(const FZoneBodyRecord* Row) { return *Row; }

template<class RowType>
static bool ProjectTerraFamily(const wms::FrameFamily& Family,const TArray<RowType>& Rows,int64 Revision,
    const FString& Transaction,FString& OutCanonical,FString& Error)
{
    TArray<FWmsCopperBody> Bodies;
    const auto Schema=wms::SchemaFor(Family);
    const FString RootName=UTF8_TO_TCHAR(Schema.root);
    const FName ExpectedMaterial(UTF8_TO_TCHAR(Schema.material));
    bool Root=false;
    for(const auto& Item:Rows)
    {
        const auto& R=WmsRecordRef(Item);
        const FString Name=R.BodyId.ToString();
        if(Name!=RootName && !Name.StartsWith(RootName+TEXT("."))) continue;
        if(Family!=wms::FrameFamily::Copper && (Name==RootName)!=R.ParentId.IsNone()) return false;
        if(R.MaterialId!=ExpectedMaterial || Bodies.Num()>=512) return false;
        auto& B=Bodies.AddDefaulted_GetRef();
        B.BodyId=R.BodyId.ToString();
        Root |= B.BodyId==RootName;
        B.ParentId=R.ParentId.IsNone()?FString():R.ParentId.ToString();
        B.CutOrdinal=R.CutOrdinal; B.Role=RoleToString(R.Role); B.MaterialId=R.MaterialId.ToString();
        B.WorldXf=R.WorldXf; B.LinearVelocityCmS=R.LinearVelocityCmS; B.AngularVelocityRadS=R.AngularVelocityRadS;
        B.MassKg=R.MassKg; B.InternalEnergyJ=R.InternalEnergyJ+R.State.JouleCarryJ; B.SolidFraction=R.SolidFraction;
        B.StoredCharge=R.State.StoredCharge; B.Humidity=R.State.Humidity; B.TemperatureK=R.State.TemperatureK;
        B.SurfaceTemperatureK=R.State.SurfaceTemperatureK; B.CoreTemperatureK=R.State.CoreTemperatureK;
        B.MagicInjectionJBySource=R.State.InjectionJBySource;
        B.OxidationLevel=R.OxidationLevel; B.MagnetizationLevel=R.MagnetizationLevel;
        B.ElectricalConductivity=R.ElectricalConductivity; B.bIsBurning=R.bIsBurning;
        B.RemainingFuelSeconds=R.RemainingFuelSeconds; B.FuelTotalSeconds=R.FuelTotalSeconds;
        B.bThermalNodesInitialized=R.bNodesInitialized; B.AmbientK=R.AmbientK;
        B.bThermalTarget=R.bThermalTarget; B.bCatalogBody=R.bCatalogBody;
        if(R.Role==EZoneBodyRole::Tombstone || R.Role==EZoneBodyRole::Dust) B.SolidFraction=0;
        for(const auto& P:R.Parts)
        {
            auto& V=B.Parts.AddDefaulted_GetRef();
            V.MaterialId=P.MaterialId; V.FillFraction=P.FillFraction; V.V=P.V; V.I=P.I; V.TriSlot=P.TriSlot;
        }
        for(const auto& F:R.Fields)
        {
            auto& V=B.Fields.AddDefaulted_GetRef();
            V.Family=F.Family; V.Axis=F.Axis; V.Origin=F.Origin; V.ScaleCm=F.ScaleCm; V.SkinCm=F.SkinCm; V.Seed=F.Seed;
            for(const auto& E:F.Entries)
            {
                auto& T=V.Entries.AddDefaulted_GetRef();
                T.CatalogId=E.CatalogId; T.Fraction=E.Fraction; T.Rho=E.Rho; T.Cp=E.Cp; T.L=E.L;
            }
        }
        if(!ValidateSnapshotBody(B,Error,Family)) return false;
    }
    if(!Root || Revision<1) return false;
    Bodies.Sort([](const FWmsCopperBody& A,const FWmsCopperBody& B){return A.BodyId<B.BodyId;});
    std::string Raw,Err;
    if(!BuildEnvelopeRaw(Bodies,FString(UTF8_TO_TCHAR(WmsDry::PlayPlan().World)),UTF8_TO_TCHAR(Schema.zone),1,Transaction,
        Revision==1?TEXT("GENESIS"):TEXT("BODY_SNAPSHOT"),Revision-1,Revision,Revision,Raw,Err,Family))
    {
        Error=UTF8_TO_TCHAR(Err.c_str());
        return false;
    }
    if(Family==wms::FrameFamily::Copper) OutCanonical=UTF8_TO_TCHAR(Raw.c_str());
    else OutCanonical=UTF8_TO_TCHAR(wms::Sha256Hex(Raw).c_str());
    return true;
}

bool UWmsCopperRuntimeSubsystem::ProjectFrame(const TArray<FZoneBodyRecord>& Rows,int64 Revision,
    const FString& Transaction,FString& OutCanonical,FString& Error)
{
    return ProjectTerraFamily(wms::FrameFamily::Copper,Rows,Revision,Transaction,OutCanonical,Error);
}

bool UWmsCopperRuntimeSubsystem::ProjectCatalogFrame(const TArray<FZoneBodyRecord>& Rows,
    const TMap<FName,FName>& Expected,int64 Revision,const FString& Transaction,FString& OutDigest,FString& Error)
{
    TMap<FName,TArray<const FZoneBodyRecord*>> Groups;
    for(const auto& R:Rows)
    {
        const FString Id=R.BodyId.ToString();
        if(!Id.StartsWith(TEXT("WGS_"))) continue;
        int32 Dot=0;
        const FName Key=Id.FindChar('.',Dot)?FName(*Id.Left(Dot)):R.BodyId;
        const FName* Mat=Expected.Find(Key);
        if(!Mat || Mat->IsNone() || *Mat!=R.MaterialId) return false;
        Groups.FindOrAdd(Key).Add(&R);
    }
    if(Groups.Num()!=Expected.Num()) return false;
    TArray<FName> Keys;
    Groups.GetKeys(Keys);
    Keys.Sort(FNameLexicalLess());
    std::string Digests;
    for(const FName Key:Keys)
    {
        const wms::FrameFamily Scope(TCHAR_TO_UTF8(*Key.ToString()),TCHAR_TO_UTF8(*Expected.FindChecked(Key).ToString()));
        FString Hash;
        if(!ProjectTerraFamily(Scope,Groups.FindChecked(Key),Revision,Transaction,Hash,Error)) return false;
        Digests+=TCHAR_TO_UTF8(*Hash);
    }
    OutDigest=UTF8_TO_TCHAR(wms::Sha256Hex(Digests).c_str());
    return true;
}

bool UWmsCopperRuntimeSubsystem::ProjectStoneFrame(const TArray<FZoneBodyRecord>& Rows,int64 Revision,
    const FString& Transaction,FString& OutDigest,FString& Error)
{
    // Geometry is already stored by the zone. Bind both validated families
    // to the same transaction without another copy of their vertex buffers.
    FString Granite,Basalt;
    if(!ProjectTerraFamily(wms::FrameFamily::Granite,Rows,Revision,Transaction,Granite,Error) ||
       !ProjectTerraFamily(wms::FrameFamily::Basalt,Rows,Revision,Transaction,Basalt,Error)) return false;
    OutDigest=Granite+TEXT(".")+Basalt;
    return true;
}

bool UWmsCopperRuntimeSubsystem::IsWmsEnabledByConfig()
{
#if WITH_DEV_AUTOMATION_TESTS
    return GIsAutomationTesting && CVarWmsCopperRuntime.GetValueOnGameThread() != 0;
#else
    return false;
#endif
}
FString UWmsCopperRuntimeSubsystem::ConfiguredRootDir()
{
    FString R = CVarWmsCopperRoot.GetValueOnGameThread();
    if (R.IsEmpty()) R = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WmsCopper"));
    return FPaths::ConvertRelativePathToFull(R);
}
FString UWmsCopperRuntimeSubsystem::ConfiguredWorldId()
{
    FString W = CVarWmsCopperWorld.GetValueOnGameThread();
    if (W.IsEmpty()) W = TEXT("L_TerraLab");
    return W;
}
void UWmsCopperRuntimeSubsystem::EnsureWorker()
{
    if (!Worker) { Worker = new FWmsWorker(); Worker->Start(); }
}
void UWmsCopperRuntimeSubsystem::ShutdownRuntime(UWorld* World)
{
    if (World != GetWorld() || Retirement) return;
    if (State == EWmsDoctrineState::Inactive && !Worker) return;
    if (!QueuedVelocity.IsEmpty())
    {
        UE_LOG(LogWmsCopper, Warning, TEXT("WMS_UNMANAGED_TEARDOWN queued velocity count=%d, not persisted"), QueuedVelocity.Num());
        QueuedVelocity.Reset();
    }
    if (State == EWmsDoctrineState::HandoffPending || State == EWmsDoctrineState::Restoring || bCommitInFlight)
        UE_LOG(LogWmsCopper, Warning, TEXT("WMS shutdown with pending operation state=%s"), *GetStateName());
    if (Worker)
    {
        if (HeldLease)
        {
            auto Lease = HeldLease;
            HeldLease.reset();
            Worker->Enqueue([Lease]() { Lease->Close(); });
        }
        if (HeldSessionLease)
        {
            auto SessionLease = HeldSessionLease;
            HeldSessionLease.reset();
            Worker->Enqueue([SessionLease]() { SessionLease->Close(); });
        }
        // Transfer ownership. The pool reaper drains the FIFO, joins the worker and
        // destroys unpolled completions off GT. Jobs capture only worker-local values.
        FWmsWorker* Retiring = Worker;
        Worker = nullptr;
        ++SessionSerial;
        State = EWmsDoctrineState::Retiring;
        bActivationReady = false;
        bActivationPublishPending = false;
        Retirement = std::make_shared<std::atomic<bool>>(false);
        Async(EAsyncExecution::ThreadPool, [Retiring, Signal = Retirement]() {
            Retiring->Stop();
            delete Retiring;
            Signal->store(true, std::memory_order_release);
        });
    }
    bHandoffCancelRequested = false;
    bCommitInFlight = false;
    StagedPlanBodies.Reset();
    bStagingPlanValid = false;
}
bool UWmsCopperRuntimeSubsystem::IsReadyForFinishDestroy()
{
    return (!Retirement || HasRetired()) && Super::IsReadyForFinishDestroy();
}
FString UWmsCopperRuntimeSubsystem::GetStateName() const
{
    switch (State)
    {
    case EWmsDoctrineState::Inactive: return TEXT("INACTIVE");
    case EWmsDoctrineState::Loading: return TEXT("LOADING");
    case EWmsDoctrineState::Active: return TEXT("ACTIVE");
    case EWmsDoctrineState::CapturePending: return TEXT("CAPTURE_PENDING");
    case EWmsDoctrineState::Durable: return TEXT("DURABLE_VERIFIED");
    case EWmsDoctrineState::HandoffPending: return TEXT("HANDOFF_PENDING");
    case EWmsDoctrineState::Evicted: return TEXT("EVICTED");
    case EWmsDoctrineState::Restoring: return TEXT("RESTORE_STAGING");
    case EWmsDoctrineState::Failed: return TEXT("FAILED");
    case EWmsDoctrineState::Quarantined: return TEXT("QUARANTINED");
    case EWmsDoctrineState::Retiring: return HasRetired() ? TEXT("RETIRED") : TEXT("RETIRING");
    default: return TEXT("UNKNOWN");
    }
}
FString UWmsCopperRuntimeSubsystem::GetLastReceiptJson() const
{
    if (!bHasReceipt) return FString();
    std::string J = wms::ReceiptToJson(LatestReceipt);
    return FString(UTF8_TO_TCHAR(J.c_str()));
}
bool UWmsCopperRuntimeSubsystem::IsActivationReady() const { return bActivationReady; }
bool UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(const UWorld* World, FName InZoneId)
{
    const UWmsCopperRuntimeSubsystem* Sub = UWmsCopperRuntimeSubsystem::Get(World);
    return Sub && Sub->State != EWmsDoctrineState::Inactive && Sub->ZoneId == InZoneId && !Sub->WorldId.IsEmpty();
}
bool UWmsCopperRuntimeSubsystem::BeginActivation(UWorld* World, FName InZoneId, const FString& InRootDir, const FString& InWorldId)
{
    if (!IsWmsEnabledByConfig() || !World || World != GetWorld() || InZoneId.IsNone()) return false;
    if (State != EWmsDoctrineState::Inactive)
        return InZoneId==ZoneId && InWorldId==WorldId && RootDir==InRootDir && !IsActivationFailed();
    const auto TestRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("WmsCopperTests"));
    if (!FPaths::IsUnderDirectory(InRootDir,TestRoot)) {
        FailActive(TEXT("WMS_TEST_ROOT_REQUIRED")); return false;
    }
    ZoneId = InZoneId; RootDir = InRootDir; WorldId = InWorldId;
    UE_LOG(LogWmsCopper, Display, TEXT("WMS activation begin root=%s world=%s zone=%s"), *RootDir, *WorldId, *InZoneId.ToString());
    State = EWmsDoctrineState::Loading; LastError.Reset(); bActivationReady = false; bActivationPublishPending = false;
    bHasReceipt = false; ProviderFence = 0; StorageRevision = 0; StorageEpoch = 1; bHasCommittedFingerprint = false; CommittedFingerprint.Reset();
    StagedPlanBodies.Reset(); bStagingPlanValid = false; StagedPlanToken = ++PendingJobToken; SessionSerial++;
    if (PendingRequestCount >= kMaxPendingRequests) { FailActive(TEXT("QUEUE_FULL")); return false; }
    EnsureWorker();
    const uint64 Token = StagedPlanToken; const uint64 Session = SessionSerial;
    const std::string Root = TCHAR_TO_UTF8(*RootDir); const std::string W = TCHAR_TO_UTF8(*WorldId); const std::string Z = TCHAR_TO_UTF8(*InZoneId.ToString());
    PendingRequestCount++;
    QueueHighWater = FMath::Max(QueueHighWater, PendingRequestCount);
    Worker->Enqueue([Worker = Worker, Delay = TestWorkerDelayMs, Token, Session, Root, W, Z]() {
        FWmsCompletion C; C.Kind = EWmsJobKind::Activation; C.Token = Token; C.Session = Session;
        C.ThreadId = (int32)FPlatformTLS::GetCurrentThreadId(); C.WorkerOps = 1;
        if (Delay > 0) FPlatformProcess::Sleep(Delay / 1000.0f);
        wms::DurableStore Store(Root, W, Z);
        // Validate/Open store before creating the session lock artifact: corrupt or
        // missing HEAD must fail typed without creating session.wms side effects.
        if (const auto* Plan=WmsDry::Find(W); Plan && (!WmsDry::CheckInputs(*Plan) || Z!="TT5_v1")) {
            C.Error=TEXT("REFUSED_RECIPE_OR_CATALOG"); Worker->Post(std::move(C)); return;
        }
        C.Open = Store.Open();
        C.RawBytes = 0;
        if (C.Open.kind != wms::RecoveryKind::BOOTSTRAP && C.Open.kind != wms::RecoveryKind::COMMITTED_OK) {
            C.bOk = false; C.Error = FString::Printf(TEXT("%s:%s"), UTF8_TO_TCHAR(C.Open.code.c_str()), UTF8_TO_TCHAR(C.Open.detail.c_str()));
            Worker->Post(std::move(C)); return;
        }
        auto Sess = std::make_shared<wms::SessionLease>();
        auto Lease = std::make_shared<wms::HandoffLease>();
        std::string Raw, Code, Detail;
        wms::OpenResult OR;
        if (!TerraActivation::ReadCurrent(Store, C.Open, *Sess, *Lease, OR, Raw, Code, Detail)) {
            C.Error = FString::Printf(TEXT("activation refused %hs:%hs"),Code.c_str(),Detail.c_str());
            Worker->Post(std::move(C)); return;
        }
        C.WorkerOps += 3;
        C.SessionLease = Sess;
        if (OR.kind == wms::RecoveryKind::BOOTSTRAP) {
            C.Open = OR; C.Lease = Lease; C.bOk = true;
            Worker->Post(std::move(C)); return;
        }
        if (OR.kind != wms::RecoveryKind::COMMITTED_OK) {
            Lease->Close(); Sess->Close(); C.SessionLease.reset(); C.bOk = false; C.Error = FString::Printf(TEXT("read under lease failed %hs"), OR.code.c_str());
            Worker->Post(std::move(C)); return;
        }
        wms::ParsedEnvelope Env; wms::ValidationResult VR;
        if (!wms::ParseStoredEnvelope(Raw, Env, VR) || !WmsDry::Matches(W,Env.doc)) {
            Lease->Close(); Sess->Close(); C.SessionLease.reset(); C.bOk = false; C.Error = FString::Printf(TEXT("decode envelope or recipe mismatch %hs"), VR.code.c_str());
            Worker->Post(std::move(C)); return;
        }
        std::string DecErr;
        if (!DecodeBodies(Env.doc, C.Bodies, DecErr)) {
            Lease->Close(); Sess->Close(); C.SessionLease.reset(); C.bOk = false; C.Error = FString::Printf(TEXT("decode bodies failed %hs"), DecErr.c_str());
            Worker->Post(std::move(C)); return;
        }
        C.Open = OR;
        C.MetaEpoch = OR.current.epoch; C.MetaRevision = OR.current.revision; C.MetaFence = OR.current.snapshot_fence;
        C.Checksum = UTF8_TO_TCHAR(OR.current.checksum_sha256.c_str());
        C.RawBytes = Raw.size(); C.CanonicalBytes = Env.canonical_complete.size();
        C.Lease = Lease; C.bOk = true;
        Worker->Post(std::move(C));
    });
    return true;
}

bool UWmsCopperRuntimeSubsystem::CaptureLiveSnapshot(UWorld* World, FWmsCopperSnapshot& Out, FString& OutError, const AActor* Only) const
{
    if (!IsInGameThread()) { OutError=TEXT("CAPTURE_REQUIRES_GAME_THREAD"); return false; }
    Out = FWmsCopperSnapshot{};
    if (!World) { OutError = TEXT("no world"); return false; }
    UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    if (!Zones) { OutError = TEXT("no zone subsystem"); return false; }
    TMap<FName, FZoneBodyRecord> ById;
    {
        TArray<FZoneBodyRecord> Captured;
        if(!Zones->TryGetBodyRecords(ZoneId,Captured))
        {
            OutError=TEXT("ZONE_GEOMETRY_UNAVAILABLE");
            return false;
        }
        for(auto& Row:Captured)
        {
            const FName Key=Row.BodyId;
            if(IsCopperId(Key.ToString())) ById.Add(Key,MoveTemp(Row));
        }
    }
    TSet<FString> Seen;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (Only && Actor!=Only) continue;
        const FName IdName = ZoneBodyPersistence::FindBodyId(Actor);
        const FString Id = IdName.ToString();
        if (!IsCopperId(Id)) continue;
        const FZoneBodyRecord* Rec = ById.Find(IdName);
        if (Actor->IsHidden())
        {
            if (!Rec || Rec->Role != EZoneBodyRole::Tombstone) { OutError = FString::Printf(TEXT("hidden copper actor %s lacks tombstone record"), *Id); return false; }
            continue;
        }
        if (Seen.Contains(Id)) { OutError = FString::Printf(TEXT("duplicate live copper id %s"), *Id); return false; }
        // A cut publishes the parent tombstone before SliceRouter hides the retired
        // source actor in the same Game Thread call; capture treats that parent as
        // dead record (authoritative durable role), never as a live body.
        if (Rec && (Rec->Role == EZoneBodyRole::Tombstone || Rec->Role == EZoneBodyRole::Dust)) { continue; }
        Seen.Add(Id);
        UMaterialStateComponent* MatState = Actor->FindComponentByClass<UMaterialStateComponent>();
        URunePhysicsComponent* Rune = Actor->FindComponentByClass<URunePhysicsComponent>();
        UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if (!MatState || !Rune || !Root) { OutError = FString::Printf(TEXT("live copper %s missing state/rune/root"), *Id); return false; }
        // Solver completion alone says nothing about inputs for the next step.
        // Never consume these here. Only Chaos may apply them to the velocity.
        if (Root->IsSimulatingPhysics())
        {
            const FBodyInstance* Instance=Root->GetBodyInstance();
            const FPhysicsActorHandle Handle=Instance ? Instance->GetPhysicsActor() : nullptr;
            if (!Handle) { OutError=TEXT("CHAOS_BODY_UNAVAILABLE"); return false; }
            const auto& Proxy=Handle->GetGameThreadAPI();
            if (!Proxy.LinearImpulseVelocity().IsZero() || !Proxy.AngularImpulseVelocity().IsZero() ||
                !Proxy.Acceleration().IsZero() || !Proxy.AngularAcceleration().IsZero())
            {
                OutError=TEXT("CHAOS_INPUT_PENDING");
                return false;
            }
        }
        CompoundGeometry::FCompound Shape;
        if (!SliceRouter::GetRegisteredCompound(Actor, Shape) || Shape.Parts.IsEmpty()) { OutError = FString::Printf(TEXT("live copper %s missing registered compound geometry"), *Id); return false; }
        FWmsCopperBody B;
        B.BodyId = Id; B.MaterialId = MatState->Profile.MaterialName.ToString();
        if (Rec) { B.ParentId = Rec->ParentId.IsNone() ? FString() : Rec->ParentId.ToString(); B.CutOrdinal = Rec->CutOrdinal; B.Role = RoleToString(Rec->Role); }
        else if (Id == kCopperRootId) { B.Role = TEXT("Source"); B.CutOrdinal = 0; }
        else { OutError = FString::Printf(TEXT("live copper %s missing lineage record"), *Id); return false; }
        B.WorldXf = Actor->GetActorTransform();
        if (Root->IsSimulatingPhysics()) { B.LinearVelocityCmS = Root->GetPhysicsLinearVelocity(); B.AngularVelocityRadS = Root->GetPhysicsAngularVelocityInRadians(); }
        B.MassKg = MatState->GetMassKg(); B.InternalEnergyJ = double(MatState->Profile.InternalEnergy_J)+MatState->JouleCarryJ; B.SolidFraction = MatState->Profile.SolidFraction;
        // The standalone schema has no network reservoir. Keep live ownership
        // until a world frame can carry both independent charge channels.
        if (const auto* Grid=World->GetSubsystem<UEMNetworkSubsystem>())
        {
            float PendingA=0.f,PendingS=0.f;
            Grid->ReadInjection(Actor,PendingA,PendingS);
            if(Grid->GetNodeCharge(Actor)!=0.f || PendingS>0.f)
            {
                OutError=TEXT("LIVE_NETWORK_CHARGE_REQUIRES_WORLD_FRAME");
                return false;
            }
        }
        // Standalone WMS 1.1 cannot encode clock state. Never issue an eviction
        // receipt that silently resets it. World-v2 stores both in the zone.
        if(Rune->GetStellarField().TimeRate!=1.f || Actor->CustomTimeDilation!=1.f)
        {
            OutError=TEXT("LIVE_CLOCK_REQUIRES_WORLD_FRAME");
            return false;
        }
        B.StoredCharge = Rune->GetStoredCharge(); B.Humidity = Rune->GetProfile().Humidity;
        B.TemperatureK = MatState->Profile.Temperature_K; B.SurfaceTemperatureK = MatState->SurfaceTemperatureK; B.CoreTemperatureK = MatState->CoreTemperatureK;
        for (const auto& KV : Rune->GetMagicInjectionJBySource()) B.MagicInjectionJBySource.Add(KV.Key, KV.Value);
        B.OxidationLevel = MatState->Profile.OxidationLevel; B.MagnetizationLevel = MatState->Profile.MagnetizationLevel; B.ElectricalConductivity = MatState->Profile.ElectricalConductivity;
        B.bIsBurning = MatState->bIsBurning; B.RemainingFuelSeconds = MatState->RemainingFuelSeconds; B.FuelTotalSeconds = MatState->FuelTotalSeconds;
        B.bThermalNodesInitialized = MatState->bThermalNodesInitialized; B.AmbientK = MatState->AmbientTemperatureK;
        B.bThermalTarget = Actor->ActorHasTag(TEXT("RuneWorldThermalTarget")); B.bCatalogBody = Actor->ActorHasTag(TEXT("RuneCatalogBody"));
        for (const auto& P : Shape.Parts)
        {
            FWmsCopperPart WP; WP.MaterialId = P.MaterialId; WP.FillFraction = P.FillFraction; WP.V = P.Poly.V; WP.I = P.Poly.I; WP.TriSlot = P.Poly.TriSlot;
            B.Parts.Add(MoveTemp(WP));
        }
        for (const auto& F : Shape.Fields)
        {
            FWmsCopperField WF; WF.Family = F.Family.IsNone() ? FName(TEXT("Metal")) : F.Family; WF.Axis = F.Axis; WF.Origin = F.Origin; WF.SkinCm = F.SkinCm; WF.ScaleCm = F.ScaleCm; WF.Seed = F.Seed;
            for (const auto& E : F.Entries) { FWmsCopperFieldEntry WE; WE.CatalogId = E.CatalogId; WE.Fraction = E.Fraction; WE.Rho = E.Rho; WE.Cp = E.Cp; WE.L = E.L; WF.Entries.Add(WE); }
            B.Fields.Add(MoveTemp(WF));
        }
        FString VErr;
        if (!ValidateSnapshotBody(B, VErr)) { OutError = FString::Printf(TEXT("capture validation %s: %s"), *Id, *VErr); return false; }
        Out.Bodies.Add(MoveTemp(B));
    }
    if (Only)
    {
        if (Out.Bodies.Num()!=1) { OutError=TEXT("MEMBER_NOT_LIVE"); return false; }
        Out.Fingerprint=BuildSnapshotFingerprint(Out.Bodies);
        return true;
    }
    // Install all live records must have visible actors; add dead records.
    for (const auto& Pair : ById)
    {
        const FZoneBodyRecord& R = Pair.Value;
        const FString Id = Pair.Key.ToString();
        if (!IsCopperId(Id)) continue;
        if (R.Role == EZoneBodyRole::Source || R.Role == EZoneBodyRole::Side || R.Role == EZoneBodyRole::Chip)
        {
            if (!Seen.Contains(Id)) { OutError = FString::Printf(TEXT("live copper record %s has no visible actor"), *Id); return false; }
            continue;
        }
        if (R.Role == EZoneBodyRole::Tombstone || R.Role == EZoneBodyRole::Dust)
        {
            if (R.Role==EZoneBodyRole::Dust && R.State.NetworkChargeC!=0.f)
            {
                OutError=TEXT("DUST_NETWORK_CHARGE_REQUIRES_WORLD_FRAME");
                return false;
            }
            if (Seen.Contains(Id)) { OutError = FString::Printf(TEXT("dead record %s has live actor"), *Id); return false; }
            FWmsCopperBody B;
            B.BodyId = Id; B.ParentId = R.ParentId.IsNone() ? FString() : R.ParentId.ToString(); B.CutOrdinal = R.CutOrdinal;
            B.Role = RoleToString(R.Role); B.MaterialId = R.MaterialId.IsNone() ? FString(TEXT("Copper")) : R.MaterialId.ToString();
            B.WorldXf = R.WorldXf; B.MassKg = R.MassKg; B.InternalEnergyJ = R.InternalEnergyJ+R.State.JouleCarryJ; B.StoredCharge = R.State.StoredCharge;
            B.TemperatureK = R.State.TemperatureK; B.SurfaceTemperatureK = R.State.SurfaceTemperatureK; B.CoreTemperatureK = R.State.CoreTemperatureK;
            B.SolidFraction = 0.f; FString VErr;
            if (!ValidateSnapshotBody(B, VErr)) { OutError = FString::Printf(TEXT("dead record validation %s: %s"), *Id, *VErr); return false; }
            Out.Bodies.Add(MoveTemp(B));
        }
    }
    bool bHasRoot = false;
    for (const auto& B : Out.Bodies) if (B.BodyId == kCopperRootId) bHasRoot = true;
    if (!bHasRoot) { OutError = TEXT("copper root TT5_Copper missing from capture"); return false; }
    if (Out.Bodies.Num() > 512) { OutError = TEXT("copper body count exceeds envelope limit"); return false; }
    Out.Bodies.Sort([](const FWmsCopperBody& A, const FWmsCopperBody& B) { return A.BodyId < B.BodyId; });
    Out.Fingerprint = BuildSnapshotFingerprint(Out.Bodies);
    return true;
}
bool UWmsCopperRuntimeSubsystem::ComputeLiveFingerprint(UWorld* World, FString& OutFingerprint, FString& OutError) const
{
    FWmsCopperSnapshot Snap;
    if (!CaptureLiveSnapshot(World, Snap, OutError)) return false;
    OutFingerprint = Snap.Fingerprint;
    return true;
}

bool UWmsCopperRuntimeSubsystem::RequestCaptureCommit(UWorld* World, FName InZoneId)
{
    // PublishCut requests a snapshot synchronously while its own write scope
    // is alive. Queued work has not been applied and must block that snapshot.
    if (!IsInGameThread() || (bClosing && bCloseCommitSubmitted)) return false;
    if (!QueuedVelocity.IsEmpty()) { LastError=TEXT("QUEUED_VELOCITY_PENDING"); return false; }
    if (!World || World != GetWorld() || InZoneId != ZoneId || !bSessionHeld || bActivationReady || Retirement)
        return false;
    if (State == EWmsDoctrineState::Inactive || State == EWmsDoctrineState::Loading || State == EWmsDoctrineState::HandoffPending ||
        State == EWmsDoctrineState::Evicted || State == EWmsDoctrineState::Restoring || State == EWmsDoctrineState::Failed || State == EWmsDoctrineState::Quarantined)
        return false;
    if (InZoneId != ZoneId) return false;
    if (!Worker) EnsureWorker();
    if (bCommitInFlight)
    {
        bPendingRecapture = true;
        return true;
    }
    if (PendingRequestCount >= kMaxPendingRequests) { LastError = TEXT("QUEUE_FULL"); return false; }
    FWmsCopperSnapshot Snap; FString Err;
    if (!CaptureLiveSnapshot(World, Snap, Err)) { LastError = Err; CommitRefusedCount++; UE_LOG(LogWmsCopper, Warning, TEXT("WMS capture refused: %s"), *Err); return false; }
    PendingCommitFingerprint = Snap.Fingerprint;
    PendingCommitFence = ProviderFence;
    PendingCommitBaseRevision = StorageRevision;
    PendingCommitToken = ++PendingJobToken;
    const uint64 Token = PendingCommitToken; const uint64 Session = SessionSerial;
    const int64 Epoch = (StorageRevision == 0) ? 1 : StorageEpoch;
    const int64 Base = (StorageRevision == 0) ? 0 : StorageRevision;
    const int64 Rev = (StorageRevision == 0) ? 1 : Base + 1;
    FString Kind;
    if (StorageRevision == 0) Kind = TEXT("GENESIS");
    else if (bNextCommitIsCut) Kind = TEXT("CUT");
    else Kind = TEXT("BODY_SNAPSHOT");
    bNextCommitIsCut = false;
    const FString TxId = FString::Printf(TEXT("tx-%s"), *FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower));
    const std::string Root = TCHAR_TO_UTF8(*RootDir), W = TCHAR_TO_UTF8(*WorldId), Z = TCHAR_TO_UTF8(*ZoneId.ToString());
    const std::string Tx = TCHAR_TO_UTF8(*TxId), KindS = TCHAR_TO_UTF8(*Kind);
    const wms::FaultPlan Fault = bHasTestFault ? TestCommitFault : wms::FaultPlan{};
    bCommitInFlight = true; State = EWmsDoctrineState::CapturePending;
    PendingRequestCount++; QueueHighWater = FMath::Max(QueueHighWater, PendingRequestCount);
    TArray<FWmsCopperBody> BodiesCopy = MoveTemp(Snap.Bodies);
    Worker->Enqueue([Worker = Worker, Delay = TestWorkerDelayMs, Token, Session, Root, W, Z, Epoch, Base, Rev, KindS, Tx, BodiesCopy = MoveTemp(BodiesCopy), Fence = PendingCommitFence, Fault]() {
        FWmsCompletion C; C.Kind = EWmsJobKind::Commit; C.Token = Token; C.Session = Session;
        C.ThreadId = (int32)FPlatformTLS::GetCurrentThreadId(); C.WorkerOps = 1;
        if (Delay > 0) FPlatformProcess::Sleep(Delay / 1000.0f);
        std::string Raw, Err;
        if (!BuildEnvelopeRaw(BodiesCopy, UTF8_TO_TCHAR(W.c_str()), UTF8_TO_TCHAR(Z.c_str()), Epoch, UTF8_TO_TCHAR(Tx.c_str()), UTF8_TO_TCHAR(KindS.c_str()), Base, Rev, Fence, Raw, Err)) {
            C.bOk = false; C.Error = FString::Printf(TEXT("build envelope failed: %hs"), Err.c_str());
            Worker->Post(std::move(C)); return;
        }
        C.CanonicalBytes = Raw.size(); C.RawBytes = Raw.size();
        wms::DurableStore Store(Root, W, Z, Fault, 0);
        C.Commit = Store.Commit(Raw, Fence);
        C.WorkerOps++;
        if (C.Commit.committed || (C.Commit.idempotent && C.Commit.has_receipt)) {
            C.bOk = true; C.Receipt = C.Commit.receipt; C.MetaEpoch = C.Commit.current.epoch; C.MetaRevision = C.Commit.current.revision; C.MetaFence = C.Commit.current.snapshot_fence;
        } else {
            C.bOk = false; C.Error = FString::Printf(TEXT("%s:%s"), UTF8_TO_TCHAR(C.Commit.status.c_str()), UTF8_TO_TCHAR(C.Commit.detail.c_str()));
        }
        Worker->Post(std::move(C));
    });
    return true;
}
bool UWmsCopperRuntimeSubsystem::RequestEvict(UWorld* World)
{
    if (InFlightWriters || !QueuedVelocity.IsEmpty() || (bClosing && bCloseHandoffSubmitted)) return false;
    if (!World || World != GetWorld() || !bSessionHeld || bActivationReady) return false;
    if (State != EWmsDoctrineState::Durable || !bHasReceipt || bCommitInFlight || bPendingRecapture)
    {
        EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_STATE_OR_NOT_DURABLE");
        return false;
    }
    FString LiveFp, Err;
    if (!ComputeLiveFingerprint(World, LiveFp, Err)) { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_LIVE_CAPTURE:") + Err; return false; }
    if (ProviderFence != LatestReceipt.snapshot_fence || !bHasCommittedFingerprint || LiveFp != CommittedFingerprint)
    {
        EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_LIVE_MUTATED_OR_STALE_RECEIPT");
        State = EWmsDoctrineState::Active;
        return false;
    }
    if (PendingRequestCount >= kMaxPendingRequests) { LastError = TEXT("QUEUE_FULL"); return false; }
    if (!Worker) EnsureWorker();
    PendingHandoffReceipt = LatestReceipt; PendingHandoffFence = ProviderFence;
    bHandoffCancelRequested = false;
    PendingHandoffToken = ++PendingJobToken; const uint64 Token = PendingHandoffToken; const uint64 Session = SessionSerial;
    const std::string Root = TCHAR_TO_UTF8(*RootDir), W = TCHAR_TO_UTF8(*WorldId), Z = TCHAR_TO_UTF8(*ZoneId.ToString());
    const wms::Receipt ReceiptCopy = LatestReceipt; const int64 Fence = ProviderFence;
    State = EWmsDoctrineState::HandoffPending; LastError.Reset();
    PendingRequestCount++; QueueHighWater = FMath::Max(QueueHighWater, PendingRequestCount);
    Worker->Enqueue([Worker = Worker, Delay = TestWorkerDelayMs, Token, Session, Root, W, Z, ReceiptCopy, Fence]() {
        FWmsCompletion C; C.Kind = EWmsJobKind::Handoff; C.Token = Token; C.Session = Session;
        C.ThreadId = (int32)FPlatformTLS::GetCurrentThreadId(); C.WorkerOps = 1;
        if (Delay > 0) FPlatformProcess::Sleep(Delay / 1000.0f);
        wms::DurableStore Store(Root, W, Z);
        auto Lease = std::make_shared<wms::HandoffLease>();
        std::string LC, LD;
        if (!Store.AcquireHandoffLease(1000, *Lease, LC, LD)) { C.bOk = false; C.Error = FString::Printf(TEXT("LEASE_FAILED:%hs:%hs"), LC.c_str(), LD.c_str()); Worker->Post(std::move(C)); return; }
        C.WorkerOps++;
        wms::ReceiptVerifyResult V = Store.VerifyReceiptUnderLease(*Lease, ReceiptCopy, Fence);
        C.WorkerOps++;
        C.Receipt = ReceiptCopy;
        if (!V.ok) { Lease->Close(); C.bOk = false; C.Error = FString::Printf(TEXT("VERIFY_FAILED:%hs"), V.code.c_str()); Worker->Post(std::move(C)); return; }
        C.bOk = true; C.Lease = Lease; C.MetaEpoch = V.committed.epoch; C.MetaRevision = V.committed.revision; C.MetaFence = V.committed.snapshot_fence;
        Worker->Post(std::move(C));
    });
    return true;
}
bool UWmsCopperRuntimeSubsystem::RequestRestore(UWorld* World)
{
    if (bClosing || Retirement) return false;
    if (!World || World != GetWorld() || !bSessionHeld) return false;
    if (State != EWmsDoctrineState::Evicted) { LastError = TEXT("RESTORE_REFUSED_NOT_EVICTED"); return false; }
    if (PendingRequestCount >= kMaxPendingRequests) { LastError = TEXT("QUEUE_FULL"); return false; }
    if (!Worker) EnsureWorker();
    const uint64 Token = ++PendingJobToken; const uint64 Session = SessionSerial;
    const std::string Root = TCHAR_TO_UTF8(*RootDir), W = TCHAR_TO_UTF8(*WorldId), Z = TCHAR_TO_UTF8(*ZoneId.ToString());
    State = EWmsDoctrineState::Restoring; LastError.Reset();
    PendingRequestCount++; QueueHighWater = FMath::Max(QueueHighWater, PendingRequestCount);
    Worker->Enqueue([Worker = Worker, Delay = TestWorkerDelayMs, Token, Session, Root, W, Z]() {
        FWmsCompletion C; C.Kind = EWmsJobKind::Restore; C.Token = Token; C.Session = Session;
        C.ThreadId = (int32)FPlatformTLS::GetCurrentThreadId(); C.WorkerOps = 1;
        if (Delay > 0) FPlatformProcess::Sleep(Delay / 1000.0f);
        wms::DurableStore Store(Root, W, Z);
        auto Lease = std::make_shared<wms::HandoffLease>();
        std::string LC, LD;
        if (!Store.AcquireHandoffLease(1000, *Lease, LC, LD)) { C.bOk = false; C.Error = FString::Printf(TEXT("LEASE_FAILED:%hs:%hs"), LC.c_str(), LD.c_str()); Worker->Post(std::move(C)); return; }
        C.WorkerOps++;
        std::string Raw;
        wms::OpenResult OR = Store.OpenAndReadUnderLease(*Lease, Raw);
        C.WorkerOps++;
        if (OR.kind != wms::RecoveryKind::COMMITTED_OK) { Lease->Close(); C.bOk = false; C.Error = FString::Printf(TEXT("RESTORE_READ_FAILED:%hs"), OR.code.c_str()); Worker->Post(std::move(C)); return; }
        wms::ParsedEnvelope Env; wms::ValidationResult VR;
        if (!wms::ParseStoredEnvelope(Raw, Env, VR) || !WmsDry::Matches(W,Env.doc)) {
            Lease->Close(); C.Error=TEXT("RESTORE_DECODE_OR_PROVENANCE_FAILED"); Worker->Post(std::move(C)); return;
        }
        std::string DecErr;
        if (!DecodeBodies(Env.doc, C.Bodies, DecErr)) { Lease->Close(); C.bOk = false; C.Error = FString::Printf(TEXT("RESTORE_BODIES_FAILED:%hs"), DecErr.c_str()); Worker->Post(std::move(C)); return; }
        C.Open = OR; C.MetaEpoch = OR.current.epoch; C.MetaRevision = OR.current.revision; C.MetaFence = OR.current.snapshot_fence;
        C.Checksum = UTF8_TO_TCHAR(OR.current.checksum_sha256.c_str());
        C.RawBytes = Raw.size(); C.CanonicalBytes = Env.canonical_complete.size();
        C.Lease = Lease; C.bOk = true;
        Worker->Post(std::move(C));
    });
    return true;
}
void UWmsCopperRuntimeSubsystem::NotifyLiveMutation(UWorld* World, FName BodyId)
{
    if (!World || World!=GetWorld() || !bSessionHeld || Retirement || !IsCopperId(BodyId.ToString())) return;
    if (State == EWmsDoctrineState::Inactive || State == EWmsDoctrineState::Loading || State == EWmsDoctrineState::Evicted ||
        State == EWmsDoctrineState::Restoring || State == EWmsDoctrineState::Failed || State == EWmsDoctrineState::Quarantined)
        return;
    if (!WorldId.IsEmpty() && ZoneId != NAME_None)
    {
        if (State == EWmsDoctrineState::HandoffPending)
        {
            bHandoffCancelRequested = true;
            LastError = TEXT("HANDOFF_CANCELLED_BY_LIVE_MUTATION");
            UE_LOG(LogWmsCopper, Warning, TEXT("WMS handoff cancelled by admitted live mutation body=%s"), *BodyId.ToString());
        }
        ProviderFence++;
        bHasCommittedFingerprint = false;
        if (State == EWmsDoctrineState::Durable) State = EWmsDoctrineState::Active;
        if (State == EWmsDoctrineState::CapturePending) bPendingRecapture = true;
    }
}

int32 UWmsCopperRuntimeSubsystem::CountLiveCopperActors(UWorld* World) const
{
    int32 Count = 0;
    if (!World) return 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (It->IsHidden()) continue;
        const FString Id = ZoneBodyPersistence::FindBodyId(*It).ToString();
        if (IsCopperId(Id)) ++Count;
    }
    return Count;
}

bool UWmsCopperRuntimeSubsystem::DetachLiveActors(UWorld* World, FString& OutError, int32& OutDestroyed, int64& OutReleasedMassBytes)
{
    OutDestroyed = 0; OutReleasedMassBytes = 0;
    if (!World) { OutError = TEXT("no world"); return false; }
    if (bTestFailDetach) { OutError = TEXT("TEST_INJECTED_DETACH_FAILURE"); return false; }
    TGuardValue<bool> DetachGuard(bDetachInProgress,true);
    FWmsCopperSnapshot Group;
    if (!CaptureLiveSnapshot(World,Group,OutError) || Group.Fingerprint!=CommittedFingerprint)
    {
        bHasCommittedFingerprint=false;
        OutError=TEXT("DETACH_GROUP_CHANGED");
        return false;
    }
    TMap<FString,FString> Expected;
    for (const auto& B:Group.Bodies)
        Expected.Add(B.BodyId,BuildSnapshotFingerprint(TArray<FWmsCopperBody>{B}));
    TMap<AActor*,FString> Membership;
    TSet<AActor*> Retired;
    TArray<AActor*> Targets;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        const FString Id = ZoneBodyPersistence::FindBodyId(*It).ToString();
        if (IsCopperId(Id))
        {
            Targets.Add(*It);
            Membership.Add(*It,Id);
            if (It->IsHidden()) Retired.Add(*It);
        }
    }
    for (AActor* A : Targets)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (DetachProbe) DetachProbe(OutDestroyed);
#endif
        const auto& Id=Membership.FindChecked(A);
        FWmsCopperSnapshot Current;
        if (!IsValid(A) || ZoneBodyPersistence::FindBodyId(A).ToString()!=Id ||
            A->IsHidden()!=Retired.Contains(A) || bHandoffCancelRequested ||
            (!Retired.Contains(A) && (!Expected.Contains(Id) || !CaptureLiveSnapshot(World,Current,OutError,A) ||
             Current.Fingerprint!=Expected.FindChecked(Id))))
        {
            bHasCommittedFingerprint=false;
            OutError=OutDestroyed ? TEXT("DETACH_PARTIAL_QUARANTINE") : TEXT("DETACH_GROUP_CHANGED");
            return false;
        }
        if (UMaterialStateComponent* St = A->FindComponentByClass<UMaterialStateComponent>()) OutReleasedMassBytes += FMath::RoundToInt64(St->GetMassKg() * 1000.0);
        if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(A->GetRootComponent()))
        {
            Root->SetSimulatePhysics(false);
            Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Root->SetComponentTickEnabled(false);
        }
        if (URunePhysicsComponent* Rune = A->FindComponentByClass<URunePhysicsComponent>()) Rune->ReleaseFieldControllers();
        A->SetActorHiddenInGame(true);
        if (!A->Destroy()) {
            OutError=TEXT("DETACH_PARTIAL_QUARANTINE");
            return false;
        }
        ++OutDestroyed;
    }
    // Restore also rejects hidden tags. Check all remaining actors, including
    // any synchronously created by Destroy callbacks.
    bool bTaggedRemaining=false;
    for (TActorIterator<AActor> It(World); It; ++It)
        if (IsCopperId(ZoneBodyPersistence::FindBodyId(*It).ToString())) { bTaggedRemaining=true; break; }
    if (bTaggedRemaining || bHandoffCancelRequested)
    {
        OutError=TEXT("DETACH_PARTIAL_QUARANTINE");
        return false;
    }
    // Clear provider-owned in-memory zone records after detach; durable authority only.
    if (UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>()) Zones->WmsClearZoneMemory(ZoneId);
    return true;
}

bool UWmsCopperRuntimeSubsystem::ApplyRestorePlan(UWorld* World, const TArray<FWmsCopperBody>& Bodies, bool bActivation, FString& OutError)
{
    if (!World) { OutError = TEXT("no world"); return false; }
    UZoneStateSubsystem* Zones = World->GetSubsystem<UZoneStateSubsystem>();
    if (!Zones) { OutError = TEXT("no zone subsystem"); return false; }
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        const FString Id = ZoneBodyPersistence::FindBodyId(*It).ToString();
        if (IsCopperId(Id)) { OutError = FString::Printf(TEXT("copper actor %s already present before restore"), *Id); return false; }
    }
    TArray<AActor*> Spawned;
    TArray<const FWmsCopperBody*> SpawnedBodies;
    auto Abort = [&]() {
        for (AActor* A : Spawned) if (IsValid(A)) { if (UPrimitiveComponent* R = Cast<UPrimitiveComponent>(A->GetRootComponent())) { R->SetSimulatePhysics(false); R->SetCollisionEnabled(ECollisionEnabled::NoCollision); } A->Destroy(); }
        return false;
    };
    int32 StagedIdx = 0;
    for (const FWmsCopperBody& B : Bodies)
    {
        const bool bLive = (B.Role == TEXT("Source") || B.Role == TEXT("Side") || B.Role == TEXT("Chip"));
        if (!bLive) continue;
        if (TestFailRestoreAfterBodies >= 0 && StagedIdx >= TestFailRestoreAfterBodies) { OutError = TEXT("TEST_INJECTED_RESTORE_STAGING_FAILURE"); Abort(); return false; }
        CompoundGeometry::FCompound Shape;
        for (const FWmsCopperPart& P : B.Parts)
        {
            CompoundGeometry::FCompoundPart CP; CP.MaterialId = P.MaterialId; CP.FillFraction = P.FillFraction;
            CP.Poly.V = P.V; CP.Poly.I = P.I; CP.Poly.TriSlot = P.TriSlot;
            Shape.Parts.Add(MoveTemp(CP));
        }
        for (const FWmsCopperField& F : B.Fields)
        {
            SliceField::FMaterialField MF; MF.Family = F.Family; MF.Axis = F.Axis; MF.Origin = F.Origin; MF.ScaleCm = F.ScaleCm; MF.SkinCm = F.SkinCm; MF.Seed = F.Seed;
            for (const auto& E : F.Entries) { SliceGeometry::FCompositionEntry CE; CE.CatalogId = E.CatalogId; CE.Fraction = E.Fraction; CE.Rho = E.Rho; CE.Cp = E.Cp; CE.L = E.L; MF.Entries.Add(CE); }
            Shape.Fields.Add(MoveTemp(MF));
        }
        // SliceKerfChip births use SpawnPieceEx, including the field-derived
        // COM nudge and diagonal inertia scale. Rebuild through the same path.
        const bool bChip=B.Role==TEXT("Chip");
        if (bChip && (Shape.Parts.Num()!=1 || Shape.Fields.Num()!=1 || Shape.Parts[0].FillFraction!=1.f))
        { OutError=TEXT("UNSUPPORTED_CHIP_GEOMETRY"); Abort(); return false; }
        AActor* Actor = bChip
            ? MaterialLabSliceBody::SpawnPieceEx(World,Shape.Parts[0].Poly,FName(*B.MaterialId),Shape.Fields[0],
                B.InternalEnergyJ,FTransform::Identity,0.f)
            : MaterialLabSliceBody::SpawnCompoundPiece(World, Shape, B.InternalEnergyJ);
        if (!Actor) { OutError = FString::Printf(TEXT("staging spawn failed for %s"), *B.BodyId); Abort(); return false; }
        Spawned.Add(Actor); SpawnedBodies.Add(&B);
        if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent()))
        {
            Root->SetSimulatePhysics(false);
            Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Root->SetComponentTickEnabled(false);
        }
        Actor->SetActorHiddenInGame(true);
        Actor->SetActorTickEnabled(false);
        ++StagedIdx;
    }
    // Apply state while staged inactive; all staging must succeed before membership install/publish.
    for (int32 i = 0; i < Spawned.Num(); ++i)
    {
        AActor* Actor = Spawned[i]; const FWmsCopperBody& B = *SpawnedBodies[i];
        UMaterialStateComponent* MatState = Actor->FindComponentByClass<UMaterialStateComponent>();
        URunePhysicsComponent* Rune = Actor->FindComponentByClass<URunePhysicsComponent>();
        UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if (!MatState || !Rune || !Root) { OutError = FString::Printf(TEXT("staged %s missing components"), *B.BodyId); Abort(); return false; }
        if (MatState->Profile.MaterialName.ToString() != B.MaterialId) { OutError = FString::Printf(TEXT("staged %s material mismatch"), *B.BodyId); Abort(); return false; }
        Actor->SetActorScale3D(B.WorldXf.GetScale3D());
        Root->SetWorldLocationAndRotation(B.WorldXf.GetLocation(), B.WorldXf.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
        MatState->Profile.Temperature_K = B.TemperatureK;
        MatState->MassKg = static_cast<float>(B.MassKg);
        Root->SetMassOverrideInKg(NAME_None, static_cast<float>(B.MassKg), true);
        MatState->Profile.InternalEnergy_J = static_cast<float>(B.InternalEnergyJ);
        MatState->JouleCarryJ=B.InternalEnergyJ-double(MatState->Profile.InternalEnergy_J);
        MatState->ApplyHeatEnergy(0.f);
        MatState->SurfaceTemperatureK = B.SurfaceTemperatureK; MatState->CoreTemperatureK = B.CoreTemperatureK;
        MatState->AmbientTemperatureK = B.AmbientK; MatState->bThermalNodesInitialized = B.bThermalNodesInitialized;
        if (B.bThermalNodesInitialized) MatState->EvaluateThermalShock();
        MatState->Profile.OxidationLevel = B.OxidationLevel; MatState->Profile.MagnetizationLevel = B.MagnetizationLevel;
        MatState->Profile.ElectricalConductivity = B.ElectricalConductivity;
        MatState->bIsBurning = B.bIsBurning; MatState->RemainingFuelSeconds = B.RemainingFuelSeconds; MatState->FuelTotalSeconds = B.FuelTotalSeconds;
        if (!Rune->RestoreStoredCharge(B.StoredCharge))
        {
            OutError=TEXT("invalid staged charge");
            Abort();
            return false;
        }
        Rune->ApplyContactHeatDelta(MatState->Profile.Temperature_K - Rune->GetTemperature());
        FRunePhysicsProfile RP = Rune->GetProfile(); RP.Humidity = B.Humidity; Rune->SetProfile(RP);
        Rune->SetMagicInjectionJBySource(B.MagicInjectionJBySource);
        Actor->Tags.AddUnique(TEXT("SliceConserveVolume"));
        Actor->Tags.AddUnique(FName(*(FString(TEXT("ZBID:")) + B.BodyId)));
        if (B.Role == TEXT("Chip")) { Actor->Tags.AddUnique(TEXT("SliceKerfChip")); Root->SetUseCCD(true); }
        if (B.bThermalTarget) Actor->Tags.AddUnique(TEXT("RuneWorldThermalTarget"));
        if (B.bCatalogBody) Actor->Tags.AddUnique(TEXT("RuneCatalogBody"));
        if (B.Role == TEXT("Source")) Actor->Tags.AddUnique(TEXT("TerraTarget"));
        if (UMaterialStatePresentationComponent* Pres = Actor->FindComponentByClass<UMaterialStatePresentationComponent>()) Pres->RefreshState();
    }
    // Commit in-memory record view from the same disk plan.
    TArray<FZoneBodyRecord> Records;
    for (const FWmsCopperBody& B : Bodies)
    {
        FZoneBodyRecord R; R.BodyId = FName(*B.BodyId); R.ParentId = B.ParentId.IsEmpty() ? NAME_None : FName(*B.ParentId);
        R.CutOrdinal = B.CutOrdinal; R.Role = StringToRole(TCHAR_TO_UTF8(*B.Role)); R.MaterialId = FName(*B.MaterialId);
        R.WorldXf = B.WorldXf; R.LinearVelocityCmS = B.LinearVelocityCmS; R.AngularVelocityRadS = B.AngularVelocityRadS;
        R.MassKg = B.MassKg; R.InternalEnergyJ = B.InternalEnergyJ; R.SolidFraction = B.SolidFraction;
        if(R.Role!=EZoneBodyRole::Dust && R.Role!=EZoneBodyRole::Tombstone)
        {
            R.InternalEnergyJ=double(float(B.InternalEnergyJ));
            R.State.JouleCarryJ=B.InternalEnergyJ-R.InternalEnergyJ;
        }
        R.State.StoredCharge = B.StoredCharge; R.State.Humidity = B.Humidity; R.State.TemperatureK = B.TemperatureK;
        R.State.SurfaceTemperatureK = B.SurfaceTemperatureK; R.State.CoreTemperatureK = B.CoreTemperatureK;
        R.State.InjectionJBySource = B.MagicInjectionJBySource;
        R.OxidationLevel = B.OxidationLevel; R.MagnetizationLevel = B.MagnetizationLevel; R.ElectricalConductivity = B.ElectricalConductivity;
        R.bIsBurning = B.bIsBurning; R.RemainingFuelSeconds = B.RemainingFuelSeconds; R.FuelTotalSeconds = B.FuelTotalSeconds;
        R.bNodesInitialized = B.bThermalNodesInitialized; R.AmbientK = B.AmbientK; R.bThermalTarget = B.bThermalTarget; R.bCatalogBody = B.bCatalogBody;
        for (const FWmsCopperPart& P : B.Parts)
        {
            FZonePolyPart ZP; ZP.MaterialId = P.MaterialId; ZP.FillFraction = P.FillFraction; ZP.V = P.V; ZP.I = P.I; ZP.TriSlot = P.TriSlot; R.Parts.Add(MoveTemp(ZP));
        }
        for (const FWmsCopperField& F : B.Fields)
        {
            FZoneFieldPart ZF; ZF.Family = F.Family; ZF.Axis = F.Axis; ZF.Origin = F.Origin; ZF.SkinCm = F.SkinCm; ZF.ScaleCm = F.ScaleCm; ZF.Seed = F.Seed;
            for (const auto& E : F.Entries) { FZoneCompositionEntry ZE; ZE.CatalogId = E.CatalogId; ZE.Fraction = E.Fraction; ZE.Rho = E.Rho; ZE.Cp = E.Cp; ZE.L = E.L; ZF.Entries.Add(ZE); }
            R.Fields.Add(MoveTemp(ZF));
        }
        Records.Add(MoveTemp(R));
    }
    Zones->WmsInstallLoadedRecords(ZoneId, Records);
    // Publish staged actors in one Game Thread step.
    for (int32 i = 0; i < Spawned.Num(); ++i)
    {
        AActor* Actor = Spawned[i]; const FWmsCopperBody& B = *SpawnedBodies[i];
        UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent());
        if (!Root) { OutError = TEXT("staged actor root lost at publish"); Abort(); return false; }
        Root->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Root->SetSimulatePhysics(true);
        Root->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Root->SetComponentTickEnabled(true);
        Actor->SetActorHiddenInGame(false);
        Actor->SetActorTickEnabled(true);
        Root->SetPhysicsLinearVelocity(B.LinearVelocityCmS, false);
        Root->SetPhysicsAngularVelocityInRadians(B.AngularVelocityRadS, false);
    }
    return true;
}

void UWmsCopperRuntimeSubsystem::ReleaseLeaseAsync(std::shared_ptr<wms::HandoffLease> Lease)
{
    if (!Lease) return;
    if (!Worker) {
        Async(EAsyncExecution::ThreadPool, [Lease]() { Lease->Close(); });
        return;
    }
    ++PendingReleases;
    Worker->Enqueue([Worker = Worker, Lease]() {
        Lease->Close();
        FWmsCompletion C; C.Kind = EWmsJobKind::ReleaseLease; C.bOk = true;
        C.ThreadId = int32(FPlatformTLS::GetCurrentThreadId()); C.WorkerOps = 1;
        Worker->Post(std::move(C));
    });
    bWaitingLeaseRelease = true;
}

EWmsDoctrineState UWmsCopperRuntimeSubsystem::LiveStateAfterFailedHandoff(bool bDirty) const
{
    if (bDirty || !bHasReceipt || ProviderFence != LatestReceipt.snapshot_fence || !bHasCommittedFingerprint)
        return EWmsDoctrineState::Active;
    return EWmsDoctrineState::Durable;
}

bool UWmsCopperRuntimeSubsystem::PublishAtomicHandoff(UWorld* World, uint64 Token)
{
    if (bClosing && !IsBoundaryQuiet(World)) bHandoffCancelRequested=true;
    if (State != EWmsDoctrineState::HandoffPending || Token != PendingHandoffToken || !HeldLease || !HeldLease->held())
    {
        EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_STALE_HANDOFF_TOKEN_OR_LEASE");
        if (State == EWmsDoctrineState::HandoffPending)
        {
            bHandoffCancelRequested = false; bHandoffVerifiedPaused = false;
            State = LiveStateAfterFailedHandoff(ProviderFence != LatestReceipt.snapshot_fence);
        }
        return false;
    }
    if (bHandoffCancelRequested)
    {
        EvictRefusedCount++; LastError = TEXT("HANDOFF_CANCELLED_BY_LIVE_MUTATION");
        bHandoffCancelRequested = false; bHasCommittedFingerprint = false;
        State = EWmsDoctrineState::Active;
        return false;
    }
    if (!bHasReceipt) { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_NO_RECEIPT"); State = EWmsDoctrineState::Active; return false; }
    if (LatestReceipt.world_id != TCHAR_TO_UTF8(*WorldId) || LatestReceipt.zone_id != TCHAR_TO_UTF8(*ZoneId.ToString()) ||
        LatestReceipt.revision != StorageRevision || LatestReceipt.snapshot_fence != ProviderFence)
    { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_RECEIPT_BINDING_MISMATCH"); bHasCommittedFingerprint = false; State = EWmsDoctrineState::Active; return false; }
    FString LiveFp, Err;
    if (!ComputeLiveFingerprint(World, LiveFp, Err)) { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_LIVE_CAPTURE:") + Err; State = EWmsDoctrineState::Active; return false; }
    if (!bHasCommittedFingerprint || LiveFp != CommittedFingerprint)
    { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_LIVE_MUTATED"); bHasCommittedFingerprint = false; State = EWmsDoctrineState::Active; return false; }
    int32 Destroyed = 0; int64 MassG = 0;
    if (!DetachLiveActors(World, Err, Destroyed, MassG))
    {
        EvictRefusedCount++; LastError = Err;
        State = Err==TEXT("DETACH_PARTIAL_QUARANTINE") ? EWmsDoctrineState::Quarantined : LiveStateAfterFailedHandoff(false);
        return false;
    }
    if (Destroyed <= 0) { EvictRefusedCount++; LastError = TEXT("EVICTION_REFUSED_NO_LIVE_ACTORS"); State = LiveStateAfterFailedHandoff(false); return false; }
    State = EWmsDoctrineState::Evicted;
    bHandoffCancelRequested = false;
    bHasCommittedFingerprint = false; CommittedFingerprint.Reset();
    // Release lease on worker thread; external writers stay excluded until release executes.
    bHandoffVerifiedPaused = false;
    ReleaseLeaseAsync(std::move(HeldLease));
    UE_LOG(LogWmsCopper, Display, TEXT("WMS eviction linearized: destroyed=%d released_mass_g=%lld revision=%lld fence=%lld"), Destroyed, (long long)MassG, StorageRevision, ProviderFence);
    return true;
}

bool UWmsCopperRuntimeSubsystem::PublishRestorePlan(UWorld* World, uint64 Token)
{
    const bool bActivation = bActivationPublishPending;
    if (!bStagingPlanValid || Token != StagedPlanToken || !HeldLease || !HeldLease->held())
    { LastError = TEXT("RESTORE_REFUSED_STALE_STAGING_OR_LEASE"); State = bActivation ? EWmsDoctrineState::Failed : EWmsDoctrineState::Evicted; return false; }
    FString Err;
    if (!ApplyRestorePlan(World, StagedPlanBodies, bActivation, Err))
    {
        LastError = TEXT("RESTORE_PUBLISH_FAILED:") + Err;
        State = bActivation ? EWmsDoctrineState::Failed : EWmsDoctrineState::Evicted;
        StagedPlanBodies.Reset(); bStagingPlanValid = false;
        ReleaseLeaseAsync(std::move(HeldLease));
        return false;
    }
    StorageRevision = StagedPlanRevision; StorageEpoch = StagedPlanEpoch; ProviderFence = StagedPlanSnapshotFence;
    if (bHasReceipt)
    {
        if (LatestReceipt.revision != StorageRevision || LatestReceipt.epoch != StorageEpoch ||
            LatestReceipt.snapshot_fence != StagedPlanSnapshotFence || LatestReceipt.checksum_sha256 != TCHAR_TO_UTF8(*StagedPlanChecksum))
            bHasReceipt = false;
    }
    FString LiveFp, ErrFp;
    if (ComputeLiveFingerprint(World, LiveFp, ErrFp)) { CommittedFingerprint = LiveFp; bHasCommittedFingerprint = true; }
    else { bHasCommittedFingerprint = false; LastError = ErrFp; }
    State = bHasReceipt ? EWmsDoctrineState::Durable : EWmsDoctrineState::Active;
    StagedPlanBodies.Reset(); bStagingPlanValid = false;
    StagedPlanToken = 0;
    bActivationPublishPending = false; bActivationReady = false;
    // Release lease on worker after atomic publish.
    ReleaseLeaseAsync(std::move(HeldLease));
    UE_LOG(LogWmsCopper, Display, TEXT("WMS restore published: revision=%lld fence=%lld activation=%d"), StorageRevision, ProviderFence, bActivation ? 1 : 0);
    return true;
}

bool UWmsCopperRuntimeSubsystem::ApplyActivationRestore(UWorld* World)
{
    if (!World || World!=GetWorld() || Retirement || IsActivationFailed() || !bSessionHeld) return false;
    if (!bActivationPublishPending) {
        if (bActivationReady && !bActivationHadSnapshot) {
            if (!HeldLease || !HeldLease->held()) { FailActive(TEXT("BOOTSTRAP_LEASE_LOST")); return false; }
            bActivationReady = false;
            ReleaseLeaseAsync(std::move(HeldLease));
        }
        return true;
    }
    if (!bStagingPlanValid) {
        ReleaseLeaseAsync(std::move(HeldLease));
        FailActive(TEXT("RESTORE_PLAN_MISSING")); return false;
    }
    const uint64 Token = StagedPlanToken;
    return PublishRestorePlan(World, Token);
}

void UWmsCopperRuntimeSubsystem::FailActive(const FString& Why)
{
    State = EWmsDoctrineState::Failed; LastError = Why; bActivationReady = false; bActivationPublishPending = false;
    UE_LOG(LogWmsCopper, Error, TEXT("WMS runtime failed: %s"), *Why);
}

void UWmsCopperRuntimeSubsystem::Poll(UWorld* World)
{
    if (bDetachInProgress || !Worker || !World || World != GetWorld()) return;
    if (bClosing && State!=EWmsDoctrineState::Evicted && !IsBoundaryQuiet(World)) CancelManagedClose();
    std::vector<FWmsCompletion> Cs = Worker->Take();
    for (FWmsCompletion& C : Cs)
    {
        WorkerStorageOps += C.WorkerOps; LastWorkerThreadId = C.ThreadId;
        LastCanonicalBytes = C.CanonicalBytes; LastRawBytes = C.RawBytes;
        if (C.Kind == EWmsJobKind::ReleaseLease) {
            check(PendingReleases > 0);
            bWaitingLeaseRelease = --PendingReleases > 0;
            bLeaseHeld = bWaitingLeaseRelease || HeldLease != nullptr;
            continue;
        }
        check(PendingRequestCount > 0);
        --PendingRequestCount;
        if (C.Session != SessionSerial)
        {
            ReleaseLeaseAsync(C.Lease);
            if (C.SessionLease && Worker) { auto S = C.SessionLease; Worker->Enqueue([S]() { S->Close(); }); }
            continue;
        }
        if (C.Kind == EWmsJobKind::Activation)
        {
            if (C.Token != StagedPlanToken)
            {
                ReleaseLeaseAsync(C.Lease);
                if (C.SessionLease && Worker) { auto S = C.SessionLease; Worker->Enqueue([S]() { S->Close(); }); }
                continue;
            }
            if (!C.bOk)
            {
                if (C.SessionLease && Worker) { auto S = C.SessionLease; Worker->Enqueue([S]() { S->Close(); }); }
                FailActive(C.Error); continue;
            }
            HeldSessionLease = C.SessionLease; bSessionHeld = HeldSessionLease && HeldSessionLease->held();
            if (C.Open.kind == wms::RecoveryKind::BOOTSTRAP)
            {
                HeldLease = std::move(C.Lease);
                bLeaseHeld = HeldLease && HeldLease->held();
                if (!bLeaseHeld || !bSessionHeld) { FailActive(TEXT("LEASE_MISSING")); continue; }
                bActivationHadSnapshot = false; bStagingPlanValid = false; bActivationPublishPending = false; bActivationReady = true;
                State = EWmsDoctrineState::Active; StorageRevision = 0; StorageEpoch = 1; ProviderFence = 0; bHasReceipt = false; bHasCommittedFingerprint = false;
            }
            else
            {
                bActivationHadSnapshot = true; StagedPlanBodies = MoveTemp(C.Bodies); StagedPlanSnapshotFence = C.MetaFence;
                StagedPlanEpoch = C.MetaEpoch; StagedPlanRevision = C.MetaRevision; StagedPlanChecksum = C.Checksum;
                bStagingPlanValid = true; bActivationPublishPending = true; bActivationReady = true; StagedPlanToken = C.Token;
                HeldLease = C.Lease; bLeaseHeld = HeldLease && HeldLease->held();
                StorageRevision = C.MetaRevision; StorageEpoch = C.MetaEpoch; ProviderFence = C.MetaFence;
                State = EWmsDoctrineState::Loading;
            }
            continue;
        }
        if (C.Kind == EWmsJobKind::Commit)
        {
            if (C.Token != PendingCommitToken) continue;
            bCommitInFlight = false;
            if (C.bOk && C.Commit.committed && C.Commit.has_receipt)
            {
                LatestReceipt = C.Receipt; bHasReceipt = true;
                StorageRevision = C.MetaRevision; StorageEpoch = C.MetaEpoch;
                CommittedFingerprint = PendingCommitFingerprint;
                bHasCommittedFingerprint = !CommittedFingerprint.IsEmpty();
                CommitSuccessCount++;
                if (bHasCommittedFingerprint && ProviderFence == LatestReceipt.snapshot_fence && !bPendingRecapture) State = EWmsDoctrineState::Durable;
                else State = EWmsDoctrineState::Active;
                LastError.Reset();
            }
            else
            {
                CommitRefusedCount++; LastError = C.Error;
                State = EWmsDoctrineState::Active; bPendingRecapture = false;
                UE_LOG(LogWmsCopper, Warning, TEXT("WMS commit refused/failed: %s"), *LastError);
            }
            PendingCommitFingerprint.Reset();
            if (bPendingRecapture && State != EWmsDoctrineState::Failed && State != EWmsDoctrineState::Evicted)
            {
                bPendingRecapture = false;
                RequestCaptureCommit(World, ZoneId);
            }
            continue;
        }
        if (C.Kind == EWmsJobKind::Handoff)
        {
            if (C.Token != PendingJobToken || State != EWmsDoctrineState::HandoffPending)
            {
                ReleaseLeaseAsync(C.Lease);
                bHandoffCancelRequested = false;
                if (State == EWmsDoctrineState::HandoffPending)
                    State = LiveStateAfterFailedHandoff(ProviderFence != LatestReceipt.snapshot_fence);
                continue;
            }
            if (!C.bOk || !C.Lease)
            {
                EvictRefusedCount++; LastError = C.Error;
                ReleaseLeaseAsync(C.Lease);
                HeldLease.reset(); bLeaseHeld = false;
                bHandoffCancelRequested = false;
                State = LiveStateAfterFailedHandoff(ProviderFence != LatestReceipt.snapshot_fence);
                continue;
            }
            HeldLease = C.Lease; bLeaseHeld = HeldLease && HeldLease->held();
            if (bTestPauseHandoff && !bHandoffCancelRequested)
            {
                bHandoffVerifiedPaused = true;
                continue;
            }
            bHandoffVerifiedPaused = false;
            if (!PublishAtomicHandoff(World, C.Token))
            {
                auto Lease = HeldLease; HeldLease.reset(); bLeaseHeld = false;
                ReleaseLeaseAsync(Lease);
            }
            continue;
        }
        if (C.Kind == EWmsJobKind::Restore)
        {
            if (C.Token != PendingJobToken || State != EWmsDoctrineState::Restoring)
            {
                ReleaseLeaseAsync(C.Lease);
                continue;
            }
            if (!C.bOk || !C.Lease)
            {
                LastError = C.Error; State = EWmsDoctrineState::Evicted;
                ReleaseLeaseAsync(C.Lease);
                HeldLease.reset(); bLeaseHeld = false;
                UE_LOG(LogWmsCopper, Error, TEXT("WMS restore read failed: %s"), *LastError);
                continue;
            }
            StagedPlanBodies = MoveTemp(C.Bodies); StagedPlanSnapshotFence = C.MetaFence; StagedPlanEpoch = C.MetaEpoch;
            StagedPlanRevision = C.MetaRevision; StagedPlanChecksum = C.Checksum; bStagingPlanValid = true; StagedPlanToken = C.Token;
            HeldLease = C.Lease; bLeaseHeld = HeldLease && HeldLease->held();
            bActivationPublishPending = false;
            if (!PublishRestorePlan(World, C.Token))
            {
                ReleaseLeaseAsync(std::move(HeldLease));
            }
            continue;
        }
    }
    if (bHandoffVerifiedPaused && (!bTestPauseHandoff || bHandoffCancelRequested) && State == EWmsDoctrineState::HandoffPending)
    {
        bHandoffVerifiedPaused = false;
        if (!PublishAtomicHandoff(World, PendingJobToken))
        {
            auto Lease = HeldLease; HeldLease.reset(); bLeaseHeld = false;
            ReleaseLeaseAsync(Lease);
        }
    }
    AdvanceManagedClose(World);
}

FWmsWriteScope::FWmsWriteScope(AActor* Actor)
{
#if WITH_DEV_AUTOMATION_TESTS
    if (!GIsAutomationTesting || !Actor) return;
    if (!IsInGameThread()) return; // worker code must never access actors, GT-only admission
    UWorld* W=Actor->GetWorld();
    auto* Owner=UWmsCopperRuntimeSubsystem::Get(W);
    if (!Owner || Owner->State==EWmsDoctrineState::Inactive) return;
    const auto Id=ZoneBodyPersistence::FindBodyId(Actor);
    if (Id.IsNone() || !IsCopperId(Id.ToString())) return;
    auto* Zones=W->GetSubsystem<UZoneStateSubsystem>();
    bAllowed=Zones && Zones->ResolveZoneId()==Owner->ZoneId &&
        Owner->IsSessionHeld() && Owner->IsAuthorityActive() && !Owner->bClosing;
    if (!bAllowed) return;
    Sub=Owner;
    Session=Owner->SessionSerial;
    ++Sub->InFlightWriters;
#endif
}
FWmsWriteScope::~FWmsWriteScope()
{
    if (Sub)
    {
        check(IsInGameThread() && Sub->InFlightWriters>0 && Sub->SessionSerial==Session);
        --Sub->InFlightWriters;
    }
}

FGuid UWmsCopperRuntimeSubsystem::QueueVelocityChange(AActor* Body, const FVector& DeltaCmS)
{
    if (!IsInGameThread() || !IsWmsEnabledByConfig() || !IsValid(Body) || Body->GetWorld()!=GetWorld() ||
        !GetWorld() || GetWorld()->bIsTearingDown || Body->IsHidden() || !IsSessionHeld() ||
        !IsAuthorityActive() || bClosing || bCommitInFlight || bActivationReady || Retirement ||
        DeltaCmS.ContainsNaN() || DeltaCmS.IsZero() || QueuedVelocity.Num()>=64) return {};
    const FName Id=ZoneBodyPersistence::FindBodyId(Body);
    auto* P=Cast<UPrimitiveComponent>(Body->GetRootComponent());
    if (!IsCopperId(Id.ToString()) || !P || !P->IsSimulatingPhysics()) return {};
    FWmsWriteScope Admission(Body);
    if (!Admission.Allowed()) return {};
    const FGuid Key=FGuid::NewGuid();
    QueuedVelocity.Add(Key,FVelocityReservation{Body,P,Id,DeltaCmS,SessionSerial});
    GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(
        this,&UWmsCopperRuntimeSubsystem::DeliverVelocityChange,Key));
    return Key;
}

bool UWmsCopperRuntimeSubsystem::CancelVelocityChange(const FGuid& Key)
{
    return IsInGameThread() && QueuedVelocity.Remove(Key)==1;
}

void UWmsCopperRuntimeSubsystem::DeliverVelocityChange(FGuid Key)
{
    check(IsInGameThread());
    const FVelocityReservation* Entry=QueuedVelocity.Find(Key);
    if (!Entry) return; // already cancelled
    const auto Job=*Entry;
    auto* Body=Job.Actor.Get();
    auto* P=Job.Primitive.Get();
    // An undeliverable command remains reserved until explicitly cancelled.
    if (!Body || !P || !GetWorld() || GetWorld()->bIsTearingDown || Body->GetWorld()!=GetWorld() ||
        Body->GetRootComponent()!=P || Body->IsHidden() || !P->IsSimulatingPhysics() ||
        Job.Session!=SessionSerial || ZoneBodyPersistence::FindBodyId(Body)!=Job.BodyId ||
        !IsWmsEnabledByConfig() || !IsSessionHeld() || !IsAuthorityActive() || bClosing || Retirement)
    {
        LastError=TEXT("QUEUED_VELOCITY_STALE");
        return;
    }
    FWmsWriteScope Admission(Body);
    if (!Admission.Allowed()) { LastError=TEXT("QUEUED_VELOCITY_REFUSED"); return; }
    P->AddImpulse(Job.DeltaCmS,NAME_None,true);
    NotifyLiveMutation(GetWorld(),Job.BodyId);
    QueuedVelocity.Remove(Key);
}

bool UWmsCopperRuntimeSubsystem::IsBoundaryQuiet(UWorld* W) const
{
    if (!W || W!=GetWorld() || W->bInTick || W->bIsTearingDown || !QueuedVelocity.IsEmpty() || InFlightWriters!=0) return false;
    auto* Scene=W->GetPhysicsScene();
    return Scene && Scene->IsCompletionEventComplete() &&
        Scene->GetSolver() && Scene->GetSolver()->IsPendingTasksComplete() &&
        (!bClosing || W->GetTimeSeconds()==CloseWorldTime);
}

bool UWmsCopperRuntimeSubsystem::RequestManagedClose(UWorld* W)
{
    if (bClosing || !IsWmsEnabledByConfig() || !IsBoundaryQuiet(W) || !IsSessionHeld() ||
        !IsAuthorityActive() || bCommitInFlight || bActivationReady || PendingRequestCount || PendingReleases)
        return false;
    // The test owner keeps the world between ticks until the terminal result.
    CloseWorldTime=W->GetTimeSeconds();
    bClosing=true;
    bCloseCommitSubmitted=false;
    bCloseHandoffSubmitted=false;
    bManagedDetached=false;
    LastError.Reset();
    if (!RequestCaptureCommit(W,ZoneId)) { bClosing=false; return false; }
    bCloseCommitSubmitted=true;
    return true;
}

bool UWmsCopperRuntimeSubsystem::CancelManagedClose()
{
    if (bDetachInProgress || !bClosing || bManagedDetached || State==EWmsDoctrineState::Evicted || Retirement) return false;
    // The worker may still publish an older revision. Keep that receipt for
    // sequencing, but never certify live state after reopening admission.
    if (bCommitInFlight) PendingCommitFingerprint.Reset();
    if (State==EWmsDoctrineState::HandoffPending)
    {
        bHasCommittedFingerprint=false;
        bHandoffCancelRequested=true;
    }
    bClosing=false;
    LastError=TEXT("MANAGED_CLOSE_CANCELLED");
    return true;
}

void UWmsCopperRuntimeSubsystem::AdvanceManagedClose(UWorld* W)
{
    if (!bClosing || Retirement) return;
    if (State==EWmsDoctrineState::Evicted)
    {
        if (PendingReleases || PendingRequestCount || bLeaseHeld || InFlightWriters) return;
        bManagedDetached=true;
        ShutdownRuntime(W);
        return;
    }
    if (!IsBoundaryQuiet(W))
    {
        CancelManagedClose();
        LastError=TEXT("MANAGED_CLOSE_BOUNDARY_LOST");
        return;
    }
    if (bCommitInFlight || State==EWmsDoctrineState::HandoffPending) return;
    if (!bCloseHandoffSubmitted && State==EWmsDoctrineState::Durable && RequestEvict(W))
    {
        bCloseHandoffSubmitted=true;
        return;
    }
    bClosing=false;
    if (LastError.IsEmpty()) LastError=TEXT("MANAGED_CLOSE_REFUSED");
}

void UWmsCopperRuntimeSubsystem::NotifyCutMutation(UWorld* World)
{
    const auto Before = ProviderFence;
    NotifyLiveMutation(World, FName(kCopperRootId));
    if (Before != ProviderFence) bNextCommitIsCut = true;
}
void WmsCopperNotifyActor(AActor* Actor)
{
#if WITH_DEV_AUTOMATION_TESTS
    if (!Actor || !GIsAutomationTesting) return;
    auto* W = Actor->GetWorld();
    auto* Sub = UWmsCopperRuntimeSubsystem::Get(W);
    if (!Sub || !Sub->IsSessionHeld()) return;
    auto* Zones = W->GetSubsystem<UZoneStateSubsystem>();
    if (!Zones || !UWmsCopperRuntimeSubsystem::IsWmsActiveForWorld(W, Zones->ResolveZoneId())) return;
    const auto Id = ZoneBodyPersistence::FindBodyId(Actor);
    if (!Id.IsNone() && IsCopperId(Id.ToString())) Sub->NotifyLiveMutation(W, Id);
#endif
}
void WmsCopperNotifyMutation(UWorld* World, FName BodyId)
{
    if (UWmsCopperRuntimeSubsystem* Sub = UWmsCopperRuntimeSubsystem::Get(World)) Sub->NotifyLiveMutation(World, BodyId);
}
void WmsCopperNotifyCutCompleted(UWorld* World)
{
    if (UWmsCopperRuntimeSubsystem* Sub = UWmsCopperRuntimeSubsystem::Get(World)) Sub->NotifyCutMutation(World);
}
