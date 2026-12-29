#include "MaterialLabSliceBody.h"
#include "Levels/SliceContinuation.h"
#include "Levels/SliceCanopy.h"
#include "Levels/TreeCanopyOverlay.h"

#include "ProceduralMeshComponent.h"
#include "MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Data/MaterialVisualResolver.h"
#include "Runes/RunePhysicsComponent.h"
#include "EngineUtils.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "Runes/SliceRouter.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "World/SimLoadShard.h"

// SHARD-HOOK (ADDENDUM D): below-threshold kerf chips go to the dust ledger and
// the VFX counter instead of spawning actors. ChipPlacementMode 1 stays the
// emergency all-dust switch. Thresholds are the SimLoadShard defaults.
namespace MaterialLabSliceBody
{
static bool GShardHookUseThresholds = true;
static FSimLoadShardThresholds GShardHookThresholds;
static int32 GShardHookVfxEmitted = 0;

static void LimitPhysicalChips(SliceField::FKerfSplit& Split, float CellCm, int32 Limit)
{
	if (Limit == MAX_int32) return;
	const int32 Keep = (CellCm >= 3.f && Split.MChipKg >= .05)
		? FMath::Clamp(Limit, 0, Split.ChipCount) : 0;
	GShardHookVfxEmitted += Split.ChipCount - Keep;
	Split.ChipCount = Keep;
}

GAME_API bool& UseShardThresholds() { return GShardHookUseThresholds; }
GAME_API FSimLoadShardThresholds& ShardThresholds() { return GShardHookThresholds; }
GAME_API int32 GetShardHookVfxEmitted() { return GShardHookVfxEmitted; }

// One chip -> one classifier call. Kerf chips leave the cut as free debris, so
// bResting stays false and the class can only be Body or Vfx.
GAME_API bool ShardHookChipIsBody(double ChipMassKg, float SizeCm)
{
	if (!GShardHookUseThresholds)
	{
		return true;
	}
	FSimLoadShard Shard;
	Shard.MassKg = ChipMassKg;
	Shard.SizeCm = SizeCm;
	Shard.bResting = false;
	return SimLoadShard::ClassifyShard(Shard, GShardHookThresholds) == ESimLoadShardClass::Body;
}
}

