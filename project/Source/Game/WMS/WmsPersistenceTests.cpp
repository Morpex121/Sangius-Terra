// TL-DS stage 01 persistence regressions.
// Direct DurableStore tests use isolated slots under Saved/WmsCopperTests and
// pin the full-snapshot storage guarantees (no delta chain exists in the native
// format). The runtime test pins snapshot immutability, slot binding and the
// capacity-one coalescing commit queue.
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "World/ZoneStateSubsystem.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStateComponent.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "WMS/wms_storage.h"
#include "WMS/wms_envelope.h"
#include "WMS/wms_json.h"
#include "WMS/WmsCopperRuntime.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace WmsPersistenceTest
{
constexpr double WmsPersistTol = 1.e-6;

FString WmsPersistF(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
std::string WmsPersistU(const FString& S) { return std::string(TCHAR_TO_UTF8(*S)); }

FString WmsPersistMakeRoot(const TCHAR* Tag)
{
    const FString G = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WmsCopperTests"), FString::Printf(TEXT("TL01_%s_%s"), Tag, *G)));
}
FString WmsPersistMakeWorld(const TCHAR* Tag)
{
    return FString::Printf(TEXT("%s_%s"), Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
}
FString WmsPersistMakeZone(const TCHAR* Tag)
{
    return FString::Printf(TEXT("%s_%s"), Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits));
}
FString WmsPersistTx() { return FString(TEXT("tx-")) + FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower); }

struct FWmsPersistCleanup
{
    TArray<FString> Roots;
    ~FWmsPersistCleanup() { for (const FString& R : Roots) IFileManager::Get().DeleteDirectory(*R, false, true); }
    void Add(const FString& R) { Roots.Add(R); }
};

bool WmsPersistNear(double A, double B, double Tol = WmsPersistTol)
{
    return FMath::Abs(A - B) <= Tol * FMath::Max(1.0, FMath::Max(FMath::Abs(A), FMath::Abs(B)));
}

bool WmsPersistWriteFile(const FString& Path, const std::string& Bytes)
{
    TArray<uint8> Arr;
    Arr.Append(reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size()));
    return FFileHelper::SaveArrayToFile(Arr, *Path);
}

std::string WmsPersistReadFile(const FString& Path)
{
    TArray<uint8> Arr;
    if (!FFileHelper::LoadFileToArray(Arr, *Path)) return std::string();
    return std::string(reinterpret_cast<const char*>(Arr.GetData()), static_cast<size_t>(Arr.Num()));
}

bool WmsPersistCopySlot(const FString& SrcDir, const FString& DstDir)
{
    IFileManager::Get().MakeDirectory(*DstDir, true);
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(SrcDir, TEXT("*")), true, false);
    for (const FString& F : Files)
    {
        if (IFileManager::Get().Copy(*FPaths::Combine(DstDir, F), *FPaths::Combine(SrcDir, F), true, true) != COPY_OK) return false;
    }
    return true;
}

int32 WmsPersistCountFiles(const FString& Dir, const TCHAR* Pattern)
{
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(Dir, Pattern), true, false);
    return Files.Num();
}

FString WmsPersistSlotPath(const std::string& ZoneDir, const std::string& File)
{
    return FPaths::Combine(WmsPersistF(ZoneDir), WmsPersistF(File));
}

FWmsCopperBody WmsPersistLiveBody(const FString& Id, double MassKg, double EnergyJ, float TempK)
{
    FWmsCopperBody B;
    B.BodyId = Id;
    B.Role = TEXT("Source");
    B.MaterialId = TEXT("Copper");
    B.WorldXf = FTransform(FRotator(3.f, 12.f, 0.f), FVector(4850.0, 1750.0, 390.0), FVector(1.0, 1.0, 1.0));
    B.LinearVelocityCmS = FVector(15.0, -3.0, 8.0);
    B.AngularVelocityRadS = FVector(0.1, 0.2, -0.3);
    B.MassKg = MassKg;
    B.InternalEnergyJ = EnergyJ;
    B.SolidFraction = 0.75f;
    B.StoredCharge = 12.f;
    B.Humidity = 0.37f;
    B.TemperatureK = TempK;
    B.SurfaceTemperatureK = TempK - 1.f;
    B.CoreTemperatureK = TempK + 2.f;
    B.MagicInjectionJBySource.Add(FName(TEXT("Cast")), 2500.f);
    B.MagicInjectionJBySource.Add(FName(TEXT("Contact")), 125.5f);
    B.OxidationLevel = 0.1f;
    B.MagnetizationLevel = 0.05f;
    B.ElectricalConductivity = 58.f;
    B.bIsBurning = false;
    B.RemainingFuelSeconds = 42.5f;
    B.FuelTotalSeconds = 120.f;
    B.bThermalNodesInitialized = true;
    B.AmbientK = 293.15f;
    B.bThermalTarget = true;
    B.bCatalogBody = false;

    FWmsCopperPart P;
    P.MaterialId = FName(TEXT("Copper"));
    P.FillFraction = 1.0;
    P.V = { FVector(0.0, 0.0, 0.0), FVector(10.0, 0.0, 0.0), FVector(0.0, 10.0, 0.0), FVector(0.0, 0.0, 10.0) };
    P.I = { 0, 1, 2, 0, 1, 3, 0, 2, 3, 1, 2, 3 };
    P.TriSlot = { 0, 0, 0, 0 };
    B.Parts.Add(P);

    FWmsCopperField F;
    F.Family = FName(TEXT("cone"));
    F.Axis = FVector(0.0, 0.0, 1.0);
    F.Origin = FVector(0.0, 0.0, 0.0);
    F.SkinCm = 1.f;
    F.ScaleCm = 10.f;
    F.Seed = 1337;
    FWmsCopperFieldEntry E;
    E.CatalogId = FName(TEXT("copper"));
    E.Fraction = 1.f;
    E.Rho = 8.96f;
    E.Cp = 385.f;
    E.L = 205.f;
    F.Entries.Add(E);
    B.Fields.Add(F);
    return B;
}

TArray<FWmsCopperBody> WmsPersistCutBodies(double Side0Mass, double Side1Mass, double DustMass)
{
    TArray<FWmsCopperBody> Bodies;
    FWmsCopperBody Root = WmsPersistLiveBody(TEXT("TT5_Copper"), 11.0, 1200.0, 310.f);
    Root.Role = TEXT("Tombstone");
    Root.Parts.Reset();
    Root.Fields.Reset();
    Root.SolidFraction = 0.f;
    Root.Humidity = 0.f;
    Root.MassKg = 0.0;
    Root.InternalEnergyJ = 0.0;
    Bodies.Add(Root);

    FWmsCopperBody S0 = WmsPersistLiveBody(TEXT("TT5_Copper.c1.s0"), Side0Mass, 500.0, 305.f);
    S0.Role = TEXT("Side");
    S0.ParentId = TEXT("TT5_Copper");
    S0.CutOrdinal = 1;
    Bodies.Add(S0);

    FWmsCopperBody S1 = WmsPersistLiveBody(TEXT("TT5_Copper.c1.s1"), Side1Mass, 600.0, 306.f);
    S1.Role = TEXT("Side");
    S1.ParentId = TEXT("TT5_Copper");
    S1.CutOrdinal = 1;
    Bodies.Add(S1);

    FWmsCopperBody Dust;
    Dust.BodyId = TEXT("TT5_Copper.c1.dust");
    Dust.ParentId = TEXT("TT5_Copper");
    Dust.CutOrdinal = 1;
    Dust.Role = TEXT("Dust");
    Dust.MaterialId = TEXT("Copper");
    Dust.MassKg = DustMass;
    Dust.InternalEnergyJ = 100.0;
    Dust.SolidFraction = 0.f;
    Dust.Humidity = 0.f;
    Dust.TemperatureK = 300.f;
    Dust.SurfaceTemperatureK = 300.f;
    Dust.CoreTemperatureK = 300.f;
    Dust.AmbientK = 293.15f;
    Bodies.Add(Dust);
    return Bodies;
}

struct FWmsPersistSpec
{
    double Mass = 11.0;
    double Energy = 1000.0;
    float Temp = 300.f;
    float Humidity = 0.2f;
    float Charge = 12.f;
    float Solid = 0.75f;
    float RemainingFuel = 42.5f;
    float FuelTotal = 120.f;
    float Oxidation = 0.1f;
    float Magnetization = 0.05f;
    float Conductivity = 58.f;
    float MagicCast = 2500.f;
    float MagicContact = 125.5f;
    FVector LinearVelocity = FVector(15.0, -3.0, 8.0);
    FVector AngularVelocity = FVector(0.1, 0.2, -0.3);
    FVector Location = FVector(4850.0, 1750.0, 390.0);
    bool bBurning = false;
};

FWmsPersistSpec WmsPersistSpecForRevision(int64 Revision)
{
    FWmsPersistSpec S;
    S.Mass = 11.0 + 0.125 * static_cast<double>(Revision);
    S.Energy = 1000.0 + 17.5 * static_cast<double>(Revision);
    S.Temp = 300.f + static_cast<float>(Revision);
    S.Humidity = static_cast<float>(Revision) / 200.f;
    S.Charge = 12.f + 0.1f * static_cast<float>(Revision);
    S.Solid = 1.0f - 0.002f * static_cast<float>(Revision);
    S.RemainingFuel = 120.f - 0.25f * static_cast<float>(Revision);
    S.FuelTotal = 120.f;
    S.Oxidation = 0.001f * static_cast<float>(Revision);
    S.Magnetization = 0.05f + 0.0005f * static_cast<float>(Revision);
    S.Conductivity = 58.f + 0.01f * static_cast<float>(Revision);
    S.MagicCast = 2500.f + 3.f * static_cast<float>(Revision);
    S.MagicContact = 125.5f;
    S.LinearVelocity = FVector(1.5 * static_cast<double>(Revision), -0.5 * static_cast<double>(Revision), 0.25 * static_cast<double>(Revision));
    S.AngularVelocity = FVector(0.1, 0.2 + 0.001 * static_cast<double>(Revision), -0.3);
    S.Location = FVector(4850.0 + static_cast<double>(Revision), 1750.0, 390.0 + 0.5 * static_cast<double>(Revision));
    S.bBurning = (Revision % 2) == 0;
    return S;
}

FWmsCopperBody WmsPersistLiveBodyForSpec(const FString& Id, const FWmsPersistSpec& S)
{
    FWmsCopperBody B = WmsPersistLiveBody(Id, S.Mass, S.Energy, S.Temp);
    B.Humidity = S.Humidity;
    B.StoredCharge = S.Charge;
    B.SolidFraction = S.Solid;
    B.RemainingFuelSeconds = S.RemainingFuel;
    B.FuelTotalSeconds = S.FuelTotal;
    B.OxidationLevel = S.Oxidation;
    B.MagnetizationLevel = S.Magnetization;
    B.ElectricalConductivity = S.Conductivity;
    B.LinearVelocityCmS = S.LinearVelocity;
    B.AngularVelocityRadS = S.AngularVelocity;
    B.WorldXf = FTransform(FRotator(3.f, 12.f, 0.f), S.Location, FVector(1.0, 1.0, 1.0));
    B.MagicInjectionJBySource.Add(FName(TEXT("Cast")), S.MagicCast);
    B.MagicInjectionJBySource.Add(FName(TEXT("Contact")), S.MagicContact);
    B.bIsBurning = S.bBurning;
    return B;
}

TArray<FWmsCopperBody> WmsPersistBodiesForRevision(int64 Revision)
{
    TArray<FWmsCopperBody> Bodies;
    Bodies.Add(WmsPersistLiveBodyForSpec(TEXT("TT5_Copper"), WmsPersistSpecForRevision(Revision)));
    return Bodies;
}

bool WmsPersistBuild(const TArray<FWmsCopperBody>& Bodies, const FString& World, const FString& Zone,
                     int64 Epoch, const FString& Tx, const TCHAR* Kind, int64 Base, int64 Rev, int64 Fence,
                     std::string& OutRaw)
{
    std::string Err;
    return WmsTestBuildEnvelopeRaw(Bodies, World, Zone, Epoch, Tx, FString(Kind), Base, Rev, Fence, OutRaw, Err);
}

const wms::JValue* WmsPersistFindBody(const wms::ParsedEnvelope& Env, const std::string& Id)
{
    const wms::JValue* Payload = Env.doc.Find("payload");
    if (!Payload) return nullptr;
    const wms::JValue* Bodies = Payload->Find("bodies");
    if (!Bodies || Bodies->type != wms::JValue::Type::Array) return nullptr;
    for (const wms::JValue& B : Bodies->arr)
    {
        const wms::JValue* IdV = B.Find("body_id");
        if (IdV && IdV->type == wms::JValue::Type::String && IdV->str == Id) return &B;
    }
    return nullptr;
}

