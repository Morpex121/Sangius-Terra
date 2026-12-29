#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/SliceRouter.h"
#include "Terrain/StTerrainLabGameMode.h"

// Unity discipline: every helper carries the SliceMineral prefix, no file-scope using.
namespace SliceMineralTest
{
    constexpr double SliceMineralMassTol = 1.e-6;

    // Visible slice pieces that are not in Exclude.
    static void SliceMineralCollect(UWorld* W, const TSet<AActor*>& Exclude, TArray<AActor*>& Out)
    {
        Out.Reset();
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->IsHidden() || !It->ActorHasTag(TEXT("MaterialLabSlicePiece")) || Exclude.Contains(*It)) { continue; }
            Out.Add(*It);
        }
    }

    static void SliceMineralSnapshot(UWorld* W, TSet<AActor*>& Out)
    {
        TArray<AActor*> All;
        SliceMineralCollect(W, TSet<AActor*>(), All);
        Out.Reset();
        for (AActor* A : All) { Out.Add(A); }
    }

    static bool SliceMineralIsRetired(AActor* A)
    {
        auto* Root = Cast<UPrimitiveComponent>(A->GetRootComponent());
        return A->IsHidden() && Root && Root->GetCollisionEnabled() == ECollisionEnabled::NoCollision
            && !Root->IsSimulatingPhysics();
    }

    // Catalog id, charge share, registration of every new piece; returns summed live mass.
    static double SliceMineralCheckPieces(FAutomationTestBase& T, const TArray<AActor*>& Pieces, FName Id,
        double ParentCharge, double ParentMass, const TCHAR* Gen, int32& OutHalves, int32& OutChips)
    {
        double Live = 0.;
        OutHalves = 0;
        OutChips = 0;
        for (AActor* A : Pieces)
        {
            auto* State = A->FindComponentByClass<UMaterialStateComponent>();
            auto* Rune = A->FindComponentByClass<URunePhysicsComponent>();
            if (!State || !Rune) { T.AddError(FString::Printf(TEXT("%s %s: missing state or rune body"), Gen, *Id.ToString())); continue; }
            Live += State->GetMassKg();
            T.TestTrue(*FString::Printf(TEXT("%s %s catalog id inherited by %s"), Gen, *Id.ToString(), *A->GetName()),
                State->Profile.MaterialName == Id);
            T.TestTrue(*FString::Printf(TEXT("%s %s procedural and registered %s"), Gen, *Id.ToString(), *A->GetName()),
                SliceRouter::IsProcedural(A));
            T.TestTrue(*FString::Printf(TEXT("%s %s charge share %s"), Gen, *Id.ToString(), *A->GetName()),
                FMath::Abs(Rune->GetStoredCharge() - ParentCharge * State->GetMassKg() / ParentMass) < .001);
            if (A->ActorHasTag(TEXT("SliceKerfChip"))) { ++OutChips; } else { ++OutHalves; }
        }
        return Live;
    }

    static bool SliceMineralRun(FAutomationTestBase& T, UWorld* W, FName Id)
    {
        const FString Name = Id.ToString();
        AActor* Source = nullptr;
        for (TActorIterator<AActor> It(W); It; ++It)
        {
            if (It->ActorHasTag(TEXT("TerraTarget")) && It->ActorHasTag(Id)) { Source = *It; break; }
        }
        if (!T.TestNotNull(*FString::Printf(TEXT("%s TerraLab target"), *Name), Source)) { return false; }
        if (!T.TestTrue(*FString::Printf(TEXT("%s registered compound"), *Name), SliceRouter::IsProcedural(Source))) { return false; }
        auto* State = Source->FindComponentByClass<UMaterialStateComponent>();
        auto* Rune = Source->FindComponentByClass<URunePhysicsComponent>();
        auto* Root = Cast<UPrimitiveComponent>(Source->GetRootComponent());
        if (!State || !Rune || !Root) { T.AddError(*FString::Printf(TEXT("%s: missing state, rune body or root"), *Name)); return false; }
        T.TestTrue(*FString::Printf(TEXT("%s source catalog id"), *Name), State->Profile.MaterialName == Id);

        State->ApplyHeat(40.f);
        Rune->ApplyContactChargeDelta(12.f);
        const double Mass = State->GetMassKg();
        const double Charge = Rune->GetStoredCharge();

        // First cut through the real router: horizontal plane through the mass centroid.
        TSet<AActor*> Before1;
        SliceMineralSnapshot(W, Before1);
        MaterialLabSliceBody::FSliceCutLedger L1;
        if (!T.TestTrue(*FString::Printf(TEXT("%s first cut"), *Name),
            SliceRouter::TrySlice(Source, Source->GetActorLocation(), FVector::UpVector, 11.f, &L1))) { return false; }
        T.TestTrue(*FString::Printf(TEXT("%s source retired NoCollision"), *Name), SliceMineralIsRetired(Source));
        T.TestFalse(*FString::Printf(TEXT("%s retired source refuses a second cut"), *Name),
            SliceRouter::TrySlice(Source, Source->GetActorLocation(), FVector::UpVector, 11.f));
        T.TestTrue(*FString::Printf(TEXT("%s ledger source matches live mass"), *Name),
            FMath::Abs(L1.MSrcKg - Mass) <= Mass * SliceMineralMassTol);
        T.TestTrue(*FString::Printf(TEXT("%s ledger closed with dust"), *Name),
            L1.MDustKg >= 0. && FMath::Abs(L1.MSumKg - Mass) <= Mass * SliceMineralMassTol);

        TArray<AActor*> Gen1;
        SliceMineralCollect(W, Before1, Gen1);
        int32 Halves1 = 0, Chips1 = 0;
        const double Live1 = SliceMineralCheckPieces(T, Gen1, Id, Charge, Mass, TEXT("gen1"), Halves1, Chips1);
        T.TestEqual(*FString::Printf(TEXT("%s halves"), *Name), Halves1, 2);
        T.TestTrue(*FString::Printf(TEXT("%s chips match ledger"), *Name), Chips1 == L1.ChipCount);
        T.TestTrue(*FString::Printf(TEXT("%s live mass plus dust"), *Name),
            FMath::Abs(Live1 + L1.MDustKg - Mass) <= Mass * SliceMineralMassTol);
        if (Halves1 != 2) { return false; }

        // Rotate and displace the heavier half, then cut it again in its CURRENT frame.
        AActor* Half = nullptr;
        double HalfMass = 0.;
        for (AActor* A : Gen1)
        {
            if (A->ActorHasTag(TEXT("SliceKerfChip"))) { continue; }
            const double M = A->FindComponentByClass<UMaterialStateComponent>()->GetMassKg();
            if (M > HalfMass) { HalfMass = M; Half = A; }
        }
        auto* HalfRune = Half->FindComponentByClass<URunePhysicsComponent>();
        auto* HalfRoot = Cast<UPrimitiveComponent>(Half->GetRootComponent());
        const double HalfCharge = HalfRune->GetStoredCharge();
        const FVector Moved = Half->GetActorLocation() + FVector(37., -23., 55.);
        Half->SetActorLocationAndRotation(Moved, FRotator(24., 41., 17.), false, nullptr, ETeleportType::TeleportPhysics);
        T.TestTrue(*FString::Printf(TEXT("%s half really moved"), *Name),
            Half->GetActorLocation().Equals(Moved, 1.) && !Half->GetActorRotation().IsNearlyZero(1.));
        const FVector N2 = Half->GetActorQuat().RotateVector(FVector(.35, .2, .9).GetSafeNormal());

        TSet<AActor*> Before2;
        SliceMineralSnapshot(W, Before2);
        MaterialLabSliceBody::FSliceCutLedger L2;
        if (!T.TestTrue(*FString::Printf(TEXT("%s second cut in current frame"), *Name),
            SliceRouter::TrySlice(Half, Half->GetActorLocation(), N2, 11.f, &L2))) { return false; }
        T.TestTrue(*FString::Printf(TEXT("%s retired half NoCollision"), *Name), SliceMineralIsRetired(Half));
        T.TestTrue(*FString::Printf(TEXT("%s second ledger source matches half"), *Name),
            FMath::Abs(L2.MSrcKg - HalfMass) <= HalfMass * SliceMineralMassTol);
        T.TestTrue(*FString::Printf(TEXT("%s second ledger closed"), *Name),
            L2.MDustKg >= 0. && FMath::Abs(L2.MSumKg - HalfMass) <= HalfMass * SliceMineralMassTol);

        TArray<AActor*> Gen2;
        SliceMineralCollect(W, Before2, Gen2);
        int32 Halves2 = 0, Chips2 = 0;
        SliceMineralCheckPieces(T, Gen2, Id, HalfCharge, HalfMass, TEXT("gen2"), Halves2, Chips2);
        T.TestEqual(*FString::Printf(TEXT("%s second halves"), *Name), Halves2, 2);
        T.TestTrue(*FString::Printf(TEXT("%s second chips match ledger"), *Name), Chips2 == L2.ChipCount);
        if (Halves2 == 2)
        {
            AActor* Side[2] = {};
            int32 K = 0;
            for (AActor* A : Gen2) { if (!A->ActorHasTag(TEXT("SliceKerfChip")) && K < 2) { Side[K++] = A; } }
            const FVector D = Side[0]->GetActorLocation() - Side[1]->GetActorLocation();
            T.TestTrue(*FString::Printf(TEXT("%s halves separate along the rotated normal"), *Name),
                D.Size() > .5 && FMath::Abs(FVector::DotProduct(D.GetSafeNormal(), N2)) >= .5);
        }

        // Whole-chain closure: every live piece from both generations plus both dust ledgers.
        TArray<AActor*> All;
        SliceMineralCollect(W, Before1, All);
        double LiveAll = 0.;
        for (AActor* A : All) { LiveAll += A->FindComponentByClass<UMaterialStateComponent>()->GetMassKg(); }
        T.TestTrue(*FString::Printf(TEXT("%s total mass with both dust ledgers"), *Name),
            FMath::Abs(LiveAll + L1.MDustKg + L2.MDustKg - Mass) <= Mass * SliceMineralMassTol);
        T.AddInfo(FString::Printf(TEXT("SliceMineral %s mass=%.6f dust1=%.6f dust2=%.6f halfMass=%.6f chips=%d+%d charge=%.4f->%.4f live=%.6f"),
            *Name, Mass, L1.MDustKg, L2.MDustKg, HalfMass, Chips1, Chips2, Charge, HalfCharge, LiveAll));
        (void)HalfRoot;
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceMineralContinuationTest, "Game.Levels.SliceMineralContinuation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceMineralContinuationTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld Fixture(TEXT("SliceMineral"));
    UWorld* W = Fixture.Get();
    auto* Mode = W->SpawnActor<AStTerrainLabGameMode>();
    if (!TestNotNull(TEXT("mode"), Mode)) { return false; }
    Mode->StartPlay();
    Mode->Tick(.26f);
    Mode->Tick(.26f);
    bool bOk = true;
    for (const TCHAR* Id : {TEXT("Granite"), TEXT("Copper")})
    {
        bOk = SliceMineralTest::SliceMineralRun(*this, W, FName(Id)) && bOk;
    }
    int32 Voxels = 0;
    for (TActorIterator<ARuneVoxelBlock> It(W); It; ++It) { ++Voxels; }
    TestEqual(TEXT("no ARuneVoxelBlock was born"), Voxels, 0);
    return bOk;
}
#endif
