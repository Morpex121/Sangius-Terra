// COMPOUND-1: compound bodies (<=16 convex parts) divide by a plane into <=2
// side actors; the crown is a real part, so a cut never makes it vanish.
#include "Misc/AutomationTest.h"

#include "MaterialLabAssets.h"
#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/SliceRouter.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialStateComponent.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CompoundTestLocal
{
	// TREE-REBUILD: the tree is ONE procedural compound (PMC root, per-part convex
	// hulls). Loc keeps the old centre idiom; the actor origin is the mass centroid,
	// so the trunk bottom is read from bounds, not from loc - 300.
	AActor* SpawnTree(CreatureFightFixture::FWorld& World, FVector Loc)
	{
		return MaterialLabSliceBody::SpawnProceduralTree(World.Get(),
			Loc - FVector(0.f, 0.f, 300.f), 600.f, UMaterialLabFixture::FirstWoodId(), NAME_None);
	}

	FVector TreeBase(AActor* Tree)
	{
		FVector Origin = FVector::ZeroVector, Extent = FVector::ZeroVector;
		Tree->GetActorBounds(false, Origin, Extent);
		return FVector(Origin.X, Origin.Y, Origin.Z - Extent.Z);
	}

	// Cube carrier (scale 1) carrying a custom compound in its root frame.
	AActor* SpawnCarrier(CreatureFightFixture::FWorld& World, FVector Loc,
		const CompoundGeometry::FCompound& Local)
	{
		MaterialLab::FMaterialLabFixtureDesc Desc;
		Desc.MaterialId = UMaterialLabFixture::FirstWoodId();
		Desc.Shape = MaterialLab::EFixtureShape::Cube;
		Desc.SizeCm = 100.f;
		Desc.Location = Loc;
		AActor* Body = UMaterialLabFixture::SpawnBody(World.Get(), Desc);
		if (Body)
		{
			Body->SetActorLocation(Loc);
			SliceRouter::RegisterCompound(Body, Local);
		}
		return Body;
	}

	TArray<AActor*> FindCompoundPieces(UWorld* World)
	{
		TArray<AActor*> Out;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabCompoundPiece"))))
			{
				Out.Add(*It);
			}
		}
		return Out;
	}

	int32 CountPieces(UWorld* World)
	{
		int32 N = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
			{
				++N;
			}
		}
		return N;
	}

	UMaterialStateComponent* StateOf(AActor* A)
	{
		return A ? A->FindComponentByClass<UMaterialStateComponent>() : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryMassSumTest,
	"Game.Levels.CompoundGeometry.CompoundMassSum",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryMassSumTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	const FVector Base(0.f, 0.f, 0.f);
	FCompound C = MakeTreeCompound(Base, 600.f, NAME_None, NAME_None);
	TestTrue(TEXT("tree compound bounded (<=16 watertight parts)"), IsBounded(C));
	TestTrue(TEXT("tree parts <= 16"), C.Parts.Num() <= MaxParts);
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
	Field.Entries.Add(E);
	const int32 N = C.Parts.Num();
	for (int32 i = 0; i < N; ++i)
	{
		C.Fields.Add(Field);
	}
	double Sum = 0.0;
	for (const FCompoundPart& Part : C.Parts)
	{
		SliceField::FMassProps P;
		SliceField::ComputeMassProps(Part.Poly, Field, P);
		Sum += P.MassKg * Part.FillFraction;
	}
	const double M = MassKg(C);
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 massSum parts=%d m=%.6f sum=%.6f"), N, M, Sum);
	TestTrue(TEXT("m_compound = sum(m_part) +/-0.01%"), FMath::Abs(M - Sum) <= 1.e-4 * Sum);
	// Trunk is an exact prism: rho * pi r^2 h (r = 0.05H).
	SliceField::FMassProps Trunk;
	SliceField::ComputeMassProps(C.Parts[0].Poly, Field, Trunk);
	// 20-gon prism: n/2 * r^2 * sin(2*pi/n) * h (0.8% under the circumscribed circle).
	const double Analytic = 700.0 * 10.0 * FMath::Square(30.0) * FMath::Sin(2.0 * PI / 20.0) * 600.0 * 1.e-6;
	TestTrue(TEXT("trunk mass = analytic 20-gon prism +/-0.01%"),
		FMath::Abs(Trunk.MassKg - Analytic) <= 1.e-4 * Analytic);
	return true;
}