int32 WmsPersistBodyCount(const wms::ParsedEnvelope& Env)
{
    const wms::JValue* Payload = Env.doc.Find("payload");
    const wms::JValue* Bodies = Payload ? Payload->Find("bodies") : nullptr;
    return (Bodies && Bodies->type == wms::JValue::Type::Array) ? static_cast<int32>(Bodies->arr.size()) : -1;
}

bool WmsPersistNum(const wms::JValue& Obj, const char* Key, double& Out)
{
    const wms::JValue* V = Obj.Find(Key);
    if (!V || V->type != wms::JValue::Type::Number) return false;
    Out = V->number_is_int ? static_cast<double>(V->number_int) : V->number_double;
    return true;
}

bool WmsPersistVec(const wms::JValue& Obj, const char* Key, double& X, double& Y, double& Z)
{
    const wms::JValue* V = Obj.Find(Key);
    if (!V || V->type != wms::JValue::Type::Array || V->arr.size() != 3) return false;
    auto Num = [](const wms::JValue& J, double& D) -> bool
    {
        if (J.type != wms::JValue::Type::Number) return false;
        D = J.number_is_int ? static_cast<double>(J.number_int) : J.number_double;
        return true;
    };
    return Num(V->arr[0], X) && Num(V->arr[1], Y) && Num(V->arr[2], Z);
}

bool WmsPersistBool(const wms::JValue& Obj, const char* Key, bool& Out)
{
    const wms::JValue* V = Obj.Find(Key);
    if (!V || V->type != wms::JValue::Type::Bool) return false;
    Out = V->boolean;
    return true;
}

bool WmsPersistNestedNum(const wms::JValue& Obj, const char* Key, double& Out)
{
    const wms::JValue* Child = Obj.Find(Key);
    if (!Child || Child->type != wms::JValue::Type::Object) return false;
    return WmsPersistNum(*Child, "value", Out);
}

bool WmsPersistMapValueNum(const wms::JValue& Obj, const char* MapKey, const char* EntryKey, double& Out)
{
    const wms::JValue* MapField = Obj.Find(MapKey);
    if (!MapField || MapField->type != wms::JValue::Type::Object) return false;
    const wms::JValue* Value = MapField->Find("value");
    if (!Value || Value->type != wms::JValue::Type::Object) return false;
    return WmsPersistNum(*Value, EntryKey, Out);
}

void WmsPersistVerifyLiveBody(FAutomationTestBase& T, const wms::ParsedEnvelope& Env, const std::string& Id,
                              const FWmsPersistSpec& S, const TCHAR* Label)
{
    const wms::JValue* Body = WmsPersistFindBody(Env, Id);
    if (!T.TestNotNull(FString::Printf(TEXT("%s: body %hs present"), Label, Id.c_str()), Body)) return;
    double D = 0.0;
    bool Bl = false;
    T.TestEqual(FString::Printf(TEXT("%s: role"), Label), WmsPersistF((*Body->Find("role")).str), FString(TEXT("Source")));
    T.TestTrue(FString::Printf(TEXT("%s: composition material"), Label), WmsPersistF((*Body->Find("material_id")).str) == FString(TEXT("Copper")));
    const wms::JValue* Parts = Body->Find("parts");
    T.TestTrue(FString::Printf(TEXT("%s: one composition part"), Label), Parts && Parts->type == wms::JValue::Type::Array && Parts->arr.size() == 1);
    if (Parts && Parts->arr.size() == 1)
    {
        const wms::JValue& Part = Parts->arr[0];
        T.TestTrue(FString::Printf(TEXT("%s: part material/fill"), Label),
            Part.Find("material_id") && WmsPersistF(Part.Find("material_id")->str) == FString(TEXT("Copper")) &&
            WmsPersistNum(Part, "fill_fraction", D) && WmsPersistNear(D, 1.0));
    }
    T.TestTrue(FString::Printf(TEXT("%s: mass_kg"), Label), WmsPersistNum(*Body, "mass_kg", D) && WmsPersistNear(D, S.Mass));
    T.TestTrue(FString::Printf(TEXT("%s: internal_energy_j"), Label), WmsPersistNum(*Body, "internal_energy_j", D) && WmsPersistNear(D, S.Energy));
    T.TestTrue(FString::Printf(TEXT("%s: solid_fraction"), Label), WmsPersistNum(*Body, "solid_fraction", D) && WmsPersistNear(D, S.Solid));
    const wms::JValue* State = Body->Find("state");
    T.TestTrue(FString::Printf(TEXT("%s: state object"), Label), State && State->type == wms::JValue::Type::Object);
    if (State)
    {
        T.TestTrue(FString::Printf(TEXT("%s: stored_charge"), Label), WmsPersistNum(*State, "stored_charge", D) && WmsPersistNear(D, S.Charge));
        T.TestTrue(FString::Printf(TEXT("%s: temperature_k"), Label), WmsPersistNum(*State, "temperature_k", D) && WmsPersistNear(D, S.Temp));
    }
    T.TestTrue(FString::Printf(TEXT("%s: remaining_fuel_seconds"), Label), WmsPersistNum(*Body, "remaining_fuel_seconds", D) && WmsPersistNear(D, S.RemainingFuel));
    T.TestTrue(FString::Printf(TEXT("%s: fuel_total_seconds"), Label), WmsPersistNum(*Body, "fuel_total_seconds", D) && WmsPersistNear(D, S.FuelTotal));
    T.TestTrue(FString::Printf(TEXT("%s: oxidation_level"), Label), WmsPersistNum(*Body, "oxidation_level", D) && WmsPersistNear(D, S.Oxidation));
    T.TestTrue(FString::Printf(TEXT("%s: magnetization_level"), Label), WmsPersistNum(*Body, "magnetization_level", D) && WmsPersistNear(D, S.Magnetization));
    T.TestTrue(FString::Printf(TEXT("%s: electrical_conductivity"), Label), WmsPersistNum(*Body, "electrical_conductivity", D) && WmsPersistNear(D, S.Conductivity));
    T.TestTrue(FString::Printf(TEXT("%s: is_burning"), Label), WmsPersistBool(*Body, "is_burning", Bl) && Bl == S.bBurning);
    if (State)
    {
        T.TestTrue(FString::Printf(TEXT("%s: humidity"), Label), WmsPersistNestedNum(*State, "humidity", D) && WmsPersistNear(D, S.Humidity));
        T.TestTrue(FString::Printf(TEXT("%s: magic Cast"), Label), WmsPersistMapValueNum(*State, "magic_injection_j_by_source", "Cast", D) && WmsPersistNear(D, S.MagicCast));
        T.TestTrue(FString::Printf(TEXT("%s: magic Contact"), Label), WmsPersistMapValueNum(*State, "magic_injection_j_by_source", "Contact", D) && WmsPersistNear(D, S.MagicContact));
        const wms::JValue* Em = State->Find("em_fields");
        T.TestTrue(FString::Printf(TEXT("%s: em_fields explicit unsupported"), Label), Em && Em->Find("status") && Em->Find("status")->type == wms::JValue::Type::String && Em->Find("status")->str == "UNSUPPORTED");
    }
    double X = 0.0, Y = 0.0, Z = 0.0;
    T.TestTrue(FString::Printf(TEXT("%s: linear_velocity_cm_s"), Label), WmsPersistVec(*Body, "linear_velocity_cm_s", X, Y, Z) &&
        WmsPersistNear(X, S.LinearVelocity.X) && WmsPersistNear(Y, S.LinearVelocity.Y) && WmsPersistNear(Z, S.LinearVelocity.Z));
    T.TestTrue(FString::Printf(TEXT("%s: angular_velocity_rad_s"), Label), WmsPersistVec(*Body, "angular_velocity_rad_s", X, Y, Z) &&
        WmsPersistNear(X, S.AngularVelocity.X) && WmsPersistNear(Y, S.AngularVelocity.Y) && WmsPersistNear(Z, S.AngularVelocity.Z));
    const wms::JValue* Transform = Body->Find("transform");
    T.TestTrue(FString::Printf(TEXT("%s: transform location_cm"), Label), Transform && Transform->type == wms::JValue::Type::Object &&
        WmsPersistVec(*Transform, "location_cm", X, Y, Z) &&
        WmsPersistNear(X, S.Location.X) && WmsPersistNear(Y, S.Location.Y) && WmsPersistNear(Z, S.Location.Z));
}

bool WmsPersistReadCurrent(const std::string& Root, const std::string& World, const std::string& Zone,
                           wms::OpenResult& OutOpen, std::string& OutRaw)
{
    wms::DurableStore Store(Root, World, Zone, wms::FaultPlan{}, 3000);
    OutOpen = Store.Open();
    if (OutOpen.kind != wms::RecoveryKind::COMMITTED_OK) return false;
    wms::HandoffLease Lease;
    std::string C, D;
    if (!Store.AcquireHandoffLease(3000, Lease, C, D)) return false;
    wms::OpenResult Read = Store.OpenAndReadUnderLease(Lease, OutRaw);
    return Read.kind == wms::RecoveryKind::COMMITTED_OK && !OutRaw.empty();
}

bool WmsPersistParse(const std::string& Raw, wms::ParsedEnvelope& OutEnv)
{
    wms::ValidationResult VR;
    return wms::ParseStoredEnvelope(Raw, OutEnv, VR);
}