namespace SliceBodyLocal
{
static TArray<FVector> VertexNormals(const SliceGeometry::FConvexPoly& Poly)
{
	TArray<FVector> Normals;
	Normals.Init(FVector::ZeroVector, Poly.V.Num());
	for (int32 t = 0; t + 2 < Poly.I.Num(); t += 3)
	{
		const int32 i0 = Poly.I[t], i1 = Poly.I[t + 1], i2 = Poly.I[t + 2];
		const FVector Face = FVector::CrossProduct(Poly.V[i1] - Poly.V[i0], Poly.V[i2] - Poly.V[i0]);
		Normals[i0] += Face;
		Normals[i1] += Face;
		Normals[i2] += Face;
	}
	for (FVector& N : Normals)
	{
		N = N.GetSafeNormal();
	}
	return Normals;
}

static SliceGeometry::FConvexPoly MakeCube(double L, FVector Center)
{
	const double H = L * 0.5;
	SliceGeometry::FConvexPoly C;
	C.V = {
		Center + FVector(-H, -H, -H), Center + FVector(H, -H, -H),
		Center + FVector(H, H, -H), Center + FVector(-H, H, -H),
		Center + FVector(-H, -H, H), Center + FVector(H, -H, H),
		Center + FVector(H, H, H), Center + FVector(-H, H, H) };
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
}

namespace MaterialLabSliceBody
{
AActor* SpawnPiece(UWorld* World, const SliceGeometry::FConvexPoly& Poly,
	FName MaterialId, double MassKg, double EnergyJ, const FTransform& Transform)
{
	if (!World || Poly.V.Num() < 4 || Poly.I.Num() < 12 || MassKg <= 0.0)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(Transform.GetLocation(), Transform.Rotator(), Params);
	if (!Actor)
	{
		return nullptr;
	}

	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Actor);
	Actor->SetRootComponent(Mesh);
	// Complex-as-simple is a static tri-mesh: Chaos refuses SetSimulatePhysics on it.
	// Convex by construction -> hull from Poly.V equals the geometry exactly.
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetMobility(EComponentMobility::Movable);
	const TArray<FVector> Normals = SliceBodyLocal::VertexNormals(Poly);
	Mesh->CreateMeshSection(0, Poly.V, Poly.I, Normals,
		TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
	Mesh->RegisterComponent();
	TArray<FVector> HullVerts;
	for (const FVector& V : Poly.V)
	{
		bool bDup = false;
		for (const FVector& H : HullVerts)
		{
			if (V.Equals(H, 1.e-3))
			{
				bDup = true;
				break;
			}
		}
		if (!bDup)
		{
			HullVerts.Add(V);
		}
	}
	if (HullVerts.Num() > 64)
	{
		UE_LOG(LogTemp, Error,
			TEXT("SliceBody: hull %d verts > 64, decimating to bounds box"), HullVerts.Num());
		const FBox Bounds(Poly.V);
		const FVector Mn = Bounds.Min, Mx = Bounds.Max;
		HullVerts = {
			{Mn.X, Mn.Y, Mn.Z}, {Mx.X, Mn.Y, Mn.Z}, {Mx.X, Mx.Y, Mn.Z}, {Mn.X, Mx.Y, Mn.Z},
			{Mn.X, Mn.Y, Mx.Z}, {Mx.X, Mn.Y, Mx.Z}, {Mx.X, Mx.Y, Mx.Z}, {Mn.X, Mx.Y, Mx.Z} };
	}
	// Public path to UpdateCollision (private): fills AggGeom.ConvexElems,
	// sets CTF_UseDefault, cooks convex and recreates physics state.
	Mesh->AddCollisionConvexMesh(HullVerts);
	// Spawn transform only reaches the native root; root was attached after spawn.
	Actor->SetActorLocation(Transform.GetLocation());

	if (!UMaterialLabFixture::AttachBody(Actor, MaterialId))
	{
		Actor->Destroy();
		return nullptr;
	}

	// AttachBody derives mass from bounds; the slice split is exact by volume.
	if (UMaterialStateComponent* Material = Actor->FindComponentByClass<UMaterialStateComponent>())
	{
		Material->MassKg = static_cast<float>(MassKg);
	}
	Mesh->SetMassOverrideInKg(NAME_None, static_cast<float>(MassKg), true);

	USlicePieceComponent* Piece = NewObject<USlicePieceComponent>(Actor);
	Piece->EnergyJ = EnergyJ;
	Actor->AddInstanceComponent(Piece);
	Piece->RegisterComponent();

	Actor->Tags.Add(FName(TEXT("MaterialLabSlicePiece")));
	if (!Mesh->IsSimulatingPhysics())
	{
		UBodySetup* BS = Mesh->GetBodySetup();
		UE_LOG(LogTemp, Error,
			TEXT("SliceBody: piece not simulating: convexElems=%d traceFlag=%d complexAsSimple=%d collision=%d"),
			BS ? BS->AggGeom.ConvexElems.Num() : -1,
			BS ? static_cast<int32>(BS->CollisionTraceFlag) : -1,
			Mesh->bUseComplexAsSimpleCollision ? 1 : 0,
			static_cast<int32>(Mesh->GetCollisionEnabled()));
	}
	return Actor;
}

int32 CutAndSpawn(UWorld* World, const SliceGeometry::FConvexPoly& Src,
	FVector P, FVector N, float KerfCm, FName MaterialId, double SrcMassKg, double SrcEnergyJ)
{
	if (!World || SrcMassKg <= 0.0)
	{
		return 0;
	}
	SliceGeometry::FConvexPoly A, B;
	TArray<FVector> Cap;
	if (!SliceGeometry::ClipByPlane(Src, P, N, KerfCm, A, B, Cap))
	{
		return 0;
	}
	const double VSrc = SliceGeometry::Volume(Src);
	if (VSrc <= 0.0)
	{
		return 0;
	}
	const double RhoEff = SrcMassKg / (VSrc * 1.e-6);
	int32 Count = 0;
	const SliceGeometry::FConvexPoly* Pieces[2] = { &A, &B };
	for (const SliceGeometry::FConvexPoly* Piece : Pieces)
	{
		const double Vi = SliceGeometry::Volume(*Piece);
		if (Vi <= 0.0)
		{
			continue;
		}
		const double Mi = RhoEff * Vi * 1.e-6;
		const double Ei = SrcEnergyJ * Mi / SrcMassKg;
		if (SpawnPiece(World, *Piece, MaterialId, Mi, Ei, FTransform::Identity))
		{
			++Count;
		}
	}
	return Count;
}

AActor* SpawnPieceEx(UWorld* World, const SliceGeometry::FConvexPoly& Poly,
	FName MaterialId, const SliceField::FMaterialField& Field, double EnergyJ,
	const FTransform& Transform, float CapCellCm)
{
	SliceField::FMassProps Props;
	if (!World || !SliceField::ComputeMassProps(Poly, Field, Props) || Props.MassKg <= 0.0)
	{
		return nullptr;
	}
	// Rebase to the geometric centroid: actor carries world position, verts are local.
	SliceGeometry::FConvexPoly Local;
	Local.I = Poly.I;
	Local.TriSlot = Poly.TriSlot;
	for (const FVector& V : Poly.V)
	{
		Local.V.Add(V - Props.CGeo);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector WorldPos = Transform.GetRotation().RotateVector(Props.CGeo) + Transform.GetLocation();
	AActor* Actor = World->SpawnActor<AActor>(WorldPos, Transform.Rotator(), Params);
	if (!Actor)
	{
		return nullptr;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Actor);
	Actor->SetRootComponent(Mesh);
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetMobility(EComponentMobility::Movable);
	const TArray<FVector> Normals = ::SliceBodyLocal::VertexNormals(Local);
	TArray<int32> SurfI;
	for (int32 t = 0; t + 2 < Local.I.Num(); t += 3)
	{
		if (Local.TriSlot.IsValidIndex(t / 3) && Local.TriSlot[t / 3] == 1)
		{
			continue;
		}
		// PMC/DX front faces are clockwise on screen: our outward CCW loops cull
		// the outside skin (the SLICE-2 "open box" artifact). Flip for rendering.
		SurfI.Add(Local.I[t]); SurfI.Add(Local.I[t + 2]); SurfI.Add(Local.I[t + 1]);
	}
	Mesh->CreateMeshSection(0, Local.V, SurfI, Normals,
		TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
	if (UMaterialInterface* Surf = UMaterialVisualResolver::Get().GetVisualMaterial(MaterialId))
	{
		Mesh->SetMaterial(0, Surf);
	}

	// Cap: boundary loop of cap tris -> field raster -> one section per entry (<=4).
	FVector CapN = FVector::ZeroVector;
	TArray<FVector> CapPts;
	for (int32 t = 0; t + 2 < Local.I.Num(); t += 3)
	{
		if (!Local.TriSlot.IsValidIndex(t / 3) || Local.TriSlot[t / 3] != 1)
		{
			continue;
		}
		const FVector& A = Local.V[Local.I[t]];
		const FVector& B = Local.V[Local.I[t + 1]];
		const FVector& C = Local.V[Local.I[t + 2]];
		if (CapN.IsZero())
		{
			CapN = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		}
		for (const FVector& V : { A, B, C })
		{
			bool bDup = false;
			for (const FVector& Q : CapPts)
			{
				if (V.Equals(Q, 1.e-3)) { bDup = true; break; }
			}
			if (!bDup)
			{
				CapPts.Add(V);
			}
		}
	}
	if (CapPts.Num() >= 3 && CapCellCm > 0.f && !CapN.IsZero())
	{
		FVector Center = FVector::ZeroVector;
		for (const FVector& V : CapPts) { Center += V; }
		Center /= CapPts.Num();
		FVector T, B;
		SliceField::CapBasis(CapN, T, B);
		CapPts.Sort([&](const FVector& L, const FVector& R)
		{
			const FVector DL = L - Center, DR = R - Center;
			return FMath::Atan2(FVector::DotProduct(DL, B), FVector::DotProduct(DL, T))
				< FMath::Atan2(FVector::DotProduct(DR, B), FVector::DotProduct(DR, T));
		});
		// Cap raster runs in rebased local coords: bring the field origin along.
		SliceField::FMaterialField CapField = Field;
		CapField.Origin = Transform.GetRotation().UnrotateVector(Field.Origin - Transform.GetLocation()) - Props.CGeo;
		const TArray<SliceGeometry::FCapCell> Cells = SliceField::RasterizeCapField(
			CapPts, Center, CapN, CapCellCm, CapField, Local);
		int32 Section = 1;
		for (int32 e = 0; e < Field.Entries.Num() && Section <= 4; ++e)
		{
			TArray<SliceGeometry::FCapCell> EntryCells;
			for (const SliceGeometry::FCapCell& Cell : Cells)
			{
				if (Cell.EntryIndex == e)
				{
					EntryCells.Add(Cell);
				}
			}
			if (EntryCells.Num() == 0)
			{
				continue;
			}
			const TArray<SliceGeometry::FCapRect> Rects = SliceGeometry::GreedyMerge(EntryCells);
			TArray<FVector> RV;
			TArray<int32> RI;
			for (const SliceGeometry::FCapRect& Rect : Rects)
			{
				const FVector C00 = Center + T * (Rect.Min.X * CapCellCm) + B * (Rect.Min.Y * CapCellCm);
				const FVector C10 = Center + T * ((Rect.Max.X + 1) * CapCellCm) + B * (Rect.Min.Y * CapCellCm);
				const FVector C11 = Center + T * ((Rect.Max.X + 1) * CapCellCm) + B * ((Rect.Max.Y + 1) * CapCellCm);
				const FVector C01 = Center + T * (Rect.Min.X * CapCellCm) + B * ((Rect.Max.Y + 1) * CapCellCm);
				const int32 Base = RV.Num();
				RV.Add(C00); RV.Add(C10); RV.Add(C11); RV.Add(C01);
				if (FVector::DotProduct(FVector::CrossProduct(C10 - C00, C01 - C00), CapN) >= 0.0)
				{
					RI.Add(Base); RI.Add(Base + 2); RI.Add(Base + 1);
					RI.Add(Base); RI.Add(Base + 3); RI.Add(Base + 2);
				}
				else
				{
					RI.Add(Base); RI.Add(Base + 1); RI.Add(Base + 2);
					RI.Add(Base); RI.Add(Base + 2); RI.Add(Base + 3);
				}
			}
			Mesh->CreateMeshSection(Section, RV, RI, TArray<FVector>(),
				TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), false);
			if (UMaterialInterface* CapMat = UMaterialVisualResolver::Get().GetVisualMaterial(Field.Entries[e].CatalogId))
			{
				Mesh->SetMaterial(Section, CapMat);
			}
			++Section;
		}
	}
	Mesh->SetWorldLocation(WorldPos);
	Mesh->RegisterComponent();
	TArray<FVector> HullVerts;
	for (const FVector& V : Local.V)
	{
		bool bDup = false;
		for (const FVector& H : HullVerts)
		{
			if (V.Equals(H, 1.e-3)) { bDup = true; break; }
		}
		if (!bDup)
		{
			HullVerts.Add(V);
		}
	}
	if (HullVerts.Num() > 64)
	{
		const FBox Bounds(Local.V);
		const FVector Mn = Bounds.Min, Mx = Bounds.Max;
		HullVerts = {
			{Mn.X, Mn.Y, Mn.Z}, {Mx.X, Mn.Y, Mn.Z}, {Mx.X, Mx.Y, Mn.Z}, {Mn.X, Mx.Y, Mn.Z},
			{Mn.X, Mn.Y, Mx.Z}, {Mx.X, Mn.Y, Mx.Z}, {Mx.X, Mx.Y, Mx.Z}, {Mn.X, Mx.Y, Mx.Z} };
	}
	Mesh->AddCollisionConvexMesh(HullVerts);
	// Root pose established before registration to avoid a stale first-step target.
	if (!UMaterialLabFixture::AttachBody(Actor, MaterialId))
	{
		Actor->Destroy();
		return nullptr;
	}
	if (UMaterialStateComponent* Material = Actor->FindComponentByClass<UMaterialStateComponent>())
	{
		Material->MassKg = static_cast<float>(Props.MassKg);
	}
	Mesh->SetMassOverrideInKg(NAME_None, static_cast<float>(Props.MassKg), true);
	// UE 5.8: COM offset is COMNudge (bone space); full inertia tensor is not
	// exposed, only a diagonal InertiaTensorScale against the Chaos-computed one.
	if (FBodyInstance* BI = Mesh->GetBodyInstance())
	{
		BI->COMNudge = Props.DeltaC; // hull centroid == local origin after rebase
		BI->UpdateMassProperties();
		const FVector IChaos = Mesh->GetInertiaTensor();
		FVector Scale(1.0, 1.0, 1.0);
		if (IChaos.X > 1.e-9) { Scale.X = Props.InertiaDiag.X / IChaos.X; }
		if (IChaos.Y > 1.e-9) { Scale.Y = Props.InertiaDiag.Y / IChaos.Y; }
		if (IChaos.Z > 1.e-9) { Scale.Z = Props.InertiaDiag.Z / IChaos.Z; }
		BI->InertiaTensorScale = Scale;
		BI->UpdateMassProperties();
		UE_LOG(LogTemp, Display,
			TEXT("SLICE3 body m=%.3f dC=(%.2f,%.2f,%.2f) iscale=(%.3f,%.3f,%.3f) sections=%d"),
			Props.MassKg, Props.DeltaC.X, Props.DeltaC.Y, Props.DeltaC.Z,
			Scale.X, Scale.Y, Scale.Z, Mesh->GetNumSections());
	}
	USlicePieceComponent* Piece = NewObject<USlicePieceComponent>(Actor);
	Piece->EnergyJ = EnergyJ;
	Actor->AddInstanceComponent(Piece);
	Piece->RegisterComponent();
	Actor->Tags.Add(FName(TEXT("MaterialLabSlicePiece")));
	SliceContinuation::RegisterSolid(Actor, Local, MaterialId, Field, Props.CGeo);
	return Actor;
}

int32 CutAndSpawnEx(UWorld* World, const SliceGeometry::FConvexPoly& Src,
	FVector P, FVector N, float R, FName MaterialId, const SliceField::FMaterialField& Field,
	double SrcEnergyJ, FSliceCutLedger* OutLedger, int32 BodyChipLimit)
{
	GShardHookVfxEmitted = 0;
	if (!World)
	{
		return 0;
	}
	const double Kerf = SliceField::KerfWidthCm(R);
	const float s = SliceGeometry::CellSizeCm(R);
	SliceGeometry::FConvexPoly A, B;
	TArray<FVector> Cap;
	if (!SliceGeometry::ClipByPlane(Src, P, N, static_cast<float>(Kerf), A, B, Cap))
	{
		return 0;
	}
	SliceField::FMassProps SrcP;
	if (!SliceField::ComputeMassProps(Src, Field, SrcP))
	{
		return 0;
	}
	SliceGeometry::FConvexPoly Slab;
	SliceField::FMassProps KerfP;
	double ACut = 0.0;
	if (SliceField::KerfSlab(Cap, N, Kerf, Slab))
	{
		ACut = SliceGeometry::ProjectedArea(Slab, N);
		SliceField::ComputeMassProps(Slab, Field, KerfP);
	}
	const double KerfRho = KerfP.RhoEff > 0.0 ? KerfP.RhoEff : SrcP.RhoEff;
	SliceField::FKerfSplit KS = SliceField::ComputeKerf(ACut, R, s, KerfRho);
	const double HeatSrc = SrcP.MassKg * SrcP.CpEff;
	double MPieces = 0.0, EPieces = 0.0;
	int32 Count = 0;
	const SliceGeometry::FConvexPoly* Pieces[2] = { &A, &B };
	for (const SliceGeometry::FConvexPoly* PiecePoly : Pieces)
	{
		SliceField::FMassProps Pi;
		if (!SliceField::ComputeMassProps(*PiecePoly, Field, Pi) || Pi.MassKg <= 0.0)
		{
			continue;
		}
		const double Ei = HeatSrc > 0.0 ? SrcEnergyJ * (Pi.MassKg * Pi.CpEff) / HeatSrc : 0.0;
		if (SpawnPieceEx(World, *PiecePoly, MaterialId, Field, Ei, FTransform::Identity, s))
		{
			MPieces += Pi.MassKg;
			EPieces += Ei;
			++Count;
		}
	}
	if (Count == 2)
	{
		KS.MSpoilKg = SrcP.MassKg - MPieces;
		while (KS.ChipCount > 0 && KS.ChipCount * KS.MChipKg > KS.MSpoilKg) { --KS.ChipCount; }
		LimitPhysicalChips(KS, s, BodyChipLimit);
		KS.MDustKg = KS.MSpoilKg - KS.ChipCount * KS.MChipKg;
	}
	// Eject tapered, volume-equivalent chips outside the actual cut contour.
	const double EKerf = SrcEnergyJ - EPieces;
	FRandomStream Rng(SliceGeometry::MakeSeed(MaterialId, P, N, R, 0));
	SliceField::FMaterialField ChipField;
	SliceGeometry::FCompositionEntry ChipEntry;
	ChipField.Family = Field.Family;
	ChipEntry.CatalogId = MaterialId;
	ChipEntry.Fraction = 1.f;
	ChipEntry.Rho = static_cast<float>(KerfRho);
	ChipEntry.Cp = static_cast<float>(KerfP.CpEff > 0.0 ? KerfP.CpEff : SrcP.CpEff);
	ChipEntry.L = static_cast<float>(KerfP.LEff);
	ChipField.Entries.Add(ChipEntry);
	double MChips = 0.0;
	double ChipDustKg = 0.0;
	int32 BodyChips = 0;
	for (int32 c = 0; c < KS.ChipCount; ++c)
	{
		if (!ShardHookChipIsBody(KS.MChipKg, s))
		{
			ChipDustKg += KS.MChipKg;
			++GShardHookVfxEmitted;
			continue;
		}
		const double EChip = KS.MSpoilKg > 0.0 ? EKerf * KS.MChipKg / KS.MSpoilKg : 0.0;
		if (SliceContinuation::EjectChip(World, MaterialId, ChipField, EChip, s, Cap, N, c, Rng))
		{
			MChips += KS.MChipKg;
			++BodyChips;
			++Count;
		}
		else
		{
			ChipDustKg += KS.MChipKg; // spawn failure: mass stays in the ledger
		}
	}
	const double MDustAll = KS.MDustKg + ChipDustKg;
	const double MSum = MPieces + MChips + MDustAll;
	UE_LOG(LogTemp, Display, TEXT("SHARDHOOK slice m_src=%.6f m_sum=%.6f residual=%.3e body_chips=%d vfx=%d"),
		SrcP.MassKg, MSum, MSum - SrcP.MassKg, BodyChips, GShardHookVfxEmitted);
	if (OutLedger)
	{
		OutLedger->MSrcKg = SrcP.MassKg;
		OutLedger->MPiecesKg = MPieces;
		OutLedger->MKerfKg = KS.MSpoilKg;
		OutLedger->MChipsKg = MChips;
		OutLedger->MDustKg = MDustAll;
		OutLedger->MSumKg = MSum;
		OutLedger->ESrcJ = SrcEnergyJ;
		OutLedger->EPiecesJ = EPieces;
		OutLedger->EKerfJ = EKerf;
		OutLedger->ChipCount = BodyChips;
		OutLedger->CSrc = SrcP.CMass;
		OutLedger->DeltaCSrc = SrcP.DeltaC;
		OutLedger->KerfCm = Kerf;
		OutLedger->CellCm = s;
	}
	UE_LOG(LogTemp, Display,
		TEXT("SLICE3 ledger m_src=%.3f m_pieces=%.3f m_kerf=%.3f m_chips=%.3f m_dust=%.3f m_sum=%.3f ")
		TEXT("E_src=%.1f E_pieces=%.1f E_kerf=%.1f chips=%d kerf=%.3f s=%.2f ")
		TEXT("Csrc=(%.1f,%.1f,%.1f) dC=(%.2f,%.2f,%.2f)"),
		SrcP.MassKg, MPieces, KerfP.MassKg, MChips, MDustAll, MSum,
		SrcEnergyJ, EPieces, EKerf, BodyChips, Kerf, static_cast<double>(s),
		SrcP.CMass.X, SrcP.CMass.Y, SrcP.CMass.Z,
		SrcP.DeltaC.X, SrcP.DeltaC.Y, SrcP.DeltaC.Z);
	return Count;
}
}

namespace MaterialLabSliceBody
{
// Both the normal path and diagnostic mode 2 require clearance.
static int32 GChipPlacementMode = 2;
int32& ChipPlacementMode() { return GChipPlacementMode; }

namespace SliceBodyLocal
{
struct FCompoundSideMass
{
	double MassKg = 0.0;
	double HeatJPerK = 0.0;
	FVector Centroid = FVector::ZeroVector;
	TArray<double> PartMass;
};

static bool SliceBodyCompoundMass(const CompoundGeometry::FCompound& Side, FCompoundSideMass& Out)
{
	Out = FCompoundSideMass();
	for (int32 i = 0; i < Side.Parts.Num(); ++i)
	{
		if (!Side.Fields.IsValidIndex(i)) { return false; }
		const auto& Field = Side.Fields[i];
		const auto& Poly = Side.Parts[i].Poly;
		SliceField::FMassProps Pi;
		if (Field.Entries.Num() == 1)
		{
			// A uniform part needs only the analytic zeroth and first moments.
			// Chaos cooks the compound inertia. Do not sample a second tensor.
			Pi.MassKg = SliceGeometry::Volume(Poly) * 1.e-6 * Field.Entries[0].Rho;
			Pi.CMass = SliceGeometry::Centroid(Poly);
			Pi.CpEff = Field.Entries[0].Cp;
		}
		else if (!SliceField::ComputeMassProps(Poly, Field, Pi)) { return false; }
		if (Pi.MassKg <= 0.0) { return false; }
		Pi.MassKg *= Side.Parts[i].FillFraction;
		Out.MassKg += Pi.MassKg;
		Out.HeatJPerK += Pi.MassKg * Pi.CpEff;
		Out.Centroid += Pi.MassKg * Pi.CMass;
		Out.PartMass.Add(Pi.MassKg);
	}
	if (Out.MassKg <= 0.0)
	{
		return false;
	}
	Out.Centroid /= Out.MassKg;
	return true;
}

static TArray<FVector> SliceBodyHullVerts(const SliceGeometry::FConvexPoly& Poly)
{
	TArray<FVector> HullVerts;
	for (const FVector& V : Poly.V)
	{
		bool bDup = false;
		for (const FVector& H : HullVerts)
		{
			if (V.Equals(H, 1.e-3)) { bDup = true; break; }
		}
		if (!bDup)
		{
			HullVerts.Add(V);
		}
	}
	if (HullVerts.Num() > 64)
	{
		const FBox Bounds(Poly.V);
		const FVector Mn = Bounds.Min, Mx = Bounds.Max;
		HullVerts = {
			{Mn.X, Mn.Y, Mn.Z}, {Mx.X, Mn.Y, Mn.Z}, {Mx.X, Mx.Y, Mn.Z}, {Mn.X, Mx.Y, Mn.Z},
			{Mn.X, Mn.Y, Mx.Z}, {Mx.X, Mn.Y, Mx.Z}, {Mx.X, Mx.Y, Mx.Z}, {Mn.X, Mx.Y, Mx.Z} };
	}
	return HullVerts;
}
}

AActor* SpawnCompoundPiece(UWorld* World, const CompoundGeometry::FCompound& Side, double EnergyJ)
{
	SliceBodyLocal::FCompoundSideMass M;
	if (!World || !SliceBodyLocal::SliceBodyCompoundMass(Side, M))
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(M.Centroid, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return nullptr;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Actor);
	Actor->SetRootComponent(Mesh);
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->SetMobility(EComponentMobility::Movable);
	TArray<TArray<FVector>> Hulls;
	int32 Section = 0;
	for (int32 i = 0; i < Side.Parts.Num(); ++i)
	{
		if (!M.PartMass.IsValidIndex(i) || M.PartMass[i] <= 0.0)
		{
			continue;
		}
		SliceGeometry::FConvexPoly Local;
		Local.I = Side.Parts[i].Poly.I;
		Local.TriSlot = Side.Parts[i].Poly.TriSlot;
		for (const FVector& V : Side.Parts[i].Poly.V)
		{
			Local.V.Add(V - M.Centroid);
		}
		Hulls.Add(SliceBodyLocal::SliceBodyHullVerts(Local));
		TArray<FVector> Normals;
		TArray<int32> SurfI;
		const FName SurfaceId = Side.Parts[i].MaterialId;
		if (Side.Parts.Num() == 1 && (SurfaceId == TEXT("Granite") ||
			SurfaceId == TEXT("Basalt") || SurfaceId == TEXT("Copper")))
		{
			// Split only render corners at hard mineral edges. The convex
			// hull above and the registered SLICE poly keep shared vertices.
			const TArray<FVector> Points = MoveTemp(Local.V);
			Local.V.Reserve(Local.I.Num());
			Normals.Reserve(Local.I.Num());
			SurfI.Reserve(Local.I.Num());
			for (int32 t = 0; t + 2 < Local.I.Num(); t += 3)
			{
				const FVector& A = Points[Local.I[t]];
				const FVector& B = Points[Local.I[t + 1]];
				const FVector& C = Points[Local.I[t + 2]];
				const FVector Face = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
				SurfI.Add(Local.V.Add(A)); SurfI.Add(Local.V.Add(C)); SurfI.Add(Local.V.Add(B));
				Normals.Add(Face); Normals.Add(Face); Normals.Add(Face);
			}
		}
		else
		{
			Normals = ::SliceBodyLocal::VertexNormals(Local);
			for (int32 t = 0; t + 2 < Local.I.Num(); t += 3)
			{
				SurfI.Add(Local.I[t]); SurfI.Add(Local.I[t + 2]); SurfI.Add(Local.I[t + 1]);
			}
		}
		if (Side.Parts[i].FillFraction == CompoundGeometry::CrownFillFraction)
		{
			// Only the visual buffer gains leaf folds. Chaos uses the original hull.
			SliceCanopy::FoldLeaves(Side.Parts[i].Poly, Local.V, SurfI, Normals);
		}
		Mesh->CreateMeshSection(Section, Local.V, SurfI, Normals,
			TArray<FVector2D>(), TArray<FColor>(), TArray<FProcMeshTangent>(), true);
		if (UMaterialInterface* PartMat = UMaterialVisualResolver::Get().GetVisualMaterial(Side.Parts[i].MaterialId))
		{
			Mesh->SetMaterial(Section, PartMat);
		}
		++Section;
	}
	// Set the root pose before registration. A kinematic move after registration
	// queues a Position target that can overwrite a later dynamic teleport on step one.
	Mesh->SetWorldLocation(M.Centroid);
	Mesh->RegisterComponent();
	Mesh->SetCollisionConvexMeshes(Hulls);
	if (!UMaterialLabFixture::AttachBody(Actor, Side.Parts[0].MaterialId))
	{
		Actor->Destroy();
		return nullptr;
	}
	if (UMaterialStateComponent* Material = Actor->FindComponentByClass<UMaterialStateComponent>())
	{
		Material->MassKg = static_cast<float>(M.MassKg);
	}
	Mesh->SetMassOverrideInKg(NAME_None, static_cast<float>(M.MassKg), true);
	// Hull volume alone treats sparse foliage as solid. The root is already
	// at the mass-weighted centroid, with identity rotation at birth.
	if (Mesh->IsSimulatingPhysics())
	{
		const FVector Offset = M.Centroid - Mesh->GetCenterOfMass();
		if (!Offset.IsNearlyZero(.001)) { Mesh->SetCenterOfMass(Offset); }
	}
	USlicePieceComponent* Piece = NewObject<USlicePieceComponent>(Actor);
	Piece->EnergyJ = EnergyJ;
	Actor->AddInstanceComponent(Piece);
	Piece->RegisterComponent();
	Actor->Tags.Add(FName(TEXT("MaterialLabSlicePiece")));
	Actor->Tags.Add(FName(TEXT("MaterialLabCompoundPiece")));
	SliceContinuation::RegisterSide(Actor, Side);
	UE_LOG(LogTemp, Display, TEXT("SLICECOMPOUND piece m=%.3f sections=%d elems=%d origin=(%.1f,%.1f,%.1f) sim=%d"),
		M.MassKg, Section, Hulls.Num(), M.Centroid.X, M.Centroid.Y, M.Centroid.Z,
		Mesh->IsSimulatingPhysics() ? 1 : 0);
	return Actor;
}

AActor* SpawnProceduralTree(UWorld* World, FVector BottomAnchor, float HeightCm,
	FName WoodId, FName TreeTag)
{
	if (!World || HeightCm <= 0.f || WoodId.IsNone())
	{
		return nullptr;
	}
	FName CrownId = WoodId;
	for (const TCHAR* Candidate : { TEXT("Leafcrown"), TEXT("Basaltpine") })
	{
		if (UMaterialLabFixture::FindDataById(FName(Candidate)))
		{
			CrownId = FName(Candidate);
			break;
		}
	}
	// Root frame: bottom at local Z=0, PMC root scale 1, so the router's root
	// transform is a pure translation to the mass centroid.
	CompoundGeometry::FCompound Local = CompoundGeometry::MakeTreeCompound(
		FVector::ZeroVector, HeightCm, WoodId, CrownId);
	CompoundGeometry::FCompound WorldParts = Local;
	UMaterialData* WoodData = UMaterialLabFixture::FindDataById(WoodId);
	if (!WoodData)
	{
		return nullptr;
	}
	// The crown is a SPARSE WOOD medium: FillFraction 0.03 carries the emptiness,
	// the solid fraction stays at the wood catalog rho (700). Integrating the
	// Leafcrown catalog row (597) instead would drop the crown to 178 kg.
	const FMaterialProfile WoodProf = WoodData->ToProfile();
	int32 VertCount = 0;
	for (CompoundGeometry::FCompoundPart& Part : WorldParts.Parts)
	{
		VertCount += Part.Poly.V.Num();
		for (FVector& V : Part.Poly.V)
		{
			V += BottomAnchor;
		}
		SliceField::FMaterialField F;
		F.Origin = FBox(Part.Poly.V).GetCenter();
		F.Axis = FVector::UpVector;
		F.ScaleCm = 10.f;
		F.Family = FName(TEXT("Wood"));
		SliceGeometry::FCompositionEntry E;
		E.CatalogId = Part.MaterialId;
		E.Fraction = 1.f;
		E.Rho = FMath::Max(1.f, WoodProf.Density_kgm3);
		E.Cp = FMath::Max(1.f, WoodProf.HeatCapacity_JkgK);
		E.L = FMath::Max(0.f, WoodProf.LatentHeatFusion_JPerKg);
		F.Entries.Add(E);
		WorldParts.Fields.Add(F);
	}
	// SpawnCompoundPiece sets the actor transform BEFORE AttachBody (TREE-PIE-1:
	// Chaos discards a transform applied to an already simulating root).
	AActor* Tree = SpawnCompoundPiece(World, WorldParts, 0.0);
	if (!Tree)
	{
		return nullptr;
	}
	// A tree is a cut SOURCE, not a cut piece: the piece tags would count it against
	// the room piece budget and against the piece census in tests and in the router.
	// SpawnCompoundPiece registered the exact fields and geometry in the root frame.
	Tree->Tags.Remove(FName(TEXT("MaterialLabSlicePiece")));
	Tree->Tags.Remove(FName(TEXT("MaterialLabCompoundPiece")));
	if (!TreeTag.IsNone())
	{
		Tree->Tags.Add(TreeTag);
	}
	Tree->Tags.Add(FName(TEXT("MaterialLabTree")));
    if (auto* TreeMesh=Cast<UProceduralMeshComponent>(Tree->GetRootComponent()))
        TreeCanopyOverlay::TryAttach(World,Tree,TreeMesh,WorldParts);
	float MassKg = 0.f;
	if (const UMaterialStateComponent* State = Tree->FindComponentByClass<UMaterialStateComponent>())
	{
		MassKg = State->MassKg;
	}
	UE_LOG(LogTemp, Display,
		TEXT("TREEBUILT %s parts=%d verts=%d m=%.3f bottom=(%.1f,%.1f,%.1f) h=%.1f crown=%s"),
		TreeTag.IsNone() ? TEXT("tree") : *TreeTag.ToString(), Local.Parts.Num(), VertCount, MassKg,
		BottomAnchor.X, BottomAnchor.Y, BottomAnchor.Z, HeightCm, *CrownId.ToString());
	return Tree;
}

int32 CutCompoundAndSpawn(UWorld* World, const CompoundGeometry::FCompound& Src,
	FVector P, FVector N, float R, FName ChipMaterialId, double SrcEnergyJ, FSliceCutLedger* OutLedger, int32 BodyChipLimit)
{
	GShardHookVfxEmitted = 0;
	if (!World || !CompoundGeometry::IsBounded(Src))
	{
		return 0;
	}
	const double Kerf = SliceField::KerfWidthCm(R);
	const float s = SliceGeometry::CellSizeCm(R);
	CompoundGeometry::FCompound A, B;
	TArray<TArray<FVector>> Caps;
	TArray<int32> CapPart;
	if (!CompoundGeometry::ClipCompoundByPlane(Src, P, N, static_cast<float>(Kerf), A, B, Caps, CapPart))
	{
		return 0;
	}
	SliceContinuation::StripEmptyParts(A);
	SliceContinuation::StripEmptyParts(B);
	for (int32 I = Caps.Num() - 1; I >= 0; --I)
	{
		if (Caps[I].Num() < 3) { Caps.RemoveAt(I); CapPart.RemoveAt(I); }
	}
	SliceBodyLocal::FCompoundSideMass SourceMass, MA, MB;
	if (Caps.IsEmpty() || !SliceContinuation::CanCook(A) || !SliceContinuation::CanCook(B)
		|| !SliceBodyLocal::SliceBodyCompoundMass(Src, SourceMass)
		|| !SliceBodyLocal::SliceBodyCompoundMass(A, MA)
		|| !SliceBodyLocal::SliceBodyCompoundMass(B, MB))
	{
		return 0;
	}
	const double MSrc = SourceMass.MassKg;
	const double HeatSrc = SourceMass.HeatJPerK;
	// Exact residual of the two clipped sides. A*kerf is only first order
	// when the plane intersects tapered trunks or oblique branches.
	const double MKerf = MSrc - MA.MassKg - MB.MassKg;
	const auto VolumeOf = [](const CompoundGeometry::FCompound& Shape)
	{
		double Volume = 0.;
		for (const auto& Part : Shape.Parts) { Volume += SliceGeometry::Volume(Part.Poly); }
		return Volume;
	};
	const double VKerf = VolumeOf(Src) - VolumeOf(A) - VolumeOf(B);
	if (MSrc <= 0. || HeatSrc <= 0. || MKerf < 0. || VKerf < 0. || Kerf <= 0.) { return 0; }
	const double KerfHeat = HeatSrc - MA.HeatJPerK - MB.HeatJPerK;
	const double KerfRho = VKerf > 0. ? MKerf / (VKerf * 1.e-6) : 0.;
	SliceField::FKerfSplit KS = SliceField::ComputeKerf(VKerf / Kerf, R, s, KerfRho);
	if (KS.MChipKg <= 0. || KS.MChipKg > MKerf) { KS.ChipCount = 0; }
	LimitPhysicalChips(KS, s, BodyChipLimit);
	KS.MDustKg = MKerf - KS.ChipCount * KS.MChipKg;
	double MPieces = 0.0, EPieces = 0.0;
	int32 Count = 0;
	const double SideHeat[2] = { MA.HeatJPerK, MB.HeatJPerK };
	const CompoundGeometry::FCompound* Sides[2] = { &A, &B };
	for (int32 k = 0; k < 2; ++k)
	{
		const double Ei = SrcEnergyJ * SideHeat[k] / HeatSrc;
		if (SpawnCompoundPiece(World, *Sides[k], Ei))
		{
			MPieces += k == 0 ? MA.MassKg : MB.MassKg;
			EPieces += Ei;
			++Count;
		}
	}
	// Mode 1 deliberately sends all kerf mass to dust for the diagnostic.
	if (ChipPlacementMode() == 1)
	{
		// Diagnostic cell B: chip mass stays in the ledger as dust so the cut is not rolled back.
		GShardHookVfxEmitted += KS.ChipCount;
		KS.MDustKg += KS.MChipKg * KS.ChipCount;
		KS.ChipCount = 0;
	}
	const double EKerf = SrcEnergyJ - EPieces;
	SliceField::FMaterialField ChipField;
	SliceGeometry::FCompositionEntry ChipEntry;
	ChipEntry.CatalogId = ChipMaterialId;
	ChipEntry.Fraction = 1.f;
	ChipEntry.Rho = static_cast<float>(KerfRho);
	ChipEntry.Cp = static_cast<float>(MKerf > 0.0 ? KerfHeat / MKerf : 0.0);
	ChipField.Entries.Add(ChipEntry);
	FRandomStream Rng(SliceGeometry::MakeSeed(ChipMaterialId, P, N, R, 0));
	double MChips = 0.0;
	double ChipDustKg = 0.0;
	int32 BodyChips = 0;
	for (int32 c = 0; c < KS.ChipCount; ++c)
	{
		if (!ShardHookChipIsBody(KS.MChipKg, s))
		{
			ChipDustKg += KS.MChipKg;
			++GShardHookVfxEmitted;
			continue;
		}
		const int32 Section = c % Caps.Num();
		const int32 Part = CapPart[Section];
		const FName Id = Src.Parts[Part].MaterialId;
		ChipField.Family = Src.Fields[Part].Family;
		ChipField.Entries[0].CatalogId = Id;
		ChipField.Entries[0].L = Src.Fields[Part].Entries[0].L;
		const double EChip = MKerf > 0.0 ? EKerf * KS.MChipKg / MKerf : 0.0;
		if (SliceContinuation::EjectChip(World, Id, ChipField, EChip, s, Caps[Section], N, c, Rng))
		{
			MChips += KS.MChipKg;
			++BodyChips;
			++Count;
		}
		else
		{
			ChipDustKg += KS.MChipKg; // spawn failure: mass stays in the ledger
		}
	}
	const double MDustAll = KS.MDustKg + ChipDustKg;
	UE_LOG(LogTemp, Display, TEXT("SHARDHOOK compound m_src=%.6f m_sum=%.6f residual=%.3e body_chips=%d vfx=%d"),
		MSrc, MPieces + MChips + MDustAll, MPieces + MChips + MDustAll - MSrc, BodyChips, GShardHookVfxEmitted);
	if (OutLedger)
	{
		OutLedger->MSrcKg = MSrc;
		OutLedger->MPiecesKg = MPieces;
		OutLedger->MKerfKg = MKerf;
		OutLedger->MChipsKg = MChips;
		OutLedger->MDustKg = MDustAll;
		OutLedger->MSumKg = MPieces + MChips + MDustAll;
		OutLedger->ESrcJ = SrcEnergyJ;
		OutLedger->EPiecesJ = EPieces;
		OutLedger->EKerfJ = EKerf;
		OutLedger->ChipCount = BodyChips;
		OutLedger->CSrc = SourceMass.Centroid;
		OutLedger->DeltaCSrc = FVector::ZeroVector;
		OutLedger->KerfCm = Kerf;
		OutLedger->CellCm = s;
	}
	UE_LOG(LogTemp, Display,
		TEXT("SLICECOMPOUND ledger partsA=%d partsB=%d caps=%d m_src=%.3f m_pieces=%.3f m_kerf=%.3f m_chips=%.3f m_dust=%.3f m_sum=%.3f E_src=%.1f E_pieces=%.1f chips=%d kerf=%.3f"),
		A.Parts.Num(), B.Parts.Num(), Caps.Num(), MSrc, MPieces, MKerf, MChips, MDustAll,
		MPieces + MChips + MDustAll, SrcEnergyJ, EPieces, BodyChips, Kerf);
	return Count;
}
}

static void SliceBodyProbeExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		UE_LOG(LogTemp, Warning, TEXT("SliceProbe: no world"));
		return;
	}
	const FVector Center(1500.0, -3000.0, 300.0);
	const SliceGeometry::FConvexPoly Cube = SliceBodyLocal::MakeCube(100.0, Center);
	FName MatId = UMaterialLabFixture::FirstStoneId();
	if (MatId.IsNone())
	{
		MatId = UMaterialLabFixture::FirstWoodId();
	}
	double SrcMassKg = 2500.0;
	if (UMaterialData* Data = UMaterialLabFixture::FindDataById(MatId))
	{
		SrcMassKg = FMath::Max(0.1, static_cast<double>(Data->ToProfile().Density_kgm3));
	}
	const int32 Count = MaterialLabSliceBody::CutAndSpawn(
		World, Cube, Center, FVector(0.0, 0.0, 1.0), 2.f, MatId, SrcMassKg, 0.0);
	UE_LOG(LogTemp, Display, TEXT("SliceProbe: pieces=%d mat=%s mass=%.1f center=(1500,-3000,300)"),
		Count, *MatId.ToString(), SrcMassKg);
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeCmd(
	TEXT("SliceProbe"),
	TEXT("SLICE-2 probe: 100cm cube at (1500,-3000,300), horizontal center cut, two PMC bodies"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceBodyProbeExec));

// SLICE-3 calibration: known mass, known drop height (100cm), read load via SliceProbeRead.
static void SliceProbeCalibExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	const FVector Center(1500.0, -3000.0, 150.0);
	const SliceGeometry::FConvexPoly Cube = SliceBodyLocal::MakeCube(100.0, Center);
	FName MatId = UMaterialLabFixture::FirstStoneId();
	double Rho = 2500.0;
	if (UMaterialData* Data = UMaterialLabFixture::FindDataById(MatId))
	{
		Rho = FMath::Max(100.0, static_cast<double>(Data->ToProfile().Density_kgm3));
	}
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = MatId; E.Fraction = 1.f; E.Rho = static_cast<float>(Rho); E.Cp = 800.f;
	Field.Entries.Add(E);
	AActor* A = MaterialLabSliceBody::SpawnPieceEx(World, Cube, MatId, Field, 0.0, FTransform::Identity, 0.f);
	UE_LOG(LogTemp, Display, TEXT("SLICE3 calib spawn actor=%d m=%.1f dh=100 center=(1500,-3000,150)"),
		A ? 1 : 0, Rho);
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeCalibCmd(
	TEXT("SliceProbeCalib"),
	TEXT("SLICE-3: 100cm stone cube, 100cm drop, known mass for k_imp calibration"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeCalibExec));

// SLICE-3 rest pair: wood-ring field, 10cm drop (< h_crit), cut at spawn.
static void SliceProbeRestExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	const FVector Center(1500.0, -3000.0, 60.0);
	const SliceGeometry::FConvexPoly Cube = SliceBodyLocal::MakeCube(100.0, Center);
	const FName WoodId = UMaterialLabFixture::FirstWoodId();
	const FName LateId = UMaterialLabFixture::FirstStoneId();
	SliceField::FMaterialField Field;
	Field.Family = FName(TEXT("Wood"));
	Field.Axis = FVector(1, 0, 0);
	Field.Origin = Center;
	Field.ScaleCm = 10.f;
	SliceGeometry::FCompositionEntry Early;
	Early.CatalogId = WoodId; Early.Fraction = 0.5f; Early.Rho = 500.f; Early.Cp = 1200.f;
	SliceGeometry::FCompositionEntry Late;
	Late.CatalogId = LateId.IsNone() ? WoodId : LateId; Late.Fraction = 0.5f; Late.Rho = 900.f; Late.Cp = 1000.f;
	Field.Entries.Add(Early);
	Field.Entries.Add(Late);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	const int32 Count = MaterialLabSliceBody::CutAndSpawnEx(
		World, Cube, Center, FVector(1, 0, 0), 1.f, WoodId, Field, 1.e5, &Ledger);
	// Separate the halves along Y so the -X facing cap is unobstructed for the camera.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))) && It->GetActorLocation().X > Center.X)
		{
			// Simulating bodies revert plain SetActorLocation on next physics sync.
			It->GetRootComponent()->SetWorldLocation(
				It->GetActorLocation() + FVector(0, -250, 0), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("SLICE3 rest spawn count=%d dh=10 center=(1500,-3000,60) cutN=X"), Count);
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeRestCmd(
	TEXT("SliceProbeRest"),
	TEXT("SLICE-3: wood-ring cube, 10cm drop, resting pair with field cap"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeRestExec));

// SLICE-3 cascade: small chip from 300cm must survive, big piece from 100cm must fracture.
static void SliceProbeCascadeExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	const float s = SliceGeometry::CellSizeCm(1.f);
	SliceField::FMaterialField Field;
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = UMaterialLabFixture::FirstStoneId(); E.Fraction = 1.f; E.Rho = 2500.f; E.Cp = 800.f;
	Field.Entries.Add(E);
	const SliceGeometry::FConvexPoly Chip = SliceBodyLocal::MakeCube(s, FVector(1700.0, -3000.0, 300.0 + s * 0.5));
	AActor* ChipA = MaterialLabSliceBody::SpawnPieceEx(World, Chip, E.CatalogId, Field, 0.0, FTransform::Identity, 0.f);
	const SliceGeometry::FConvexPoly Big = SliceBodyLocal::MakeCube(100.0, FVector(1300.0, -3000.0, 150.0));
	AActor* BigA = MaterialLabSliceBody::SpawnPieceEx(World, Big, E.CatalogId, Field, 0.0, FTransform::Identity, 0.f);
	UE_LOG(LogTemp, Display, TEXT("SLICE3 cascade spawn chip=%d big=%d s=%.2f chipDrop=300 bigDrop=100"),
		ChipA ? 1 : 0, BigA ? 1 : 0, static_cast<double>(s));
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeCascadeCmd(
	TEXT("SliceProbeCascade"),
	TEXT("SLICE-3: chip 300cm drop vs big piece 100cm drop, observe fracture cascade"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeCascadeExec));

static void SliceProbeReadExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		const FVector Loc = It->GetActorLocation();
		UProceduralMeshComponent* Mesh = It->FindComponentByClass<UProceduralMeshComponent>();
		URunePhysicsComponent* Phys = It->FindComponentByClass<URunePhysicsComponent>();
		const float Load = Phys ? Phys->GetLastImpactLoad() : 0.f;
		const float Vms = Phys ? Phys->GetLastImpactSpeedMs() : 0.f;
		const float Mass = Mesh ? Mesh->GetMass() : 0.f;
		UE_LOG(LogTemp, Display,
			TEXT("SLICE3 read loc=(%.1f,%.1f,%.1f) sim=%d hidden=%d mass=%.1f load=%.2f v=%.2f"),
			Loc.X, Loc.Y, Loc.Z, Mesh && Mesh->IsSimulatingPhysics() ? 1 : 0,
			It->IsHidden() ? 1 : 0, Mass, Load, Vms);
		if (Load > 0.f && Vms > 0.f && Mass > 0.f)
		{
			const double KImp = static_cast<double>(Load) / (Mass * Vms * Vms);
			const double HCritCm = 30.0 / (2.0 * KImp * Mass * 9.81) * 100.0;
			UE_LOG(LogTemp, Display, TEXT("SLICE3 calib k_imp=%.6f h_crit=%.1fcm thr=30"), KImp, HCritCm);
		}
	}
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeReadCmd(
	TEXT("SliceProbeRead"),
	TEXT("SLICE-3: read slice piece transforms, impact load/speed, derive k_imp and h_crit"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeReadExec));

// SLICE-3-F acceptance camera: look-at computed from the LIVE chip position, never hardcoded,
// never reused across probes with different target heights (H1 framing, diag_20261201).
static void SliceProbeShotExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	AActor* Chip = nullptr;
	double BestMass = TNumericLimits<double>::Max();
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		UProceduralMeshComponent* Mesh = It->FindComponentByClass<UProceduralMeshComponent>();
		const double M = Mesh ? Mesh->GetMass() : 0.0;
		if (M > 0.0 && M < BestMass) { BestMass = M; Chip = *It; }
	}
	if (!Chip)
	{
		UE_LOG(LogTemp, Warning, TEXT("SLICE3 shot: no slice piece found"));
		return;
	}
	const FVector Target = Chip->GetActorLocation();
	const FVector CamLoc = Target + FVector(150.0, 0.0, 80.0);
	const FRotator CamRot = (Target - CamLoc).Rotation();
	ACameraActor* Cam = nullptr;
	for (TActorIterator<ACameraActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(FName(TEXT("SliceProbeCam")))) { Cam = *It; break; }
	}
	if (!Cam)
	{
		Cam = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity);
		if (Cam) { Cam->Tags.Add(FName(TEXT("SliceProbeCam"))); }
	}
	if (!Cam)
	{
		UE_LOG(LogTemp, Warning, TEXT("SLICE3 shot: camera spawn failed"));
		return;
	}
	Cam->SetActorLocationAndRotation(CamLoc, CamRot);
	APlayerController* PC = World->GetFirstPlayerController();
	if (PC)
	{
		PC->SetViewTarget(Cam);
		PC->ConsoleCommand(TEXT("HighResShot 960x540"), true);
	}
	UE_LOG(LogTemp, Display, TEXT("SLICE3 shot chip=(%.1f,%.1f,%.1f) cam=(%.1f,%.1f,%.1f) pitch=%.2f yaw=%.2f"),
		Target.X, Target.Y, Target.Z, CamLoc.X, CamLoc.Y, CamLoc.Z, CamRot.Pitch, CamRot.Yaw);
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeShotCmd(
	TEXT("SliceProbeShot"),
	TEXT("SLICE-3: acceptance screenshot, camera look-at from live chip position"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeShotExec));