// TREE-REBUILD: sum-of-parts counts the overlapping crown clusters once per part.
// The cluster radii carry the calibration that restores the authored crown volume
// (9.952 m3 -> 209.0 kg at rho 700 x fill 0.03); fill and density stay untouched.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCrownMassCalibratedTest,
	"Game.Levels.CompoundGeometry.CrownMassCalibrated",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCrownMassCalibratedTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	FCompound C = MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
	Field.Entries.Add(E);
	for (int32 i = 0; i < C.Parts.Num(); ++i)
	{
		C.Fields.Add(Field);
	}
	double Crown = 0.0, Solid = 0.0;
	int32 Clusters = 0;
	for (int32 i = 0; i < C.Parts.Num(); ++i)
	{
		SliceField::FMassProps P;
		if (!SliceField::ComputeMassProps(C.Parts[i].Poly, Field, P))
		{
			continue;
		}
		const double M = P.MassKg * C.Parts[i].FillFraction;
		if (C.Parts[i].FillFraction < 1.0)
		{
			Crown += M;
			++Clusters;
		}
		else
		{
			Solid += M;
		}
	}
	const double Tree = MassKg(C);
	UE_LOG(LogTemp, Display, TEXT("CROWNCAL clusters=%d crown=%.4f solid=%.4f tree=%.4f"),
		Clusters, Crown, Solid, Tree);
	TestEqual(TEXT("six crown clusters"), Clusters, CrownClusters);
	TestTrue(TEXT("crown mass 209.0 kg +/-1%"), FMath::Abs(Crown - 209.0) <= 0.01 * 209.0);
	TestTrue(TEXT("tree mass 1550.7 kg +/-1%"), FMath::Abs(Tree - 1550.7) <= 0.01 * 1550.7);
	TestTrue(TEXT("tree = crown + solid parts"), FMath::Abs(Tree - (Crown + Solid)) <= 1.e-6 * Tree);
	TestTrue(TEXT("crown fill fraction stays 0.03"),
		FMath::IsNearlyEqual(static_cast<double>(C.Parts[1].FillFraction), 0.03, 1.e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCutAtBaseKeepsCrownTest,
	"Game.Levels.CompoundGeometry.CutAtBaseKeepsCrown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCutAtBaseKeepsCrownTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundBase"));
	const FVector Loc(0.f, 0.f, 400.f);
	AActor* Tree = CompoundTestLocal::SpawnTree(World, Loc);
	if (!TestNotNull(TEXT("tree body"), Tree))
	{
		return false;
	}
	TestTrue(TEXT("tree registered as compound"), SliceRouter::IsCompound(Tree));
	const FVector Base = CompoundTestLocal::TreeBase(Tree);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice at base"), SliceRouter::TrySlice(Tree, Base + FVector(0.f, 0.f, 40.f),
		FVector(0.f, 0.f, 1.f), 1.f, &Ledger)))
	{
		return false;
	}
	const TArray<AActor*> Pieces = CompoundTestLocal::FindCompoundPieces(World.Get());
	TestEqual(TEXT("2 side actors"), Pieces.Num(), 2);
	TestTrue(TEXT("source retired"), Tree->IsHidden());
	AActor* Upper = nullptr;
	AActor* Lower = nullptr;
	for (AActor* P : Pieces)
	{
		if (P->GetActorLocation().Z > Base.Z + 100.f) { Upper = P; } else { Lower = P; }
	}
	if (!TestNotNull(TEXT("upper side"), Upper) || !TestNotNull(TEXT("lower side"), Lower))
	{
		return false;
	}
	UProceduralMeshComponent* UpperMesh = Upper->FindComponentByClass<UProceduralMeshComponent>();
	UProceduralMeshComponent* LowerMesh = Lower->FindComponentByClass<UProceduralMeshComponent>();
	int32 UpperElems = 0, LowerElems = 0;
	if (UpperMesh && UpperMesh->GetBodySetup()) { UpperElems = UpperMesh->GetBodySetup()->AggGeom.ConvexElems.Num(); }
	if (LowerMesh && LowerMesh->GetBodySetup()) { LowerElems = LowerMesh->GetBodySetup()->AggGeom.ConvexElems.Num(); }
	const FBox UpperBounds = Upper->GetComponentsBoundingBox(true);
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 baseCut upper=(%.1f,%.1f,%.1f) elems=%d sections=%d lowerElems=%d crownTop=%.1f"),
		Upper->GetActorLocation().X, Upper->GetActorLocation().Y, Upper->GetActorLocation().Z,
		UpperElems, UpperMesh ? UpperMesh->GetNumSections() : -1, LowerElems, UpperBounds.Max.Z);
	TestTrue(TEXT("upper keeps trunk top + 2 branches + crown (>=4 parts)"), UpperElems >= 4);
	TestEqual(TEXT("lower = trunk base only"), LowerElems, 1);
	TestTrue(TEXT("crown present in the upper actor (reaches 0.95H)"), UpperBounds.Max.Z >= Base.Z + 570.f);
	TestTrue(TEXT("upper origin pulled up by the crown mass"), Upper->GetActorLocation().Z > Base.Z + 300.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCutThroughCrownOnlyTest,
	"Game.Levels.CompoundGeometry.CutThroughCrownOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCutThroughCrownOnlyTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundCrownOnly"));
	const FVector Loc(0.f, 0.f, 400.f);
	// Short trunk (0..300) wholly below the crown cut; crown spans 450..650.
	CompoundGeometry::FCompound Local;
	CompoundGeometry::FCompoundPart Trunk;
	Trunk.Poly = CompoundGeometry::MakeFrustum(FVector(0.f, 0.f, -50.f), FVector::UpVector, 20.f, 20.f, 300.f);
	Trunk.MaterialId = UMaterialLabFixture::FirstWoodId();
	CompoundGeometry::FCompoundPart Crown;
	Crown.Poly = CompoundGeometry::MakeEllipsoid(FVector(0.f, 0.f, 500.f), FVector(150.f, 150.f, 100.f));
	Crown.MaterialId = UMaterialLabFixture::FirstWoodId();
	Local.Parts.Add(Trunk);
	Local.Parts.Add(Crown);
	AActor* Body = CompoundTestLocal::SpawnCarrier(World, Loc, Local);
	if (!TestNotNull(TEXT("carrier"), Body))
	{
		return false;
	}
	const double TrunkVolume = SliceGeometry::Volume(Trunk.Poly);
	const FVector CutP = Loc + FVector(0.f, 0.f, 530.f);
	if (!TestTrue(TEXT("TrySlice through crown only"), SliceRouter::TrySlice(Body, CutP, FVector(0.f, 0.f, 1.f), 1.f, nullptr)))
	{
		return false;
	}
	const TArray<AActor*> Pieces = CompoundTestLocal::FindCompoundPieces(World.Get());
	TestEqual(TEXT("2 side actors"), Pieces.Num(), 2);
	AActor* Lower = nullptr;
	AActor* Upper = nullptr;
	for (AActor* P : Pieces)
	{
		if (P->GetActorLocation().Z < CutP.Z) { Lower = P; } else { Upper = P; }
	}
	if (!TestNotNull(TEXT("lower"), Lower) || !TestNotNull(TEXT("upper crown cap"), Upper))
	{
		return false;
	}
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	SliceRouter::GetLastCutLedger(Ledger);
	TestTrue(TEXT("only the crown crossed: kerf < 2% of m_src"),
		Ledger.MKerfKg < 0.02 * Ledger.MSrcKg);
	UProceduralMeshComponent* UpperMesh = Upper->FindComponentByClass<UProceduralMeshComponent>();
	TestEqual(TEXT("upper = crown cap only (1 part)"),
		UpperMesh && UpperMesh->GetBodySetup() ? UpperMesh->GetBodySetup()->AggGeom.ConvexElems.Num() : 0, 1);
	UProceduralMeshComponent* LowerMesh = Lower->FindComponentByClass<UProceduralMeshComponent>();
	const int32 LowerElems = LowerMesh && LowerMesh->GetBodySetup() ? LowerMesh->GetBodySetup()->AggGeom.ConvexElems.Num() : 0;
	const UMaterialStateComponent* LowerState = CompoundTestLocal::StateOf(Lower);
	const double LowerMass = LowerState ? LowerState->MassKg : 0.0;
	const double Rho = UMaterialLabFixture::FindDataById(Trunk.MaterialId) ? UMaterialLabFixture::FindDataById(Trunk.MaterialId)->ToProfile().Density_kgm3 : 0.0;
	const double ExpectMass = Rho * TrunkVolume * 1.e-6;
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 crownOnly lowerElems=%d lowerMass=%.3f expect=%.3f trunkV=%.0f"),
		LowerElems, LowerMass, ExpectMass, TrunkVolume);
	TestEqual(TEXT("lower = trunk whole + lower crown half (2 parts)"), LowerElems, 2);
	TestTrue(TEXT("lower mass >= whole trunk (trunk lost nothing to kerf)"), LowerMass >= ExpectMass * (1.0 - 1.e-6));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryAimHitsCrownTest,
	"Game.Levels.CompoundGeometry.AimHitsCrown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryAimHitsCrownTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundAim"));
	const FVector Loc(0.f, 0.f, 400.f);
	AActor* Tree = CompoundTestLocal::SpawnTree(World, Loc);
	if (!TestNotNull(TEXT("tree body"), Tree))
	{
		return false;
	}
	const FVector Base = CompoundTestLocal::TreeBase(Tree);
	const FVector Start = Base + FVector(-350.f, 0.f, 468.f); // through the crown centre (0.78H)
	FHitResult Hit;
	const bool bHit = UKismetSystemLibrary::SphereTraceSingle(World.Get(), Start, Start + FVector(700.f, 0.f, 0.f),
		30.f, UEngineTypes::ConvertToTraceType(ECC_Visibility), false, TArray<AActor*>(), EDrawDebugTrace::None,
		Hit, true);
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 aim leafTrace hit=%d actor=%s comp=%s"),
		bHit ? 1 : 0, Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("none"),
		Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("none"));
	TestTrue(TEXT("sphere sweep 60cm through foliage hits"), bHit);
	TestTrue(TEXT("hit == tree body"), Hit.GetActor() == Tree);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCompoundLedgerTest,
	"Game.Levels.CompoundGeometry.CompoundLedger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCompoundLedgerTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundLedger"));
	const FVector Loc(0.f, 0.f, 400.f);
	AActor* Tree = CompoundTestLocal::SpawnTree(World, Loc);
	if (!TestNotNull(TEXT("tree body"), Tree))
	{
		return false;
	}
	UMaterialStateComponent* SrcState = CompoundTestLocal::StateOf(Tree);
	const double FixtureMass = SrcState ? SrcState->MassKg : 0.0;
	const FVector Base = CompoundTestLocal::TreeBase(Tree);
	const FVector CutP = Base + FVector(0.f, 0.f, 250.f);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice mid-trunk"), SliceRouter::TrySlice(Tree, CutP, FVector(0.f, 0.f, 1.f), 10.f, &Ledger)))
	{
		return false;
	}
	TestTrue(TEXT("m_pieces + m_kerf = m_src (+/-0.01%)"),
		FMath::Abs(Ledger.MPiecesKg + Ledger.MKerfKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("m_pieces + m_chips + m_dust = m_src (+/-0.01%)"),
		FMath::Abs(Ledger.MSumKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("E_pieces + E_kerf = E_src (+/-0.1%)"),
		FMath::Abs(Ledger.EPiecesJ + Ledger.EKerfJ - Ledger.ESrcJ) <= 1.e-3 * Ledger.ESrcJ);
	double MassSum = 0.0;
	FVector Moment = FVector::ZeroVector;
	for (TActorIterator<AActor> It(World.Get()); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		const UMaterialStateComponent* S = CompoundTestLocal::StateOf(*It);
		if (S)
		{
			MassSum += S->MassKg;
			Moment += S->MassKg * It->GetActorLocation();
		}
	}
	const FVector Residual = Moment + Ledger.MDustKg * CutP - Ledger.MSrcKg * Ledger.CSrc;
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 ledger fixtureMass=%.3f m_src=%.3f m_pieces=%.3f m_kerf=%.3f m_chips=%.3f m_dust=%.3f E_src=%.1f residual=(%.1f,%.1f,%.1f)"),
		FixtureMass, Ledger.MSrcKg, Ledger.MPiecesKg, Ledger.MKerfKg, Ledger.MChipsKg, Ledger.MDustKg,
		Ledger.ESrcJ, Residual.X, Residual.Y, Residual.Z);
	TestTrue(TEXT("spawned mass + dust = m_src (+/-0.01%)"),
		FMath::Abs(MassSum + Ledger.MDustKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	TestTrue(TEXT("mass centroid conserved (|residual| <= 0.5cm * m_src)"),
		Residual.Size() <= 0.5 * Ledger.MSrcKg);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryPartsBoundedTest,
	"Game.Levels.CompoundGeometry.PartsBounded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryPartsBoundedTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundBounded"));
	const FVector Loc(0.f, 0.f, 400.f);
	AActor* Tree = CompoundTestLocal::SpawnTree(World, Loc);
	if (!TestNotNull(TEXT("tree body"), Tree))
	{
		return false;
	}
	const FVector Base = CompoundTestLocal::TreeBase(Tree);
	const float R = 10.f;
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice through crown"), SliceRouter::TrySlice(Tree, Base + FVector(0.f, 0.f, 480.f),
		FVector(0.f, 0.f, 1.f), R, &Ledger)))
	{
		return false;
	}
	const TArray<AActor*> Sides = CompoundTestLocal::FindCompoundPieces(World.Get());
	const int32 Pieces = CompoundTestLocal::CountPieces(World.Get());
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 bounded sides=%d pieces=%d chips=%d kmax=%d"),
		Sides.Num(), Pieces, Ledger.ChipCount, SliceField::KerfMaxChips(R));
	TestTrue(TEXT("<=2 side actors"), Sides.Num() <= 2);
	TestEqual(TEXT("actors = 2 sides + chips"), Pieces, Sides.Num() + Ledger.ChipCount);
	TestTrue(TEXT("chips <= k_max(R)"), Ledger.ChipCount <= SliceField::KerfMaxChips(R));
	int32 MaxElems = 0;
	for (AActor* S : Sides)
	{
		UProceduralMeshComponent* M = S->FindComponentByClass<UProceduralMeshComponent>();
		MaxElems = FMath::Max(MaxElems, M && M->GetBodySetup() ? M->GetBodySetup()->AggGeom.ConvexElems.Num() : 0);
	}
	TestTrue(TEXT("parts per actor <= 5"), MaxElems <= CompoundGeometry::MaxParts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometrySinglePartUnchangedTest,
	"Game.Levels.CompoundGeometry.SinglePartUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometrySinglePartUnchangedTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("CompoundSingle"));
	const FVector Loc(0.f, 0.f, 200.f);
	MaterialLab::FMaterialLabFixtureDesc Desc;
	Desc.MaterialId = UMaterialLabFixture::FirstStoneId();
	Desc.Shape = MaterialLab::EFixtureShape::Cube;
	Desc.SizeCm = 100.f;
	Desc.Location = Loc;
	AActor* Body = UMaterialLabFixture::SpawnBody(World.Get(), Desc);
	if (!TestNotNull(TEXT("stone body"), Body) || !TestTrue(TEXT("stone id"), !Desc.MaterialId.IsNone()))
	{
		return false;
	}
	Body->SetActorLocation(Loc);
	TestTrue(TEXT("not a compound"), !SliceRouter::IsCompound(Body));
	SliceRouter::RegisterSliceable(Body);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	if (!TestTrue(TEXT("TrySlice single"), SliceRouter::TrySlice(Body, Loc, FVector(0.f, 0.f, 1.f), 1.f, &Ledger)))
	{
		return false;
	}
	TestEqual(TEXT("no compound actors"), CompoundTestLocal::FindCompoundPieces(World.Get()).Num(), 0);
	TestEqual(TEXT("2 halves + chips"), CompoundTestLocal::CountPieces(World.Get()), 2 + Ledger.ChipCount);
	TestTrue(TEXT("m_pieces + m_kerf = m_src (+/-0.01%)"),
		FMath::Abs(Ledger.MPiecesKg + Ledger.MKerfKg - Ledger.MSrcKg) <= 1.e-4 * Ledger.MSrcKg);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryFillFactorMassTest,
	"Game.Levels.CompoundGeometry.FillFactorMass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryFillFactorMassTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
	Field.Entries.Add(E);
	auto MassOf = [&Field](const FCompoundPart& Part, double Fill) {
		SliceField::FMassProps P;
		SliceField::ComputeMassProps(Part.Poly, Field, P);
		return P.MassKg * Fill;
	};
	FCompound C = MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	int32 CrownParts = 0;
	double SolidSum = 0.0, FilledSum = 0.0, CrownSolid = 0.0, CrownFilled = 0.0, SolidFilled = 0.0;
	for (int32 i = 0; i < C.Parts.Num(); ++i)
	{
		SolidSum += MassOf(C.Parts[i], 1.0);
		FilledSum += MassOf(C.Parts[i], C.Parts[i].FillFraction);
		if (C.Parts[i].FillFraction != 1.0)
		{
			++CrownParts;
			CrownSolid += MassOf(C.Parts[i], 1.0);
			CrownFilled += MassOf(C.Parts[i], C.Parts[i].FillFraction);
		}
		else
		{
			SolidFilled += MassOf(C.Parts[i], C.Parts[i].FillFraction);
		}
	}
	for (int32 i = 0; i < C.Parts.Num(); ++i) { C.Fields.Add(Field); }
	const double M = MassKg(C);
	const double TrunkAnalytic = 700.0 * 10.0 * FMath::Square(30.0) * FMath::Sin(2.0 * PI / 20.0) * 600.0 * 1.e-6;
	UE_LOG(LogTemp, Display, TEXT("COMPOUND2 fill solidTree=%.3f filledTree=%.3f crownSolid=%.3f crownFilled=%.3f trunk=%.3f trunkAnalytic=%.3f crownShare=%.3f"),
		SolidSum, FilledSum, CrownSolid, CrownFilled,
		MassOf(C.Parts[0], 1.0), TrunkAnalytic, CrownFilled / FilledSum);
	TestEqual(TEXT("only the crown clusters are sparse (fill 0.03)"), CrownParts, CrownClusters);
	TestTrue(TEXT("solid parts keep fill=1 and their mass"), FMath::IsNearlyEqual(MassOf(C.Parts[0], 1.0), TrunkAnalytic, 1.e-4 * TrunkAnalytic)
		&& FMath::IsNearlyEqual(SolidFilled, SolidSum - CrownSolid, 1.e-9 * SolidSum));
	TestTrue(TEXT("crown mass = rho*V*0.03 (+/-0.01%)"),
		FMath::Abs(CrownFilled - 0.03 * CrownSolid) <= 1.e-4 * CrownSolid);
	TestTrue(TEXT("m_tree = sum(m_part * fill) (+/-0.01%)"), FMath::Abs(M - FilledSum) <= 1.e-4 * FilledSum);
	TestTrue(TEXT("6m tree 1000..2500 kg (rho 700 solid parts, crown fill 0.03)"), M > 1000.0 && M < 2500.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCentroidExactTest,
	"Game.Levels.CompoundGeometry.CentroidExact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCentroidExactTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
	Field.Entries.Add(E);
	FCompound Src = MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	for (int32 i = 0; i < Src.Parts.Num(); ++i) { Src.Fields.Add(Field); }
	const FVector SrcC = MassCentroid(Src);
	const double SrcM = MassKg(Src);
	const FVector Cuts[3] = { FVector(0.f, 0.f, 250.f), FVector(0.f, 0.f, 468.f), FVector(-20.f, 0.f, 300.f) };
	const FVector Normals[3] = { FVector(0.f, 0.f, 1.f), FVector(0.f, 0.f, 1.f), FVector(0.f, 1.f, 1.f) };
	for (int32 k = 0; k < 3; ++k)
	{
		const float Kerf = 2.f;
		FCompound A, B;
		TArray<TArray<FVector>> Caps;
		TArray<int32> CapPart;
		if (!TestTrue(TEXT("clip"), ClipCompoundByPlane(Src, Cuts[k], Normals[k], Kerf, A, B, Caps, CapPart)))
		{
			return false;
		}
		FVector Moment = MassKg(A) * MassCentroid(A) + MassKg(B) * MassCentroid(B);
		double MKerf = 0.0, KerfVol = 0.0, KerfArea = 0.0;
		FVector KerfMoment = FVector::ZeroVector;
		for (int32 c = 0; c < Caps.Num(); ++c)
		{
			SliceGeometry::FConvexPoly Slab;
			SliceField::FMassProps KP;
			if (SliceField::KerfSlab(Caps[c], Normals[k], Kerf, Slab)
				&& SliceField::ComputeMassProps(Slab, Src.Fields[CapPart[c]], KP))
			{
				KP.MassKg *= Src.Parts[CapPart[c]].FillFraction;
				MKerf += KP.MassKg;
				Moment += KP.MassKg * KP.CMass;
				KerfMoment += KP.MassKg * KP.CMass;
				KerfVol += SliceGeometry::Volume(Slab);
				KerfArea += SliceGeometry::ProjectedArea(Slab, Normals[k]);
			}
		}
		const FVector Residual = Moment - SrcM * SrcC;
		// DIAG-D: chip bodies leave the kerf slab (their share of the slab moment leaves with them);
		// dust stays unbodied at the slab centroid. Positions follow the production spawn rule.
		const FVector ChipN = Normals[k].GetSafeNormal();
		const float ChipR = 10.f;
		const float ChipS = SliceGeometry::CellSizeCm(ChipR);
		const double ChipRho = KerfVol > 0.0 ? MKerf / (KerfVol * 1.e-6) : 0.0;
		const SliceField::FKerfSplit KS = SliceField::ComputeKerf(KerfArea, ChipR, ChipS, ChipRho);
		FRandomStream ChipRng(SliceGeometry::MakeSeed(NAME_None, Cuts[k], ChipN, ChipR, 0));
		FVector ChipT, ChipB;
		SliceField::CapBasis(ChipN, ChipT, ChipB);
		FVector ChipMoment = FVector::ZeroVector;
		for (int32 c = 0; c < KS.ChipCount; ++c)
		{
			const FVector Off = ChipT * ChipRng.FRandRange(-20.f, 20.f) + ChipB * ChipRng.FRandRange(-20.f, 20.f)
				+ ChipN * (Kerf * 0.5 + ChipS * 0.5 + c * 0.2);
			ChipMoment += KS.MChipKg * (Cuts[k] + Off);
		}
		const double MChips = KS.ChipCount * KS.MChipKg;
		const FVector KerfC = MKerf > 0.0 ? KerfMoment / MKerf : FVector::ZeroVector;
		const FVector ResidualBodies = Residual - MChips * KerfC + ChipMoment;
		UE_LOG(LogTemp, Display, TEXT("COMPOUND2 chips cut=%d chips=%d m_chip=%.3f m_chips=%.3f m_dust=%.3f m_spoil=%.3f spoilVsKerf=%.3e residualBodiesCm=%.6f dustOffsetCm=%.6f"),
			k, KS.ChipCount, KS.MChipKg, MChips, KS.MDustKg, KS.MSpoilKg, (KS.MSpoilKg - MKerf) / SrcM,
			ResidualBodies.Size() / SrcM, KS.MDustKg * (KerfC - SrcC).Size() / SrcM);
		const double MassErr = (MassKg(A) + MassKg(B) + MKerf - SrcM) / SrcM;
		UE_LOG(LogTemp, Display, TEXT("COMPOUND2 centroid cut=%d m_src=%.3f m_a=%.3f m_b=%.3f m_kerf=%.3f massErr=%.3e residualCm=%.6f"),
			k, SrcM, MassKg(A), MassKg(B), MKerf, MassErr, Residual.Size() / SrcM);
		for (int32 i = 0; i < Src.Parts.Num(); ++i)
		{
			FCompound One, OA, OB;
			One.Parts.Add(Src.Parts[i]);
			One.Fields.Add(Field);
			TArray<TArray<FVector>> OCaps;
			TArray<int32> OIdx;
			ClipCompoundByPlane(One, Cuts[k], Normals[k], Kerf, OA, OB, OCaps, OIdx);
			UE_LOG(LogTemp, Display, TEXT("COMPOUND2 centroid cut=%d part=%d fill=%.2f mSrc=%.3f mA=%.3f mB=%.3f caps=%d"),
				k, i, Src.Parts[i].FillFraction, MassKg(One), MassKg(OA), MassKg(OB), OCaps.Num());
		}
		TestTrue(TEXT("mass closes (+/-0.01%)"), FMath::Abs(MassErr) <= 1.e-4);
		TestTrue(TEXT("|sum m_i C_i + m_kerf C_kerf - m_src C_src| / m_src <= 0.01 cm"),
			Residual.Size() / SrcM <= 0.01);
		TestTrue(TEXT("DIAG-D |sum m_i C_i + m_kerf_dust C_kerf + sum m_chip C_chip - m_src C_src| / m_src <= 0.01 cm"),
			ResidualBodies.Size() / SrcM <= 0.01);
	}
	return true;
}

namespace CompoundDiagLocal
{
SliceGeometry::FConvexPoly DiagCube(double Half, FVector Center)
{
	SliceGeometry::FConvexPoly P;
	static const int32 Tris[36] = {
		0, 3, 2,  0, 2, 1,  4, 5, 6,  4, 6, 7,  0, 1, 5,  0, 5, 4,
		3, 7, 6,  3, 6, 2,  1, 2, 6,  1, 6, 5,  0, 4, 7,  0, 7, 3 };
	static const double S[8][3] = { {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1}, {-1,-1,1}, {1,-1,1}, {1,1,1}, {-1,1,1} };
	for (int32 i = 0; i < 8; ++i)
	{
		P.V.Add(Center + FVector(S[i][0] * Half, S[i][1] * Half, S[i][2] * Half));
	}
	for (int32 i = 0; i < 36; ++i)
	{
		P.I.Add(Tris[i]);
	}
	P.TriSlot.Init(0, 12);
	return P;
}

// Every directed edge exactly once and its reverse exactly once.
bool DiagOrientedClosed(const SliceGeometry::FConvexPoly& Poly, FString& Why)
{
	TMap<uint64, int32> Fwd;
	for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const int32 A = Poly.I[i + k], B = Poly.I[i + (k + 1) % 3];
			if (A == B || !Poly.V.IsValidIndex(A) || !Poly.V.IsValidIndex(B))
			{
				Why = TEXT("degenerate index");
				return false;
			}
			++Fwd.FindOrAdd((static_cast<uint64>(A) << 32) | static_cast<uint32>(B), 0);
		}
	}
	for (const auto& Pair : Fwd)
	{
		if (Pair.Value != 1)
		{
			Why = FString::Printf(TEXT("directed edge x%d"), Pair.Value);
			return false;
		}
		const uint64 Rev = (Pair.Key << 32) | (Pair.Key >> 32);
		const int32* R = Fwd.Find(Rev);
		if (!R || *R != 1)
		{
			Why = TEXT("reverse edge missing");
			return false;
		}
	}
	return true;
}

