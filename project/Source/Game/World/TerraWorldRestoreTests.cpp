#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "World/ZoneStateSubsystem.h"
#include "World/ZoneSaveGame.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Components/PrimitiveComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainLabGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ZoneRestoreTest
{
    constexpr double ZoneRestoreMassTol = 1.e-6;   // relative, double ledger
    constexpr double ZoneRestoreEnergyTol = 1.e-4; // relative, float profile ulp
    constexpr float ZoneRestoreFractionTol = 1.e-3f;
    static FName ZoneRestoreMakeZoneId(const TCHAR* Prefix)
    {
        return FName(*FString::Printf(TEXT("%s_%s"), Prefix,
            *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    }

    struct FZoneRestoreSlotGuard
    {
        TArray<FName> Zones;
        void Add(FName ZoneId) { Zones.Add(ZoneId); }
        ~FZoneRestoreSlotGuard()
        {
            for (FName Z : Zones)
            {
                UGameplayStatics::DeleteGameInSlot(UZoneSaveGame::ZoneSlotName(Z), 0);
            }
        }
    };

    static AStTerrainLabGameMode* ZoneRestoreBoot(CreatureFightFixture::FWorld& Fixture,
        FName ZoneId, FAutomationTestBase& T)
    {
        UWorld* W = Fixture.Get();
        if (!T.TestNotNull(TEXT("fixture world"), W)) { return nullptr; }
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
        if (!T.TestNotNull(TEXT("zone subsystem"), Zones)) { return nullptr; }
        Zones->ZoneIdOverride = ZoneId;
        auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
        if (!T.TestNotNull(TEXT("mode"), Mode)) { return nullptr; }
        Mode->StartPlay();
        Mode->Tick(.26f);
        Mode->Tick(.26f);
        return Mode;
    }

    static AActor* ZoneRestoreFindById(UWorld* W, FName BodyId)
    {
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (ZoneBodyPersistence::FindBodyId(*It) == BodyId) { return *It; }
        }
        return nullptr;
    }

    static bool ZoneRestoreInLineage(FName Id, FName RootId)
    {
        if (Id.IsNone()) { return false; }
        const FString S = Id.ToString();
        const FString Root = RootId.ToString();
        return S == Root || S.StartsWith(Root + TEXT("."));
    }

    static void ZoneRestoreCensus(UWorld* W, TMap<FName, int32>& OutCount)
    {
        OutCount.Reset();
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) { continue; }
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!Id.IsNone()) { OutCount.FindOrAdd(Id)++; }
        }
    }

    static bool ZoneRestoreNoDuplicates(FAutomationTestBase& T, UWorld* W, const TCHAR* Gen)
    {
        TMap<FName, int32> Count;
        ZoneRestoreCensus(W, Count);
        bool bOk = true;
        for (const TPair<FName, int32>& P : Count)
        {
            bOk &= T.TestEqual(*FString::Printf(TEXT("%s no duplicate of %s"), Gen,
                *P.Key.ToString()), P.Value, 1);
        }
        return bOk;
    }

    static bool ZoneRestoreBodyLive(FAutomationTestBase& T, AActor* A, const TCHAR* What)
    {
        if (!T.TestNotNull(What, A)) { return false; }
        auto* Root = Cast<UPrimitiveComponent>(A->GetRootComponent());
        bool bOk = T.TestFalse(TEXT("restored body not hidden"), A->IsHidden());
        bOk &= T.TestTrue(TEXT("restored body simulating"), Root && Root->IsSimulatingPhysics());
        bOk &= T.TestTrue(TEXT("restored body registered for next cut"), SliceRouter::IsProcedural(A));
        return bOk;
    }

    static double ZoneRestoreLineageMass(UWorld* W, FName RootId)
    {
        double Sum = 0.0;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) { continue; }
            if (!ZoneRestoreInLineage(ZoneBodyPersistence::FindBodyId(*It), RootId)) { continue; }
            if (auto* S = It->FindComponentByClass<UMaterialStateComponent>()) { Sum += S->GetMassKg(); }
        }
        return Sum;
    }

    static double ZoneRestoreLineageEnergy(UWorld* W, FName RootId)
    {
        double Sum = 0.0;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden()) { continue; }
            if (!ZoneRestoreInLineage(ZoneBodyPersistence::FindBodyId(*It), RootId)) { continue; }
            if (auto* S = It->FindComponentByClass<UMaterialStateComponent>()) { Sum += S->Profile.InternalEnergy_J; }
        }
        return Sum;
    }

    static double ZoneRestoreDustMass(UZoneStateSubsystem* Zones, FName ZoneId, FName ParentId)
    {
        double Sum = 0.0;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(ZoneId))
        {
            if (R.Role == EZoneBodyRole::Dust && R.ParentId == ParentId) { Sum += R.MassKg; }
        }
        return Sum;
    }

    static double ZoneRestoreDustEnergy(UZoneStateSubsystem* Zones, FName ZoneId, FName ParentId)
    {
        double Sum = 0.0;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(ZoneId))
        {
            if (R.Role == EZoneBodyRole::Dust && R.ParentId == ParentId) { Sum += R.InternalEnergyJ; }
        }
        return Sum;
    }

    static float ZoneRestoreHeatToHalfMelt(UMaterialStateComponent* State)
    {
        State->ApplyHeatEnergy(0.f);
        const float Lf = State->Profile.LatentHeatFusion_JPerKg;
        if (Lf <= 0.f) { return 1.f; }
        const double Mass = State->GetMassKg();
        const double HTarget = State->Profile.EnthalpyJPerKgAtTemperature(State->Profile.MeltingPoint_K)
            + 0.5 * Lf;
        State->ApplyHeatEnergy(static_cast<float>(Mass * HTarget - State->Profile.InternalEnergy_J));
        return 0.5f;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCopperSliceRoundTripTest,
    "Game.World.TerraRestore.CopperSliceRoundTrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraCopperSliceRoundTripTest::RunTest(const FString& Parameters)
{
    using namespace ZoneRestoreTest;
    FZoneRestoreSlotGuard Guard;
    const FName ZoneId = ZoneRestoreMakeZoneId(TEXT("WS1Copper"));
    Guard.Add(ZoneId);
    const FName CopperId(TEXT("TT5_Copper"));
    const FName ForeignId(TEXT("TT3_Granite")); // live foreign ZBID body
    double MSrc = 0.0, ESrc = 0.0, DustMass = 0.0, DustEnergy = 0.0;
    float ExpectedFraction = 1.f;
    int32 PiecesA = 0;
    FName ReCutHalfId;

    {
        CreatureFightFixture::FWorld WorldA(TEXT("WS1CopperWorldA"));
        auto* Mode = ZoneRestoreBoot(WorldA, ZoneId, *this);
        if (!Mode) { return false; }
        UWorld* W = WorldA.Get();
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();

        AActor* Copper = ZoneRestoreFindById(W, CopperId);
        if (!TestNotNull(TEXT("copper TerraTarget spawned with stable id"), Copper)) { return false; }
        AActor* Foreign = ZoneRestoreFindById(W, ForeignId);
        if (!TestNotNull(TEXT("foreign granite body present"), Foreign)) { return false; }
        auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
        auto* Rune = Copper->FindComponentByClass<URunePhysicsComponent>();
        if (!TestNotNull(TEXT("copper state"), State) || !TestNotNull(TEXT("copper rune"), Rune)) { return false; }

        FZoneBodyRecord Incomplete;
        Incomplete.BodyId = CopperId;
        Incomplete.Role = EZoneBodyRole::Tombstone;
        Incomplete.MaterialId = TEXT("Copper");
        TestFalse(TEXT("reject tombstone without offspring"), Zones->PublishCut(ZoneId,{Incomplete}));
        TestFalse(TEXT("no early tombstone in memory"), Zones->IsBodyDestroyed(ZoneId,CopperId));
        TestFalse(TEXT("no intermediate disk event"), UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId),0));
        ExpectedFraction = ZoneRestoreHeatToHalfMelt(State);
        TestEqual(TEXT("actual half fusion"), ExpectedFraction, 0.5f);
        auto* Presentation = Copper->FindComponentByClass<UMaterialStatePresentationComponent>();
        if (!TestNotNull(TEXT("copper presentation"),Presentation)) return false;
        Presentation->RefreshState();
        const FVector Scale = Copper->GetActorScale3D();
        TestTrue(TEXT("plateau slump active"),Scale.Z < 0.8 && Scale.X > 1.);
        TestTrue(TEXT("slump preserves material volume"),FMath::Abs(Scale.X*Scale.Y*Scale.Z-1.)<1.e-6);
        AddInfo(FString::Printf(TEXT("AM02 copper mass=%.9g E=%.9g T=%.6f solid=%.6f"), State->GetMassKg(), State->Profile.InternalEnergy_J, State->Profile.Temperature_K, State->Profile.SolidFraction));
        TestTrue(TEXT("copper on the melt plateau stays Solid (slice gate passes)"),
            State->GetPhase() == EMaterialPhase::Solid);
        TestEqual(TEXT("copper solid fraction ~ expected"), State->Profile.SolidFraction,
            ExpectedFraction, ZoneRestoreFractionTol);
        Rune->ApplyContactChargeDelta(12.f);
        MSrc = State->GetMassKg();
        ESrc = State->Profile.InternalEnergy_J;
        const double ForeignMass = Foreign->FindComponentByClass<UMaterialStateComponent>()->GetMassKg();
        TestTrue(TEXT("foreign body is massive (balance must ignore it)"), ForeignMass > 1.0);

        MaterialLabSliceBody::FSliceCutLedger L1;
        TArray<AActor*> NewPieces;
        if (!TestTrue(TEXT("production slice through the router"),
            SliceRouter::TrySlice(Copper, Copper->GetActorLocation(), FVector::UpVector, 11.f,
                &L1, &NewPieces))) { return false; }
        PiecesA = NewPieces.Num();
        TestFalse(TEXT("disk committed"), Zones->IsDirty(ZoneId));
        AddInfo(FString::Printf(TEXT("AM02 cut1 sides+chips=%d dust=%.9g"),PiecesA,L1.MDustKg));
        TestTrue(TEXT("cut ledger closes"), FMath::Abs(L1.MSumKg - MSrc) <= MSrc * ZoneRestoreMassTol);
        TestTrue(TEXT("source retired hidden"), Copper->IsHidden());

        TestTrue(TEXT("zone slot auto-saved by the cut"),
            UGameplayStatics::DoesSaveGameExist(UZoneSaveGame::ZoneSlotName(ZoneId), 0));
        TestTrue(TEXT("parent recorded Destroyed"), Zones->IsBodyDestroyed(ZoneId, CopperId));
        bool bTombOk = false;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(ZoneId))
        {
            if (R.BodyId == CopperId)
            {
                bTombOk = (R.Role == EZoneBodyRole::Tombstone) && R.Parts.IsEmpty() && R.Fields.IsEmpty();
            }
        }
        TestTrue(TEXT("parent is a geometry-free tombstone (correction 3)"), bTombOk);
        DustMass = ZoneRestoreDustMass(Zones, ZoneId, CopperId);
        DustEnergy = ZoneRestoreDustEnergy(Zones, ZoneId, CopperId);
        TestTrue(TEXT("dust mass matches ledger"), FMath::Abs(DustMass - L1.MDustKg) <= MSrc * ZoneRestoreMassTol);
        TestTrue(TEXT("lineage mass + dust == source (foreign bodies excluded)"),
            FMath::Abs(ZoneRestoreLineageMass(W, CopperId) + DustMass - MSrc) <= MSrc * ZoneRestoreMassTol);
        TestTrue(TEXT("lineage energy + dust == source"),
            FMath::Abs(ZoneRestoreLineageEnergy(W, CopperId) + DustEnergy - ESrc) <= ESrc * ZoneRestoreEnergyTol);
    } // world A destroyed: memory gone, slot survives

    {
        CreatureFightFixture::FWorld WorldB(TEXT("WS1CopperWorldB"));
        auto* Mode = ZoneRestoreBoot(WorldB, ZoneId, *this); // grove restores via production path
        if (!Mode) { return false; }
        UWorld* W = WorldB.Get();
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();

        TestNull(TEXT("cut copper source not respawned"), ZoneRestoreFindById(W, CopperId));
        TestTrue(TEXT("Destroyed record survived reload"), Zones->IsBodyDestroyed(ZoneId, CopperId));
        TestNotNull(TEXT("foreign granite respawned fresh"), ZoneRestoreFindById(W, ForeignId));
        TestTrue(TEXT("no duplicate bodies after restore"), ZoneRestoreNoDuplicates(*this, W, TEXT("restore1")));

        TMap<FName, int32> Count;
        ZoneRestoreCensus(W, Count);
        int32 LivePieces = 0;
        for (const TPair<FName, int32>& P : Count)
        {
            if (ZoneRestoreInLineage(P.Key, CopperId) && P.Key != CopperId) { LivePieces += P.Value; }
        }
        TestEqual(TEXT("all cut pieces restored"), LivePieces, PiecesA);

        AActor* FirstHalf = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (It->IsHidden() || !ZoneRestoreInLineage(Id, CopperId) || Id == CopperId) { continue; }
            if (It->ActorHasTag(TEXT("SliceKerfChip"))) { continue; }
            auto* S = It->FindComponentByClass<UMaterialStateComponent>();
            if (!S) { continue; }
            if (!FirstHalf) { FirstHalf = *It; }
            ZoneRestoreBodyLive(*this, *It, TEXT("restored half"));
            TestEqual(TEXT("half melt fraction restored"), S->Profile.SolidFraction,
                ExpectedFraction, ZoneRestoreFractionTol);
            TestTrue(TEXT("half temperature on plateau"),
                FMath::Abs(S->Profile.Temperature_K - S->Profile.MeltingPoint_K) < 1.f);
            TestTrue(TEXT("half phase Solid on plateau"), S->GetPhase() == EMaterialPhase::Solid);
        }
        TestTrue(TEXT("lineage mass balance after restore (dust once)"),
            FMath::Abs(ZoneRestoreLineageMass(W, CopperId) + DustMass - MSrc) <= MSrc * ZoneRestoreMassTol);
        TestTrue(TEXT("lineage energy balance after restore (dust once)"),
            FMath::Abs(ZoneRestoreLineageEnergy(W, CopperId) + DustEnergy - ESrc) <= ESrc * ZoneRestoreEnergyTol);

        const int32 Before = Count.Num();
        TestTrue(TEXT("repeat RestoreZone succeeds"), Zones->RestoreZone(ZoneId));
        TestTrue(TEXT("repeat apply succeeds"), ZoneBodyRestore::ApplySavedBodies(W, ZoneId));
        TMap<FName, int32> Count2;
        ZoneRestoreCensus(W, Count2);
        TestEqual(TEXT("repeat restore spawns nothing new"), Count2.Num(), Before);
        TestTrue(TEXT("still no duplicates"), ZoneRestoreNoDuplicates(*this, W, TEXT("restore2")));

        if (!TestNotNull(TEXT("a half to re-slice"), FirstHalf)) { return false; }
        auto* HalfState = FirstHalf->FindComponentByClass<UMaterialStateComponent>();
        const double HalfMass = HalfState->GetMassKg();
        MaterialLabSliceBody::FSliceCutLedger L2;
        TestTrue(TEXT("re-slice of the restored half works"),
            SliceRouter::TrySlice(FirstHalf, FirstHalf->GetActorLocation(), FVector::ForwardVector,
                11.f, &L2));
        TestTrue(TEXT("second ledger closes"),
            FMath::Abs(L2.MSumKg - HalfMass) <= HalfMass * ZoneRestoreMassTol);
        TestTrue(TEXT("half retired after second cut"), FirstHalf->IsHidden());
        ReCutHalfId = ZoneBodyPersistence::FindBodyId(FirstHalf);
        bool bGen2 = false;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(ZoneId))
        {
            if (R.ParentId == ReCutHalfId && R.Role == EZoneBodyRole::Side) { bGen2 = true; }
        }
        TestTrue(TEXT("hierarchical child ids recorded for the re-slice"), bGen2);
    }

    {
        CreatureFightFixture::FWorld WorldC(TEXT("WS1CopperWorldC"));
        auto* Mode = ZoneRestoreBoot(WorldC, ZoneId, *this);
        if (!Mode) { return false; }
        UWorld* W = WorldC.Get();
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
        TestNull(TEXT("re-cut half not resurrected"), ZoneRestoreFindById(W, ReCutHalfId));
        TestNull(TEXT("original source still absent"), ZoneRestoreFindById(W, CopperId));
        TestTrue(TEXT("no duplicates in third world"), ZoneRestoreNoDuplicates(*this, W, TEXT("restore3")));
        const double DustAll = ZoneRestoreDustMass(Zones, ZoneId, CopperId)
            + ZoneRestoreDustMass(Zones, ZoneId, ReCutHalfId);
        TestTrue(TEXT("third-world lineage mass balance (both dust ledgers once)"),
            FMath::Abs(ZoneRestoreLineageMass(W, CopperId) + DustAll - MSrc) <= MSrc * ZoneRestoreMassTol);
        bool bGen2Live = false;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!It->IsHidden() && !Id.IsNone()
                && Id.ToString().StartsWith(ReCutHalfId.ToString() + TEXT(".c"))) { bGen2Live = true; }
        }
        const double E3 = ZoneRestoreLineageEnergy(W,CopperId) + ZoneRestoreDustEnergy(Zones,ZoneId,CopperId) + ZoneRestoreDustEnergy(Zones,ZoneId,ReCutHalfId);
        TestTrue(TEXT("third world energy including both residues"), FMath::Abs(E3-ESrc)<=ESrc*ZoneRestoreEnergyTol);
        AddInfo(FString::Printf(TEXT("AM02 third live=%.9g dust=%.9g totalE=%.9g"),ZoneRestoreLineageMass(W,CopperId),DustAll,E3));
        TestTrue(TEXT("second generation alive in third world"), bGen2Live);
        for (const auto& Row : Zones->GetBodyRecords(ZoneId))
        {
            if (Row.Role==EZoneBodyRole::Side || Row.Role==EZoneBodyRole::Chip)
            {
                AActor* Live = ZoneRestoreFindById(W,Row.BodyId);
                if (!ZoneRestoreBodyLive(*this,Live,TEXT("third world exact identity"))) return false;
                TestEqual(TEXT("chip role survived"),Live->ActorHasTag(TEXT("SliceKerfChip")),Row.Role==EZoneBodyRole::Chip);
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraShardLifeAfterBirthTest,
    "Game.World.TerraRestore.ShardLifeAfterBirth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraShardLifeAfterBirthTest::RunTest(const FString& Parameters)
{
    using namespace ZoneRestoreTest;
    FZoneRestoreSlotGuard Guard;
    const FName ZoneId = ZoneRestoreMakeZoneId(TEXT("WS1Life"));
    Guard.Add(ZoneId);
    const FName CopperId(TEXT("TT5_Copper"));
    FVector MovedPos = FVector::ZeroVector;
    float CooledFraction = 1.f;
    float ExpectedCharge = 0.f;
    FName HalfId;

    {
        CreatureFightFixture::FWorld WorldA(TEXT("WS1LifeWorldA"));
        if (!ZoneRestoreBoot(WorldA, ZoneId, *this)) { return false; }
        UWorld* W = WorldA.Get();
        AActor* Copper = ZoneRestoreFindById(W, CopperId);
        if (!TestNotNull(TEXT("copper"), Copper)) { return false; }
        auto* State = Copper->FindComponentByClass<UMaterialStateComponent>();
        ZoneRestoreHeatToHalfMelt(State);
        MaterialLabSliceBody::FSliceCutLedger L;
        TestTrue(TEXT("cut"), SliceRouter::TrySlice(Copper, Copper->GetActorLocation(),
            FVector::UpVector, 11.f, &L));
    }

    {
        CreatureFightFixture::FWorld WorldB(TEXT("WS1LifeWorldB"));
        if (!ZoneRestoreBoot(WorldB, ZoneId, *this)) { return false; }
        UWorld* W = WorldB.Get();
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
        AActor* Half = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            const FName Id = ZoneBodyPersistence::FindBodyId(*It);
            if (!It->IsHidden() && !Id.IsNone() && Id != CopperId
                && ZoneRestoreInLineage(Id, CopperId) && !It->ActorHasTag(TEXT("SliceKerfChip")))
            { Half = *It; HalfId = Id; break; }
        }
        if (!TestNotNull(TEXT("restored half to mutate"), Half)) { return false; }
        auto* State = Half->FindComponentByClass<UMaterialStateComponent>();
        auto* Rune = Half->FindComponentByClass<URunePhysicsComponent>();
        auto* Root = Cast<UPrimitiveComponent>(Half->GetRootComponent());
        if (!TestNotNull(TEXT("half state"), State) || !TestNotNull(TEXT("half rune"), Rune)
            || !TestNotNull(TEXT("half root"), Root)) { return false; }

        MovedPos = Half->GetActorLocation() + FVector(150., -80., 200.);
        Root->SetWorldLocation(MovedPos, false, nullptr, ETeleportType::TeleportPhysics);
        const float Lf = State->Profile.LatentHeatFusion_JPerKg;
        if (Lf > 0.f)
        {
            State->ApplyHeatEnergy(static_cast<float>(-0.3 * Lf * State->GetMassKg()));
            CooledFraction = 0.8f;
        }
        if(!TestTrue(TEXT("distinct clocks"),Rune->RestoreClockRates(.375f,.75f))) return false;
        auto MaterialClockProfile=Rune->GetProfile();
        MaterialClockProfile.Humidity=.625f;
        Rune->SetProfile(MaterialClockProfile);
        const float ChargeBefore = Rune->GetStoredCharge();
        Rune->ApplyContactChargeDelta(7.f);
        ExpectedCharge = ChargeBefore + 7.f;
        TestEqual(TEXT("cooling raised the solid fraction"), State->Profile.SolidFraction,
            CooledFraction, ZoneRestoreFractionTol);

        Root->SetPhysicsLinearVelocity(FVector(15.,-3.,8.));
        Root->SetPhysicsAngularVelocityInRadians(FVector(.1,.2,-.3));
        TestTrue(TEXT("explicit fresh save"), Zones->SaveZone(ZoneId));
        bool bSnapshotMoved = false;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(Zones->ResolveZoneId()))
        {
            if (R.BodyId == HalfId)
            {
                bSnapshotMoved = R.WorldXf.GetLocation().Equals(MovedPos, 0.5)
                    && FMath::Abs(R.SolidFraction - CooledFraction) < ZoneRestoreFractionTol
                    && FMath::Abs(R.State.StoredCharge - ExpectedCharge) < 1.e-3f;
            }
        }
        TestTrue(TEXT("refresh captured move+cool+charge into the snapshot"), bSnapshotMoved);
    } // EndPlay refresh may run again here — idempotent, same coherent state

    {
        CreatureFightFixture::FWorld WorldC(TEXT("WS1LifeWorldC"));
        if (!ZoneRestoreBoot(WorldC, ZoneId, *this)) { return false; }
        UWorld* W = WorldC.Get();
        UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
        AActor* Half = ZoneRestoreFindById(W, HalfId);
        if (!TestNotNull(TEXT("mutated half restored"), Half)) { return false; }
        auto* State = Half->FindComponentByClass<UMaterialStateComponent>();
        auto* Rune = Half->FindComponentByClass<URunePhysicsComponent>();
        ZoneRestoreBodyLive(*this, Half, TEXT("mutated half"));
        auto* Root = CastChecked<UPrimitiveComponent>(Half->GetRootComponent());
        TestTrue(TEXT("linear velocity restored"),Root->GetPhysicsLinearVelocity().Equals(FVector(15.,-3.,8.),1.e-3));
        TestTrue(TEXT("angular velocity restored"),Root->GetPhysicsAngularVelocityInRadians().Equals(FVector(.1,.2,-.3),1.e-3));
        TestEqual(TEXT("cooled fraction restored"), State->Profile.SolidFraction,
            CooledFraction, ZoneRestoreFractionTol);
        TestEqual(TEXT("charge restored"), Rune->GetStoredCharge(), ExpectedCharge, 1.e-3f);
        TestEqual(TEXT("contact clock restored"),Rune->GetStellarField().TimeRate,.375f);
        TestEqual(TEXT("actor clock restored"),Half->CustomTimeDilation,.75f);
        TestEqual(TEXT("humidity restored"),Rune->GetProfile().Humidity,.625f);
        bool bPoseOk = false;
        for (const FZoneBodyRecord& R : Zones->GetBodyRecords(ZoneId))
        {
            if (R.BodyId == HalfId) { bPoseOk = R.WorldXf.GetLocation().Equals(MovedPos, 0.5); }
        }
        TestTrue(TEXT("snapshot pose is the moved pose"), bPoseOk);
        TestTrue(TEXT("live pose near the moved pose (gravity settling tolerated)"),
            Half->GetActorLocation().Equals(MovedPos, 0.5));

        const float LiveCharge = Rune->GetStoredCharge() + 5.f;
        Rune->ApplyContactChargeDelta(5.f);
        TestTrue(TEXT("repeat RestoreZone"), Zones->RestoreZone(ZoneId));
        TestTrue(TEXT("repeat apply (top-up only)"), ZoneBodyRestore::ApplySavedBodies(W, ZoneId));
        TestEqual(TEXT("live charge NOT rolled back by re-apply"), Rune->GetStoredCharge(),
            LiveCharge, 1.e-3f);
        TestTrue(TEXT("no duplicates after re-apply"), ZoneRestoreNoDuplicates(*this, W, TEXT("life")));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSlotStatusesTest,
    "Game.World.TerraRestore.SlotStatuses",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraSlotStatusesTest::RunTest(const FString& Parameters)
{
    using namespace ZoneRestoreTest;
    using EStatus = UZoneStateSubsystem::EZoneLoadStatus;
    FZoneRestoreSlotGuard Guard;
    const FName ZoneId = ZoneRestoreMakeZoneId(TEXT("WS1Status"));
    Guard.Add(ZoneId);
    const FString Slot = UZoneSaveGame::ZoneSlotName(ZoneId);
    const FString SlotPath = UZoneSaveGame::ZoneSlotFilePath(ZoneId);

    CreatureFightFixture::FWorld Fixture(TEXT("WS1StatusWorld"));
    UWorld* W = Fixture.Get();
    if (!TestNotNull(TEXT("world"), W)) { return false; }
    UZoneStateSubsystem* Zones = W->GetSubsystem<UZoneStateSubsystem>();
    if (!TestNotNull(TEXT("zones"), Zones)) { return false; }

    TestTrue(TEXT("status Missing on absent slot"), Zones->RestoreZoneEx(ZoneId) == EStatus::Missing);
    TestFalse(TEXT("RestoreZone wrapper false on Missing"), Zones->RestoreZone(ZoneId));

    TestTrue(TEXT("garbage slot file written"),
        FFileHelper::SaveStringToFile(TEXT("this is not a savegame payload"), *SlotPath));
    TArray<uint8> BytesBefore;
    FFileHelper::LoadFileToArray(BytesBefore, *SlotPath);
    TestTrue(TEXT("status Corrupt on garbage"), Zones->RestoreZoneEx(ZoneId) == EStatus::Corrupt);
    TestFalse(TEXT("wrapper false on Corrupt"), Zones->RestoreZone(ZoneId));
    TestEqual(TEXT("no records leaked into memory"), Zones->GetZoneChanges(ZoneId).Num(), 0);
    TestEqual(TEXT("no bodies leaked into memory"), Zones->GetBodyRecords(ZoneId).Num(), 0);
    FZoneBodyRecord Probe;
    Probe.BodyId = FName(TEXT("Probe"));
    Probe.Role = EZoneBodyRole::Source;
    Probe.MaterialId = FName(TEXT("Copper"));
    Probe.MassKg = 1.0;
    TestFalse(TEXT("publish refused while quarantined"),
        Zones->PublishBodySnapshot(ZoneId, { Probe }));
    TestFalse(TEXT("SaveZone refused while quarantined"), Zones->SaveZone(ZoneId));
    TestTrue(TEXT("nothing published"), Zones->GetBodyRecords(ZoneId).IsEmpty());
    TArray<uint8> BytesAfter;
    FFileHelper::LoadFileToArray(BytesAfter, *SlotPath);
    TestTrue(TEXT("corrupt slot bytes UNCHANGED (no auto-overwrite)"), BytesBefore == BytesAfter);
    Zones->ForgetZone(ZoneId);
    TestFalse(TEXT("ForgetZone deleted the corrupt slot"), FPaths::FileExists(SlotPath));
    TestTrue(TEXT("save works after ForgetZone"), Zones->PublishBodySnapshot(ZoneId, { Probe }));

    Zones->ForgetZone(ZoneId);
    UZoneSaveGame* Future = NewObject<UZoneSaveGame>(GetTransientPackage());
    Future->SchemaVersion = 99;
    FZoneChangeRecord R;
    R.TargetId = FName(TEXT("X"));
    Future->Zones.Add(ZoneId).Records.Add(R);
    TestTrue(TEXT("future-version slot written"), UGameplayStatics::SaveGameToSlot(Future, Slot, 0));
    FFileHelper::LoadFileToArray(BytesBefore, *SlotPath);
    TestTrue(TEXT("status UnsupportedVersion"), Zones->RestoreZoneEx(ZoneId) == EStatus::UnsupportedVersion);
    TestFalse(TEXT("wrapper false on UnsupportedVersion"), Zones->RestoreZone(ZoneId));
    TestFalse(TEXT("save refused on unsupported slot"), Zones->SaveZone(ZoneId));
    FFileHelper::LoadFileToArray(BytesAfter, *SlotPath);
    TestTrue(TEXT("unsupported slot bytes UNCHANGED"), BytesBefore == BytesAfter);
    Zones->ForgetZone(ZoneId);

    TestTrue(TEXT("bodies only publish"), Zones->PublishBodySnapshot(ZoneId,{Probe}));
    TestTrue(TEXT("bodies only load"), Zones->RestoreZoneEx(ZoneId)==EStatus::Loaded);
    TestEqual(TEXT("one source"), Zones->GetBodyRecords(ZoneId).Num(),1);
    TestTrue(TEXT("empty history"), Zones->GetZoneChanges(ZoneId).IsEmpty());
    TestFalse(TEXT("duplicate packet refused"),Zones->PublishBodySnapshot(ZoneId,{Probe,Probe}));
    TestTrue(TEXT("read valid payload"), FFileHelper::LoadFileToArray(BytesBefore,*SlotPath));
    if (BytesBefore.Num()<32) return false;
    BytesBefore[BytesBefore.Num()-12] ^= 1;
    TestTrue(TEXT("write damaged payload"), FFileHelper::SaveArrayToFile(BytesBefore,*SlotPath));
    TestTrue(TEXT("checksum failure"), Zones->RestoreZoneEx(ZoneId)==EStatus::Corrupt);
    TestFalse(TEXT("memory cannot overwrite corrupted disk"),Zones->SaveZone(ZoneId));
    FFileHelper::LoadFileToArray(BytesAfter,*SlotPath);
    TestTrue(TEXT("corrupt payload preserved"), BytesAfter==BytesBefore);
    Zones->ForgetZone(ZoneId);
    UZoneSaveGame* Legacy = NewObject<UZoneSaveGame>(GetTransientPackage());
    Legacy->SchemaVersion = 1;
    Legacy->Zones.Add(ZoneId).Records.Add(R);
    TestTrue(TEXT("legacy slot written"), UGameplayStatics::SaveGameToSlot(Legacy, Slot, 0));
    TestTrue(TEXT("legacy v1 restore compatible"), Zones->RestoreZoneEx(ZoneId) == EStatus::Loaded);
    TestEqual(TEXT("legacy record restored"), Zones->GetZoneChanges(ZoneId).Num(), 1);
    TestEqual(TEXT("legacy has no bodies"), Zones->GetBodyRecords(ZoneId).Num(), 0);
    return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
