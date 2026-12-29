#include "MaterialLabFixture.h"
#include "MaterialLabSliceBody.h"

#include "Misc/AutomationTest.h"

#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "Runes/CompoundGeometry.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/SliceRouter.h"

// TREE-REBUILD: the lab tree is ONE procedural compound. The same 13 parts are its
// collision hulls and its render sections; there is no authored tree mesh, no engine
// Cylinder carrier, no NoCollision visual child and no hidden crown proxy sphere.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialLabTreeIsProceduralOnlyTest,
	"Game.Levels.MaterialLabTreeIsProceduralOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialLabTreeIsProceduralOnlyTest::RunTest(const FString& Parameters)
{
	CreatureFightFixture::FWorld World(TEXT("MatLabProceduralTree"));
	const FVector Bottom(0.f, 0.f, 0.f);
	AActor* Tree = MaterialLabSliceBody::SpawnProceduralTree(World.Get(), Bottom, 600.f,
		UMaterialLabFixture::FirstWoodId(), FName(TEXT("Tree_1")));
	if (!TestNotNull(TEXT("procedural tree spawned"), Tree))
	{
		return false;
	}

	// Zero static-mesh components rules out all four forbidden layers at once:
	// SM_HP_Tree / SM_Tree_Fracture visual, Cylinder carrier, Sphere crown proxies.
	TInlineComponentArray<UStaticMeshComponent*> Statics(Tree);
	TestEqual(TEXT("no static mesh component: no authored mesh, no carrier, no proxy"),
		Statics.Num(), 0);

	UProceduralMeshComponent* Mesh = Tree->FindComponentByClass<UProceduralMeshComponent>();
	if (!TestNotNull(TEXT("procedural mesh present"), Mesh))
	{
		return false;
	}
	TestTrue(TEXT("procedural mesh is the root"), Tree->GetRootComponent() == Mesh);

	const CompoundGeometry::FCompound Ref = CompoundGeometry::MakeTreeCompound(
		FVector::ZeroVector, 600.f, NAME_None, NAME_None);
	TestEqual(TEXT("render sections == compound parts"), Mesh->GetNumSections(), Ref.Parts.Num());
	UBodySetup* Setup = Mesh->GetBodySetup();
	const int32 Elems = Setup ? Setup->AggGeom.ConvexElems.Num() : 0;
	TestEqual(TEXT("collision convex elems == compound parts"), Elems, Ref.Parts.Num());

	int32 Verts = 0, MaxPartVerts = 0;
	for (const CompoundGeometry::FCompoundPart& Part : Ref.Parts)
	{
		Verts += Part.Poly.V.Num();
		MaxPartVerts = FMath::Max(MaxPartVerts, Part.Poly.V.Num());
	}
	TestEqual(TEXT("tree vertex budget"), Verts, 484);
	TestTrue(TEXT("every part <= 64 verts"), MaxPartVerts <= 64);
	if (Setup)
	{
		for (const FKConvexElem& Elem : Setup->AggGeom.ConvexElems)
		{
			TestTrue(TEXT("hull is the real part, not an 8-vertex bounds box"),
				Elem.VertexData.Num() > 8);
		}
	}

	FVector Origin = FVector::ZeroVector, Extent = FVector::ZeroVector;
	Tree->GetActorBounds(false, Origin, Extent);
	UE_LOG(LogTemp, Display, TEXT("TREEPROC parts=%d sections=%d elems=%d verts=%d maxPart=%d h=%.2f bottom=%.2f"),
		Ref.Parts.Num(), Mesh->GetNumSections(), Elems, Verts, MaxPartVerts,
		2.f * Extent.Z, Origin.Z - Extent.Z);
	TestTrue(TEXT("tree height 600cm"), FMath::IsNearlyEqual(2.f * Extent.Z, 600.f, 5.f));
	TestTrue(TEXT("trunk bottom on the anchor"), FMath::IsNearlyEqual(Origin.Z - Extent.Z, Bottom.Z, 1.f));

	TestTrue(TEXT("tree visible"), !Tree->IsHidden() && !Mesh->bHiddenInGame);
	TestTrue(TEXT("collision QueryAndPhysics"),
		Mesh->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics);
	TestTrue(TEXT("tree simulates physics"), Mesh->IsSimulatingPhysics());
	TestNotNull(TEXT("MaterialState wired"), Tree->FindComponentByClass<UMaterialStateComponent>());
	TestNotNull(TEXT("Presentation wired"), Tree->FindComponentByClass<UMaterialStatePresentationComponent>());
	TestNotNull(TEXT("RunePhysics wired"), Tree->FindComponentByClass<URunePhysicsComponent>());
	TestTrue(TEXT("registered as a compound cut source"), SliceRouter::IsCompound(Tree));
	TestTrue(TEXT("tree is a source, not a cut piece"),
		!Tree->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))));
	return true;
}