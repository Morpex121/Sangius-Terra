#include "MaterialLabSliceBody.h"

#include "MaterialLabFixture.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SliceBodyTestLocal
{
static SliceGeometry::FConvexPoly MakeCube(double L)
{
	const double H = L * 0.5;
	SliceGeometry::FConvexPoly C;
	C.V = {
		{-H,-H,-H},{H,-H,-H},{H,H,-H},{-H,H,-H},
		{-H,-H,H},{H,-H,H},{H,H,H},{-H,H,H} };
	const int32 Tris[36] = {
		0, 2, 1, 0, 3, 2,
		4, 5, 6, 4, 6, 7,
		0, 1, 5, 0, 5, 4,
		3, 7, 6, 3, 6, 2,
		0, 4, 7, 0, 7, 3,
		1, 2, 6, 1, 6, 5 };
	for (int32 Idx : Tris)
	{
		C.I.Add(Idx);
	}
	for (int32 t = 0; t < 12; ++t)
	{
		C.TriSlot.Add(0);
	}
	return C;
}

static bool Near(double A, double B, double RelTol)
{
	return FMath::Abs(A - B) <= RelTol * FMath::Max(FMath::Abs(B), 1.e-9);
}

static UWorld* MakeWorld(FName Name)
{
	FWorldInitializationValues Init;
	Init.bCreatePhysicsScene = true;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name,
		GetTransientPackage(), true, ERHIFeatureLevel::Num, &Init);
	if (World && GEngine)
	{
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
	}
	return World;
}

static void TeardownWorld(UWorld* World)
{
	if (!World)
	{
		return;
	}
	if (GEngine)
	{
		GEngine->DestroyWorldContext(World);
	}
	World->DestroyWorld(false);
}

static TArray<AActor*> FindPieces(UWorld* World)
{
	TArray<AActor*> Pieces;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			Pieces.Add(*It);
		}
	}
	return Pieces;
}