// SLICE-5: horizontal log L=200cm D=60cm resting on floor, registered sliceable.
static void SliceProbeLogExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cyl)
	{
		UE_LOG(LogTemp, Warning, TEXT("SLICE5 log: failed to load Cylinder"));
		return;
	}
	const FVector Loc(1500.0, -3000.0, 32.0);
	const FRotator Rot(90.f, 0.f, 0.f); // local Z axis -> world +X (horizontal)
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Log = World->SpawnActor<AActor>(Loc, Rot, Params);
	if (!Log)
	{
		return;
	}
	UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Log);
	Log->SetRootComponent(Mesh);
	Mesh->SetStaticMesh(Cyl);
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetWorldScale3D(FVector(0.6, 0.6, 2.0)); // D=60cm, L=200cm
	Mesh->RegisterComponent();
	Log->SetActorLocationAndRotation(Loc, Rot);
	const FName WoodId = UMaterialLabFixture::FirstWoodId();
	if (!UMaterialLabFixture::AttachBody(Log, WoodId))
	{
		Log->Destroy();
		return;
	}
	SliceRouter::RegisterSliceable(Log);
	Log->Tags.Add(FName(TEXT("SliceProbeLogTarget")));
	UE_LOG(LogTemp, Display, TEXT("SLICE5 log spawn mat=%s loc=(1500,-3000,32) L=200 D=60 sliceable=1"),
		*WoodId.ToString());
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeLogCmd(
	TEXT("SliceProbeLog"),
	TEXT("SLICE-5: spawn horizontal sliceable log L=200cm D=60cm on floor"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeLogExec));