// Every vertex behind every non-degenerate triangle plane (winding = outward).
bool DiagConvex(const SliceGeometry::FConvexPoly& Poly, double Tol, int32& OutDegenerate, double& OutMaxViolation)
{
	OutDegenerate = 0;
	OutMaxViolation = 0.0;
	for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
	{
		const FVector V0 = Poly.V[Poly.I[i]], V1 = Poly.V[Poly.I[i + 1]], V2 = Poly.V[Poly.I[i + 2]];
		const FVector Cr = FVector::CrossProduct(V1 - V0, V2 - V0);
		const double Area = Cr.Size() * 0.5;
		if (Area < 1.e-6)
		{
			++OutDegenerate;
			continue;
		}
		const FVector N = Cr / (2.0 * Area);
		for (const FVector& V : Poly.V)
		{
			OutMaxViolation = FMath::Max(OutMaxViolation, FVector::DotProduct(N, V - V0));
		}
	}
	return OutMaxViolation <= Tol;
}
}

// DIAG-A: plain cube, oblique normals; plane centred on the cube and off-axis (plane point outside the cap polygon).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryDiagClipByPlaneCubeTest,
	"Game.Levels.CompoundGeometry.DiagClipByPlaneCube",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryDiagClipByPlaneCubeTest::RunTest(const FString& Parameters)
{
	using namespace SliceGeometry;
	const FConvexPoly Cube = CompoundDiagLocal::DiagCube(50.0, FVector::ZeroVector);
	const double VSrc = Volume(Cube);
	const FVector Ns[3] = { FVector(0.0, 1.0, 1.0).GetSafeNormal(), FVector(1.0, 1.0, 1.0).GetSafeNormal(),
		FVector(0.3, 0.5, 0.81).GetSafeNormal() };
	const double Kerfs[2] = { 0.678, 2.0 };
	int32 Red = 0;
	for (int32 n = 0; n < 3; ++n)
	{
		for (int32 k = 0; k < 2; ++k)
		{
			for (int32 o = 0; o < 2; ++o)
			{
				const FVector P = o == 0 ? FVector::ZeroVector : Ns[n] * 60.0;
				FConvexPoly A, B, Slab;
				TArray<FVector> Cap;
				FString WhyA = TEXT("clip false"), WhyB;
				double VA = -1.0, VB = -1.0, VK = -1.0, SumErr = -1.0, VPrism = 0.0;
				// VPrism (A_cut*kappa) is logged only: it is a model, not a bound for off-axis planes.
				bool bOK = ClipByPlane(Cube, P, Ns[n], Kerfs[k], A, B, Cap);
				bool bClosedA = false, bClosedB = false;
				if (bOK)
				{
					VA = Volume(A);
					VB = Volume(B);
					bClosedA = CompoundDiagLocal::DiagOrientedClosed(A, WhyA);
					bClosedB = CompoundDiagLocal::DiagOrientedClosed(B, WhyB);
					// V_kerf is the exact remainder (canon). The prism A_cut*kappa (logged as a model)
					// differs from it by O(kappa^2): cube 100, n=(0,1,1), kappa=2 -> +200.1 cm3 (+0.7%).
					VK = VSrc - VA - VB;
					VPrism = 0.0;
					if (SliceField::KerfSlab(Cap, Ns[n], Kerfs[k], Slab))
					{
						VPrism = Volume(Slab);
					}
					SumErr = (VA + VB + VK - VSrc) / VSrc;
				}
				const bool bRed = !bOK || VA > VSrc * (1.0 + 1.e-9) || VB > VSrc * (1.0 + 1.e-9)
					|| FMath::Abs(SumErr) > 1.e-6 || !bClosedA || !bClosedB || VK < 0.0;
				Red += bRed ? 1 : 0;
				const FString Tag = FString::Printf(TEXT("n=%d kerf=%.3f off=%d"), n, Kerfs[k], o);
				UE_LOG(LogTemp, Display, TEXT("DIAG-A %s %s V_src=%.4f V_A=%.4f V_B=%.4f V_kerf=%.4f prism=%.4f sumErr=%.3e closedA=%d(%s) closedB=%d(%s) cap=%d"),
					*Tag, bRed ? TEXT("RED") : TEXT("ok"), VSrc, VA, VB, VK, VPrism, SumErr, bClosedA, *WhyA, bClosedB, *WhyB, Cap.Num());
				TestTrue(FString::Printf(TEXT("DIAG-A %s: clip true"), *Tag), bOK);
				TestTrue(FString::Printf(TEXT("DIAG-A %s: V_A <= V_src"), *Tag), VA <= VSrc * (1.0 + 1.e-9));
				TestTrue(FString::Printf(TEXT("DIAG-A %s: V_B <= V_src"), *Tag), VB <= VSrc * (1.0 + 1.e-9));
				TestTrue(FString::Printf(TEXT("DIAG-A %s: V_A+V_B+V_kerf = V_src +/-0.0001%% (exact remainder)"), *Tag), FMath::Abs(SumErr) <= 1.e-6);
				TestTrue(FString::Printf(TEXT("DIAG-A %s: A oriented-closed %s"), *Tag, *WhyA), bClosedA);
				TestTrue(FString::Printf(TEXT("DIAG-A %s: B oriented-closed %s"), *Tag, *WhyB), bClosedB);
			}
		}
	}
	TestEqual(TEXT("DIAG-A red cases"), Red, 0);
	return true;
}

// DIAG-B: validity of every generated part (convexity, oriented closure, volume sign, degenerate triangles).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryDiagPartValidityTest,
	"Game.Levels.CompoundGeometry.DiagPartValidity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryDiagPartValidityTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	struct FEntry { const TCHAR* Name; SliceGeometry::FConvexPoly Poly; };
	TArray<FEntry> Parts;
	const FVector Up(0.0, 0.0, 1.0);
	const FVector BranchDir = FVector(96.0, 24.0, 126.0);
	Parts.Add({ TEXT("frustum trunk 16"), MakeFrustum(FVector::ZeroVector, Up, 30.f, 30.f, 600.f, 16) });
	Parts.Add({ TEXT("frustum branch 8"), MakeFrustum(FVector(0.0, 0.0, 270.0), BranchDir, 12.f, 6.f, BranchDir.Size(), 8) });
	Parts.Add({ TEXT("frustum cone"), MakeFrustum(FVector::ZeroVector, Up, 30.f, 0.1f, 100.f, 16) });
	Parts.Add({ TEXT("frustum horizontal"), MakeFrustum(FVector::ZeroVector, FVector(1.0, 0.2, 0.0), 10.f, 5.f, 200.f, 16) });
	Parts.Add({ TEXT("ellipsoid 10x2"), MakeEllipsoid(FVector(0.0, 0.0, 468.0), FVector(168.0, 168.0, 120.0), 10, 2) });
	Parts.Add({ TEXT("ellipsoid 12x4"), MakeEllipsoid(FVector::ZeroVector, FVector(50.0, 50.0, 50.0), 12, 4) });
	const FCompound Tree = MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	for (int32 i = 0; i < Tree.Parts.Num(); ++i)
	{
		Parts.Add({ *FString::Printf(TEXT("tree part %d"), i), Tree.Parts[i].Poly });
	}
	int32 Red = 0;
	for (const FEntry& E : Parts)
	{
		int32 Degen = 0;
		double Viol = 0.0;
		const bool bConvex = CompoundDiagLocal::DiagConvex(E.Poly, 1.e-3, Degen, Viol);
		FString Why;
		const bool bClosed = CompoundDiagLocal::DiagOrientedClosed(E.Poly, Why);
		const double V = SliceGeometry::Volume(E.Poly);
		const bool bRed = !bConvex || !bClosed || V <= 0.0 || Degen > 0;
		Red += bRed ? 1 : 0;
		UE_LOG(LogTemp, Display, TEXT("DIAG-B %s %s V=%.3f convexViol=%.3e degen=%d closed=%d(%s) verts=%d tris=%d"),
			E.Name, bRed ? TEXT("RED") : TEXT("ok"), V, Viol, Degen, bClosed, *Why, E.Poly.V.Num(), E.Poly.I.Num() / 3);
		TestTrue(FString::Printf(TEXT("DIAG-B %s convex"), E.Name), bConvex);
		TestTrue(FString::Printf(TEXT("DIAG-B %s no degenerate triangles"), E.Name), Degen == 0);
		TestTrue(FString::Printf(TEXT("DIAG-B %s oriented-closed %s"), E.Name, *Why), bClosed);
		TestTrue(FString::Printf(TEXT("DIAG-B %s volume > 0"), E.Name), V > 0.0);
	}
	TestEqual(TEXT("DIAG-B red parts"), Red, 0);
	return true;
}