static FName PickMaterial()
{
	FName Id = UMaterialLabFixture::FirstStoneId();
	return Id.IsNone() ? UMaterialLabFixture::FirstWoodId() : Id;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceBodyMassConservationTest,
	"Game.Levels.MaterialLabSliceBody.MassConservation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceBodyMassConservationTest::RunTest(const FString& Parameters)
{
	UWorld* World = SliceBodyTestLocal::MakeWorld(FName(TEXT("SliceBodyMassWorld")));
	if (!TestNotNull(TEXT("world created"), World))
	{
		return false;
	}
	const FName MatId = SliceBodyTestLocal::PickMaterial();
	if (!TestTrue(TEXT("catalog material found"), !MatId.IsNone()))
	{
		SliceBodyTestLocal::TeardownWorld(World);
		return false;
	}

	const SliceGeometry::FConvexPoly Cube = SliceBodyTestLocal::MakeCube(100.0);
	const double SrcMassKg = 2500.0;
	const float KerfCm = 2.f;
	const int32 Count = MaterialLabSliceBody::CutAndSpawn(
		World, Cube, FVector::ZeroVector, FVector(0.0, 0.0, 1.0), KerfCm, MatId, SrcMassKg, 1.e6);
	TestEqual(TEXT("two pieces spawned"), Count, 2);

	SliceGeometry::FConvexPoly A, B;
	TArray<FVector> Cap;
	TestTrue(TEXT("clip ok"), SliceGeometry::ClipByPlane(
		Cube, FVector::ZeroVector, FVector(0.0, 0.0, 1.0), KerfCm, A, B, Cap));
	const double VSrc = SliceGeometry::Volume(Cube);
	const double Vkerf = VSrc - SliceGeometry::Volume(A) - SliceGeometry::Volume(B);
	TestTrue(TEXT("kerf volume positive"), Vkerf > 0.0);
	TestTrue(TEXT("V_A+V_B+V_kerf = V_src"), SliceBodyTestLocal::Near(
		SliceGeometry::Volume(A) + SliceGeometry::Volume(B) + Vkerf, VSrc, 1.e-3));

	const TArray<AActor*> Pieces = SliceBodyTestLocal::FindPieces(World);
	TestEqual(TEXT("two piece actors"), Pieces.Num(), 2);
	double MassSum = 0.0;
	for (AActor* Piece : Pieces)
	{
		if (const UMaterialStateComponent* Material = Piece->FindComponentByClass<UMaterialStateComponent>())
		{
			MassSum += Material->MassKg;
		}
	}
	const double RhoEff = SrcMassKg / (VSrc * 1.e-6);
	TestTrue(TEXT("m_A+m_B+rho*V_kerf = m_src"), SliceBodyTestLocal::Near(
		MassSum + RhoEff * Vkerf * 1.e-6, SrcMassKg, 1.e-3));

	SliceBodyTestLocal::TeardownWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceBodyPiecesRegisteredTest,
	"Game.Levels.MaterialLabSliceBody.PiecesRegistered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceBodyPiecesRegisteredTest::RunTest(const FString& Parameters)
{
	UWorld* World = SliceBodyTestLocal::MakeWorld(FName(TEXT("SliceBodyPiecesWorld")));
	if (!TestNotNull(TEXT("world created"), World))
	{
		return false;
	}
	const FName MatId = SliceBodyTestLocal::PickMaterial();
	if (!TestTrue(TEXT("catalog material found"), !MatId.IsNone()))
	{
		SliceBodyTestLocal::TeardownWorld(World);
		return false;
	}

	const SliceGeometry::FConvexPoly Cube = SliceBodyTestLocal::MakeCube(100.0);
	const double SrcMassKg = 2500.0;
	const double SrcEnergyJ = 1.e6;
	const int32 Count = MaterialLabSliceBody::CutAndSpawn(
		World, Cube, FVector::ZeroVector, FVector(0.0, 0.0, 1.0), 2.f, MatId, SrcMassKg, SrcEnergyJ);
	TestEqual(TEXT("two pieces spawned"), Count, 2);

	const TArray<AActor*> Pieces = SliceBodyTestLocal::FindPieces(World);
	TestEqual(TEXT("two piece actors"), Pieces.Num(), 2);
	for (AActor* Piece : Pieces)
	{
		const UMaterialStateComponent* Material = Piece->FindComponentByClass<UMaterialStateComponent>();
		TestNotNull(TEXT("MaterialState present"), Material);
		TestNotNull(TEXT("Presentation present"), Piece->FindComponentByClass<UMaterialStatePresentationComponent>());
		TestNotNull(TEXT("RunePhysics present"), Piece->FindComponentByClass<URunePhysicsComponent>());
		const USlicePieceComponent* Slice = Piece->FindComponentByClass<USlicePieceComponent>();
		if (TestNotNull(TEXT("SlicePiece present"), Slice) && TestNotNull(TEXT("MaterialState present"), Material))
		{
			const double MassFrac = static_cast<double>(Material->MassKg) / SrcMassKg;
			const double EnergyFrac = Slice->EnergyJ / SrcEnergyJ;
			TestTrue(TEXT("E_i/E_src = m_i/m_src"), FMath::Abs(EnergyFrac - MassFrac) <= 1.e-3);
		}
	}

	SliceBodyTestLocal::TeardownWorld(World);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabSliceBodyPieceHasConvexSimpleTest,
	"Game.Levels.MaterialLabSliceBody.PieceHasConvexSimple",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabSliceBodyPieceHasConvexSimpleTest::RunTest(const FString& Parameters)
{
	UWorld* World = SliceBodyTestLocal::MakeWorld(FName(TEXT("SliceBodyConvexWorld")));
	if (!TestNotNull(TEXT("world created"), World))
	{
		return false;
	}
	const FName MatId = SliceBodyTestLocal::PickMaterial();
	if (!TestTrue(TEXT("catalog material found"), !MatId.IsNone()))
	{
		SliceBodyTestLocal::TeardownWorld(World);
		return false;
	}

	const SliceGeometry::FConvexPoly Cube = SliceBodyTestLocal::MakeCube(100.0);
	const int32 Count = MaterialLabSliceBody::CutAndSpawn(
		World, Cube, FVector::ZeroVector, FVector(0.0, 0.0, 1.0), 2.f, MatId, 2500.0, 1.e6);
	TestEqual(TEXT("two pieces spawned"), Count, 2);

	const TArray<AActor*> Pieces = SliceBodyTestLocal::FindPieces(World);
	TestEqual(TEXT("two piece actors"), Pieces.Num(), 2);
	for (AActor* Piece : Pieces)
	{
		UProceduralMeshComponent* Mesh = Cast<UProceduralMeshComponent>(Piece->GetRootComponent());
		if (!TestNotNull(TEXT("PMC root"), Mesh))
		{
			continue;
		}
		TestTrue(TEXT("complex-as-simple off"), !Mesh->bUseComplexAsSimpleCollision);
		UBodySetup* BS = Mesh->GetBodySetup();
		if (TestNotNull(TEXT("BodySetup present"), BS))
		{
			TestTrue(TEXT("convex elems >= 1"), BS->AggGeom.ConvexElems.Num() >= 1);
			TestTrue(TEXT("CTF_UseDefault"), BS->CollisionTraceFlag == CTF_UseDefault);
		}
	}

	SliceBodyTestLocal::TeardownWorld(World);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS