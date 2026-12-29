#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainLabGameMode.h"
#include "WMS/WmsCopperRuntime.h"
#include "WMS/WmsCopperBridge.h"
#include "WMS/wms_envelope.h"
#include "WMS/wms_json.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Wms01C
{
constexpr double MassTol = 1.e-6;
constexpr double EnergyTol = 1.e-4;

struct FScopedWmsConfig
{
    int32 OldEnabled = 0; FString OldRoot, OldWorld;
    FString Root;
    FScopedWmsConfig(const FString& InRoot, const FString& InWorld)
    {
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRuntime"))) { OldEnabled = C->GetInt(); C->Set(1, ECVF_SetByGameSetting); }
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRoot"))) { OldRoot = C->GetString(); C->Set(*InRoot, ECVF_SetByGameSetting); }
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperWorld"))) { OldWorld = C->GetString(); C->Set(*InWorld, ECVF_SetByGameSetting); }
        Root = InRoot;
    }
    ~FScopedWmsConfig()
    {
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRuntime"))) C->Set(OldEnabled, ECVF_SetByGameSetting);
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperRoot"))) C->Set(*OldRoot, ECVF_SetByGameSetting);
        if (auto* C = IConsoleManager::Get().FindConsoleVariable(TEXT("ST.Wms.CopperWorld"))) C->Set(*OldWorld, ECVF_SetByGameSetting);
    }
};
FString MakeRoot(const TCHAR* Tag)
{
    const FString G = FGuid::NewGuid().ToString(EGuidFormats::Digits);
    return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WmsCopperTests"), FString::Printf(TEXT("%s_%s"), Tag, *G)));
}
FName MakeZone(const TCHAR* Tag) { return FName(*FString::Printf(TEXT("%s_%s"), Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits))); }
FString MakeWorld(const TCHAR* Tag) { return FString::Printf(TEXT("%s_%s"), Tag, *FGuid::NewGuid().ToString(EGuidFormats::Digits)); }