void WmsPersistVerifyEnvelopeBody(FAutomationTestBase& T, const std::string& Raw, const TCHAR* Label,
                                  const std::string& BodyId, const FWmsPersistSpec& S)
{
    wms::ParsedEnvelope Env;
    if (!T.TestTrue(FString::Printf(TEXT("%s: canonical envelope parses"), Label), WmsPersistParse(Raw, Env))) return;
    WmsPersistVerifyLiveBody(T, Env, BodyId, S, Label);
}
} // namespace WmsPersistenceTest

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistencePayloadBindingTest, "WMS.Persistence.PayloadBindingSameMetadataMassMismatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistencePayloadBindingTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Bind"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("BindW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("BindZ"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    FWmsPersistSpec S11;
    S11.Mass = 11.0;
    FWmsPersistSpec S18 = S11;
    S18.Mass = 18.0;
    TArray<FWmsCopperBody> B11;
    B11.Add(WmsPersistLiveBodyForSpec(TEXT("TT5_Copper"), S11));
    TArray<FWmsCopperBody> B18;
    B18.Add(WmsPersistLiveBodyForSpec(TEXT("TT5_Copper"), S18));

    const FString Tx = WmsPersistTx();
    std::string Raw11, Raw18;
    if (!TestTrue(TEXT("build 11kg envelope"), WmsPersistBuild(B11, WorldF, ZoneF, 1, Tx, TEXT("GENESIS"), 0, 1, 0, Raw11))) return false;
    if (!TestTrue(TEXT("build 18kg same-metadata envelope"), WmsPersistBuild(B18, WorldF, ZoneF, 1, Tx, TEXT("GENESIS"), 0, 1, 0, Raw18))) return false;
    TestTrue(TEXT("same metadata bytes differ by payload"), Raw11 != Raw18);

    wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult Open0 = Store.Open();
    TestEqual(TEXT("isolated slot bootstraps"), static_cast<int32>(Open0.kind), static_cast<int32>(wms::RecoveryKind::BOOTSTRAP));
    wms::CommitResult C11 = Store.Commit(Raw11, 0);
    if (!TestTrue(TEXT("11kg genesis committed with receipt"), C11.committed && C11.has_receipt)) return false;
    TestEqual(TEXT("receipt revision 1"), C11.receipt.revision, static_cast<int64>(1));
    TestEqual(TEXT("receipt base 0"), C11.receipt.base_revision, static_cast<int64>(0));
    TestEqual(TEXT("receipt epoch 1"), C11.receipt.epoch, static_cast<int64>(1));

    wms::ParsedEnvelope Env11, Env18;
    if (!TestTrue(TEXT("parse 11kg bytes"), WmsPersistParse(Raw11, Env11)) ||
        !TestTrue(TEXT("parse 18kg bytes"), WmsPersistParse(Raw18, Env18))) return false;
    TestTrue(TEXT("11kg receipt binds 11kg checksum"), C11.receipt.checksum_sha256 == Env11.meta.checksum_sha256);
    TestTrue(TEXT("receipt checksum differs from 18kg payload"), C11.receipt.checksum_sha256 != Env18.meta.checksum_sha256);

    // Same transaction id/metadata with the other body must never be published under the first receipt.
    wms::CommitResult C18 = Store.Commit(Raw18, 0);
    TestFalse(TEXT("18kg bytes refused for same tx id"), C18.committed);
    TestEqual(TEXT("conflict is typed"), WmsPersistF(C18.status), FString(TEXT("CONFLICT_TX_ID")));

    wms::OpenResult After = Store.Open();
    TestEqual(TEXT("head remains rev1"), After.current.revision, static_cast<int64>(1));
    TestTrue(TEXT("head checksum equals 11kg receipt"), After.current.checksum_sha256 == C11.receipt.checksum_sha256);
    TestTrue(TEXT("11kg receipt verifies"), Store.VerifyReceipt(C11.receipt, 0).ok);
    TestEqual(TEXT("head generation bytes are 11kg"), WmsPersistReadFile(WmsPersistSlotPath(Store.zone_dir(), C11.receipt.generation_file)), Raw11);

    std::string ReadRaw;
    wms::OpenResult LoadOpen;
    if (!TestTrue(TEXT("fresh load confirms rev1"), WmsPersistReadCurrent(RootU, WorldU, ZoneU, LoadOpen, ReadRaw))) return false;
    TestEqual(TEXT("loaded revision"), LoadOpen.current.revision, static_cast<int64>(1));
    TestTrue(TEXT("loaded bytes equal 11kg envelope"), ReadRaw == Raw11);
    WmsPersistVerifyEnvelopeBody(*this, ReadRaw, TEXT("rev1 11kg"), "TT5_Copper", S11);

    wms::Receipt Forged = C11.receipt;
    Forged.checksum_sha256 = Env18.meta.checksum_sha256;
    wms::ReceiptVerifyResult VForged = Store.VerifyReceipt(Forged, 0);
    TestFalse(TEXT("forged 18kg receipt rejected"), VForged.ok);
    TestEqual(TEXT("forged checksum mismatch typed"), WmsPersistF(VForged.code), FString(TEXT("RECEIPT_MISMATCH")));

    // Simulate publishing the other body's bytes into the generation file referenced by receipt 1.
    const FString GenPath = WmsPersistSlotPath(Store.zone_dir(), C11.receipt.generation_file);
    if (!TestTrue(TEXT("overwrite generation with 18kg bytes"), WmsPersistWriteFile(GenPath, Raw18))) return false;
    wms::DurableStore Detect(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult CorruptOpen = Detect.Open();
    TestEqual(TEXT("tampered current requires repair"), static_cast<int32>(CorruptOpen.kind), static_cast<int32>(wms::RecoveryKind::REPAIR_REQUIRED));
    TestEqual(TEXT("tampered current typed"), WmsPersistF(CorruptOpen.code), FString(TEXT("CURRENT_CORRUPT_NO_BACKUP")));
    TestFalse(TEXT("tampered slot exposes no current"), CorruptOpen.has_current);
    wms::ReceiptVerifyResult VCorrupt = Detect.VerifyReceipt(C11.receipt, 0);
    TestFalse(TEXT("receipt rejected over foreign body bytes"), VCorrupt.ok);
    TestTrue(TEXT("unhealthy storage typed"), WmsPersistF(VCorrupt.code).StartsWith(TEXT("STORAGE_NOT_HEALTHY:CURRENT_CORRUPT")));

    TArray<FWmsCopperBody> B2 = WmsPersistBodiesForRevision(2);
    std::string Raw2;
    if (!TestTrue(TEXT("build rev2"), WmsPersistBuild(B2, WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 1, 2, 1, Raw2))) return false;
    wms::CommitResult C2 = Detect.Commit(Raw2, 1);
    TestFalse(TEXT("normal publish refused on unclean slot"), C2.committed);
    TestEqual(TEXT("refusal stays repair required"), WmsPersistF(C2.status), FString(TEXT("REPAIR_REQUIRED")));
    return true;
}

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceHundredRevisionsTest, "WMS.Persistence.HundredRevisionsReadAfterEach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceHundredRevisionsTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Hundred"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("HundredW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("HundredZ"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::vector<wms::Receipt> Receipts;
    Receipts.reserve(100);
    for (int64 R = 1; R <= 100; ++R)
    {
        const TArray<FWmsCopperBody> Bodies = WmsPersistBodiesForRevision(R);
        const int64 Base = (R == 1) ? 0 : R - 1;
        const TCHAR* Kind = (R == 1) ? TEXT("GENESIS") : (((R % 5) == 0) ? TEXT("CUT") : TEXT("BODY_SNAPSHOT"));
        const FString Tx = WmsPersistTx();
        std::string Raw;
        if (!TestTrue(FString::Printf(TEXT("rev %lld builds"), R), WmsPersistBuild(Bodies, WorldF, ZoneF, 1, Tx, Kind, Base, R, R, Raw))) return false;
        wms::CommitResult CR = Store.Commit(Raw, R);
        if (!TestTrue(FString::Printf(TEXT("rev %lld committed"), R), CR.committed && CR.has_receipt))
        {
            AddError(FString::Printf(TEXT("commit failed rev %lld: %s %s"), R, *WmsPersistF(CR.status), *WmsPersistF(CR.detail)));
            return false;
        }
        TestEqual(FString::Printf(TEXT("rev %lld receipt revision"), R), CR.receipt.revision, R);
        TestEqual(FString::Printf(TEXT("rev %lld receipt base"), R), CR.receipt.base_revision, Base);
        TestEqual(FString::Printf(TEXT("rev %lld receipt epoch"), R), CR.receipt.epoch, static_cast<int64>(1));
        TestEqual(FString::Printf(TEXT("rev %lld receipt fence"), R), CR.receipt.snapshot_fence, R);
        TestEqual(FString::Printf(TEXT("rev %lld status"), R), WmsPersistF(CR.status), FString(TEXT("COMMITTED")));
        Receipts.push_back(CR.receipt);

        // Read after every revision through the real load path (fresh store + lease).
        wms::OpenResult OR;
        std::string ReadRaw;
        if (!TestTrue(FString::Printf(TEXT("rev %lld fresh load succeeds"), R), WmsPersistReadCurrent(RootU, WorldU, ZoneU, OR, ReadRaw))) return false;
        TestEqual(FString::Printf(TEXT("rev %lld loaded revision"), R), OR.current.revision, R);
        TestEqual(FString::Printf(TEXT("rev %lld loaded epoch"), R), OR.current.epoch, static_cast<int64>(1));
        TestTrue(FString::Printf(TEXT("rev %lld loaded checksum"), R), OR.current.checksum_sha256 == CR.receipt.checksum_sha256);
        if (R >= 2)
        {
            TestTrue(FString::Printf(TEXT("rev %lld has independent backup"), R), OR.has_backup);
            TestEqual(FString::Printf(TEXT("rev %lld backup revision"), R), OR.backup.revision, R - 1);
            TestTrue(FString::Printf(TEXT("rev %lld backup checksum"), R), OR.backup.checksum_sha256 == Receipts[static_cast<size_t>(R - 2)].checksum_sha256);
        }
        wms::ParsedEnvelope Env;
        if (!TestTrue(FString::Printf(TEXT("rev %lld raw parses"), R), WmsPersistParse(ReadRaw, Env))) return false;
        TestEqual(FString::Printf(TEXT("rev %lld envelope revision"), R), Env.meta.revision, R);
        TestEqual(FString::Printf(TEXT("rev %lld envelope base"), R), Env.meta.base_revision, Base);
        TestEqual(FString::Printf(TEXT("rev %lld envelope epoch"), R), Env.meta.epoch, static_cast<int64>(1));
        TestEqual(FString::Printf(TEXT("rev %lld envelope fence"), R), Env.meta.snapshot_fence, R);
        TestEqual(FString::Printf(TEXT("rev %lld envelope tx"), R), WmsPersistF(Env.meta.transaction_id), Tx);
        TestTrue(FString::Printf(TEXT("rev %lld no tombstones"), R), Env.tombstone_ids.empty());
        WmsPersistVerifyLiveBody(*this, Env, "TT5_Copper", WmsPersistSpecForRevision(R), TEXT("hundred"));

        TestTrue(FString::Printf(TEXT("rev %lld receipt verifies"), R), Store.VerifyReceipt(CR.receipt, R).ok);
        wms::ReceiptVerifyResult StaleFence = Store.VerifyReceipt(CR.receipt, R + 1);
        TestFalse(FString::Printf(TEXT("rev %lld stale provider fence refused"), R), StaleFence.ok);
        TestEqual(FString::Printf(TEXT("rev %lld stale provider fence typed"), R), WmsPersistF(StaleFence.code), FString(TEXT("STALE_PROVIDER_FENCE")));
    }
    wms::ReceiptVerifyResult StaleReceipt = Store.VerifyReceipt(Receipts[0], 100);
    TestFalse(TEXT("old receipt rejected as stale"), StaleReceipt.ok);
    TestEqual(TEXT("stale receipt typed"), WmsPersistF(StaleReceipt.code), FString(TEXT("STALE_RECEIPT")));

    // Previous-version return is a distinct recovery outcome, never a silent read fallback.
    const FString CopyRoot = WmsPersistMakeRoot(TEXT("HundredCopy"));
    Cleanup.Add(CopyRoot);
    const FString CopySlot = FPaths::Combine(CopyRoot, WorldF, ZoneF);
    if (!TestTrue(TEXT("copy slot for rollback test"), WmsPersistCopySlot(WmsPersistF(Store.zone_dir()), CopySlot))) return false;
    if (!TestTrue(TEXT("corrupt HEAD pointer on copy"), WmsPersistWriteFile(FPaths::Combine(CopySlot, TEXT("HEAD")), "not-a-head-json"))) return false;
    const std::string CopyRootU = WmsPersistU(CopyRoot);
    wms::DurableStore CopyStore(CopyRootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult Roll = CopyStore.Open();
    TestEqual(TEXT("corrupt HEAD maps to rollback outcome"), static_cast<int32>(Roll.kind), static_cast<int32>(wms::RecoveryKind::ROLLBACK_DETECTED));
    TestEqual(TEXT("rollback code typed"), WmsPersistF(Roll.code), FString(TEXT("HEAD_CORRUPT_PREV_VALID")));
    TestTrue(TEXT("rollback candidate exposed separately"), Roll.has_rollback_candidate && Roll.rollback_detected && Roll.repair_required);
    TestEqual(TEXT("rollback candidate is previous version 99"), Roll.rollback_candidate.revision, static_cast<int64>(99));
    TestFalse(TEXT("rollback exposes no current without repair"), Roll.has_current);
    wms::ReceiptVerifyResult RollReceipt = CopyStore.VerifyReceipt(Receipts[99], 100);
    TestFalse(TEXT("receipt in rollback state not healthy"), RollReceipt.ok);
    TestTrue(TEXT("rollback storage state typed"), WmsPersistF(RollReceipt.code).StartsWith(TEXT("STORAGE_NOT_HEALTHY:HEAD_CORRUPT_PREV_VALID")));

    std::string NormalRaw;
    if (!TestTrue(TEXT("build normal post-rollback envelope"), WmsPersistBuild(WmsPersistBodiesForRevision(101), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 100, 101, 101, NormalRaw))) return false;
    wms::CommitResult NormalRefused = CopyStore.Commit(NormalRaw, 101);
    TestFalse(TEXT("normal commit refused in rollback state"), NormalRefused.committed);
    TestEqual(TEXT("rollback requires explicit repair"), WmsPersistF(NormalRefused.status), FString(TEXT("ROLLBACK_DETECTED")));

    std::string RepairRaw;
    if (!TestTrue(TEXT("build explicit new-epoch repair"), WmsPersistBuild(WmsPersistBodiesForRevision(101), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("REPAIR"), 0, 1, 1000, RepairRaw))) return false;
    wms::CommitResult Repair = CopyStore.Commit(RepairRaw, 1000);
    TestTrue(TEXT("explicit repair committed"), Repair.committed && Repair.has_receipt);
    TestEqual(TEXT("repair begins independent epoch 2 rev 1"), Repair.receipt.epoch, static_cast<int64>(2));
    TestEqual(TEXT("repair revision 1"), Repair.receipt.revision, static_cast<int64>(1));
    wms::OpenResult AfterRepair = CopyStore.Open();
    TestEqual(TEXT("repaired slot healthy"), static_cast<int32>(AfterRepair.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
    TestEqual(TEXT("repaired epoch"), AfterRepair.current.epoch, static_cast<int64>(2));
    TestEqual(TEXT("repaired revision"), AfterRepair.current.revision, static_cast<int64>(1));
    TestTrue(TEXT("evidence of corrupt HEAD preserved"), WmsPersistCountFiles(FPaths::Combine(CopySlot, TEXT("evidence")), TEXT("HEAD.corrupt-*.json")) >= 1);
    return true;
}

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceCorruptCopyTest, "WMS.Persistence.CorruptCurrentAndAncestorOnCopy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceCorruptCopyTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Corrupt"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("CorruptW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("CorruptZ"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::vector<wms::Receipt> Receipts;
    std::vector<std::string> Raws;
    // rev1: live genesis; rev2: cut with tombstone root + 2 sides + dust; rev3: updated cut.
    TArray<TArray<FWmsCopperBody>> Revisions;
    Revisions.Add(WmsPersistBodiesForRevision(1));
    Revisions.Add(WmsPersistCutBodies(5.0, 5.5, 0.5));
    Revisions.Add(WmsPersistCutBodies(5.25, 5.5, 0.25));
    for (int32 i = 0; i < Revisions.Num(); ++i)
    {
        const int64 R = i + 1;
        const int64 Base = (R == 1) ? 0 : R - 1;
        const TCHAR* Kind = (R == 1) ? TEXT("GENESIS") : TEXT("CUT");
        std::string Raw;
        if (!TestTrue(FString::Printf(TEXT("build rev %lld"), R), WmsPersistBuild(Revisions[i], WorldF, ZoneF, 1, WmsPersistTx(), Kind, Base, R, R, Raw))) return false;
        wms::CommitResult CR = Store.Commit(Raw, R);
        if (!TestTrue(FString::Printf(TEXT("commit rev %lld"), R), CR.committed && CR.has_receipt)) return false;
        Receipts.push_back(CR.receipt);
        Raws.push_back(Raw);
    }
    wms::ParsedEnvelope Env3;
    if (!TestTrue(TEXT("rev3 parses"), WmsPersistParse(Raws[2], Env3))) return false;
    TestTrue(TEXT("cut records removed root tombstone"), std::find(Env3.tombstone_ids.begin(), Env3.tombstone_ids.end(), "TT5_Copper") != Env3.tombstone_ids.end());
    TestEqual(TEXT("cut carries tombstone+2 sides+dust"), WmsPersistBodyCount(Env3), 4);
    const wms::JValue* RemovedRoot = WmsPersistFindBody(Env3, "TT5_Copper");
    TestTrue(TEXT("removed root is tombstone"), RemovedRoot && WmsPersistF(RemovedRoot->Find("role")->str) == FString(TEXT("Tombstone")));

    const FString SrcSlot = WmsPersistF(Store.zone_dir());
    auto MakeCopy = [&](const TCHAR* Tag, FString& OutSlot, std::string& OutRootU) -> bool
    {
        const FString CopyRoot = WmsPersistMakeRoot(Tag);
        Cleanup.Add(CopyRoot);
        OutSlot = FPaths::Combine(CopyRoot, WorldF, ZoneF);
        OutRootU = WmsPersistU(CopyRoot);
        return WmsPersistCopySlot(SrcSlot, OutSlot);
    };

    // A: corrupt current generation file -> typed repair outcome with previous-version candidate.
    {
        FString SlotA; std::string RootA;
        if (!TestTrue(TEXT("copy A"), MakeCopy(TEXT("CorruptA"), SlotA, RootA))) return false;
        if (!TestTrue(TEXT("corrupt current gen"), WmsPersistWriteFile(FPaths::Combine(SlotA, WmsPersistF(Receipts[2].generation_file)), Raws[2].substr(0, Raws[2].size() / 2)))) return false;
        wms::DurableStore SA(RootA, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::OpenResult OA = SA.Open();
        TestEqual(TEXT("A: kind"), static_cast<int32>(OA.kind), static_cast<int32>(wms::RecoveryKind::REPAIR_REQUIRED));
        TestEqual(TEXT("A: code"), WmsPersistF(OA.code), FString(TEXT("CURRENT_CORRUPT")));
        TestTrue(TEXT("A: previous version exposed as candidate"), OA.has_rollback_candidate && OA.rollback_candidate.revision == 2);
        TestFalse(TEXT("A: corrupt current not exposed"), OA.has_current);
        wms::ReceiptVerifyResult VA = SA.VerifyReceipt(Receipts[2], 3);
        TestFalse(TEXT("A: receipt not valid over corrupt current"), VA.ok);
        TestTrue(TEXT("A: typed unhealthy"), WmsPersistF(VA.code).StartsWith(TEXT("STORAGE_NOT_HEALTHY:CURRENT_CORRUPT")));
        std::string NormalRaw;
        TestTrue(TEXT("A: build normal rev4"), WmsPersistBuild(WmsPersistCutBodies(5.3, 5.5, 0.2), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 3, 4, 4, NormalRaw));
        TestEqual(TEXT("A: normal commit refused"), WmsPersistF(SA.Commit(NormalRaw, 4).status), FString(TEXT("REPAIR_REQUIRED")));
        std::string RepairRaw;
        if (!TestTrue(TEXT("A: build repair"), WmsPersistBuild(WmsPersistCutBodies(5.4, 5.5, 0.1), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("REPAIR"), 3, 4, 4, RepairRaw))) return false;
        wms::CommitResult RA = SA.Commit(RepairRaw, 4);
        TestTrue(TEXT("A: repair committed"), RA.committed && RA.has_receipt);
        TestEqual(TEXT("A: repair revision 4"), RA.receipt.revision, static_cast<int64>(4));
        wms::OpenResult AfterA = SA.Open();
        TestEqual(TEXT("A: repaired healthy"), static_cast<int32>(AfterA.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
        TestEqual(TEXT("A: backup is verified LKG rev2"), AfterA.backup.revision, static_cast<int64>(2));
        TestTrue(TEXT("A: evidence preserved"), WmsPersistCountFiles(FPaths::Combine(SlotA, TEXT("evidence")), TEXT("HEAD.before-repair-*")) >= 1);
        std::string ReadRaw;
        wms::OpenResult LoadA;
        TestTrue(TEXT("A: load repaired slot"), WmsPersistReadCurrent(RootA, WorldU, ZoneU, LoadA, ReadRaw));
        wms::ParsedEnvelope EnvA;
        TestTrue(TEXT("A: repaired raw parses"), WmsPersistParse(ReadRaw, EnvA));
        TestTrue(TEXT("A: repaired envelope keeps tombstone"), std::find(EnvA.tombstone_ids.begin(), EnvA.tombstone_ids.end(), "TT5_Copper") != EnvA.tombstone_ids.end());
        TestEqual(TEXT("A: repaired body count"), WmsPersistBodyCount(EnvA), 4);
    }

    // B: corrupt ancestor/backup generation on copy -> degraded but current readable, next commit heals.
    {
        FString SlotB; std::string RootB;
        if (!TestTrue(TEXT("copy B"), MakeCopy(TEXT("CorruptB"), SlotB, RootB))) return false;
        if (!TestTrue(TEXT("corrupt backup gen"), WmsPersistWriteFile(FPaths::Combine(SlotB, WmsPersistF(Receipts[1].generation_file)), "CORRUPT-ANCESTOR"))) return false;
        wms::DurableStore SB(RootB, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::OpenResult OB = SB.Open();
        TestEqual(TEXT("B: kind degraded"), static_cast<int32>(OB.kind), static_cast<int32>(wms::RecoveryKind::DEGRADED_BACKUP_CORRUPT));
        TestEqual(TEXT("B: code"), WmsPersistF(OB.code), FString(TEXT("COMMITTED_OK_BACKUP_CORRUPT")));
        TestTrue(TEXT("B: current still readable"), OB.has_current && OB.current.revision == 3 && OB.backup_corrupt);
        TestEqual(TEXT("B: current bytes intact"), WmsPersistReadFile(FPaths::Combine(SlotB, WmsPersistF(Receipts[2].generation_file))), Raws[2]);
        wms::ReceiptVerifyResult VB = SB.VerifyReceipt(Receipts[2], 3);
        TestFalse(TEXT("B: receipt ineligible in degraded state"), VB.ok);
        TestEqual(TEXT("B: degraded code"), WmsPersistF(VB.code), FString(TEXT("STORAGE_NOT_HEALTHY:COMMITTED_OK_BACKUP_CORRUPT")));
        wms::CommitResult Idem = SB.Commit(Raws[2], 3);
        TestTrue(TEXT("B: exact retry idempotent"), Idem.idempotent && !Idem.committed);
        TestFalse(TEXT("B: degraded exact retry issues no receipt"), Idem.has_receipt);
        TestEqual(TEXT("B: degraded retry code"), WmsPersistF(Idem.code), FString(TEXT("RECEIPT_INELIGIBLE_BACKUP_CORRUPT")));
        std::string Raw4;
        if (!TestTrue(TEXT("B: build rev4"), WmsPersistBuild(WmsPersistCutBodies(5.35, 5.5, 0.15), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 3, 4, 4, Raw4))) return false;
        wms::CommitResult C4 = SB.Commit(Raw4, 4);
        TestTrue(TEXT("B: next commit heals degraded slot"), C4.committed && C4.has_receipt);
        wms::OpenResult Healed = SB.Open();
        TestEqual(TEXT("B: healed healthy"), static_cast<int32>(Healed.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
        TestEqual(TEXT("B: healed current rev4"), Healed.current.revision, static_cast<int64>(4));
        TestTrue(TEXT("B: healed backup rev3"), Healed.has_backup && Healed.backup.revision == 3);
    }

    // C: corrupt HEAD with valid HEAD.prev -> explicit repair in new epoch, tombstone must survive.
    {
        FString SlotC; std::string RootC;
        if (!TestTrue(TEXT("copy C"), MakeCopy(TEXT("CorruptC"), SlotC, RootC))) return false;
        if (!TestTrue(TEXT("corrupt HEAD"), WmsPersistWriteFile(FPaths::Combine(SlotC, TEXT("HEAD")), "GARBAGE-HEAD"))) return false;
        wms::DurableStore SC(RootC, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::OpenResult OC = SC.Open();
        TestEqual(TEXT("C: rollback detected"), static_cast<int32>(OC.kind), static_cast<int32>(wms::RecoveryKind::ROLLBACK_DETECTED));
        TestTrue(TEXT("C: rollback candidate rev2"), OC.has_rollback_candidate && OC.rollback_candidate.revision == 2);
        std::string NormalRaw;
        TestTrue(TEXT("C: build normal"), WmsPersistBuild(WmsPersistCutBodies(5.3, 5.5, 0.2), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 3, 4, 4, NormalRaw));
        TestEqual(TEXT("C: normal refused"), WmsPersistF(SC.Commit(NormalRaw, 4).status), FString(TEXT("ROLLBACK_DETECTED")));
        // Resurrection attempt: same new epoch but live root instead of tombstone.
        std::string RepairLive;
        if (!TestTrue(TEXT("C: build live-root repair"), WmsPersistBuild(WmsPersistBodiesForRevision(4), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("REPAIR"), 0, 1, 4, RepairLive))) return false;
        wms::CommitResult LiveRepair = SC.Commit(RepairLive, 4);
        TestFalse(TEXT("C: repair cannot resurrect cut root"), LiveRepair.committed);
        TestEqual(TEXT("C: resurrection blocked typed"), WmsPersistF(LiveRepair.status), FString(TEXT("RESURRECTION_BLOCKED")));
        std::string RepairCut;
        if (!TestTrue(TEXT("C: build cut repair"), WmsPersistBuild(WmsPersistCutBodies(5.4, 5.5, 0.1), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("REPAIR"), 0, 1, 4, RepairCut))) return false;
        wms::CommitResult RC = SC.Commit(RepairCut, 4);
        TestTrue(TEXT("C: explicit repair committed"), RC.committed && RC.has_receipt);
        wms::OpenResult AfterC = SC.Open();
        TestEqual(TEXT("C: repaired healthy"), static_cast<int32>(AfterC.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
        TestEqual(TEXT("C: repaired epoch 2"), AfterC.current.epoch, static_cast<int64>(2));
        TestEqual(TEXT("C: repaired revision 1"), AfterC.current.revision, static_cast<int64>(1));
        TestTrue(TEXT("C: corrupt head evidence preserved"), WmsPersistCountFiles(FPaths::Combine(SlotC, TEXT("evidence")), TEXT("HEAD.corrupt-*.json")) >= 1);
        std::string ReadRaw; wms::OpenResult LoadC;
        TestTrue(TEXT("C: load repaired"), WmsPersistReadCurrent(RootC, WorldU, ZoneU, LoadC, ReadRaw));
        wms::ParsedEnvelope EnvC;
        TestTrue(TEXT("C: repaired parses"), WmsPersistParse(ReadRaw, EnvC));
        TestTrue(TEXT("C: tombstone survives epoch switch"), std::find(EnvC.tombstone_ids.begin(), EnvC.tombstone_ids.end(), "TT5_Copper") != EnvC.tombstone_ids.end());
    }

    // D: on the intact slot, a normal commit cannot resurrect the removed root or drop its tombstone.
    {
        const std::string HeadBefore = WmsPersistReadFile(FPaths::Combine(SrcSlot, TEXT("HEAD")));
        TArray<FWmsCopperBody> LiveOnly;
        LiveOnly.Add(WmsPersistLiveBody(TEXT("TT5_Copper"), 5.0, 500.0, 300.f));
        std::string ResurrectRaw;
        if (!TestTrue(TEXT("D: build live-root rev4"), WmsPersistBuild(LiveOnly, WorldF, ZoneF, 1, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 3, 4, 4, ResurrectRaw))) return false;
        wms::CommitResult Resurrect = Store.Commit(ResurrectRaw, 4);
        TestFalse(TEXT("D: resurrection rejected"), Resurrect.committed);
        TestEqual(TEXT("D: resurrection typed"), WmsPersistF(Resurrect.status), FString(TEXT("RESURRECTION_BLOCKED")));
        TestEqual(TEXT("D: HEAD untouched"), WmsPersistReadFile(FPaths::Combine(SrcSlot, TEXT("HEAD"))), HeadBefore);
        wms::OpenResult Check = Store.Open();
        TestEqual(TEXT("D: revision did not advance"), Check.current.revision, static_cast<int64>(3));
        TestTrue(TEXT("D: current checksum unchanged"), Check.current.checksum_sha256 == Receipts[2].checksum_sha256);
    }
    return true;
}

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceFailureBeforePointerReplaceTest, "WMS.Persistence.FailureBeforePointerReplaceKeepsLastReadable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceFailureBeforePointerReplaceTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Fault"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("FaultW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("FaultZ"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::vector<std::string> Raws;
    std::vector<wms::Receipt> Receipts;
    for (int64 R = 1; R <= 3; ++R)
    {
        std::string Raw;
        if (!TestTrue(FString::Printf(TEXT("build rev %lld"), R), WmsPersistBuild(WmsPersistBodiesForRevision(R), WorldF, ZoneF, 1, WmsPersistTx(), R == 1 ? TEXT("GENESIS") : TEXT("BODY_SNAPSHOT"), R == 1 ? 0 : R - 1, R, R, Raw))) return false;
        wms::CommitResult CR = Store.Commit(Raw, R);
        if (!TestTrue(FString::Printf(TEXT("commit rev %lld"), R), CR.committed && CR.has_receipt)) return false;
        Raws.push_back(Raw);
        Receipts.push_back(CR.receipt);
    }

    // Failure immediately before the HEAD pointer replace.
    std::string Raw4;
    const FString Tx4 = WmsPersistTx();
    if (!TestTrue(TEXT("build rev4"), WmsPersistBuild(WmsPersistBodiesForRevision(4), WorldF, ZoneF, 1, Tx4, TEXT("BODY_SNAPSHOT"), 3, 4, 3, Raw4))) return false;
    wms::FaultPlan F1;
    F1.fail_point = "before_head_publish";
    F1.occurrence = 1;
    wms::DurableStore Faulted(RootU, WorldU, ZoneU, F1, 3000);
    wms::CommitResult FC = Faulted.Commit(Raw4, 3);
    TestFalse(TEXT("faulted commit returns refusal"), FC.committed);
    TestFalse(TEXT("faulted commit issues no receipt"), FC.has_receipt);
    TestEqual(TEXT("faulted status typed"), WmsPersistF(FC.status), FString(TEXT("HEAD_PUBLISH_FAILED")));

    {
        wms::DurableStore Clean(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::OpenResult OR = Clean.Open();
        TestEqual(TEXT("last readable remains healthy"), static_cast<int32>(OR.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
        TestEqual(TEXT("last readable revision 3"), OR.current.revision, static_cast<int64>(3));
        TestTrue(TEXT("last readable checksum is receipt 3"), OR.current.checksum_sha256 == Receipts[2].checksum_sha256);
        TestTrue(TEXT("last readable backup rev2 intact"), OR.has_backup && OR.backup.revision == 2 && !OR.backup_corrupt);
        TestTrue(TEXT("receipt 3 verifies"), Clean.VerifyReceipt(Receipts[2], 3).ok);
        std::string ReadRaw; wms::OpenResult Load;
        if (!TestTrue(TEXT("load last readable"), WmsPersistReadCurrent(RootU, WorldU, ZoneU, Load, ReadRaw))) return false;
        TestTrue(TEXT("last readable bytes are rev3"), ReadRaw == Raws[2]);
        WmsPersistVerifyEnvelopeBody(*this, ReadRaw, TEXT("last readable rev3"), "TT5_Copper", WmsPersistSpecForRevision(3));
        // Independent full copy: backup generation file is readable without HEAD.
        const std::string BackupText = WmsPersistReadFile(WmsPersistSlotPath(Clean.zone_dir(), OR.backup.generation_file));
        wms::ParsedEnvelope BackupEnv;
        if (!TestTrue(TEXT("backup full copy parses"), WmsPersistParse(BackupText, BackupEnv))) return false;
        TestEqual(TEXT("backup envelope revision 2"), BackupEnv.meta.revision, static_cast<int64>(2));
        WmsPersistVerifyLiveBody(*this, BackupEnv, "TT5_Copper", WmsPersistSpecForRevision(2), TEXT("backup copy"));

        // Retry after the failure advances exactly one revision (failed attempt did not advance).
        wms::CommitResult Retry = Clean.Commit(Raw4, 3);
        TestTrue(TEXT("retry commits rev4"), Retry.committed && Retry.has_receipt);
        TestEqual(TEXT("retry revision 4"), Retry.receipt.revision, static_cast<int64>(4));
    }

    // Late refusal after HEAD publish but before receipt: last readable is the published rev5,
    // backup rev4 is independent and exact retry returns idempotent receipt without a new revision.
    std::string Raw5;
    const FString Tx5 = WmsPersistTx();
    if (!TestTrue(TEXT("build rev5"), WmsPersistBuild(WmsPersistBodiesForRevision(5), WorldF, ZoneF, 1, Tx5, TEXT("BODY_SNAPSHOT"), 4, 5, 4, Raw5))) return false;
    wms::FaultPlan F2;
    F2.fail_point = "after_readback_before_receipt";
    F2.occurrence = 1;
    wms::DurableStore Faulted5(RootU, WorldU, ZoneU, F2, 3000);
    wms::CommitResult FC5 = Faulted5.Commit(Raw5, 4);
    TestFalse(TEXT("late refusal returns no receipt"), FC5.committed || FC5.has_receipt);
    TestEqual(TEXT("late refusal typed"), WmsPersistF(FC5.status), FString(TEXT("RECEIPT_ABORTED")));

    wms::DurableStore After5(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult O5 = After5.Open();
    TestEqual(TEXT("published rev5 is last readable"), static_cast<int32>(O5.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
    TestEqual(TEXT("published rev5 revision"), O5.current.revision, static_cast<int64>(5));
    TestTrue(TEXT("published rev5 backup rev4 intact"), O5.has_backup && O5.backup.revision == 4);
    std::string Read5; wms::OpenResult Load5;
    if (!TestTrue(TEXT("load published rev5"), WmsPersistReadCurrent(RootU, WorldU, ZoneU, Load5, Read5))) return false;
    TestTrue(TEXT("published rev5 bytes equal retry payload"), Read5 == Raw5);
    WmsPersistVerifyEnvelopeBody(*this, Read5, TEXT("published rev5"), "TT5_Copper", WmsPersistSpecForRevision(5));
    wms::CommitResult Idem5 = After5.Commit(Raw5, 4);
    TestTrue(TEXT("exact retry idempotent with receipt"), Idem5.idempotent && !Idem5.committed && Idem5.has_receipt);
    TestEqual(TEXT("idempotent revision stays 5"), Idem5.receipt.revision, static_cast<int64>(5));
    TestEqual(TEXT("idempotent status"), WmsPersistF(Idem5.status), FString(TEXT("UNCHANGED_IDEMPOTENT")));
    TestEqual(TEXT("no extra revision after retry"), After5.Open().current.revision, static_cast<int64>(5));
    return true;
}

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceEpochForeignOldFormatTest, "WMS.Persistence.EpochMigrationForeignZoneAndOldFormat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceEpochForeignOldFormatTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Epoch"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("EpochW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("EpochZ"));
    const FString OtherZoneF = WmsPersistMakeZone(TEXT("OtherZ"));
    const FString OtherWorldF = WmsPersistMakeWorld(TEXT("OtherW"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::string Raw1, Raw2;
    if (!TestTrue(TEXT("build genesis"), WmsPersistBuild(WmsPersistBodiesForRevision(1), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 0, Raw1))) return false;
    if (!TestTrue(TEXT("commit genesis"), Store.Commit(Raw1, 0).committed)) return false;
    if (!TestTrue(TEXT("build cut rev2"), WmsPersistBuild(WmsPersistCutBodies(5.0, 5.5, 0.5), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("CUT"), 1, 2, 1, Raw2))) return false;
    wms::CommitResult C2 = Store.Commit(Raw2, 1);
    if (!TestTrue(TEXT("commit cut rev2"), C2.committed && C2.has_receipt)) return false;

    // Epoch switch with tombstones preserved.
    const FString MigTx = WmsPersistTx();
    std::string MigRaw;
    if (!TestTrue(TEXT("build migration epoch2"), WmsPersistBuild(WmsPersistCutBodies(5.1, 5.5, 0.4), WorldF, ZoneF, 2, MigTx, TEXT("MIGRATION"), 0, 1, 10, MigRaw))) return false;
    wms::CommitResult Mig = Store.Commit(MigRaw, 10);
    TestTrue(TEXT("migration committed"), Mig.committed && Mig.has_receipt);
    TestEqual(TEXT("migration epoch 2"), Mig.receipt.epoch, static_cast<int64>(2));
    TestEqual(TEXT("migration base 0"), Mig.receipt.base_revision, static_cast<int64>(0));
    TestEqual(TEXT("migration revision 1"), Mig.receipt.revision, static_cast<int64>(1));
    wms::OpenResult O2 = Store.Open();
    TestEqual(TEXT("epoch2 slot healthy"), static_cast<int32>(O2.kind), static_cast<int32>(wms::RecoveryKind::COMMITTED_OK));
    TestEqual(TEXT("epoch2 current epoch"), O2.current.epoch, static_cast<int64>(2));
    TestEqual(TEXT("epoch2 current rev 1"), O2.current.revision, static_cast<int64>(1));
    TestEqual(TEXT("previous epoch is independent backup"), O2.backup.epoch, static_cast<int64>(1));
    TestEqual(TEXT("previous backup revision 2"), O2.backup.revision, static_cast<int64>(2));
    TestTrue(TEXT("migration receipt verifies"), Store.VerifyReceipt(Mig.receipt, 10).ok);

    // Repeat migration: exact replay is idempotent and writes nothing.
    const FString SlotDir = WmsPersistF(Store.zone_dir());
    const int32 GenBefore = WmsPersistCountFiles(SlotDir, TEXT("gen-*.wms"));
    wms::CommitResult MigRepeat = Store.Commit(MigRaw, 10);
    TestTrue(TEXT("repeat migration idempotent with receipt"), MigRepeat.idempotent && !MigRepeat.committed && MigRepeat.has_receipt);
    TestEqual(TEXT("repeat migration status"), WmsPersistF(MigRepeat.status), FString(TEXT("UNCHANGED_IDEMPOTENT")));
    TestEqual(TEXT("repeat migration keeps epoch"), MigRepeat.receipt.epoch, static_cast<int64>(2));
    TestEqual(TEXT("repeat migration keeps revision"), MigRepeat.receipt.revision, static_cast<int64>(1));
    TestEqual(TEXT("repeat migration creates no new generation"), WmsPersistCountFiles(SlotDir, TEXT("gen-*.wms")), GenBefore);

    // Invalid transitions do not advance the counter/head.
    std::string BadMigSameEpoch, BadMigOldEpoch, BadNormalNewEpoch;
    if (!TestTrue(TEXT("build same-epoch migration"), WmsPersistBuild(WmsPersistCutBodies(5.1, 5.5, 0.4), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("MIGRATION"), 0, 1, 11, BadMigSameEpoch))) return false;
    if (!TestTrue(TEXT("build old-epoch migration"), WmsPersistBuild(WmsPersistCutBodies(5.1, 5.5, 0.4), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("MIGRATION"), 0, 1, 11, BadMigOldEpoch))) return false;
    if (!TestTrue(TEXT("build normal epoch jump"), WmsPersistBuild(WmsPersistCutBodies(5.1, 5.5, 0.4), WorldF, ZoneF, 3, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 1, 2, 11, BadNormalNewEpoch))) return false;
    TestEqual(TEXT("same-epoch migration refused"), WmsPersistF(Store.Commit(BadMigSameEpoch, 11).status), FString(TEXT("INVALID_EPOCH_TRANSITION")));
    TestEqual(TEXT("old-epoch migration refused"), WmsPersistF(Store.Commit(BadMigOldEpoch, 11).status), FString(TEXT("EPOCH_REGRESSION")));
    TestEqual(TEXT("normal epoch jump refused"), WmsPersistF(Store.Commit(BadNormalNewEpoch, 11).status), FString(TEXT("INVALID_EPOCH_TRANSITION")));
    TestEqual(TEXT("head unchanged after rejected transitions"), Store.Open().current.revision, static_cast<int64>(1));

    // Normal commit in epoch 2 works and becomes its own backup chain.
    std::string E2Raw2;
    if (!TestTrue(TEXT("build epoch2 rev2"), WmsPersistBuild(WmsPersistCutBodies(5.2, 5.5, 0.3), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 1, 2, 12, E2Raw2))) return false;
    wms::CommitResult E2C2 = Store.Commit(E2Raw2, 12);
    TestTrue(TEXT("epoch2 rev2 committed"), E2C2.committed && E2C2.has_receipt && E2C2.receipt.epoch == 2 && E2C2.receipt.revision == 2);
    wms::OpenResult O22 = Store.Open();
    TestTrue(TEXT("epoch2 rev2 backup is epoch2 rev1"), O22.has_backup && O22.backup.epoch == 2 && O22.backup.revision == 1);

    // Old envelope format is rejected without touching the slot.
    const std::string HeadBeforeOld = WmsPersistReadFile(FPaths::Combine(SlotDir, TEXT("HEAD")));
    std::string OldRaw;
    if (!TestTrue(TEXT("build old-format envelope"), WmsPersistBuild(WmsPersistCutBodies(5.25, 5.5, 0.25), WorldF, ZoneF, 2, WmsPersistTx(), TEXT("BODY_SNAPSHOT"), 2, 3, 13, OldRaw))) return false;
    const std::string Marker = "\"envelope_version\":\"1.1\"";
    const size_t Pos = OldRaw.find(Marker);
    if (!TestTrue(TEXT("old-format marker found"), Pos != std::string::npos)) return false;
    OldRaw.replace(Pos, Marker.size(), "\"envelope_version\":\"1.0\"");
    wms::CommitResult OldC = Store.Commit(OldRaw, 13);
    TestFalse(TEXT("old format rejected"), OldC.committed);
    TestEqual(TEXT("old format typed"), WmsPersistF(OldC.status), FString(TEXT("UNSUPPORTED_ENVELOPE_VERSION")));
    TestEqual(TEXT("HEAD unchanged after old-format refusal"), WmsPersistReadFile(FPaths::Combine(SlotDir, TEXT("HEAD"))), HeadBeforeOld);
    TestEqual(TEXT("revision unchanged after old-format refusal"), Store.Open().current.revision, static_cast<int64>(2));

    // Foreign zone/world binding: rejected before any modification, counter does not advance.
    const FString ZoneBEnvelope = OtherZoneF;
    const FString ForeignRoot = WmsPersistMakeRoot(TEXT("Foreign"));
    Cleanup.Add(ForeignRoot);
    const std::string ForeignRootU = WmsPersistU(ForeignRoot);
    wms::DurableStore ForeignTarget(ForeignRootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::string ForeignZoneRaw;
    if (!TestTrue(TEXT("build foreign-zone envelope"), WmsPersistBuild(WmsPersistBodiesForRevision(1), WorldF, ZoneBEnvelope, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 0, ForeignZoneRaw))) return false;
    wms::CommitResult ForeignZoneC = ForeignTarget.Commit(ForeignZoneRaw, 0);
    TestFalse(TEXT("foreign zone envelope rejected"), ForeignZoneC.committed);
    TestEqual(TEXT("foreign zone typed"), WmsPersistF(ForeignZoneC.status), FString(TEXT("WORLD_SCOPE_MISMATCH")));
    std::string ForeignWorldRaw;
    if (!TestTrue(TEXT("build foreign-world envelope"), WmsPersistBuild(WmsPersistBodiesForRevision(1), OtherWorldF, ZoneF, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 0, ForeignWorldRaw))) return false;
    wms::CommitResult ForeignWorldC = ForeignTarget.Commit(ForeignWorldRaw, 0);
    TestFalse(TEXT("foreign world envelope rejected"), ForeignWorldC.committed);
    TestEqual(TEXT("foreign world typed"), WmsPersistF(ForeignWorldC.status), FString(TEXT("WORLD_SCOPE_MISMATCH")));
    TestEqual(TEXT("rejected owner leaves slot bootstrap"), static_cast<int32>(ForeignTarget.Open().kind), static_cast<int32>(wms::RecoveryKind::BOOTSTRAP));
    // Same slot still bootstraps at revision 1 (no generation consumed by rejected requests).
    std::string OwnRaw;
    if (!TestTrue(TEXT("build own genesis"), WmsPersistBuild(WmsPersistBodiesForRevision(1), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 0, OwnRaw))) return false;
    wms::CommitResult OwnC = ForeignTarget.Commit(OwnRaw, 0);
    TestTrue(TEXT("own genesis commits at revision 1"), OwnC.committed && OwnC.has_receipt && OwnC.receipt.revision == 1);

    // A slot copied from a foreign zone is a typed namespace mismatch; never overwritten.
    const FString ZoneBDir = FPaths::Combine(ForeignRoot, WorldF, ZoneBEnvelope);
    const FString ForeignSlot = FPaths::Combine(ForeignRoot, WorldF, ZoneF);
    if (!TestTrue(TEXT("foreign zone genesis committed"), wms::DurableStore(ForeignRootU, WorldU, WmsPersistU(ZoneBEnvelope), wms::FaultPlan{}, 3000).Commit(ForeignZoneRaw, 0).committed)) return false;
    // Copy the foreign-zone slot into the expected zone path: the copied HEAD is foreign there.
    const FString MixedRoot = WmsPersistMakeRoot(TEXT("Mixed"));
    Cleanup.Add(MixedRoot);
    const FString MixedRootSlot = FPaths::Combine(MixedRoot, WorldF, ZoneF);
    if (!TestTrue(TEXT("copy foreign zone into expected zone path"), WmsPersistCopySlot(ZoneBDir, MixedRootSlot))) return false;
    const std::string MixedRootU = WmsPersistU(MixedRoot);
    wms::DurableStore MixedStore(MixedRootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult MixedOpen = MixedStore.Open();
    TestEqual(TEXT("foreign-zone HEAD typed mismatch"), static_cast<int32>(MixedOpen.kind), static_cast<int32>(wms::RecoveryKind::NAMESPACE_MISMATCH));
    TestEqual(TEXT("foreign-zone HEAD code"), WmsPersistF(MixedOpen.code), FString(TEXT("NAMESPACE_MISMATCH")));
    const std::string MixedHeadBefore = WmsPersistReadFile(FPaths::Combine(MixedRootSlot, TEXT("HEAD")));
    std::string ZoneARaw;
    if (!TestTrue(TEXT("build zone A envelope"), WmsPersistBuild(WmsPersistBodiesForRevision(2), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 1, ZoneARaw))) return false;
    TestEqual(TEXT("commit refused in foreign namespace"), WmsPersistF(MixedStore.Commit(ZoneARaw, 1).status), FString(TEXT("NAMESPACE_MISMATCH")));
    TestEqual(TEXT("foreign HEAD untouched"), WmsPersistReadFile(FPaths::Combine(MixedRootSlot, TEXT("HEAD"))), MixedHeadBefore);
    TestEqual(TEXT("receipt in foreign-namespace slot typed mismatch"), WmsPersistF(MixedStore.VerifyReceipt(Mig.receipt, 10).code), FString(TEXT("NAMESPACE_MISMATCH")));
    TestEqual(TEXT("receipt from another slot rejected"), WmsPersistF(ForeignTarget.VerifyReceipt(Mig.receipt, 10).code), FString(TEXT("RECEIPT_MISMATCH")));
    return true;
}

// ---------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceWorkersQueueStopTest, "WMS.Persistence.WorkersQueueAndStop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceWorkersQueueStopTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Workers"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("WorkersW"));
    const FString ZoneF = WmsPersistMakeZone(TEXT("WorkersZ"));
    const std::string WorldU = WmsPersistU(WorldF);
    const std::string ZoneU = WmsPersistU(ZoneF);
    const std::string RootU = WmsPersistU(Root);

    wms::DurableStore Setup(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    std::string GenesisRaw;
    if (!TestTrue(TEXT("build genesis"), WmsPersistBuild(WmsPersistBodiesForRevision(1), WorldF, ZoneF, 1, WmsPersistTx(), TEXT("GENESIS"), 0, 1, 0, GenesisRaw))) return false;
    if (!TestTrue(TEXT("commit genesis"), Setup.Commit(GenesisRaw, 0).committed)) return false;

    // Two concurrent workers race on one slot; CAS + busy retry keeps revisions contiguous
    // and each revision has exactly one winner/receipt.
    struct FWmsPersistWinner { int64 Revision; std::string Checksum; std::string TxId; };
    std::mutex Mutex;
    std::vector<FWmsPersistWinner> Winners;
    std::atomic<bool> Failed{ false };
    constexpr int32 KPerWorker = 25;
    const int32 KAttempts = 200;
    auto MakeTxTable = [&](int32 Worker) { std::vector<FString> Out; for (int32 i = 0; i < KAttempts; ++i) Out.push_back(WmsPersistTx()); return Out; };
    std::vector<FString> TxTable[2] = { MakeTxTable(0), MakeTxTable(1) };
    const FWmsCopperBody TemplateBody = WmsPersistLiveBody(TEXT("TT5_Copper"), 11.0, 1000.0, 300.f);

    auto RunWorker = [&](int32 Worker)
    {
        int32 Done = 0;
        for (int32 Attempt = 0; Attempt < KAttempts && Done < KPerWorker && !Failed.load(); ++Attempt)
        {
            wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 5000);
            wms::OpenResult OR = Store.Open();
            if (OR.kind != wms::RecoveryKind::COMMITTED_OK) continue;
            const int64 Base = OR.current.revision;
            const int64 Rev = Base + 1;
            TArray<FWmsCopperBody> Bodies;
            FWmsCopperBody Body = TemplateBody;
            Body.MassKg = 20.0 + Worker * 1000.0 + Done;
            Body.InternalEnergyJ = 1000.0 + Rev * 10.0;
            Bodies.Add(Body);
            std::string Raw, Err;
            if (!WmsTestBuildEnvelopeRaw(Bodies, WorldF, ZoneF, 1, TxTable[Worker][Attempt], FString(TEXT("BODY_SNAPSHOT")), Base, Rev, Base, Raw, Err))
            {
                Failed.store(true); return;
            }
            wms::CommitResult CR = Store.Commit(Raw, Base);
            if (CR.committed && CR.has_receipt)
            {
                ++Done;
                std::lock_guard<std::mutex> Lock(Mutex);
                Winners.push_back({CR.receipt.revision, CR.receipt.checksum_sha256, CR.receipt.transaction_id});
            }
            else if (CR.status == "LOCK_BUSY" || CR.status == "BASE_REVISION_MISMATCH" || CR.status == "STALE_REVISION" || CR.status == "NON_CONSECUTIVE_REVISION")
            {
                continue;
            }
            else
            {
                Failed.store(true); return;
            }
        }
        if (Done < KPerWorker) Failed.store(true);
    };
    std::thread W0(RunWorker, 0);
    std::thread W1(RunWorker, 1);
    W0.join();
    W1.join();
    TestFalse(TEXT("two workers terminated cleanly"), Failed.load());
    TestEqual(TEXT("two workers produced exact count"), static_cast<int32>(Winners.size()), 2 * KPerWorker);
    std::sort(Winners.begin(), Winners.end(), [](const FWmsPersistWinner& A, const FWmsPersistWinner& B) { return A.Revision < B.Revision; });
    bool Contiguous = Winners.size() == 2 * KPerWorker;
    for (size_t i = 0; i < Winners.size() && Contiguous; ++i)
    {
        if (Winners[i].Revision != static_cast<int64>(i + 2)) Contiguous = false;
        for (size_t j = 0; j < i && Contiguous; ++j) if (Winners[i].Checksum == Winners[j].Checksum) Contiguous = false;
    }
    TestTrue(TEXT("revisions contiguous 2..N, no duplicate counter advance"), Contiguous);
    wms::DurableStore AfterWorkers(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
    wms::OpenResult OW = AfterWorkers.Open();
    TestEqual(TEXT("final revision after 2 workers"), OW.current.revision, static_cast<int64>(1 + 2 * KPerWorker));
    TestTrue(TEXT("final checksum matches last winner"), OW.current.checksum_sha256 == Winners.back().Checksum);
    TestTrue(TEXT("backup is previous winner"), OW.has_backup && OW.backup.revision == static_cast<int64>(2 * KPerWorker));

    // Single worker thread, stop/join, last readable intact.
    std::atomic<bool> SingleFailed{ false };
    std::thread Single([&]()
    {
        for (int32 i = 0; i < 10 && !SingleFailed.load(); ++i)
        {
            wms::DurableStore Store(RootU, WorldU, ZoneU, wms::FaultPlan{}, 5000);
            wms::OpenResult OR = Store.Open();
            if (OR.kind != wms::RecoveryKind::COMMITTED_OK) { SingleFailed.store(true); return; }
            const int64 Base = OR.current.revision;
            TArray<FWmsCopperBody> Bodies;
            Bodies.Add(WmsPersistLiveBody(TEXT("TT5_Copper"), 50.0 + i, 2000.0 + i, 310.f));
            std::string Raw, Err;
            if (!WmsTestBuildEnvelopeRaw(Bodies, WorldF, ZoneF, 1, WmsPersistTx(), FString(TEXT("BODY_SNAPSHOT")), Base, Base + 1, Base, Raw, Err)) { SingleFailed.store(true); return; }
            wms::CommitResult CR = Store.Commit(Raw, Base);
            if (!CR.committed && CR.status != "LOCK_BUSY" && CR.status != "BASE_REVISION_MISMATCH") { SingleFailed.store(true); return; }
            if (!CR.committed) --i; // bounded retry on CAS conflict
        }
    });
    Single.join();
    TestFalse(TEXT("single worker stopped cleanly"), SingleFailed.load());
    const int64 FinalRev = 1 + 2 * KPerWorker + 10;
    wms::OpenResult OSingle = AfterWorkers.Open();
    TestEqual(TEXT("single worker final revision"), OSingle.current.revision, FinalRev);

    // Namespace lock models a capacity-one publication queue: overload is typed LOCK_BUSY,
    // last readable stays intact, bounded caller retry then commits exactly once.
    std::string NextRaw;
    const FString NextTx = WmsPersistTx();
    if (!TestTrue(TEXT("build next revision"), WmsPersistBuild(WmsPersistBodiesForRevision(99), WorldF, ZoneF, 1, NextTx, TEXT("BODY_SNAPSHOT"), FinalRev, FinalRev + 1, FinalRev, NextRaw))) return false;
    const std::string FinalBytesBefore = WmsPersistReadFile(FPaths::Combine(WmsPersistF(AfterWorkers.zone_dir()), WmsPersistF(OSingle.current.generation_file)));
    {
        wms::DurableStore Holder(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::HandoffLease Lease;
        std::string LC, LD;
        if (!TestTrue(TEXT("hold namespace slot lock"), Holder.AcquireHandoffLease(3000, Lease, LC, LD))) return false;
        wms::DurableStore Blocker(RootU, WorldU, ZoneU, wms::FaultPlan{}, 0);
        wms::CommitResult Busy = Blocker.Commit(NextRaw, FinalRev);
        TestFalse(TEXT("overload does not commit"), Busy.committed);
        TestEqual(TEXT("overload typed LOCK_BUSY"), WmsPersistF(Busy.status), FString(TEXT("LOCK_BUSY")));
        TestEqual(TEXT("overload does not modify last readable"), WmsPersistReadFile(FPaths::Combine(WmsPersistF(AfterWorkers.zone_dir()), WmsPersistF(OSingle.current.generation_file))), FinalBytesBefore);
        wms::OpenResult BusyOpen = Blocker.Open();
        TestEqual(TEXT("reader sees lock busy"), static_cast<int32>(BusyOpen.kind), static_cast<int32>(wms::RecoveryKind::LOCK_BUSY));
        Lease.Close();
    }
    bool Retried = false;
    for (int32 Attempt = 0; Attempt < 40 && !Retried; ++Attempt)
    {
        wms::DurableStore RetryStore(RootU, WorldU, ZoneU, wms::FaultPlan{}, 2000);
        wms::CommitResult Retry = RetryStore.Commit(NextRaw, FinalRev);
        if (Retry.committed && Retry.has_receipt)
        {
            TestEqual(TEXT("bounded retry commits exactly next revision"), Retry.receipt.revision, FinalRev + 1);
            Retried = true;
        }
        else if (Retry.status != "LOCK_BUSY")
        {
            AddError(FString::Printf(TEXT("unexpected retry failure: %s"), *WmsPersistF(Retry.status)));
            break;
        }
        else
        {
            FPlatformProcess::Sleep(0.005f);
        }
    }
    TestTrue(TEXT("bounded retry succeeded"), Retried);
    wms::OpenResult OFinal = AfterWorkers.Open();
    TestEqual(TEXT("final revision after retry"), OFinal.current.revision, FinalRev + 1);
    TestTrue(TEXT("retry did not skip or double increment"), OFinal.has_backup && OFinal.backup.revision == FinalRev);

    // Active session lease is exclusive (single owner), release allows the next owner.
    {
        wms::DurableStore S1(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        wms::SessionLease L1, L2;
        std::string C1, D1, C2, D2;
        if (!TestTrue(TEXT("first session lease"), S1.AcquireSessionLease(0, L1, C1, D1))) return false;
        wms::DurableStore S2(RootU, WorldU, ZoneU, wms::FaultPlan{}, 3000);
        TestFalse(TEXT("second session lease refused"), S2.AcquireSessionLease(0, L2, C2, D2));
        TestEqual(TEXT("session busy typed"), WmsPersistF(C2), FString(TEXT("SESSION_LOCK_BUSY")));
        L1.Close();
        TestTrue(TEXT("session lease reacquired after release"), S2.AcquireSessionLease(0, L2, C2, D2));
    }
    return true;
}

// ---------------------------------------------------------------------------
// Runtime path: immutable snapshot, slot/world/zone binding, capacity-one
// coalescing commit queue and managed close (stop) leaving last readable bytes.
// ---------------------------------------------------------------------------

namespace WmsPersistenceTest
{
struct FWmsPersistScopedConfig
{
    int32 OldEnabled = 0;
    FString OldRoot, OldWorld;
    FWmsPersistScopedConfig(const FString& InRoot, const FString& InWorld)
    {
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRuntime"))) { OldEnabled = C->GetInt(); C->Set(1, ECVF_SetByGameSetting); }
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRoot"))) { OldRoot = C->GetString(); C->Set(*InRoot, ECVF_SetByGameSetting); }
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperWorld"))) { OldWorld = C->GetString(); C->Set(*InWorld, ECVF_SetByGameSetting); }
    }
    ~FWmsPersistScopedConfig()
    {
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRuntime"))) C->Set(OldEnabled, ECVF_SetByGameSetting);
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRoot"))) C->Set(*OldRoot, ECVF_SetByGameSetting);
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperWorld"))) C->Set(*OldWorld, ECVF_SetByGameSetting);
    }
};

bool WmsPersistWaitUntil(UWorld* W, AStTerrainLabGameMode* Mode, UWmsCopperRuntimeSubsystem* Wms,
                         TFunctionRef<bool()> Done, int32 MaxLoops = 1800)
{
    for (int32 i = 0; i < MaxLoops; ++i)
    {
        if (Done()) return true;
        if (Mode) Mode->Tick(0.26f);
        if (Wms) Wms->Poll(W);
        FPlatformProcess::Sleep(0.001f);
    }
    return Done();
}

AActor* WmsPersistFindCopper(UWorld* W)
{
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (ZoneBodyPersistence::FindBodyId(*It).ToString() == TEXT("TT5_Copper")) return *It;
    }
    return nullptr;
}

void WmsPersistRuntimeSetState(AActor* Body, float Humidity, float MagicDeltaJ, float TargetTempK, double PosX)
{
    auto* Mat = Body->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Body->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Body->GetRootComponent());
    if (!Mat || !Rune || !Root) return;
    Mat->ApplyHeatEnergy(0.f);
    const double Mass = Mat->GetMassKg();
    const double HTarget = Mat->Profile.EnthalpyJPerKgAtTemperature(TargetTempK);
    Mat->ApplyHeatEnergy(static_cast<float>(Mass * HTarget - Mat->Profile.InternalEnergy_J));
    Rune->SetHumidity(Humidity);
    Rune->AddMagicInjectionJ(TEXT("Cast"), MagicDeltaJ);
    Rune->ApplyContactChargeDelta(1.f);
    Root->SetWorldLocationAndRotation(FVector(PosX, 1750.0, 390.0), FRotator(3.f, 12.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
}

double WmsPersistStoredNum(const wms::ParsedEnvelope& Env, const TCHAR* Path)
{
    // Only used for simple paths in tests: body root, state.humidity.value, etc.
    const wms::JValue* Body = WmsPersistFindBody(Env, "TT5_Copper");
    if (!Body) return -1.e300;
    const FString Key(Path);
    if (Key == TEXT("mass_kg") || Key == TEXT("internal_energy_j") || Key == TEXT("temperature_k") ||
        Key == TEXT("surface_temperature_k") || Key == TEXT("core_temperature_k") || Key == TEXT("humidity"))
    {
        double D = 0.0;
        if (WmsPersistNum(*Body, TCHAR_TO_UTF8(*Key), D)) return D;
        const wms::JValue* State = Body->Find("state");
        if (State && WmsPersistNum(*State, TCHAR_TO_UTF8(*Key), D)) return D;
        if (State && WmsPersistNestedNum(*State, TCHAR_TO_UTF8(*Key), D)) return D;
        return -1.e300;
    }
    if (Key == TEXT("magic_cast"))
    {
        const wms::JValue* State = Body->Find("state");
        double D = 0.0;
        if (State && WmsPersistMapValueNum(*State, "magic_injection_j_by_source", "Cast", D)) return D;
        return -1.e300;
    }
    if (Key == TEXT("location_x"))
    {
        const wms::JValue* Tr = Body->Find("transform");
        double X = 0.0, Y = 0.0, Z = 0.0;
        if (Tr && WmsPersistVec(*Tr, "location_cm", X, Y, Z)) return X;
        return -1.e300;
    }
    if (Key == TEXT("linear_x"))
    {
        double X = 0.0, Y = 0.0, Z = 0.0;
        if (WmsPersistVec(*Body, "linear_velocity_cm_s", X, Y, Z)) return X;
        return -1.e300;
    }
    return -1.e300;
}

// Reads the runtime slot files directly (HEAD + generation bytes) so the runtime
// test never opens a DurableStore on the game thread and never pollutes the
// game-thread storage-operation counter it asserts on.
bool WmsPersistReadSlotRaw(const FString& Root, const FString& World, const FString& Zone,
                           std::string& OutCurrentRaw, std::string& OutBackupRaw,
                           int64& OutCurrentRev, int64& OutBackupRev, bool& bOutHasBackup)
{
    OutCurrentRaw.clear(); OutBackupRaw.clear(); OutCurrentRev = 0; OutBackupRev = 0; bOutHasBackup = false;
    const FString ZoneDir = FPaths::Combine(Root, World, Zone);
    const std::string HeadRaw = WmsPersistReadFile(FPaths::Combine(ZoneDir, TEXT("HEAD")));
    if (HeadRaw.empty()) return false;
    wms::JValue Doc; std::string ErrCode, ErrDetail;
    if (!wms::ParseJsonStrict(HeadRaw, Doc, ErrCode, ErrDetail)) return false;
    const wms::JValue* Cur = Doc.Find("current");
    if (!Cur || Cur->type != wms::JValue::Type::Object) return false;
    const wms::JValue* CurFile = Cur->Find("generation_file");
    const wms::JValue* CurRevV = Cur->Find("revision");
    if (!CurFile || CurFile->type != wms::JValue::Type::String || !CurRevV || CurRevV->type != wms::JValue::Type::Number) return false;
    OutCurrentRev = CurRevV->number_int;
    OutCurrentRaw = WmsPersistReadFile(FPaths::Combine(ZoneDir, WmsPersistF(CurFile->str)));
    if (OutCurrentRaw.empty()) return false;
    const wms::JValue* Bk = Doc.Find("backup");
    if (Bk && Bk->type == wms::JValue::Type::Object)
    {
        const wms::JValue* BkFile = Bk->Find("generation_file");
        const wms::JValue* BkRevV = Bk->Find("revision");
        if (!BkFile || BkFile->type != wms::JValue::Type::String || !BkRevV || BkRevV->type != wms::JValue::Type::Number) return false;
        OutBackupRev = BkRevV->number_int;
        OutBackupRaw = WmsPersistReadFile(FPaths::Combine(ZoneDir, WmsPersistF(BkFile->str)));
        if (OutBackupRaw.empty()) return false;
        bOutHasBackup = true;
    }
    return true;
}
} // namespace WmsPersistenceTest

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWmsPersistenceRuntimeQueueTest, "WMS.Persistence.RuntimeSnapshotQueueAndBinding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWmsPersistenceRuntimeQueueTest::RunTest(const FString& Parameters)
{
    using namespace WmsPersistenceTest;
    const FString Root = WmsPersistMakeRoot(TEXT("Runtime"));
    FWmsPersistCleanup Cleanup;
    Cleanup.Add(Root);
    const FString WorldF = WmsPersistMakeWorld(TEXT("RuntimeW"));
    const FName ZoneF(*WmsPersistMakeZone(TEXT("RuntimeZ")));
    FWmsPersistScopedConfig Config(Root, WorldF);

    CreatureFightFixture::FWorld Fixture(TEXT("WmsPersistRuntimeWorld"));
    UWorld* W = Fixture.Get();
    if (!TestNotNull(TEXT("world"), W)) return false;
    UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
    if (!TestNotNull(TEXT("zone subsystem"), Zones)) return false;
    Zones->ZoneIdOverride = ZoneF;
    AStTerrainLabGameMode* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("lab game mode"), Mode)) return false;
    Mode->StartPlay();
    UWmsCopperRuntimeSubsystem* Wms = UWmsCopperRuntimeSubsystem::Get(W);
    if (!TestNotNull(TEXT("WMS subsystem"), Wms)) return false;
    const bool bReady = WmsPersistWaitUntil(W, Mode, Wms, [&]() {
        return Wms->IsActivationFailed() || (Wms->IsWmsActiveForWorld(W, ZoneF) && Wms->IsAuthorityActive() && Zones->IsSnapshotApplied(ZoneF));
    });
    if (!TestTrue(TEXT("WMS activation ready"), bReady && !Wms->IsActivationFailed()))
    {
        AddError(FString::Printf(TEXT("activation failed: %s"), *Wms->GetLastError()));
        return false;
    }
    Mode->Tick(0.26f);
    Wms->Poll(W);
    if (!TestTrue(TEXT("idle after boot"), WmsPersistWaitUntil(W, Mode, Wms, [&]() { return Wms->GetTestOutstanding() == 0; }))) return false;

    AActor* Body = WmsPersistFindCopper(W);
    if (!TestNotNull(TEXT("copper body"), Body)) return false;
    auto* Mat = Body->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Body->FindComponentByClass<URunePhysicsComponent>();
    auto* RootComp = Cast<UPrimitiveComponent>(Body->GetRootComponent());
    if (!TestNotNull(TEXT("material state"), Mat) || !TestNotNull(TEXT("rune physics"), Rune) || !TestNotNull(TEXT("root primitive"), RootComp)) return false;

    // Slot binding: wrong owner/zone/world requests are refused without moving counters.
    const int64 RevBeforeBind = Wms->GetRevision();
    const int64 FenceBeforeBind = Wms->GetProviderFence();
    const int32 SuccessBeforeBind = Wms->GetCommitSuccessCount();
    const int32 RefusedBeforeBind = Wms->GetCommitRefusedCount();
    TestFalse(TEXT("foreign zone capture refused"), Wms->RequestCaptureCommit(W, FName(TEXT("ForeignZone_TL01"))));
    TestFalse(TEXT("null world capture refused"), Wms->RequestCaptureCommit(nullptr, ZoneF));
    TestFalse(TEXT("none zone capture refused"), Wms->RequestCaptureCommit(W, NAME_None));
    TestEqual(TEXT("wrong owner does not advance revision"), Wms->GetRevision(), RevBeforeBind);
    TestEqual(TEXT("wrong owner does not advance fence"), Wms->GetProviderFence(), FenceBeforeBind);
    TestEqual(TEXT("wrong owner does not advance success counter"), Wms->GetCommitSuccessCount(), SuccessBeforeBind);
    TestEqual(TEXT("wrong owner does not advance refused counter"), Wms->GetCommitRefusedCount(), RefusedBeforeBind);
    TestEqual(TEXT("wrong owner does not queue work"), Wms->GetTestOutstanding(), 0);

    // Snapshot immutability: state A is captured at request time while the worker is delayed.
    // A live mutation to B during publication must not change the in-flight bytes (rev1 stays A);
    // it schedules exactly one coalesced follow-up snapshot publishing B (rev2).
    WmsPersistRuntimeSetState(Body, 0.22f, 1000.f, 400.f, 4850.0);
    const float HumA = Rune->GetProfile().Humidity;
    const float TempA = Mat->Profile.Temperature_K;
    const double MassA = Mat->GetMassKg();
    const double EnergyA = Mat->Profile.InternalEnergy_J;
    Wms->SetTestWorkerDelayMs(150);
    if (!TestTrue(TEXT("capture A accepted"), Wms->RequestCaptureCommit(W, ZoneF))) return false;
    WmsPersistRuntimeSetState(Body, 0.77f, 9000.f, 520.f, 4950.0);
    const float HumB = Rune->GetProfile().Humidity;
    const float TempB = Mat->Profile.Temperature_K;
    const double MassB = Mat->GetMassKg();
    const double EnergyB = Mat->Profile.InternalEnergy_J;
    const double PosBX = RootComp->GetComponentLocation().X;
    const bool bRev2 = WmsPersistWaitUntil(W, Mode, Wms, [&]() {
        return Wms->HasReceipt() && Wms->GetRevision() >= 2 && Wms->GetTestOutstanding() == 0;
    }, 3500);
    if (!TestTrue(TEXT("A then coalesced B committed"), bRev2)) return false;
    TestEqual(TEXT("mutation during capture yields exactly one follow-up commit"), Wms->GetRevision(), static_cast<int64>(2));
    {
        std::string CurRaw, BkRaw; int64 CurRev = 0, BkRev = 0; bool bHasBk = false;
        if (!TestTrue(TEXT("runtime slot HEAD readable"), WmsPersistReadSlotRaw(Root, WorldF, ZoneF.ToString(), CurRaw, BkRaw, CurRev, BkRev, bHasBk))) return false;
        TestEqual(TEXT("rev2 current revision"), CurRev, static_cast<int64>(2));
        TestTrue(TEXT("rev2 has backup rev1"), bHasBk && BkRev == 1);
        wms::ParsedEnvelope EnvA, EnvB;
        if (!TestTrue(TEXT("rev1 backup parses"), WmsPersistParse(BkRaw, EnvA))) return false;
        if (!TestTrue(TEXT("rev2 current parses"), WmsPersistParse(CurRaw, EnvB))) return false;
        TestTrue(TEXT("rev1 immutable uses captured mass A"), WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("mass_kg")), MassA));
        TestTrue(TEXT("rev1 immutable uses captured energy A"), WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("internal_energy_j")), EnergyA));
        TestTrue(TEXT("rev1 immutable uses captured humidity A"), WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("humidity")), HumA));
        TestTrue(TEXT("rev1 immutable uses captured temperature A"), WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("temperature_k")), TempA));
        TestTrue(TEXT("rev1 immutable uses captured position A"), WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("location_x")), 4850.0, 1.e-4));
        TestTrue(TEXT("live mutation B is not in rev1"), !WmsPersistNear(WmsPersistStoredNum(EnvA, TEXT("humidity")), HumB, 1.e-4));
        TestTrue(TEXT("rev2 holds live mass B"), WmsPersistNear(WmsPersistStoredNum(EnvB, TEXT("mass_kg")), MassB));
        TestTrue(TEXT("rev2 holds live energy B"), WmsPersistNear(WmsPersistStoredNum(EnvB, TEXT("internal_energy_j")), EnergyB));
        TestTrue(TEXT("rev2 holds live humidity B"), WmsPersistNear(WmsPersistStoredNum(EnvB, TEXT("humidity")), HumB, 1.e-5));
        TestTrue(TEXT("rev2 holds live temperature B"), WmsPersistNear(WmsPersistStoredNum(EnvB, TEXT("temperature_k")), TempB, 1.e-5));
        TestTrue(TEXT("rev2 holds live position B"), WmsPersistNear(WmsPersistStoredNum(EnvB, TEXT("location_x")), PosBX, 1.e-4));
    }

    // Capacity-one coalescing commit queue: rev3 is in flight; twelve live mutations
    // each issue RequestCaptureCommit during CapturePending. They coalesce to one
    // pending recapture, yielding exactly rev4 = latest live state and backup rev3 = C.
    WmsPersistRuntimeSetState(Body, 0.33f, 2000.f, 450.f, 4900.0);
    const float Rev3Humidity = Rune->GetProfile().Humidity;
    const float Rev3Temp = Mat->Profile.Temperature_K;
    const double Rev3Magic = static_cast<double>(Rune->GetMagicInjectionJ(TEXT("Cast")));
    if (!TestTrue(TEXT("coalesced capture accepted"), Wms->RequestCaptureCommit(W, ZoneF))) return false;
    float LatestHumidity = Rev3Humidity;
    float LatestTemp = Rev3Temp;
    double LatestPos = RootComp->GetComponentLocation().X;
    for (int32 i = 1; i <= 12; ++i)
    {
        WmsPersistRuntimeSetState(Body, 0.34f + 0.01f * static_cast<float>(i), 100.f, 500.f + static_cast<float>(i), 4900.0 + 10.0 * static_cast<double>(i));
        LatestHumidity = Rune->GetProfile().Humidity;
        LatestTemp = Mat->Profile.Temperature_K;
        LatestPos = RootComp->GetComponentLocation().X;
        if (!TestTrue(FString::Printf(TEXT("coalesced request %d accepted"), i), Wms->RequestCaptureCommit(W, ZoneF))) return false;
    }
    const double LatestMagic = static_cast<double>(Rune->GetMagicInjectionJ(TEXT("Cast")));
    TestTrue(TEXT("capacity-one outstanding bounded"), Wms->GetTestOutstanding() <= 1);
    TestTrue(TEXT("bounded queue high-water"), Wms->GetQueueHighWater() <= 2);
    const bool bRev4 = WmsPersistWaitUntil(W, Mode, Wms, [&]() {
        return Wms->IsAuthorityActive() && Wms->HasReceipt() && Wms->GetRevision() >= 4 && Wms->GetTestOutstanding() == 0;
    }, 3500);
    if (!TestTrue(TEXT("coalesced recapture completed"), bRev4)) return false;
    Wms->SetTestWorkerDelayMs(0);
    TestEqual(TEXT("coalescing produced exactly one pending recapture"), Wms->GetRevision(), static_cast<int64>(4));
    const int64 RevisionBeforeClose = Wms->GetRevision();
    {
        std::string CurRaw, BkRaw; int64 CurRev = 0, BkRev = 0; bool bHasBk = false;
        if (!TestTrue(TEXT("runtime slot HEAD readable after coalescing"), WmsPersistReadSlotRaw(Root, WorldF, ZoneF.ToString(), CurRaw, BkRaw, CurRev, BkRev, bHasBk))) return false;
        TestEqual(TEXT("rev4 revision"), CurRev, static_cast<int64>(4));
        TestTrue(TEXT("rev4 has backup rev3"), bHasBk && BkRev == 3);
        wms::ParsedEnvelope Env4, Env3;
        if (!TestTrue(TEXT("rev4 parses"), WmsPersistParse(CurRaw, Env4))) return false;
        if (!TestTrue(TEXT("backup rev3 parses"), WmsPersistParse(BkRaw, Env3))) return false;
        TestEqual(TEXT("rev4 epoch"), Env4.meta.epoch, static_cast<int64>(1));
        TestTrue(TEXT("rev4 holds latest humidity"), WmsPersistNear(WmsPersistStoredNum(Env4, TEXT("humidity")), LatestHumidity, 1.e-5));
        TestTrue(TEXT("rev4 holds latest temperature"), WmsPersistNear(WmsPersistStoredNum(Env4, TEXT("temperature_k")), LatestTemp, 1.e-5));
        TestTrue(TEXT("rev4 holds latest position"), WmsPersistNear(WmsPersistStoredNum(Env4, TEXT("location_x")), LatestPos, 1.e-4));
        TestTrue(TEXT("rev4 holds accumulated magic"), WmsPersistNear(WmsPersistStoredNum(Env4, TEXT("magic_cast")), LatestMagic, 1.e-3));
        // Backup rev3 is the independent full copy captured before the coalesced mutations.
        TestEqual(TEXT("backup rev3 revision"), Env3.meta.revision, static_cast<int64>(3));
        TestTrue(TEXT("backup rev3 retains in-flight humidity"), WmsPersistNear(WmsPersistStoredNum(Env3, TEXT("humidity")), Rev3Humidity, 1.e-5));
        TestTrue(TEXT("backup rev3 retains in-flight temperature"), WmsPersistNear(WmsPersistStoredNum(Env3, TEXT("temperature_k")), Rev3Temp, 1.e-5));
        TestTrue(TEXT("backup rev3 retains in-flight magic"), WmsPersistNear(WmsPersistStoredNum(Env3, TEXT("magic_cast")), Rev3Magic, 1.e-3));
        TestTrue(TEXT("backup rev3 predates coalesced latest"), !WmsPersistNear(WmsPersistStoredNum(Env3, TEXT("humidity")), LatestHumidity, 1.e-4));
    }

    // Managed close / worker stop: no GT storage ops, session released, durable bytes remain readable.
    if (!TestTrue(TEXT("managed close requested"), Wms->RequestManagedClose(W))) return false;
    const bool bClosed = WmsPersistWaitUntil(W, nullptr, Wms, [&]() { return Wms->IsReadyToClose(); }, 3500);
    if (!TestTrue(TEXT("managed close completed"), bClosed)) return false;
    TestFalse(TEXT("session lease released on close"), Wms->IsSessionHeld());
    TestEqual(TEXT("no game-thread storage ops"), Wms->GetGameThreadStorageOpCount(), 0);
    TestTrue(TEXT("close did not lose or duplicate revisions"), Wms->GetRevision() >= RevisionBeforeClose && Wms->GetRevision() <= RevisionBeforeClose + 1);
    {
        std::string CurRaw, BkRaw; int64 CurRev = 0, BkRev = 0; bool bHasBk = false;
        if (!TestTrue(TEXT("last readable after close loads"), WmsPersistReadSlotRaw(Root, WorldF, ZoneF.ToString(), CurRaw, BkRaw, CurRev, BkRev, bHasBk))) return false;
        TestTrue(TEXT("post-close revision equals runtime revision"), CurRev == Wms->GetRevision());
        TestTrue(TEXT("post-close backup full copy present"), bHasBk && BkRev == CurRev - 1);
        wms::ParsedEnvelope CloseEnv;
        TestTrue(TEXT("post-close current parses"), WmsPersistParse(CurRaw, CloseEnv));
    }
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