// DIAG-C: per-part mass bookkeeping of ClipCompoundByPlane on oblique cuts (log only, logic untouched).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryDiagPerPartClipLogTest,
	"Game.Levels.CompoundGeometry.DiagPerPartClipLog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryDiagPerPartClipLogTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
	Field.Entries.Add(E);
	FCompound Src = MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	for (int32 i = 0; i < Src.Parts.Num(); ++i) { Src.Fields.Add(Field); }
	const float R = 10.f;
	const float Kerf = static_cast<float>(SliceField::KerfWidthCm(R));
	const float s = SliceGeometry::CellSizeCm(R);
	const FVector Cuts[3] = { FVector(-20.f, 0.f, 300.f), FVector(0.f, 0.f, 400.f), FVector(20.f, 0.f, 330.f) };
	const FVector Normals[3] = { FVector(0.f, 1.f, 1.f).GetSafeNormal(), FVector(1.f, 0.3f, 0.5f).GetSafeNormal(),
		FVector(0.f, 1.f, -0.6f).GetSafeNormal() };
	const double SrcM = MassKg(Src);
	for (int32 k = 0; k < 3; ++k)
	{
		FCompound A, B;
		TArray<TArray<FVector>> Caps;
		TArray<int32> CapPart;
		ClipCompoundByPlane(Src, Cuts[k], Normals[k], Kerf, A, B, Caps, CapPart);
		double MKerf = 0.0, VSum = 0.0, ASum = 0.0;
		for (int32 c = 0; c < Caps.Num(); ++c)
		{
			SliceGeometry::FConvexPoly Slab;
			SliceField::FMassProps KP;
			if (SliceField::KerfSlab(Caps[c], Normals[k], Kerf, Slab)
				&& SliceField::ComputeMassProps(Slab, Src.Fields[CapPart[c]], KP))
			{
				KP.MassKg *= Src.Parts[CapPart[c]].FillFraction;
				MKerf += KP.MassKg;
				VSum += SliceGeometry::Volume(Slab);
				ASum += SliceGeometry::ProjectedArea(Slab, Normals[k]);
			}
		}
		const double KerfRho = VSum > 0.0 ? MKerf / (VSum * 1.e-6) : 0.0;
		const SliceField::FKerfSplit KS = SliceField::ComputeKerf(ASum, R, s, KerfRho);
		const double MPieces = MassKg(A) + MassKg(B);
		UE_LOG(LogTemp, Display, TEXT("DIAG-C cut=%d P=(%.0f,%.0f,%.0f) N=(%.3f,%.3f,%.3f) kerf=%.3f s=%.2f partsA=%d partsB=%d caps=%d m_src=%.3f m_pieces=%.3f m_kerf=%.3f m_chips=%.3f m_dust=%.3f piecesDelta=%.3f"),
			k, Cuts[k].X, Cuts[k].Y, Cuts[k].Z, Normals[k].X, Normals[k].Y, Normals[k].Z, Kerf, s,
			A.Parts.Num(), B.Parts.Num(), Caps.Num(), SrcM, MPieces, MKerf, KS.ChipCount * KS.MChipKg, KS.MDustKg, MPieces - SrcM);
		for (int32 i = 0; i < Src.Parts.Num(); ++i)
		{
			FCompound One, OA, OB;
			One.Parts.Add(Src.Parts[i]);
			One.Fields.Add(Field);
			TArray<TArray<FVector>> OCaps;
			TArray<int32> OIdx;
			double MinD = TNumericLimits<double>::Max(), MaxD = TNumericLimits<double>::Lowest();
			for (const FVector& Vx : Src.Parts[i].Poly.V)
			{
				const double D = FVector::DotProduct(Normals[k], Vx - Cuts[k]);
				MinD = FMath::Min(MinD, D);
				MaxD = FMath::Max(MaxD, D);
			}
			ClipCompoundByPlane(One, Cuts[k], Normals[k], Kerf, OA, OB, OCaps, OIdx);
			const double MSrc = MassKg(One);
			double MK = 0.0;
			for (int32 c = 0; c < OCaps.Num(); ++c)
			{
				SliceGeometry::FConvexPoly Slab;
				SliceField::FMassProps KP;
				if (SliceField::KerfSlab(OCaps[c], Normals[k], Kerf, Slab)
					&& SliceField::ComputeMassProps(Slab, Field, KP))
				{
					MK += KP.MassKg * Src.Parts[i].FillFraction;
				}
			}
			const double MA = MassKg(OA), MB = MassKg(OB);
			const TCHAR* Fate = OCaps.Num() > 0 ? TEXT("clipped") : (OA.Parts.Num() == 0 ? TEXT("whole->B") : TEXT("whole->A"));
			const double Delta = MA + MB + MK - MSrc;
			UE_LOG(LogTemp, Display, TEXT("DIAG-C cut=%d part=%d fill=%.2f d=[%.1f,%.1f] %s mA=%.3f mB=%.3f mKerf=%.3f mSrc=%.3f delta=%+.3f (%+.1f%%) %s"),
				k, i, Src.Parts[i].FillFraction, MinD, MaxD, Fate, MA, MB, MK, MSrc, Delta, MSrc > 0.0 ? 100.0 * Delta / MSrc : 0.0,
				FMath::Abs(Delta) > 1.e-6 * FMath::Max(1.0, MSrc) ? TEXT("<-- LOSES/INFLATES") : TEXT("ok"));
		}
	}
	return true;
}
#endif