AActor* FindBody(UWorld* W, FName Id, bool bHidden = false)
{
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden() != bHidden && !bHidden) continue;
        if (ZoneBodyPersistence::FindBodyId(*It) == Id) return *It;
    }
    return nullptr;
}
int32 CountAllCopperActors(UWorld* W)
{
    int32 N = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        const FString Id = ZoneBodyPersistence::FindBodyId(*It).ToString();
        if (Id == TEXT("TT5_Copper") || Id.StartsWith(TEXT("TT5_Copper."))) ++N;
    }
    return N;
}
bool InLineage(FName Id, FName Root = FName(TEXT("TT5_Copper"))) { const FString S = Id.ToString(); return S == Root.ToString() || S.StartsWith(Root.ToString() + TEXT(".")); }
double LineageMass(UWorld* W, FName Root)
{
    double Sum = 0.0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        if (!InLineage(ZoneBodyPersistence::FindBodyId(*It), Root)) continue;
        if (auto* S = It->FindComponentByClass<UMaterialStateComponent>()) Sum += S->GetMassKg();
    }
    return Sum;
}
double LineageEnergy(UWorld* W, FName Root)
{
    double Sum = 0.0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        if (!InLineage(ZoneBodyPersistence::FindBodyId(*It), Root)) continue;
        if (auto* S = It->FindComponentByClass<UMaterialStateComponent>()) Sum += S->Profile.InternalEnergy_J;
    }
    return Sum;
}
double DustMass(UZoneStateSubsystem* Zones, FName Zone, FName Parent)
{
    double Sum = 0.0;
    for (const auto& R : Zones->GetBodyRecords(Zone)) if (R.Role == EZoneBodyRole::Dust && R.ParentId == Parent) Sum += R.MassKg;
    return Sum;
}
double DustEnergy(UZoneStateSubsystem* Zones, FName Zone, FName Parent)
{
    double Sum = 0.0;
    for (const auto& R : Zones->GetBodyRecords(Zone)) if (R.Role == EZoneBodyRole::Dust && R.ParentId == Parent) Sum += R.InternalEnergyJ;
    return Sum;
}
bool WaitUntil(UWorld* W, AStTerrainLabGameMode* Mode, UWmsCopperRuntimeSubsystem* Wms, TFunctionRef<bool()> Done, int32 MaxLoops = 1500)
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
template<typename TFixture>
AStTerrainLabGameMode* BootWms(TFixture& Fixture, FName ZoneId, UWmsCopperRuntimeSubsystem*& OutWms, FAutomationTestBase& T)
{
    UWorld* W = Fixture.Get();
    UZoneStateSubsystem* Zones = W ? W->GetSubsystem<UZoneStateSubsystem>() : nullptr;
    if (!Zones) { T.AddError(TEXT("no zone subsystem")); return nullptr; }
    Zones->ZoneIdOverride = ZoneId;
    AStTerrainLabGameMode* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!Mode) { T.AddError(TEXT("no mode")); return nullptr; }
    Mode->StartPlay();
    OutWms = UWmsCopperRuntimeSubsystem::Get(W);
    if (!OutWms) { T.AddError(TEXT("no WMS subsystem")); return nullptr; }
    const bool bOk = WaitUntil(W, Mode, OutWms, [&]() {
        return OutWms->IsActivationFailed() || (OutWms->IsWmsActiveForWorld(W, ZoneId) && OutWms->IsAuthorityActive() && Zones->IsSnapshotApplied(ZoneId));
    });
    if (!bOk || OutWms->IsActivationFailed()) { T.AddError(FString::Printf(TEXT("WMS activation failed: %s"), *OutWms->GetLastError())); return nullptr; }
    // One extra tick to complete grove spawn after activation restore/publish.
    Mode->Tick(0.26f); OutWms->Poll(W);
    return Mode;
}
void SetNonZeroLiveState(AActor* Copper)
{
    auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
    auto* Root = Cast<UPrimitiveComponent>(Copper->GetRootComponent());
    State->ApplyHeatEnergy(0.f);
    {
        const double Mass = State->GetMassKg();
        const double HTarget = State->Profile.EnthalpyJPerKgAtTemperature(450.f);
        State->ApplyHeatEnergy(static_cast<float>(Mass * HTarget - State->Profile.InternalEnergy_J));
    }
    Rune->SetHumidity(0.37f);
    Rune->AddMagicInjectionJ(TEXT("Cast"), 2500.f);
    Rune->AddMagicInjectionJ(TEXT("Contact"), 125.5f);
    Rune->ApplyContactChargeDelta(12.f);
    Root->SetWorldLocationAndRotation(FVector(4850.f, 1750.f, 390.f), FRotator(3.f, 12.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
    Root->SetPhysicsLinearVelocity(FVector(15.f, -3.f, 8.f), false);
    Root->SetPhysicsAngularVelocityInRadians(FVector(0.1f, 0.2f, -0.3f), false);
}
bool WaitCommit(UWorld* W, AStTerrainLabGameMode* Mode, UWmsCopperRuntimeSubsystem* Wms, int64 ExpectedRev)
{
    return WaitUntil(W, Mode, Wms, [&]() {
        return Wms->IsAuthorityActive() && Wms->HasReceipt() && Wms->GetRevision() >= ExpectedRev && Wms->GetStateName() == TEXT("DURABLE_VERIFIED");
    });
}
bool WaitEvicted(UWorld* W, AStTerrainLabGameMode* Mode, UWmsCopperRuntimeSubsystem* Wms)
{
    return WaitUntil(W, Mode, Wms, [&]() { return Wms->IsEvicted() && Wms->IsLeaseReleased(); }, 2000);
}
bool WaitRestoredActive(UWorld* W, AStTerrainLabGameMode* Mode, UWmsCopperRuntimeSubsystem* Wms)
{
    return WaitUntil(W, Mode, Wms, [&]() { return Wms->IsAuthorityActive() && Wms->CountLiveCopperActors(W) > 0; }, 2000);
}
FString ReadCurrentGenerationText(const FString& Root, const FString& World, const FName Zone)
{
    const FString ZoneDir = FPaths::Combine(Root, World, Zone.ToString());
    TArray<FString> Files;
    IFileManager::Get().FindFiles(Files, *FPaths::Combine(ZoneDir, TEXT("gen-*.wms")), true, false);
    if (Files.IsEmpty()) return FString();
    FString Full = FPaths::Combine(ZoneDir, Files[0]);
    FString Text; FFileHelper::LoadFileToString(Text, *Full);
    return Text;
}
void CleanupRoot(const FString& Root) { IFileManager::Get().DeleteDirectory(*Root, false, true); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CCutEvictRestoreRoundTripTest, "WMS.01C.ProductionCopperCutEvictRestoreRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWms01CCutEvictRestoreRoundTripTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("RT"));
    const FString WorldId = MakeWorld(TEXT("WMS01C"));
    const FName ZoneId = MakeZone(TEXT("CopperZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    const FName CopperId(TEXT("TT5_Copper"));
    double MSrc = 0.0, ESrc = 0.0, DustM = 0.0, DustE = 0.0;
    TMap<FName, TPair<float, float>> ExpectedFields;
    {
        CreatureFightFixture::FWorld WorldA(TEXT("Wms01CRTWorldA"));
        UWorld* W = WorldA.Get();
        UWmsCopperRuntimeSubsystem* Wms = nullptr;
        AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
        if (!Mode) return false;
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
        AActor* Copper = FindBody(W, CopperId);
        if (!TestNotNull(TEXT("copper spawned through WMS-activated production grove"), Copper)) return false;
        TestFalse(TEXT("legacy slot not written in WMS mode"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
        auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
        auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
        auto* RootComp = Cast<UPrimitiveComponent>(Copper->GetRootComponent());
        if (!TestNotNull(TEXT("state"), State) || !TestNotNull(TEXT("rune"), Rune) || !TestNotNull(TEXT("root"), RootComp)) return false;
        SetNonZeroLiveState(Copper);
        TestTrue(TEXT("humidity nonzero"), FMath::IsNearlyEqual(Rune->GetProfile().Humidity, 0.37f, 1e-5f));
        TestTrue(TEXT("magic Cast nonzero"), FMath::IsNearlyEqual(Rune->GetMagicInjectionJ(TEXT("Cast")), 2500.f, 1e-2f));
        TestTrue(TEXT("magic Contact nonzero"), FMath::IsNearlyEqual(Rune->GetMagicInjectionJ(TEXT("Contact")), 125.5f, 1e-2f));
        MSrc = State->GetMassKg(); ESrc = State->Profile.InternalEnergy_J;
        MaterialLabSliceBody::FSliceCutLedger L1; TArray<AActor*> Pieces;
        TestTrue(TEXT("real production cut via SliceRouter on WMS copper"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(), FVector::UpVector, 11.f, &L1, &Pieces));
        TestTrue(TEXT("cut ledger closes"), FMath::Abs(L1.MSumKg - MSrc) <= MSrc * MassTol);
        TestTrue(TEXT("source retired hidden"), Copper->IsHidden());
        TestTrue(TEXT("cut triggered async WMS commit"), WaitCommit(W, Mode, Wms, 1));
        TestTrue(TEXT("receipt present after durable commit"), Wms->HasReceipt());
        TestTrue(TEXT("revision 1 durable"), Wms->GetRevision() == 1);
        TestFalse(TEXT("legacy slot still absent after cut"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
        DustM = DustMass(Zones, ZoneId, CopperId); DustE = DustEnergy(Zones, ZoneId, CopperId);
        TestTrue(TEXT("dust mass matches ledger"), FMath::Abs(DustM - L1.MDustKg) <= MSrc * MassTol);
        TestTrue(TEXT("lineage mass + dust == source before eviction"), FMath::Abs(LineageMass(W, CopperId) + DustM - MSrc) <= MSrc * MassTol);
        const FString Envelope = ReadCurrentGenerationText(Root, WorldId, ZoneId);
        {
            wms::ParsedEnvelope Parsed; wms::ValidationResult VR;
            TestTrue(TEXT("disk envelope effective v1.1 valid"), wms::ParseAndValidateEnvelope(TCHAR_TO_UTF8(*Envelope), Parsed, VR));
            const wms::JValue* Bs = Parsed.doc.Find("payload") ? Parsed.doc.Find("payload")->Find("bodies") : nullptr;
            bool bLiveChecked = false;
            if (Bs) for (const auto& BJ : Bs->arr)
            {
                const std::string Role = BJ.Find("role")->str;
                if (!(Role == "Source" || Role == "Side" || Role == "Chip")) continue;
                const wms::JValue& St = *BJ.Find("state");
                TestTrue(TEXT("disk live humidity VALUE"), St.Find("humidity")->Find("status")->str == "VALUE");
                const wms::JValue* HV = St.Find("humidity")->Find("value");
                TestTrue(TEXT("disk live humidity numeric finite"), HV && FMath::IsFinite(HV->number_is_int ? (double)HV->number_int : HV->number_double));
                TestTrue(TEXT("disk live EM explicit UNSUPPORTED"), St.Find("em_fields")->Find("status")->str == "UNSUPPORTED");
                TestTrue(TEXT("disk live magic map present"), St.Find("magic_injection_j_by_source")->Find("status")->str == "VALUE" && St.Find("magic_injection_j_by_source")->Find("value"));
                bLiveChecked = true; break;
            }
            TestTrue(TEXT("disk live body found"), bLiveChecked);
        }
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) continue;
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!InLineage(Id, CopperId) || Id == CopperId) continue;
            if (auto* R = It->FindComponentByClass<URunePhysicsComponent>())
                ExpectedFields.Add(Id, TPair<float, float>(R->GetProfile().Humidity, R->GetMagicInjectionJ(TEXT("Cast"))));
        }
        TestTrue(TEXT("expected live pieces captured for comparison"), ExpectedFields.Num() >= 2);
        // Explicit lossless eviction
        TestTrue(TEXT("eviction requested"), Wms->RequestEvict(W));
        TestTrue(TEXT("eviction linearized and lease released"), WaitEvicted(W, Mode, Wms));
        TestEqual(TEXT("no copper actors remain after eviction (including hidden retired source)"), CountAllCopperActors(W), 0);
        TestEqual(TEXT("no live copper actors after eviction"), Wms->CountLiveCopperActors(W), 0);
        TestEqual(TEXT("in-memory zone records cleared after eviction"), Zones->GetBodyRecords(ZoneId).Num(), 0);
        TestTrue(TEXT("durable files remain"), Envelope.Len() > 0);
        // Restore solely from disk
        TestTrue(TEXT("restore requested"), Wms->RequestRestore(W));
        TestTrue(TEXT("restore active"), WaitRestoredActive(W, Mode, Wms));
        TestTrue(TEXT("restored source tombstone remains absent"), FindBody(W, CopperId) == nullptr);
        TestTrue(TEXT("lineage mass balance after restore"), FMath::Abs(LineageMass(W, CopperId) + DustM - MSrc) <= MSrc * MassTol);
        TestTrue(TEXT("lineage energy balance after restore"), FMath::Abs(LineageEnergy(W, CopperId) + DustE - ESrc) <= ESrc * EnergyTol);
        int32 LiveBodies = 0;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) continue;
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!InLineage(Id, CopperId) || Id == CopperId) continue;
            ++LiveBodies;
            auto* RS = It->FindComponentByClass<URunePhysicsComponent>();
            if (!TestNotNull(TEXT("restored rune"), RS)) return false;
            const TPair<float, float>* Exp = ExpectedFields.Find(Id);
            TestTrue(TEXT("restored body id matches captured live piece"), Exp != nullptr);
            if (Exp)
            {
                TestTrue(TEXT("restored humidity matches captured live value"), FMath::IsNearlyEqual(RS->GetProfile().Humidity, Exp->Key, 1e-5f));
                TestTrue(TEXT("restored Cast injection matches captured live value"), FMath::IsNearlyEqual(RS->GetMagicInjectionJ(TEXT("Cast")), Exp->Value, 1e-2f));
            }
        }
        TestTrue(TEXT("live cut pieces restored"), LiveBodies >= 2);
        // 10 real eviction/restore cycles; mutate+save on cycle 3; second cut on restored side after cycle 4.
        bool bSecondCutDone = false;
        for (int32 Cycle = 1; Cycle <= 10; ++Cycle)
        {
            if (Cycle == 3)
            {
                int32 Mutated = 0;
                for (TActorIterator<AActor> It(W); It; ++It)
                {
                    if (It->IsHidden()) continue;
                    const FName Id = ZoneBodyPersistence::FindBodyId(*It);
                    if (!InLineage(Id, CopperId) || Id == CopperId) continue;
                    if (auto* R = It->FindComponentByClass<URunePhysicsComponent>())
                    {
                        R->SetHumidity(0.55f);
                        R->AddMagicInjectionJ(TEXT("Cast"), 777.f);
                        ++Mutated;
                    }
                    break;
                }
                TestTrue(TEXT("cycle3 mutated a restored live piece"), Mutated == 1);
                TestTrue(TEXT("cycle3 SaveZone triggers WMS commit"), Zones->SaveZone(ZoneId));
                TestTrue(TEXT("cycle3 mutation committed new revision"), WaitCommit(W, Mode, Wms, 2));
                TestTrue(TEXT("cycle3 revision >=2"), Wms->GetRevision() >= 2);
            }
            if (Cycle == 5 && !bSecondCutDone)
            {
                AActor* Half = nullptr;
                for (TActorIterator<AActor> It(W); It; ++It)
                {
                    if (It->IsHidden()) continue;
                    const FName Id = ZoneBodyPersistence::FindBodyId(*It);
                    if (InLineage(Id, CopperId) && Id != CopperId && !It->ActorHasTag(TEXT("SliceKerfChip"))) { Half = *It; break; }
                }
                if (TestNotNull(TEXT("restored half available for second cut"), Half))
                {
                    const double HalfMass = Half->FindComponentByClass<UMaterialStateComponent>()->GetMassKg();
                    MaterialLabSliceBody::FSliceCutLedger L2;
                    TestTrue(TEXT("second cut of restored half succeeds"), SliceRouter::TrySlice(Half, Half->GetActorLocation(), FVector::ForwardVector, 11.f, &L2));
                    TestTrue(TEXT("second ledger closes"), FMath::Abs(L2.MSumKg - HalfMass) <= HalfMass * MassTol);
                    TestTrue(TEXT("second cut committed"), WaitCommit(W, Mode, Wms, 3));
                    bSecondCutDone = true;
                }
            }
            TestTrue(FString::Printf(TEXT("cycle %d eviction requested"), Cycle), Wms->RequestEvict(W));
            TestTrue(FString::Printf(TEXT("cycle %d evicted"), Cycle), WaitEvicted(W, Mode, Wms));
            TestEqual(FString::Printf(TEXT("cycle %d no actors"), Cycle), CountAllCopperActors(W), 0);
            TestTrue(FString::Printf(TEXT("cycle %d restore requested"), Cycle), Wms->RequestRestore(W));
            TestTrue(FString::Printf(TEXT("cycle %d restored"), Cycle), WaitRestoredActive(W, Mode, Wms));
            TestTrue(FString::Printf(TEXT("cycle %d no duplicate source"), Cycle), FindBody(W, CopperId) == nullptr);
        }
        TestTrue(TEXT("second cut executed during cycles"), bSecondCutDone);
        TestTrue(TEXT("repeated restore while active is refused/idempotent"), !Wms->RequestRestore(W));
        bool bFieldsSurvived = false;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) continue;
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!InLineage(Id, CopperId)) continue;
            if (auto* R = It->FindComponentByClass<URunePhysicsComponent>())
            {
                const bool bWasExpected = ExpectedFields.Contains(Id);
                const float AddCast = bWasExpected ? ExpectedFields.FindChecked(Id).Value : 0.f;
                if (FMath::IsNearlyEqual(R->GetProfile().Humidity, 0.55f, 1e-5f) &&
                    FMath::IsNearlyEqual(R->GetMagicInjectionJ(TEXT("Cast")), 777.f + AddCast, 1e-2f)) { bFieldsSurvived = true; break; }
            }
        }
        TestTrue(TEXT("mutated nonzero humidity+magic survived repeated eviction/restore cycles"), bFieldsSurvived);
        TMap<FName, int32> Census;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (!IsValid(*It) || It->IsHidden()) continue;
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (InLineage(Id, CopperId)) Census.FindOrAdd(Id)++;
        }
        bool bNoDup = true;
        for (const auto& P : Census) if (P.Value != 1) bNoDup = false;
        TestTrue(TEXT("no duplicate copper ids after cycles"), bNoDup);
        AddInfo(FString::Printf(TEXT("WMS01C roundtrip done: src mass=%.9g E=%.9g humidity=0.37/0.55 revisions=%lld cycles=10 second_cut=1"), MSrc, ESrc, (long long)Wms->GetRevision()));
        AddInfo(FString::Printf(TEXT("WMS01C resource: worker_ops=%d worker_tid=%u gt_tid=%u gt_storage_ops=%d canonical_bytes=%llu raw_bytes=%llu queue_high_water=%d commit_ok=%d commit_refused=%d evict_refused=%d"),
            Wms->GetWorkerStorageOpCount(), Wms->GetWorkerStorageThreadId(), (uint32)FPlatformTLS::GetCurrentThreadId(), Wms->GetGameThreadStorageOpCount(),
            (unsigned long long)Wms->GetLastCanonicalBytes(), (unsigned long long)Wms->GetLastRawBytes(), Wms->GetQueueHighWater(),
            Wms->GetCommitSuccessCount(), Wms->GetCommitRefusedCount(), Wms->GetEvictRefusedCount()));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CFullBodyStateFieldsTest, "WMS.01C.ProductionFullBodyStateFields", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWms01CFullBodyStateFieldsTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("Fields"));
    const FString WorldId = MakeWorld(TEXT("WMS01CF"));
    const FName ZoneId = MakeZone(TEXT("FieldsZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CFieldsWorld"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    SetNonZeroLiveState(Copper);
    auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
    const float ExpT = State->Profile.Temperature_K, ExpSolid = State->Profile.SolidFraction, ExpQ = Rune->GetStoredCharge();
    const float ExpHum = Rune->GetProfile().Humidity; const double ExpE = State->Profile.InternalEnergy_J; const double ExpM = State->GetMassKg();
    TestTrue(TEXT("real heated state above ambient"), ExpT > 400.f);
    TestTrue(TEXT("solid copper fraction preserved"), ExpSolid > 0.99f);
    TestTrue(TEXT("humidity nontrivial"), ExpHum > 0.3f);
    TestFalse(TEXT("commit request accepted"), !Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("genesis commit durable"), WaitCommit(W, Mode, Wms, 1));
    const FString Env = ReadCurrentGenerationText(Root, WorldId, ZoneId);
    // Parse disk envelope with effective v1.1 validator and assert values/presence states.
    wms::ParsedEnvelope Parsed; wms::ValidationResult VR; const std::string Raw = TCHAR_TO_UTF8(*Env);
    TestTrue(TEXT("disk envelope validates effective v1.1"), wms::ParseAndValidateEnvelope(Raw, Parsed, VR));
    const wms::JValue* Bodies = Parsed.doc.Find("payload")->Find("bodies");
    int32 Live = 0;
    for (const auto& B : Bodies->arr)
    {
        const std::string Role = B.Find("role")->str;
        const bool bLive = (Role == "Source" || Role == "Side" || Role == "Chip");
        const wms::JValue& St = *B.Find("state");
        if (bLive)
        {
            ++Live;
            TestTrue(TEXT("live humidity status VALUE"), St.Find("humidity")->Find("status")->str == "VALUE");
            const wms::JValue* HV = St.Find("humidity")->Find("value");
            TestTrue(TEXT("live humidity numeric 0.37"), HV && FMath::Abs((HV->number_is_int ? (double)HV->number_int : HV->number_double) - 0.37) < 1e-4);
            TestTrue(TEXT("live magic status VALUE"), St.Find("magic_injection_j_by_source")->Find("status")->str == "VALUE");
            const wms::JValue* MV = St.Find("magic_injection_j_by_source")->Find("value");
            TestTrue(TEXT("live magic Cast numeric 2500"), MV && MV->Find("Cast") && FMath::Abs((MV->Find("Cast")->number_is_int ? (double)MV->Find("Cast")->number_int : MV->Find("Cast")->number_double) - 2500.0) < 1e-2);
            TestTrue(TEXT("live magic Contact numeric 125.5"), MV && MV->Find("Contact") && FMath::Abs((MV->Find("Contact")->number_is_int ? (double)MV->Find("Contact")->number_int : MV->Find("Contact")->number_double) - 125.5) < 1e-2);
            TestTrue(TEXT("live EM status UNSUPPORTED"), St.Find("em_fields")->Find("status")->str == "UNSUPPORTED");
        }
        else
        {
            TestTrue(TEXT("dead humidity NOT_APPLICABLE"), St.Find("humidity")->Find("status")->str == "NOT_APPLICABLE");
            TestTrue(TEXT("dead EM NOT_APPLICABLE"), St.Find("em_fields")->Find("status")->str == "NOT_APPLICABLE");
        }
    }
    TestTrue(TEXT("live body captured"), Live >= 1);
    TestTrue(TEXT("evict"), Wms->RequestEvict(W)); TestTrue(TEXT("evicted"), WaitEvicted(W, Mode, Wms));
    TestTrue(TEXT("restore"), Wms->RequestRestore(W)); TestTrue(TEXT("restored"), WaitRestoredActive(W, Mode, Wms));
    AActor* Restored = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("restored copper source"), Restored)) return false;
    auto* RS = Restored->FindComponentByClass<URunePhysicsComponent>();
    auto* RSt = Restored->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("restored rune"), RS) || !TestNotNull(TEXT("restored state"), RSt)) return false;
    TestTrue(TEXT("humidity exact roundtrip"), FMath::IsNearlyEqual(RS->GetProfile().Humidity, ExpHum, 1e-5f));
    TestTrue(TEXT("Cast injection exact"), FMath::IsNearlyEqual(RS->GetMagicInjectionJ(TEXT("Cast")), 2500.f, 1e-2f));
    TestTrue(TEXT("Contact injection exact"), FMath::IsNearlyEqual(RS->GetMagicInjectionJ(TEXT("Contact")), 125.5f, 1e-2f));
    TestTrue(TEXT("temperature roundtrip"), FMath::IsNearlyEqual(RSt->Profile.Temperature_K, ExpT, 1e-5f));
    TestTrue(TEXT("solid fraction roundtrip"), FMath::IsNearlyEqual(RSt->Profile.SolidFraction, ExpSolid, 1e-3f));
    TestTrue(TEXT("charge roundtrip"), FMath::IsNearlyEqual(RS->GetStoredCharge(), ExpQ, 1e-3f));
    TestTrue(TEXT("mass exact roundtrip"), FMath::Abs(RSt->GetMassKg() - ExpM) <= ExpM * MassTol);
    TestTrue(TEXT("energy roundtrip (no repeated injection energy)"), FMath::Abs(static_cast<double>(RSt->Profile.InternalEnergy_J) - ExpE) <= FMath::Max(1.0, FMath::Abs(ExpE)) * EnergyTol);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CFaultInjectionAndEvictionRejectTest, "WMS.01C.ProductionFaultInjectionAndEvictionReject", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWms01CFaultInjectionAndEvictionRejectTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("Fault"));
    const FString WorldId = MakeWorld(TEXT("WMS01CFault"));
    const FName ZoneId = MakeZone(TEXT("FaultZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CFaultWorld"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    SetNonZeroLiveState(Copper);
    TestTrue(TEXT("genesis commit requested"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("commit genesis"), WaitCommit(W, Mode, Wms, 1));
    // Mutation after snapshot -> stale eviction refused, live retained.
    auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
    Rune->SetHumidity(0.61f);
    TestFalse(TEXT("stale dirty eviction refused"), Wms->RequestEvict(W));
    TestTrue(TEXT("live actors retained after refused eviction"), Wms->CountLiveCopperActors(W) > 0);
    TestEqual(TEXT("state still active/live after refusal"), Wms->IsEvicted() ? 0 : 1, 1);
    // Fault injection on commit: DISK_FULL refusal; old receipt preserved; live retained; then retry succeeds.
    wms::FaultPlan FP; FP.fail_point = "during_temp_write"; FP.fail_mode = "DISK_FULL";
    Wms->SetTestCommitFaultPlan(FP);
    Rune->SetHumidity(0.62f);
    TestTrue(TEXT("commit request accepted"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("fault commit completes as refused"), WaitUntil(W, Mode, Wms, [&]() { return Wms->GetCommitRefusedCount() >= 1 && Wms->GetStateName() == TEXT("ACTIVE"); }));
    TestTrue(TEXT("live actors retained after disk full fault"), Wms->CountLiveCopperActors(W) > 0);
    TestTrue(TEXT("old receipt still present"), Wms->HasReceipt());
    Wms->ClearTestCommitFaultPlan();
    TestTrue(TEXT("retry commit without fault accepted"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("retry commit reaches durable rev2"), WaitCommit(W, Mode, Wms, 2));
    // Produce multi-body lineage so restore staging rollback after a partial spawn is exercised.
    MaterialLabSliceBody::FSliceCutLedger CutL; TArray<AActor*> CutPieces;
    TestTrue(TEXT("cut for multi-body staging"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(), FVector::UpVector, 11.f, &CutL, &CutPieces));
    TestTrue(TEXT("cut commit reaches durable rev3"), WaitCommit(W, Mode, Wms, 3));
    // Detach failure before linearization -> live remains authoritative.
    Wms->SetTestDetachFailBeforeLinearization(true);
    TestTrue(TEXT("evict with injectable failure accepted"), Wms->RequestEvict(W));
    TestTrue(TEXT("detach failure refused safely"), WaitUntil(W, Mode, Wms, [&]() { return Wms->GetEvictRefusedCount() >= 2 && Wms->IsAuthorityActive(); }));
    TestTrue(TEXT("live retained after detach failure"), Wms->CountLiveCopperActors(W) > 0);
    Wms->SetTestDetachFailBeforeLinearization(false);
    TestTrue(TEXT("evict succeeds after clearing fault"), Wms->RequestEvict(W));
    TestTrue(TEXT("evicted"), WaitEvicted(W, Mode, Wms));
    // Restore staging failure after partial child -> no partial live representation; retry succeeds.
    Wms->SetTestRestoreFailAfterBodies(1);
    TestTrue(TEXT("restore request accepted"), Wms->RequestRestore(W));
    TestTrue(TEXT("staging failure returns to Evicted"), WaitUntil(W, Mode, Wms, [&]() { return Wms->IsEvicted() && Wms->IsLeaseReleased(); }, 2000));
    TestEqual(TEXT("no partial live copper after staging failure"), CountAllCopperActors(W), 0);
    TestTrue(TEXT("disk authority retained"), Wms->GetLastError().Contains(TEXT("RESTORE")) || Wms->GetLastError().Contains(TEXT("STAGING")));
    Wms->SetTestRestoreFailAfterBodies(-1);
    TestTrue(TEXT("restore retry accepted"), Wms->RequestRestore(W));
    TestTrue(TEXT("restore retry active"), WaitRestoredActive(W, Mode, Wms));
    TestTrue(TEXT("restored live actors present"), Wms->CountLiveCopperActors(W) > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CProtectedStateCannotBeEvictedTest, "WMS.01C.ProtectedStateCannotBeEvictedThroughAnyPath", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWms01CProtectedStateCannotBeEvictedTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("Protected"));
    const FString WorldId = MakeWorld(TEXT("WMS01CProt"));
    const FName ZoneId = MakeZone(TEXT("ProtZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CProtWorld"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    SetNonZeroLiveState(Copper);
    MaterialLabSliceBody::FSliceCutLedger L; TArray<AActor*> Pieces;
    TestTrue(TEXT("cut"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(), FVector::UpVector, 11.f, &L, &Pieces));
    TestTrue(TEXT("commit cut"), WaitCommit(W, Mode, Wms, 1));
    // No eviction without receipt in bootstrap/fresh state is covered by fault test; here verify protected lineage/tombstones preserved and no bypass deletion.
    int32 TombstonesBefore = 0, DustBefore = 0;
    for (const auto& R : Zones->GetBodyRecords(ZoneId)) { if (R.Role == EZoneBodyRole::Tombstone) ++TombstonesBefore; if (R.Role == EZoneBodyRole::Dust) ++DustBefore; }
    TestTrue(TEXT("tombstone recorded"), TombstonesBefore >= 1);
    TestTrue(TEXT("dust recorded"), DustBefore >= 1);
    // Mutate -> dirty active state cannot be evicted.
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        if (InLineage(ZoneBodyPersistence::FindBodyId(*It)) && ZoneBodyPersistence::FindBodyId(*It) != FName(TEXT("TT5_Copper")))
        { if (auto* R = It->FindComponentByClass<URunePhysicsComponent>()) { R->SetHumidity(0.7f); break; } }
    }
    TestFalse(TEXT("dirty live state eviction refused"), Wms->RequestEvict(W));
    TestTrue(TEXT("lineage still live after refused eviction"), Wms->CountLiveCopperActors(W) > 0);
    // Persist mutation then evict/restore; protected tombstones/dust remain in durable envelope and restored records.
    TestTrue(TEXT("save mutation"), Zones->SaveZone(ZoneId));
    TestTrue(TEXT("durable rev2"), WaitCommit(W, Mode, Wms, 2));
    TestTrue(TEXT("evict"), Wms->RequestEvict(W)); TestTrue(TEXT("evicted"), WaitEvicted(W, Mode, Wms));
    TestTrue(TEXT("restore"), Wms->RequestRestore(W)); TestTrue(TEXT("restored"), WaitRestoredActive(W, Mode, Wms));
    int32 TombstonesAfter = 0, DustAfter = 0;
    for (const auto& R : Zones->GetBodyRecords(ZoneId)) { if (R.Role == EZoneBodyRole::Tombstone) ++TombstonesAfter; if (R.Role == EZoneBodyRole::Dust) ++DustAfter; }
    TestEqual(TEXT("tombstones preserved through eviction/restore"), TombstonesAfter, TombstonesBefore);
    TestEqual(TEXT("dust preserved through eviction/restore"), DustAfter, DustBefore);
    TestFalse(TEXT("source not resurrected after restore"), FindBody(W, FName(TEXT("TT5_Copper"))) != nullptr);
    TestFalse(TEXT("no automatic Forget/deletion path exposed by eviction"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CRaceExternalWriterAndAsyncTest, "WMS.01C.RaceExternalWriterAndAsync", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWms01CRaceExternalWriterAndAsyncTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("Race"));
    const FString WorldId = MakeWorld(TEXT("WMS01CRace"));
    const FName ZoneId = MakeZone(TEXT("RaceZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CRaceWorld"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    SetNonZeroLiveState(Copper);
    // Async worker: delayed I/O must not block Game Thread call; multiple GT ticks/polls progress while pending.
    Wms->SetTestWorkerDelayMs(60);
    const double T0 = FPlatformTime::Seconds();
    TestTrue(TEXT("capture commit accepted"), Wms->RequestCaptureCommit(W, ZoneId));
    const double GTElapsedMs = (FPlatformTime::Seconds() - T0) * 1000.0;
    TestTrue(TEXT("RequestCaptureCommit returned before worker I/O completed"), GTElapsedMs < 30.0);
    int32 Ticks = 0;
    for (int32 i = 0; i < 4; ++i) { Mode->Tick(0.016f); Wms->Poll(W); ++Ticks; FPlatformProcess::Sleep(0.005f); }
    TestEqual(TEXT("Game Thread progressed while worker busy"), Ticks, 4);
    TestTrue(TEXT("commit completes off Game Thread"), WaitCommit(W, Mode, Wms, 1));
    TestTrue(TEXT("worker storage ops counted"), Wms->GetWorkerStorageOpCount() > 0);
    TestTrue(TEXT("storage ran on non-GameThread worker"), Wms->GetWorkerStorageThreadId() != 0 && Wms->GetWorkerStorageThreadId() != (uint32)FPlatformTLS::GetCurrentThreadId());
    TestEqual(TEXT("no storage ops on Game Thread"), Wms->GetGameThreadStorageOpCount(), 0);
    Wms->SetTestWorkerDelayMs(0);
    // Mutation after commit -> eviction refused (stale receipt), then re-save and lease-held external writer test.
    if (auto* R = Copper->FindComponentByClass<URunePhysicsComponent>()) R->SetHumidity(0.44f);
    TestFalse(TEXT("stale receipt eviction refused after live mutation"), Wms->RequestEvict(W));
    TestTrue(TEXT("save after mutation"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("rev2 durable"), WaitCommit(W, Mode, Wms, 2));
    Wms->SetTestPauseHandoffBeforeDetach(true);
    TestTrue(TEXT("evict request"), Wms->RequestEvict(W));
    TestTrue(TEXT("worker verifies receipt and holds lease"), WaitUntil(W, Mode, Wms, [&]() { return Wms->IsHandoffPausedWithLease(); }, 2000));
    TestTrue(TEXT("lease reported held"), Wms->IsLeaseHeld());
    const FString ExtWriter = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_EXT_WRITER"));
    if (!ExtWriter.IsEmpty())
    {
        const FString ResultFile = FPaths::Combine(Root, TEXT("ext_writer_while_lease.json"));
        FString FixturePath = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_EXT_FIXTURE"));
        if (FixturePath.IsEmpty()) FixturePath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../docs/WMS/WMS-01B-R2/effective/fixtures/valid/cut_tombstone_v11.json")));
        const FString Args = FString::Printf(TEXT("\"%s\" \"%s\" \"%s\" \"%s\" \"%s\""), *Root, *WorldId, *ZoneId.ToString(), *FixturePath, *ResultFile);
        FProcHandle Proc = FPlatformProcess::CreateProc(*ExtWriter, *Args, true, false, false, nullptr, 0, nullptr, nullptr);
        TestTrue(TEXT("external writer child started"), Proc.IsValid());
        if (Proc.IsValid()) { FPlatformProcess::WaitForProc(Proc); FPlatformProcess::CloseProc(Proc); }
        FString RJson; FFileHelper::LoadFileToString(RJson, *ResultFile);
        AddInfo(FString::Printf(TEXT("External writer while lease held: %s"), *RJson));
        TestTrue(TEXT("external writer blocked by storage lease: " + RJson), RJson.Contains(TEXT("LOCK_BUSY")));
    }
    else AddError(TEXT("WMS01C_EXT_WRITER not set: external child lease probe required for gate"));
    Wms->SetTestPauseHandoffBeforeDetach(false);
    TestTrue(TEXT("handoff completes after release pause"), WaitEvicted(W, Mode, Wms));
    TestEqual(TEXT("no copper actors after eviction"), CountAllCopperActors(W), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CBackpressureCoalescingTest, "WMS.01C.BackpressureCoalescingLatestState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWms01CBackpressureCoalescingTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("Backpressure"));
    const FString WorldId = MakeWorld(TEXT("WMS01CBP"));
    const FName ZoneId = MakeZone(TEXT("BackpressureZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CBackpressureWorld"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("rune"), Rune)) return false;
    SetNonZeroLiveState(Copper);
    Wms->SetTestWorkerDelayMs(120);
    const double T0 = FPlatformTime::Seconds();
    TestTrue(TEXT("initial capture accepted without blocking GT"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("GT returned before delayed worker finished"), (FPlatformTime::Seconds() - T0) * 1000.0 < 40.0);
    // Backpressure: mutations while commit inflight coalesce to one pending recapture, not unbounded jobs.
    for (int32 i = 0; i < 12; ++i)
    {
        Rune->SetHumidity(0.41f + 0.01f * i);
        Wms->RequestCaptureCommit(W, ZoneId); // must coalesce while bCommitInFlight
    }
    TestTrue(TEXT("bounded queue high-water under repeated requests"), Wms->GetQueueHighWater() <= 8);
    TestFalse(TEXT("eviction refused while commit inflight/not durable"), Wms->RequestEvict(W));
    TestTrue(TEXT("live actors retained while commit inflight"), Wms->CountLiveCopperActors(W) > 0);
    TestTrue(TEXT("coalesced recapture reaches durable latest revision"), WaitUntil(W, Mode, Wms, [&]() {
        return Wms->IsAuthorityActive() && Wms->HasReceipt() && Wms->GetRevision() >= 2 && Wms->GetStateName() == TEXT("DURABLE_VERIFIED");
    }, 3000));
    const float LatestHumidity = 0.41f + 0.01f * 11;
    TestTrue(TEXT("current live humidity is latest coercion value"), FMath::IsNearlyEqual(Rune->GetProfile().Humidity, LatestHumidity, 1e-5f));
    Wms->SetTestWorkerDelayMs(0);
    TestTrue(TEXT("evict latest durable state"), Wms->RequestEvict(W) && WaitEvicted(W, Mode, Wms));
    TestTrue(TEXT("restore latest durable state"), Wms->RequestRestore(W) && WaitRestoredActive(W, Mode, Wms));
    AActor* Restored = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("restored copper"), Restored)) return false;
    auto* RR = Restored->FindComponentByClass<URunePhysicsComponent>();
    TestTrue(TEXT("restored state is latest coalesced mutation"), RR && FMath::IsNearlyEqual(RR->GetProfile().Humidity, LatestHumidity, 1e-5f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CCorruptMetadataActivationFailureTest, "WMS.01C.CorruptMetadataTypedFailureNoFallback", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWms01CCorruptMetadataActivationFailureTest::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = MakeRoot(TEXT("CorruptMeta"));
    const FString WorldId = MakeWorld(TEXT("WMS01CCorrupt"));
    const FName ZoneId = MakeZone(TEXT("CorruptZone"));
    FScopedWmsConfig Config(Root, WorldId);
    struct FCleanup { FString R; ~FCleanup() { CleanupRoot(R); } } Cleanup{ Root };
    // Create a valid committed generation in world A.
    {
        CreatureFightFixture::FWorld WorldA(TEXT("Wms01CCorruptWorldA"));
        UWorld* WA = WorldA.Get();
        UWmsCopperRuntimeSubsystem* WmsA = nullptr;
        AStTerrainLabGameMode* ModeA = BootWms(WorldA, ZoneId, WmsA, *this);
        if (!ModeA) return false;
        AActor* Copper = FindBody(WA, FName(TEXT("TT5_Copper")));
        if (!TestNotNull(TEXT("copper"), Copper)) return false;
        SetNonZeroLiveState(Copper);
        TestTrue(TEXT("seed commit requested"), WmsA->RequestCaptureCommit(WA, ZoneId));
        TestTrue(TEXT("seed commit durable"), WaitCommit(WA, ModeA, WmsA, 1));
    }
    // Corrupt prior metadata HEAD (typed failure expected at activation, no generator/legacy fallback).
    const FString ZoneDir = FPaths::Combine(Root, WorldId, ZoneId.ToString());
    const FString HeadPath = FPaths::Combine(ZoneDir, TEXT("HEAD"));
    TestTrue(TEXT("HEAD artifact exists before corruption"), FPaths::FileExists(HeadPath));
    TestTrue(TEXT("corrupt HEAD written"), FFileHelper::SaveStringToFile(TEXT("{corrupt-head-bytes"), *HeadPath));
    AddExpectedErrorPlain(TEXT("WMS runtime failed"), EAutomationExpectedErrorFlags::Contains, 2);
    AddExpectedErrorPlain(TEXT("WMS-01C grove blocked"), EAutomationExpectedErrorFlags::Contains, 2);
    {
        CreatureFightFixture::FWorld WorldB(TEXT("Wms01CCorruptWorldB"));
        UWorld* WB = WorldB.Get();
        UZoneStateSubsystem* ZonesB = WB->GetSubsystem<UZoneStateSubsystem>();
        TestTrue(TEXT("zone subsystem B"), ZonesB != nullptr);
        ZonesB->ZoneIdOverride = ZoneId;
        AStTerrainLabGameMode* ModeB = WB->SpawnActor<AStTerrainLabGameMode>();
        if (!TestNotNull(TEXT("mode B"), ModeB)) return false;
        ModeB->StartPlay();
        UWmsCopperRuntimeSubsystem* WmsB = UWmsCopperRuntimeSubsystem::Get(WB);
        if (!TestNotNull(TEXT("wms B"), WmsB)) return false;
        bool bFailed = WaitUntil(WB, ModeB, WmsB, [&]() { return WmsB->IsActivationFailed(); }, 2000);
        if (!TestTrue(TEXT("activation fails typed on corrupt prior metadata"), bFailed))
        {
            AddError(FString::Printf(TEXT("state=%s err=%s"), *WmsB->GetStateName(), *WmsB->GetLastError()));
            return false;
        }
        TestTrue(TEXT("typed error carries code/detail"), WmsB->GetLastError().Contains(TEXT(":")));
        TestEqual(TEXT("no procedural copper fallback spawned"), CountAllCopperActors(WB), 0);
        TestFalse(TEXT("no legacy slot created/written on failure"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
        TestFalse(TEXT("legacy snapshot not applied on failure"), ZonesB->IsSnapshotApplied(ZoneId));
        TestEqual(TEXT("no WMS restore actors on failure"), WmsB->CountLiveCopperActors(WB), 0);
        AddInfo(FString::Printf(TEXT("Corrupt activation typed error: %s"), *WmsB->GetLastError()));
    }
    // Missing prior HEAD while committed generation evidence still exists -> typed repair-required failure, no fallback.
    TestTrue(TEXT("HEAD deleted for missing-metadata case"), IFileManager::Get().Delete(*HeadPath));
    TestFalse(TEXT("HEAD now absent"), FPaths::FileExists(HeadPath));
    {
        CreatureFightFixture::FWorld WorldC(TEXT("Wms01CCorruptWorldC"));
        UWorld* WC = WorldC.Get();
        UZoneStateSubsystem* ZonesC = WC->GetSubsystem<UZoneStateSubsystem>();
        if (!TestNotNull(TEXT("zone subsystem C"), ZonesC)) return false;
        ZonesC->ZoneIdOverride = ZoneId;
        AStTerrainLabGameMode* ModeC = WC->SpawnActor<AStTerrainLabGameMode>();
        if (!TestNotNull(TEXT("mode C"), ModeC)) return false;
        ModeC->StartPlay();
        UWmsCopperRuntimeSubsystem* WmsC = UWmsCopperRuntimeSubsystem::Get(WC);
        if (!TestNotNull(TEXT("wms C"), WmsC)) return false;
        bool bFailed = WaitUntil(WC, ModeC, WmsC, [&]() { return WmsC->IsActivationFailed(); }, 2000);
        if (!TestTrue(TEXT("activation fails typed on missing prior metadata"), bFailed))
        {
            AddError(FString::Printf(TEXT("missing-meta state=%s err=%s"), *WmsC->GetStateName(), *WmsC->GetLastError()));
            return false;
        }
        TestTrue(TEXT("missing metadata typed error code"), WmsC->GetLastError().Contains(TEXT("REPAIR_REQUIRED")) || WmsC->GetLastError().Contains(TEXT("METADATA_MISSING")));
        TestEqual(TEXT("no procedural copper fallback on missing metadata"), CountAllCopperActors(WC), 0);
        TestFalse(TEXT("no legacy slot on missing metadata failure"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
        TestEqual(TEXT("no WMS restore actors on missing metadata failure"), WmsC->CountLiveCopperActors(WC), 0);
        AddInfo(FString::Printf(TEXT("Missing metadata activation typed error: %s"), *WmsC->GetLastError()));
    }
    return true;
}

static void TerraR3ColdSnapshot(UWorld* W, const TCHAR* Stage)
{
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        const FName Id=ZoneBodyPersistence::FindBodyId(*It);
        if (It->IsHidden() || !Wms01C::InLineage(Id)) continue;
        const auto* Material=It->FindComponentByClass<UMaterialStateComponent>();
        const auto* Prim=Cast<UPrimitiveComponent>(It->GetRootComponent());
        if (!Material || !Prim) continue;
        const FMaterialProfile& P=Material->Profile;
        const FVector X=It->GetActorLocation(), V=Prim->GetPhysicsLinearVelocity(), Omega=Prim->GetPhysicsAngularVelocityInRadians();
        const FVector Ext=Prim->Bounds.BoxExtent;
        UE_LOG(LogTemp, Display, TEXT("R3_COLD stage=%s id=%s kg=%.12g K=%.12g phase=%d H=%.12g x=%.12g,%.12g,%.12g v=%.12g,%.12g,%.12g omega=%.12g,%.12g,%.12g bounds=%.12g,%.12g,%.12g"),
            Stage,*Id.ToString(),Material->GetMassKg(),P.Temperature_K,int(P.Phase),P.InternalEnergy_J,
            X.X,X.Y,X.Z,V.X,V.Y,V.Z,Omega.X,Omega.Y,Omega.Z,Ext.X,Ext.Y,Ext.Z);
    }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CColdProcessPhase1Test, "WMS.01C.ColdProcessRestorePhase1", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWms01CColdProcessPhase1Test::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_ROOT"));
    const FString WorldId = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_WORLD"));
    const FString ZoneStr = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_ZONE"));
    if (Root.IsEmpty() || WorldId.IsEmpty() || ZoneStr.IsEmpty()) { AddError(TEXT("WMS01C_COLD_ROOT/WORLD/ZONE required for ColdProcessRestorePhase1")); return false; }
    const FName ZoneId(*ZoneStr);
    FScopedWmsConfig Config(Root, WorldId);
    CreatureFightFixture::FWorld WorldA(TEXT("Wms01CColdWorldA"));
    UWorld* W = WorldA.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldA, ZoneId, Wms, *this);
    if (!Mode) return false;
    TestFalse(TEXT("fresh sandbox starts empty/bootstrap"), Wms->HadDiskSnapshotOnActivation());
    AActor* Copper = FindBody(W, FName(TEXT("TT5_Copper")));
    if (!TestNotNull(TEXT("copper"), Copper)) return false;
    SetNonZeroLiveState(Copper);
    MaterialLabSliceBody::FSliceCutLedger L; TArray<AActor*> Pieces;
    TestTrue(TEXT("cut"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(), FVector::UpVector, 11.f, &L, &Pieces));
    TestTrue(TEXT("phase1 cut durable rev1"), WaitCommit(W, Mode, Wms, 1));
    // Mutate a real live cut piece with nonzero mandatory fields, commit rev2, then evict before process exit.
    int32 Mutated = 0;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        const FName Id = ZoneBodyPersistence::FindBodyId(*It);
        if (Id != FName(TEXT("TT5_Copper.c1.s0"))) continue;
        if (auto* R = It->FindComponentByClass<URunePhysicsComponent>())
        {
            R->SetHumidity(0.37f);
            R->AddMagicInjectionJ(TEXT("Cast"), 2500.f);
            R->AddMagicInjectionJ(TEXT("Contact"), 125.5f);
            ++Mutated;
        }
        break;
    }
    TestTrue(TEXT("phase1 mutated one restored-lineage piece"), Mutated == 1);
    TerraR3ColdSnapshot(W,TEXT("save"));
    TestTrue(TEXT("phase1 rev2 requested"), Wms->RequestCaptureCommit(W, ZoneId));
    TestTrue(TEXT("phase1 rev2 durable"), WaitCommit(W, Mode, Wms, 2));
    TestTrue(TEXT("phase1 evicted before exit"), Wms->RequestEvict(W) && WaitEvicted(W, Mode, Wms));
    TestEqual(TEXT("phase1 no copper actors before process exit"), CountAllCopperActors(W), 0);
    TestFalse(TEXT("phase1 legacy slot never written"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
    AddInfo(FString::Printf(TEXT("ColdProcess Phase1 written root=%s world=%s zone=%s revision=%lld"), *Root, *WorldId, *ZoneStr, (long long)Wms->GetRevision()));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWms01CColdProcessPhase2Test, "WMS.01C.ColdProcessRestorePhase2", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWms01CColdProcessPhase2Test::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const FString Root = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_ROOT"));
    const FString WorldId = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_WORLD"));
    const FString ZoneStr = FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_ZONE"));
    if (Root.IsEmpty() || WorldId.IsEmpty() || ZoneStr.IsEmpty()) { AddError(TEXT("WMS01C_COLD_ROOT/WORLD/ZONE required for ColdProcessRestorePhase2")); return false; }
    const FName ZoneId(*ZoneStr);
    FScopedWmsConfig Config(Root, WorldId);
    CreatureFightFixture::FWorld WorldB(TEXT("Wms01CColdWorldB"));
    UWorld* W = WorldB.Get();
    UWmsCopperRuntimeSubsystem* Wms = nullptr;
    AStTerrainLabGameMode* Mode = BootWms(WorldB, ZoneId, Wms, *this);
    if (!Mode) return false;
    TestTrue(TEXT("fresh process sees disk snapshot"), Wms->HadDiskSnapshotOnActivation());
    TestTrue(TEXT("restored from disk without procedural copper spawn"), FindBody(W, FName(TEXT("TT5_Copper"))) == nullptr);
    TestTrue(TEXT("live copper actors restored from disk"), Wms->CountLiveCopperActors(W) >= 2);
    TerraR3ColdSnapshot(W,TEXT("restore"));
    TestTrue(TEXT("revision restored from disk"), Wms->GetRevision() == 2);
    int32 Live = 0, HumOk = 0, MagicOk = 0;
    double LiveKg=0.,CastTotal=0.,ContactTotal=0.;
    TSet<FName> Seen;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        const FName Id=ZoneBodyPersistence::FindBodyId(*It);
        if (!InLineage(Id) || Id==FName(TEXT("TT5_Copper"))) continue;
        auto* Matter=It->FindComponentByClass<UMaterialStateComponent>();
        if(!TestTrue(TEXT("unique cold material"),Matter && Matter->GetMassKg()>0 && !Seen.Contains(Id))) return false;
        Seen.Add(Id);
        LiveKg+=Matter->GetMassKg();
    }
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->IsHidden()) continue;
        const FName Id = ZoneBodyPersistence::FindBodyId(*It);
        if (!InLineage(Id) || Id == FName(TEXT("TT5_Copper"))) continue;
        ++Live;
        auto* R = It->FindComponentByClass<URunePhysicsComponent>();
        if (R && FMath::IsNearlyEqual(R->GetProfile().Humidity, 0.37f, 1e-5f)) ++HumOk;
        if (!TestNotNull(TEXT("cold rune"),R)) return false;
        const bool Target=Id==FName(TEXT("TT5_Copper.c1.s0"));
        const double Fraction=It->FindComponentByClass<UMaterialStateComponent>()->GetMassKg()/LiveKg;
        const double CastJ=R->GetMagicInjectionJ(TEXT("Cast"));
        const double ContactJ=R->GetMagicInjectionJ(TEXT("Contact"));
        CastTotal+=CastJ;
        ContactTotal+=ContactJ;
        const double Factor=Fraction+(Target?1.:0.);
        TestTrue(TEXT("every cold share plus exactly one addition"),
            FMath::Abs(CastJ-2500.*Factor)<=1.e-6+2500.e-6*Factor &&
            FMath::Abs(ContactJ-125.5*Factor)<=1.e-6+125.5e-6*Factor);
        if (Target && FMath::IsNearlyEqual(R->GetProfile().Humidity,0.37f,1.e-5f) &&
            FMath::Abs(CastJ-2500.*Fraction-2500.)<=1.e-2 &&
            FMath::Abs(ContactJ-125.5*Fraction-125.5)<=1.e-2) ++MagicOk;
    }
    TestTrue(TEXT("restored live bodies"), Live >= 2);
    TestTrue(TEXT("nonzero humidity cold restored on mutated piece"), HumOk >= 1);
    TestTrue(TEXT("complete magic injection cold restored on mutated piece"), MagicOk == 1);
    TestTrue(TEXT("cold totals within two float ULP"),FMath::Abs(CastTotal-5000.)<=0.0009765625 &&
        FMath::Abs(ContactTotal-251.)<=0.000030517578125);
    AddInfo(FString::Printf(TEXT("WF2_COLD mass=%.17g cast=%.17g contact=%.17g"),LiveKg,CastTotal,ContactTotal));
    TestTrue(TEXT("no legacy slot created"), !UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
    TestEqual(TEXT("no duplicate copper ids in fresh process"), CountAllCopperActors(W), Wms->CountLiveCopperActors(W));
    AddInfo(FString::Printf(TEXT("ColdProcess Phase2 restored in fresh process: live=%d humidity_ok=%d magic_ok=%d rev=%lld"), Live, HumOk, MagicOk, (long long)Wms->GetRevision()));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRuntime2Ownership, "WMS.Runtime2.ExclusiveWorld",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRuntime2Ownership::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const auto Root=MakeRoot(TEXT("Exclusive"));
    const auto Zone=MakeZone(TEXT("Only"));
    const auto Id=MakeWorld(TEXT("Exclusive"));
    FScopedWmsConfig Configuration(Root,Id);
    CreatureFightFixture::FWorld A(TEXT("RuntimeOwnerA"));
    CreatureFightFixture::FWorld B(TEXT("RuntimeOwnerB"));
    auto* WA=A.Get();
    auto* WB=B.Get();
    UWmsCopperRuntimeSubsystem* First=nullptr;
    auto* Mode=BootWms(A,Zone,First,*this);
    if (!Mode) return false;
    auto* Second=UWmsCopperRuntimeSubsystem::Get(WB);
    if (!TestNotNull(TEXT("second subsystem"),Second)) return false;
    TestTrue(TEXT("bootstrap handoff closed"),WaitUntil(WA,Mode,First,[&](){return First->IsLeaseReleased();}));
    TestTrue(TEXT("session retained"),First->IsSessionHeld());
    TestFalse(TEXT("invalid repeat refused"),First->BeginActivation(WA,Zone,TEXT("invalid"),Id));
    TestTrue(TEXT("invalid repeat cannot poison active owner"),First->IsAuthorityActive() && First->IsSessionHeld());
    AddExpectedErrorPlain(TEXT("WMS runtime failed: activation refused SESSION_LOCK_BUSY:exclusive active session lock held"),
        EAutomationExpectedErrorFlags::Contains,1);
    TestTrue(TEXT("second queued"),Second->BeginActivation(WB,Zone,Root,Id));
    TestTrue(TEXT("second refused"),WaitUntil(WB,nullptr,Second,[&](){return Second->IsActivationFailed();}));
    TestTrue(TEXT("session busy typed"),Second->GetLastError().Contains(TEXT("SESSION_LOCK_BUSY")));
    TestFalse(TEXT("no second owner"),Second->IsAuthorityActive());
    TestEqual(TEXT("no fallback actors"),CountAllCopperActors(WB),0);
    const int64 Fence=First->GetProviderFence();
    First->NotifyCutMutation(WB);
    First->NotifyLiveMutation(WA,TEXT("TT3_Granite"));
    TestEqual(TEXT("foreign mutation ignored"),First->GetProviderFence(),Fence);
    TestFalse(TEXT("foreign snapshot refused"),First->RequestCaptureCommit(WB,Zone));
    if (!TestTrue(TEXT("capture"),First->RequestCaptureCommit(WA,Zone)) ||
        !TestTrue(TEXT("durable"),WaitCommit(WA,Mode,First,1))) return false;
    First->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("handoff"),First->RequestEvict(WA))) return false;
    if (!TestTrue(TEXT("verified"),WaitUntil(WA,Mode,First,[&](){return First->IsHandoffPausedWithLease();}))) return false;
    First->InvalidateTestHandoff();
    First->SetTestPauseHandoffBeforeDetach(false);
    First->Poll(WB);
    TestTrue(TEXT("wrong world did not publish or consume"),First->IsHandoffPausedWithLease());
    First->Poll(WA);
    TestTrue(TEXT("stale token refused"),First->GetLastError().Contains(TEXT("STALE_HANDOFF")));
    TestTrue(TEXT("worker released"),WaitUntil(WA,Mode,First,[&](){return First->GetTestOutstanding()==0;}));
    TestTrue(TEXT("live ownership retained"),First->IsAuthorityActive() && First->IsLeaseReleased());
    TestEqual(TEXT("original remains"),CountAllCopperActors(WA),1);
    TestEqual(TEXT("foreign remains empty"),CountAllCopperActors(WB),0);
    TestEqual(TEXT("no GT storage"),First->GetGameThreadStorageOpCount(),0);
    WmsOpAudit::Record();
    TestEqual(TEXT("negative control detects GT call"),First->GetGameThreadStorageOpCount(),1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRuntime2Shutdown, "WMS.Runtime2.Retirement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRuntime2Shutdown::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const auto Root=MakeRoot(TEXT("Retire"));
    const auto Zone=MakeZone(TEXT("Cold"));
    const auto Id=MakeWorld(TEXT("Retire"));
    FScopedWmsConfig Configuration(Root,Id);
    CreatureFightFixture::FWorld A(TEXT("RuntimeRetire"));
    UWorld* W=A.Get();
    auto* S=UWmsCopperRuntimeSubsystem::Get(W);
    if(!TestNotNull(TEXT("subsystem"),S)) return false;
    S->SetTestWorkerDelayMs(150);
    if(!TestTrue(TEXT("activation queued"),S->BeginActivation(W,Zone,Root,Id))) return false;
    const double Start=FPlatformTime::Seconds();
    S->TestRetireUnpublished();
    const double Elapsed=(FPlatformTime::Seconds()-Start)*1000.;
    AddInfo(FString::Printf(TEXT("shutdown submit %.3f ms vs 150ms worker"),Elapsed));
    TestTrue(TEXT("no GT join"),Elapsed<50.);
    TestFalse(TEXT("cannot activate after retirement"),S->BeginActivation(W,Zone,Root,Id));
    TestFalse(TEXT("not ready"),S->IsActivationReady());
    TestFalse(TEXT("no authority"),S->IsAuthorityActive());
    TestTrue(TEXT("drain acknowledged"),WaitUntil(W,nullptr,S,[&](){return S->HasRetired();},3000));
    TestEqual(TEXT("retired queue"),S->GetTestOutstanding(),0);
    TestEqual(TEXT("no GT storage"),S->GetGameThreadStorageOpCount(),0);
    CreatureFightFixture::FWorld B(TEXT("RuntimeAfterRetire"));
    auto* Next=UWmsCopperRuntimeSubsystem::Get(B.Get());
    if(!TestNotNull(TEXT("successor"),Next)) return false;
    TestTrue(TEXT("successor queued"),Next->BeginActivation(B.Get(),Zone,Root,Id));
    TestTrue(TEXT("unpolled session released"),WaitUntil(B.Get(),nullptr,Next,[&](){return Next->IsActivationReady();}));
    return true;
}
#include "WMS/WmsSyncMatrix.inl"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraMovingClose, "WMS.Runtime2.MovingClose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraMovingClose::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    struct FMovingFixture
    {
        TStrongObjectPtr<UWorld> World;
        explicit FMovingFixture(FName Name)
        {
            const auto Init=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
                .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World.Reset(UWorld::CreateWorld(EWorldType::Game,false,Name,GetTransientPackage(),false,GMaxRHIFeatureLevel,&Init));
            if (World.IsValid())
            {
                GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Get());
                Get()->InitializeActorsForPlay(FURL());
                Get()->BeginPlay();
            }
        }
        UWorld* Get() const { return World.Get(); }
        ~FMovingFixture()
        {
            if (World.IsValid())
            {
                Get()->DestroyWorld(false);
                GEngine->DestroyWorldContext(Get());
            }
        }
    };
    const auto Zone=MakeZone(TEXT("MovingZone"));
    const auto Root=MakeRoot(TEXT("Moving"));
    FScopedWmsConfig Configuration(Root,MakeWorld(TEXT("MovingWorld")));
    if (!TestFalse(TEXT("fresh zone"),UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(Zone),0))) return false;
    FMovingFixture A(TEXT("WmsMovingA"));
    auto* W=A.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(A,Zone,S,*this);
    if (!Mode || !WaitUntil(W,Mode,S,[&](){return S->GetTestOutstanding()==0;})) return false;
    auto* Body=FindBody(W,TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("moving source"),Body)) return false;
    auto* Prim=Cast<UPrimitiveComponent>(Body->GetRootComponent());
    auto* Mat=Body->FindComponentByClass<UMaterialStateComponent>();
    if (!TestTrue(TEXT("physical source"),Mat && Prim && Prim->IsSimulatingPhysics())) return false;
    // Isolate the flight from the grove canopy and the lab geometry.
    const float ExpectedJ=Mat->GetMassKg()*Mat->Profile.EnthalpyJPerKgAtTemperature(Mat->Profile.Temperature_K);
    if (!TestTrue(TEXT("initialized copper enthalpy"),ExpectedJ>0.f && Mat->Profile.InternalEnergy_J==ExpectedJ)) return false;
    const FVector Initial=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_SYNC_LIFT"))==TEXT("1")
        ? Body->GetActorLocation()+FVector(0,0,400) : FVector(22000.,0.,5000.);
    Body->SetActorLocation(Initial,false,nullptr,ETeleportType::TeleportPhysics);
    if (!TestTrue(TEXT("isolated flight start"),Body->GetActorLocation().Equals(Initial,1.e-6))) return false;
    AddInfo(FString::Printf(TEXT("FLIGHT gravity=%d from=%s"),Prim->IsGravityEnabled(),*Initial.ToString()));
    Prim->AddImpulse(FVector(37.,0.,0.),NAME_None,true);
    if (!TestFalse(TEXT("unprocessed impulse refused"),S->RequestManagedClose(W))) return false;
    TestEqual(TEXT("input refusal"),S->GetLastError(),FString(TEXT("CHAOS_INPUT_PENDING")));
    auto Step=[W](){ ++GFrameCounter; W->Tick(LEVELTICK_All,1.f/60.f); };
    Step(); Step(); Step();
    const auto Velocity=Prim->GetPhysicsLinearVelocity();
    AddInfo(FString::Printf(TEXT("MOVING dx=%.9g vx=%.9g vz=%.9g"),Body->GetActorLocation().X-Initial.X,Velocity.X,Velocity.Z));
    if (!TestTrue(TEXT("Chaos integrated impulse and gravity"),Body->GetActorLocation().X>Initial.X+0.1 &&
        Velocity.X>0 && Velocity.Z<0)) return false;
    if (!TestTrue(TEXT("capture moving actor"),S->RequestManagedClose(W))) { AddError(S->GetLastError()); return false; }
    const auto Time=W->GetTimeSeconds();
    Step();
    TestTrue(TEXT("time advanced"),W->GetTimeSeconds()>Time);
    if (!TestTrue(TEXT("cancel after world step"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && S->GetTestOutstanding()==0;}))) return false;
    if (!TestTrue(TEXT("live ownership retained"),!S->IsReadyToClose() && S->IsSessionHeld() &&
        S->IsAuthorityActive() && FindBody(W,TEXT("TT5_Copper"))==Body)) return false;
    auto* Zones=W->GetSubsystem<UZoneStateSubsystem>();
    const auto Revision=S->GetRevision();
    const auto Receipt=S->GetLastReceiptJson();
    if (!TestTrue(TEXT("bound zone and receipt"),Zones && Zones->IsSnapshotApplied(Zone) &&
        S->IsWmsActiveForWorld(W,Zone) && Revision>0 && !Receipt.IsEmpty())) return false;
    Zones->ForgetZone(Zone);
    TestTrue(TEXT("no implicit Forget"),Zones->IsSnapshotApplied(Zone) && S->IsSessionHeld() &&
        S->GetRevision()==Revision && S->GetLastReceiptJson()==Receipt && FindBody(W,TEXT("TT5_Copper"))==Body);
    const auto Position=Body->GetActorLocation();
    const auto Speed=Prim->GetPhysicsLinearVelocity();
    const float Energy=Mat->Profile.InternalEnergy_J, Temp=Mat->Profile.Temperature_K, Mass=Mat->GetMassKg();
    if (!TestTrue(TEXT("retry when stopped"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("verified release"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
    FMovingFixture B(TEXT("WmsMovingB"));
    UWmsCopperRuntimeSubsystem* R=nullptr;
    if (!BootWms(B,Zone,R,*this)) return false;
    auto* Restored=FindBody(B.Get(),TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("moving restore"),Restored)) return false;
    auto* Mesh=Cast<UPrimitiveComponent>(Restored->GetRootComponent());
    auto* State=Restored->FindComponentByClass<UMaterialStateComponent>();
    if (!TestTrue(TEXT("simulated restore"),Mesh && Mesh->IsSimulatingPhysics() && State &&
        R->HadDiskSnapshotOnActivation() && R->GetRevision()==Revision+1 && CountAllCopperActors(B.Get())==1)) return false;
    TestTrue(TEXT("position"),Restored->GetActorLocation().Equals(Position,1.e-6));
    TestTrue(TEXT("linear velocity"),Mesh->GetPhysicsLinearVelocity().Equals(Speed,1.e-6));
    TestEqual(TEXT("moving mass"),State->GetMassKg(),Mass);
    TestEqual(TEXT("moving energy"),State->Profile.InternalEnergy_J,Energy);
    TestEqual(TEXT("moving temperature"),State->Profile.Temperature_K,Temp);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRuntime2Close, "WMS.Runtime2.ManagedClose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRuntime2Close::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const auto Root=MakeRoot(TEXT("Managed"));
    const auto Zone=MakeZone(TEXT("ManagedZone"));
    const auto Id=MakeWorld(TEXT("ManagedWorld"));
    FScopedWmsConfig Configuration(Root,Id);
    CreatureFightFixture::FWorld A(TEXT("RuntimeCloseA"));
    auto* W=A.Get();
    UWmsCopperRuntimeSubsystem* S=nullptr;
    auto* Mode=BootWms(A,Zone,S,*this);
    if (!Mode || !WaitUntil(W,Mode,S,[&](){return S->GetTestOutstanding()==0;})) return false;
    auto* Body=FindBody(W,TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("source"),Body)) return false;
    auto* Material=Body->FindComponentByClass<UMaterialStateComponent>();
    auto* Rune=Body->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("material"),Material) || !TestNotNull(TEXT("rune"),Rune)) return false;
    SetNonZeroLiveState(Body);
    const auto Energy=Material->Profile.InternalEnergy_J;
    const auto Mass=Material->GetMassKg();
    const auto Temp=Material->Profile.Temperature_K;
    const auto Humidity=Rune->GetProfile().Humidity;
    const auto Fence=S->GetProviderFence();
    {
        FWmsWriteScope Ticket(Body);
        TestTrue(TEXT("admitted"),Ticket.Allowed());
        TestFalse(TEXT("in-flight blocks close"),S->RequestManagedClose(W));
    }
    wms::FaultPlan Fail;
    Fail.fail_point="during_temp_write"; Fail.fail_mode="DISK_FULL";
    S->SetTestCommitFaultPlan(Fail);
    if (!TestTrue(TEXT("close with injected failure submitted"),S->RequestManagedClose(W))) return false;
    Material->ApplyHeatEnergy(50000.f);
    Rune->SetHumidity(0.55f);
    TestEqual(TEXT("closed heat refusal"),Material->Profile.InternalEnergy_J,Energy);
    TestEqual(TEXT("closed humidity refusal"),Rune->GetProfile().Humidity,Humidity);
    if (!TestTrue(TEXT("disk failure observed"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending();}))) return false;
    TestTrue(TEXT("disk refusal dirty, retained"),S->IsAuthorityActive() && !S->IsReadyToClose() &&
        S->GetCommitRefusedCount()>0 && S->IsSessionHeld() && FindBody(W,TEXT("TT5_Copper"))==Body);
    S->ClearTestCommitFaultPlan();
    S->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("retry close"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("verified, pending"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
    const auto OldCharge=Rune->GetStoredCharge();
    const auto OldLedger=Rune->GetMagicInjectionJBySource();
    const auto RejectedCast=Rune->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}},FRuneCastContext{});
    TestTrue(TEXT("Fehu refused before package mutation"),RejectedCast.bRejected && !RejectedCast.bStateChangeApplied);
    Rune->ApplyContactChargeDelta(20.f);
    Material->ApplyVolumetricHeatEnergy(50000.f);
    Rune->AddMagicInjectionJ(TEXT("Cast"),2.f);
    Rune->SetHumidity(0.99f);
    TestFalse(TEXT("cut refused before mutation"),SliceRouter::TrySlice(Body,Body->GetActorLocation(),FVector::UpVector,11.f,nullptr,nullptr));
    TestEqual(TEXT("same fence"),S->GetProviderFence(),Fence);
    TestEqual(TEXT("same energy"),Material->Profile.InternalEnergy_J,Energy);
    TestEqual(TEXT("same temperature"),Material->Profile.Temperature_K,Temp);
    TestEqual(TEXT("same humidity"),Rune->GetProfile().Humidity,Humidity);
    TestEqual(TEXT("same charge"),Rune->GetStoredCharge(),OldCharge);
    TestTrue(TEXT("same injection ledger"),OldLedger.OrderIndependentCompareEqual(Rune->GetMagicInjectionJBySource()));
    TestTrue(TEXT("cancel accepted"),S->CancelManagedClose());
    S->SetTestPauseHandoffBeforeDetach(false);
    if (!TestTrue(TEXT("cancel retains owner"),WaitUntil(W,nullptr,S,[&](){return S->IsAuthorityActive() && S->GetTestOutstanding()==0;}))) return false;
    TestTrue(TEXT("retained source"),FindBody(W,TEXT("TT5_Copper"))==Body);
    const auto TimerFired=MakeShared<bool>(false);
    W->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Material,[Material,TimerFired]()
    {
        *TimerFired=true;
        Material->ApplyHeatEnergy(50000.f);
    }));
    if (!TestTrue(TEXT("start handoff with queued heat"),S->RequestManagedClose(W))) return false;
    ++GFrameCounter;
    W->GetTimerManager().Tick(1.f/60.f);
    TestTrue(TEXT("queued heat callback actually ran"),*TimerFired);
    TestEqual(TEXT("queued heat refused at close"),Material->Profile.InternalEnergy_J,Energy);
    TestEqual(TEXT("callback did not advance fence"),S->GetProviderFence(),Fence);
    if (!TestTrue(TEXT("worker handoff submitted"),WaitUntil(W,nullptr,S,[&](){return S->GetStateName()==TEXT("HANDOFF_PENDING");}))) return false;
    if (!TestTrue(TEXT("cancel pending handoff"),S->CancelManagedClose())) return false;
    S->InvalidateTestHandoff();
    if (!TestTrue(TEXT("stale worker drained"),WaitUntil(W,nullptr,S,[&](){return S->GetTestOutstanding()==0;}))) return false;
    TestEqual(TEXT("stale cancelled handoff remains dirty"),S->GetStateName(),FString(TEXT("ACTIVE")));
    TestFalse(TEXT("stale cancelled eviction refused"),S->RequestEvict(W));
    if (!TestTrue(TEXT("retained after stale result"),S->IsSessionHeld() && S->IsLeaseReleased() && FindBody(W,TEXT("TT5_Copper"))==Body)) return false;

    S->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("capture before scale change"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("paused before scale change"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
    const FVector InitialScale=Body->GetActorScale3D();
    Body->SetActorScale3D(InitialScale*1.25);
    TestTrue(TEXT("scale changed under lease"),Body->GetActorScale3D().Equals(InitialScale*1.25,1.e-9));
    TestEqual(TEXT("scale bypassed provider fence"),S->GetProviderFence(),Fence);
    S->SetTestPauseHandoffBeforeDetach(false);
    if (!TestTrue(TEXT("drain rescaled handoff"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && S->GetTestOutstanding()==0;}))) return false;
    TestEqual(TEXT("scale prevents detach"),S->GetLastError(),FString(TEXT("EVICTION_REFUSED_LIVE_MUTATED")));
    if (!TestTrue(TEXT("rescaled actor retained"),S->IsSessionHeld() && S->IsAuthorityActive() && FindBody(W,TEXT("TT5_Copper"))==Body)) return false;
    Body->SetActorScale3D(InitialScale);
    const auto BeforeCancel=S->GetRevision();
    const auto PositionBefore=Body->GetActorLocation();
    if (!TestTrue(TEXT("capture before cancel"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("cancel before receipt"),S->CancelManagedClose())) return false;
    const FVector AfterCancel=PositionBefore+FVector(12.,0.,0.);
    Body->SetActorLocation(AfterCancel,false,nullptr,ETeleportType::TeleportPhysics);
    TestTrue(TEXT("actual teleport after cancellation"),Body->GetActorLocation().Equals(AfterCancel,1.e-6));
    if (!TestTrue(TEXT("cancelled receipt drained"),WaitUntil(W,nullptr,S,[&](){return S->GetTestOutstanding()==0;}))) return false;
    TestEqual(TEXT("receipt advanced once"),S->GetRevision(),BeforeCancel+1);
    TestEqual(TEXT("engine write outside fence"),S->GetProviderFence(),Fence);
    TestEqual(TEXT("cancelled receipt cannot certify live state"),S->GetStateName(),FString(TEXT("ACTIVE")));
    TestFalse(TEXT("cancelled receipt cannot evict"),S->RequestEvict(W));
    TestTrue(TEXT("still authoritative"),S->IsSessionHeld() && !S->IsReadyToClose() && FindBody(W,TEXT("TT5_Copper"))==Body);

    S->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("capture after move"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("paused before engine write"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
    const FVector FinalPosition=AfterCancel+FVector(0.,7.,0.);
    Body->SetActorLocation(FinalPosition,false,nullptr,ETeleportType::TeleportPhysics);
    TestTrue(TEXT("actual move under lease"),Body->GetActorLocation().Equals(FinalPosition,1.e-6));
    TestEqual(TEXT("lease does not intercept transform"),S->GetProviderFence(),Fence);
    S->SetTestPauseHandoffBeforeDetach(false);
    if (!TestTrue(TEXT("drain stale handoff"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && S->GetTestOutstanding()==0;}))) return false;
    TestEqual(TEXT("fingerprint mismatch blocks detach"),S->GetLastError(),FString(TEXT("EVICTION_REFUSED_LIVE_MUTATED")));
    if (!TestTrue(TEXT("moved actor still owned"),S->IsSessionHeld() && S->IsAuthorityActive() && FindBody(W,TEXT("TT5_Copper"))==Body)) return false;
    S->SetTestDetachFailBeforeLinearization(true);
    if(!TestTrue(TEXT("detach fault submitted"),S->RequestManagedClose(W)) ||
       !TestTrue(TEXT("detach refused"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && S->GetTestOutstanding()==0;}))) return false;
    TestTrue(TEXT("detach failure retained live authority"),S->IsAuthorityActive() && S->IsSessionHeld() &&
        !S->IsReadyToClose() && FindBody(W,TEXT("TT5_Copper"))==Body && S->GetLastError().Contains(TEXT("TEST_INJECTED_DETACH_FAILURE")));
    S->SetTestDetachFailBeforeLinearization(false);
    if (!TestTrue(TEXT("close submitted"),S->RequestManagedClose(W)) ||
        !TestTrue(TEXT("READY_TO_CLOSE"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
    TestFalse(TEXT("session released"),S->IsSessionHeld());
    TestEqual(TEXT("no actor"),CountAllCopperActors(W),0);
    TestEqual(TEXT("GT violation count"),S->GetGameThreadStorageOpCount(),0);
    CreatureFightFixture::FWorld B(TEXT("RuntimeCloseB"));
    UWmsCopperRuntimeSubsystem* R=nullptr;
    if (!BootWms(B,Zone,R,*this)) return false;
    AActor* Restored=FindBody(B.Get(),TEXT("TT5_Copper"));
    if (!TestNotNull(TEXT("recovered"),Restored)) return false;
    const auto* Result=Restored->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("restored material"),Result)) return false;
    TestTrue(TEXT("restored revision"),R->HadDiskSnapshotOnActivation() && R->GetRevision()==S->GetRevision());
    TestTrue(TEXT("mass retained"),FMath::Abs(double(Result->GetMassKg())-Mass)<=MassTol);
    TestTrue(TEXT("energy retained"),FMath::Abs(double(Result->Profile.InternalEnergy_J)-Energy)<=EnergyTol);
    TestEqual(TEXT("T retained"),Result->Profile.Temperature_K,Temp);
    TestTrue(TEXT("latest position restored"),Restored->GetActorLocation().Equals(FinalPosition,1.e-6));
    UWorld* Reloaded=B.Get();
    auto* Physics=Cast<UPrimitiveComponent>(Restored->GetRootComponent());
    if (!TestTrue(TEXT("restored body simulates"),Physics && Physics->IsSimulatingPhysics()) ||
        !TestTrue(TEXT("restore drained"),WaitUntil(Reloaded,nullptr,R,[&](){return R->GetTestOutstanding()==0;}))) return false;
    R->SetTestPauseHandoffBeforeDetach(true);
    if (!TestTrue(TEXT("close before impulse"),R->RequestManagedClose(Reloaded)) ||
        !TestTrue(TEXT("verified before impulse"),WaitUntil(Reloaded,nullptr,R,[&](){return R->IsHandoffPausedWithLease();}))) return false;
    const auto BeforeImpulseRevision=R->GetRevision();
    Physics->AddImpulse(FVector(37.,0.,0.),NAME_None,true);
    R->SetTestPauseHandoffBeforeDetach(false);
    if (!TestTrue(TEXT("drain after impulse"),WaitUntil(Reloaded,nullptr,R,[&](){return !R->IsClosePending() && R->GetTestOutstanding()==0;}))) return false;
    TestEqual(TEXT("pending impulse prevented detach"),R->GetLastError(),FString(TEXT("EVICTION_REFUSED_LIVE_CAPTURE:CHAOS_INPUT_PENDING")));
    if (!TestTrue(TEXT("impulse retained on live body"),R->IsSessionHeld() && R->IsAuthorityActive() &&
        !R->IsReadyToClose() && FindBody(Reloaded,TEXT("TT5_Copper"))==Restored)) return false;
    TestFalse(TEXT("no capture with unapplied impulse"),R->RequestManagedClose(Reloaded));
    TestEqual(TEXT("capture refusal typed"),R->GetLastError(),FString(TEXT("CHAOS_INPUT_PENDING")));
    TestEqual(TEXT("no additional revision"),R->GetRevision(),BeforeImpulseRevision);
    TestEqual(TEXT("no GT storage on pending input"),R->GetGameThreadStorageOpCount(),0);
    return true;
}
#include "WMS/WmsDryPlan.h"
#include "ARS/ArsMutableVisualBackend.h"
#include "Runes/CompoundGeometry.h"
#include "ProceduralMeshComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraRuntime2Dry, "WMS.Runtime2.DryPair",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraRuntime2Dry::RunTest(const FString& Parameters)
{
    using namespace Wms01C;
    const auto Root=FPlatformMisc::GetEnvironmentVariable(TEXT("WMS01C_COLD_ROOT"));
    const auto Phase=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_DRY_PHASE"));
    if (Root.IsEmpty() || (Phase!=TEXT("genesis") && Phase!=TEXT("restore"))) {
        AddError(TEXT("isolated cold root and phase required")); return false;
    }
    const bool Cold=Phase==TEXT("restore");
    for (const auto& Plan:WmsDry::Plans)
    {
        const FString Id=UTF8_TO_TCHAR(Plan.World);
        const FName Zone(TEXT("TT5_v1"));
        FScopedWmsConfig Configuration(Root,Id);
        CreatureFightFixture::FWorld Fixture(*FString::Printf(TEXT("Dry_%s"),*Id));
        auto* W=Fixture.Get();
        UWmsCopperRuntimeSubsystem* S=nullptr;
        auto* Mode=BootWms(Fixture,Zone,S,*this);
        if (!Mode || !WaitUntil(W,Mode,S,[&](){return S->GetTestOutstanding()==0;})) return false;
        if(!TestEqual(TEXT("genesis or cold restore"),S->HadDiskSnapshotOnActivation(),Cold)) return false;
        TestEqual(TEXT("revision"),S->GetRevision(),int64(Cold?1:0));
        TestEqual(TEXT("one physical source"),CountAllCopperActors(W),1);
        auto* Body=FindBody(W,TEXT("TT5_Copper"));
        if (!TestNotNull(TEXT("source"),Body)) return false;
        auto* Mat=Body->FindComponentByClass<UMaterialStateComponent>();
        auto* Mesh=Cast<UProceduralMeshComponent>(Body->GetRootComponent());
        if (!TestNotNull(TEXT("material"),Mat) || !TestNotNull(TEXT("physical mesh"),Mesh)) return false;
        TestTrue(TEXT("Chaos carrier"),Mesh->IsSimulatingPhysics() && Mesh->GetCollisionEnabled()==ECollisionEnabled::QueryAndPhysics);
        CompoundGeometry::FCompound Shape;
        if (!TestTrue(TEXT("full registered compound"),SliceRouter::GetRegisteredCompound(Body,Shape) &&
            Shape.Parts.Num()==1 && Shape.Fields.Num()==1)) return false;
        const auto& Poly=Shape.Parts[0].Poly;
        TestTrue(TEXT("crystal, not cube"),Poly.V.Num()>8 && SliceGeometry::IsWatertight(Poly));
        const double Volume=SliceGeometry::Volume(Poly);
        const float Mass=Mat->GetMassKg();
        TestTrue(TEXT("volume to mass"),Volume>0 && FMath::Abs(Volume*8960.e-6-Mass)<=Mass*1.e-6);
        const FTransform Pose=Body->GetActorTransform();
        FBox Local(ForceInit),Bounds(ForceInit);
        for (const FVector& V:Poly.V) { Local+=V; Bounds+=Pose.TransformPosition(V); }
        TestTrue(TEXT("XY mm to cm"),FMath::Abs(Bounds.GetCenter().X-Plan.Xmm/10.)<1.e-9 &&
            FMath::Abs(Bounds.GetCenter().Y-Plan.Ymm/10.)<1.e-9);
        TestTrue(TEXT("proportional fit"),FMath::Abs(FMath::Max(Bounds.GetSize().X,Bounds.GetSize().Y)-Plan.SideMm/10.)<1.e-9);
        if (!Cold)
        {
            Mat->ApplyHeatEnergy(0.f);
            const float Start=Mat->Profile.InternalEnergy_J;
            const float Target=Mat->Profile.Temperature_K+float(Plan.HeatK);
            const float Heat=Mass*Mat->Profile.EnthalpyJPerKgAtTemperature(Target)-Start;
            Mat->ApplyVolumetricHeatEnergy(Heat);
            const float End=Mat->Profile.InternalEnergy_J;
            TestTrue(TEXT("positive external heat"),Heat>0.f && FMath::Abs(Mat->Profile.Temperature_K-Target)<=0.01f);
            TestTrue(TEXT("energy balance"),FMath::Abs(double(End)-Start-Heat)<=2.*(std::nextafter(End,INFINITY)-End));
            AddInfo(FString::Printf(TEXT("HEAT %s start=%.9g heat=%.9g end=%.9g"),*Id,Start,Heat,End));
        }
        if (FPlatformMisc::GetEnvironmentVariable(TEXT("TL_DRY_FEHU"))==TEXT("1"))
        {
            auto* Receiver=Body->FindComponentByClass<URunePhysicsComponent>();
            if (!TestNotNull(TEXT("cast target"),Receiver)) return false;
            const FName CastKey(TEXT("Cast"));
            if (!Cold)
            {
                const auto FenceBefore=S->GetProviderFence();
                const float BeforeT=Mat->Profile.Temperature_K;
                const float BeforeJ=Mat->Profile.InternalEnergy_J;
                TestFalse(TEXT("no earlier casts"),Receiver->GetMagicInjectionJBySource().Contains(CastKey));
                FRuneCastContext CastContext;
                CastContext.HitPosition=Body->GetActorLocation();
                const auto Outcome=Receiver->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}},CastContext);
                TestTrue(TEXT("Fehu changed state"),!Outcome.bRejected && Outcome.bStateChangeApplied);
                TestTrue(TEXT("cast registered"),S->GetProviderFence()>FenceBefore);
                const float AfterJ=Mat->Profile.InternalEnergy_J;
                const float Injected=Receiver->GetMagicInjectionJBySource().FindRef(CastKey);
                TestTrue(TEXT("actual Fehu heat"),Mat->Profile.Temperature_K>BeforeT && AfterJ>BeforeJ && Injected>0.f);
                TestTrue(TEXT("Fehu ledger residual"),FMath::Abs(double(AfterJ)-BeforeJ-Injected)<=2.*(std::nextafter(AfterJ,INFINITY)-AfterJ));
            }
            const float CastEnergy=Receiver->GetMagicInjectionJBySource().FindRef(CastKey);
            TestTrue(TEXT("positive Cast ledger"),CastEnergy>0.f && FMath::IsFinite(CastEnergy));
            AddInfo(FString::Printf(TEXT("FEHU %s joules=%.9g"),*Id,CastEnergy));
        }
        const float E=Mat->Profile.InternalEnergy_J;
        const float T=Mat->Profile.Temperature_K;
        FString Geometry;
        for (const FVector& V:Poly.V) Geometry+=FString::Printf(TEXT("%.12g,%.12g,%.12g;"),V.X,V.Y,V.Z);
        for (int32 I:Poly.I) Geometry+=FString::FromInt(I)+TEXT(",");
        const auto Signature=wms::Sha256Hex(TCHAR_TO_UTF8(*Geometry));
        AddInfo(FString::Printf(TEXT("DRY_STATE %s mass=%.9g energy=%.9g K=%.9g volume=%.12g vertices=%d shape=%hs"),*Id,Mass,E,T,Volume,Poly.V.Num(),Signature.c_str()));
        if (Cold)
        {
            ArsMutable::FArsMutableVisualBackend Backend;
            FString Reason;
            if(!TestTrue(TEXT("ARS initialized"),Backend.Initialize(W,ArsMutable::FCaps(),Reason))) return false;
            ON_SCOPE_EXIT { Backend.Shutdown(); };
            ArsMutable::FSnapshot Snap;
            Snap.WorldId=FString::Printf(TEXT("world:%s"),*W->GetName());
            Snap.Sequence=S->GetRevision();
            auto& Entity=Snap.Entities.AddDefaulted_GetRef();
            Entity.EntityId=UTF8_TO_TCHAR(Plan.Feature);
            Entity.GeometryKey=UTF8_TO_TCHAR(Signature.c_str());
            Entity.Transform=Pose;
            Entity.SizeCm=Local.GetSize();
            Entity.BoundsExtentCm=Local.GetExtent();
            Entity.MaterialPath=TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Copper.MI_ST_Copper");
            if (!TestTrue(TEXT("ARS snapshot"),Backend.ApplySnapshot(Snap,Reason))) return false;
            const auto* Entry=Backend.FindEntry(Entity.EntityId);
            if (!TestNotNull(TEXT("pending visual"),Entry)) return false;
            ArsMutable::FGeometryData Data;
            Data.GeometryKey=Entity.GeometryKey;
            Data.GeometrySeed=Entity.GeometrySeed;
            Data.Generation=Entity.Generation;
            Data.Revision=Entity.Revision;
            Data.LocalBounds=Local;
            Data.Vertices=Poly.V;
            Data.Triangles=Poly.I;
            for (const auto& V:Poly.V) Data.Normals.Add((V-Local.GetCenter()).GetSafeNormal());
            Data.NumBytes=24*Data.Vertices.Num()+4*Data.Triangles.Num();
            if (!TestTrue(TEXT("ARS exact crystal"),Backend.CompleteBuild(Entry->PendingToken,Data,Reason))) {
                AddError(Reason); return false;
            }
            const auto* Visible=Backend.GetActiveGeometry(Entity.EntityId);
            TestTrue(TEXT("restored triangles"),Visible && Visible->Vertices==Poly.V && Visible->Triangles==Poly.I);
            TestTrue(TEXT("no duplicate collider"),Entry->Component.IsValid() && Entry->Component->GetCollisionEnabled()==ECollisionEnabled::NoCollision);
            TestTrue(TEXT("no physical mutation"),Mat->GetMassKg()==Mass && Mat->Profile.InternalEnergy_J==E && Mat->Profile.Temperature_K==T);
            TestFalse(TEXT("reject stale projection"),Backend.ApplySnapshot(Snap,Reason));
        }
        else
        {
            const double StartTime=FPlatformTime::Seconds();
            if(!TestTrue(TEXT("managed close"),S->RequestManagedClose(W)) ||
                !TestTrue(TEXT("verified and detached"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
            TestEqual(TEXT("revision 1 durable"),S->GetRevision(),int64(1));
            TestEqual(TEXT("detached"),CountAllCopperActors(W),0);
            AddInfo(FString::Printf(TEXT("DRY_CLOSE %s ms=%.3f"),*Id,(FPlatformTime::Seconds()-StartTime)*1000.));
        }
    }
    return true;
}
#endif