static void SliceProbeLogShotExec(const TArray<FString>& Args, UWorld* World)
{
	if (!World)
	{
		return;
	}
	TArray<AActor*> Halves;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))))
		{
			continue;
		}
		UProceduralMeshComponent* Mesh = It->FindComponentByClass<UProceduralMeshComponent>();
		if (Mesh && Mesh->GetMass() > 10.0f)
		{
			Halves.Add(*It);
		}
	}
	if (Halves.Num() < 2)
	{
		UE_LOG(LogTemp, Warning, TEXT("SLICE5 logshot: expected 2 halves, found %d"), Halves.Num());
		return;
	}
	// Open a small viewing gap along Y on the second half so both cut-face rings are visible.
	if (UPrimitiveComponent* Root1 = Cast<UPrimitiveComponent>(Halves[1]->GetRootComponent()))
	{
		Root1->SetWorldLocation(Halves[1]->GetActorLocation() + FVector(0.0, -70.0, 0.0),
			false, nullptr, ETeleportType::TeleportPhysics);
	}
	const FVector Target = (Halves[0]->GetActorLocation() + Halves[1]->GetActorLocation()) * 0.5;
	const FVector CamLoc = Target + FVector(120.0, -170.0, 70.0);
	const FRotator CamRot = (Target - CamLoc).Rotation();
	ACameraActor* Cam = nullptr;
	for (TActorIterator<ACameraActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(FName(TEXT("SliceProbeCam")))) { Cam = *It; break; }
	}
	if (!Cam)
	{
		Cam = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity);
		if (Cam) { Cam->Tags.Add(FName(TEXT("SliceProbeCam"))); }
	}
	if (!Cam)
	{
		return;
	}
	Cam->SetActorLocationAndRotation(CamLoc, CamRot);
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		PC->SetViewTarget(Cam);
		PC->ConsoleCommand(TEXT("HighResShot 960x540"), true);
	}
	UE_LOG(LogTemp, Display, TEXT("SLICE5 logshot halves=%d target=(%.1f,%.1f,%.1f) cam=(%.1f,%.1f,%.1f)"),
		Halves.Num(), Target.X, Target.Y, Target.Z, CamLoc.X, CamLoc.Y, CamLoc.Z);
}

static FAutoConsoleCommandWithWorldAndArgs GSliceProbeLogShotCmd(
	TEXT("SliceProbeLogShot"),
	TEXT("SLICE-5: acceptance screenshot of two resting log halves with rings on cut"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SliceProbeLogShotExec));