namespace CompoundStyleLocal
{
	CompoundGeometry::FCompound StyledTree(SliceField::FMaterialField& OutField)
	{
		SliceGeometry::FCompositionEntry E;
		E.CatalogId = FName(TEXT("Wood")); E.Fraction = 1.f; E.Rho = 700.f; E.Cp = 1000.f;
		OutField.Entries.Add(E);
		CompoundGeometry::FCompound C = CompoundGeometry::MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
		for (int32 i = 0; i < C.Parts.Num(); ++i) { C.Fields.Add(OutField); }
		return C;
	}
}

// TREE-STYLE-GEO: the whole tree fits the vertex budget and no part is a bounds-box candidate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryVertexBudgetTest,
	"Game.Levels.CompoundGeometry.VertexBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryVertexBudgetTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	const FCompound C = CompoundStyleLocal::StyledTree(Field);
	int32 Total = 0, MaxPerPart = 0;
	for (const FCompoundPart& Part : C.Parts)
	{
		Total += Part.Poly.V.Num();
		MaxPerPart = FMath::Max(MaxPerPart, Part.Poly.V.Num());
		UE_LOG(LogTemp, Display, TEXT("TREESTYLE part verts=%d tris=%d fill=%.2f"), Part.Poly.V.Num(), Part.Poly.I.Num() / 3, Part.FillFraction);
	}
	UE_LOG(LogTemp, Display, TEXT("TREESTYLE vertexBudget vertsTotal=%d maxPerPart=%d parts=%d"), Total, MaxPerPart, C.Parts.Num());
	TestTrue(TEXT("tree bounded"), IsBounded(C));
	TestTrue(TEXT("400..900 vertices"), Total >= 400 && Total <= 900);
	TestTrue(TEXT("every part <= 64 vertices"), MaxPerPart <= MaxVerticesPerPart);
	TestTrue(TEXT("parts <= MaxParts"), C.Parts.Num() <= MaxParts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryCrownIsClusteredTest,
	"Game.Levels.CompoundGeometry.CrownIsClustered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryCrownIsClusteredTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	const FCompound C = CompoundStyleLocal::StyledTree(Field);
	int32 CrownParts = 0, OtherFill = 0, MaxVerts = 0, Red = 0;
	FBox CrownBox(ForceInit);
	for (const FCompoundPart& Part : C.Parts)
	{
		if (Part.FillFraction >= 1.0) { continue; }
		++CrownParts;
		MaxVerts = FMath::Max(MaxVerts, Part.Poly.V.Num());
		if (Part.FillFraction != CrownFillFraction) { ++OtherFill; }
		for (const FVector& V : Part.Poly.V) { CrownBox += V; }
		int32 Degen = 0;
		double Viol = 0.0;
		FString Why;
		const bool bOk = CompoundDiagLocal::DiagConvex(Part.Poly, 1.e-3, Degen, Viol)
			&& CompoundDiagLocal::DiagOrientedClosed(Part.Poly, Why) && Degen == 0 && SliceGeometry::Volume(Part.Poly) > 0.0;
		Red += bOk ? 0 : 1;
		UE_LOG(LogTemp, Display, TEXT("TREESTYLE cluster verts=%d V=%.0f convexViol=%.2e closed=%s"), Part.Poly.V.Num(), SliceGeometry::Volume(Part.Poly), Viol, *Why);
	}
	UE_LOG(LogTemp, Display, TEXT("TREESTYLE crown clusters=%d maxVerts=%d red=%d box=(%.0f,%.0f,%.0f)-(%.0f,%.0f,%.0f)"), CrownParts, MaxVerts, Red,
		CrownBox.Min.X, CrownBox.Min.Y, CrownBox.Min.Z, CrownBox.Max.X, CrownBox.Max.Y, CrownBox.Max.Z);
	TestEqual(TEXT("crown = 6 convex clusters"), CrownParts, CrownClusters);
	TestTrue(TEXT("every cluster convex, oriented-closed, positive volume"), Red == 0);
	TestTrue(TEXT("every cluster <= 64 vertices"), MaxVerts <= MaxVerticesPerPart);
	TestEqual(TEXT("only the crown clusters are sparse"), OtherFill, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompoundGeometryMassShiftReportTest,
	"Game.Levels.CompoundGeometry.MassShiftReport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCompoundGeometryMassShiftReportTest::RunTest(const FString& Parameters)
{
	using namespace CompoundGeometry;
	SliceField::FMaterialField Field;
	const FCompound C = CompoundStyleLocal::StyledTree(Field);
	double WoodKg = 0.0, CrownKg = 0.0, SumKg = 0.0;
	for (const FCompoundPart& Part : C.Parts)
	{
		SliceField::FMassProps P;
		SliceField::ComputeMassProps(Part.Poly, Field, P);
		P.MassKg *= Part.FillFraction;
		SumKg += P.MassKg;
		if (Part.FillFraction < 1.0) { CrownKg += P.MassKg; } else { WoodKg += P.MassKg; }
	}
	// Former crown: one ellipsoid (0.28H, 0.28H, 0.20H) centred at 0.78H.
	SliceField::FMassProps OldCrown;
	SliceField::ComputeMassProps(MakeEllipsoid(FVector(0.f, 0.f, 468.f), FVector(168.f, 168.f, 120.f)), Field, OldCrown);
	const double OldCrownKg = OldCrown.MassKg * CrownFillFraction;
	const double M = MassKg(C);
	UE_LOG(LogTemp, Display, TEXT("TREESTYLE massShift m_srcBefore=%.3f m_srcAfter=%.3f wood=%.3f crownBefore=%.3f crownAfter=%.3f sumParts=%.3f"),
		WoodKg + OldCrownKg, M, WoodKg, OldCrownKg, CrownKg, SumKg);
	TestTrue(TEXT("ledger: sum(m_part) = m_src (+/-0.01%)"), FMath::Abs(M - SumKg) <= 1.e-4 * SumKg);
	UE_LOG(LogTemp, Display, TEXT("TREESTYLE massShiftExpected ~100 -> ~82 kg; measured direction %s (%.3f -> %.3f; overlapping clusters double-count leaf mass in their intersections)"),
		CrownKg < OldCrownKg ? TEXT("down") : TEXT("UP (contradicts the block expectation)"), OldCrownKg, CrownKg);
	return true;
}
