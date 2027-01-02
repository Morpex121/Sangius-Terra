#include "SliceRouter.h"
#include "SliceDust.h"
#include "World/TerraWakeCascade.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "World/TerraWorldFrame.h"
#include "World/SimLoadGovernor.h"
#include "WMS/WmsCopperBridge.h"
#include "RunePhysicsComponent.h"
#include "RunePhysicsWorldSubsystem.h"
#include "Levels/SliceContinuation.h"
#include "Levels/ZoneBodyPersistence.h"
#include "ProceduralMeshComponent.h"

#include "Levels/MaterialLabFixture.h"
#include "Data/MaterialData.h"
#include "Materials/MaterialStateComponent.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/ConvexElem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

namespace SliceRouterLocal
{
static TSet<TWeakObjectPtr<AActor>> SliceRouterRegistry;
static MaterialLabSliceBody::FSliceCutLedger SliceRouterLastLedger;
static bool bSliceRouterHasLedger = false;

constexpr int32 SliceRouterMaxPiecesPerRoom = 200;

static bool ReservePieces(UWorld* World, int32 Count, TSet<AActor*>& Before, int32* Chips = nullptr)
{
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->ActorHasTag(TEXT("MaterialLabSlicePiece")) || It->ActorHasTag(TEXT("SliceImpactPiece")))
		{
			Before.Add(*It);
			if (!It->IsHidden() && ++Count > SliceRouterMaxPiecesPerRoom) { return false; }
		}
	}
	if (Chips)
    {
        *Chips=FMath::Min(2,SliceRouterMaxPiecesPerRoom-Count);
        if(FTerraWorldFrame::Get(World))
            if(const auto* Load=World->GetSubsystem<USimLoadGovernorSubsystem>())
                *Chips=FMath::Min(*Chips,Load->AvailableCutChips());
    }
	return true;
}

// Retain the source for post-cut diagnostics, but remove it from both
// physical registries only after all children have inherited its state.
static void RetireSource(AActor* Target)
{
	Target->SetActorHiddenInGame(true);
	if (auto* State = Target->FindComponentByClass<UMaterialStateComponent>())
	{
		if (State->IsRegistered()) State->UnregisterComponent();
	}
	if (auto* Physics = Target->FindComponentByClass<URunePhysicsComponent>())
	{
		if (auto* Coordinator = Target->GetWorld()->GetSubsystem<URunePhysicsWorldSubsystem>())
		{
			Coordinator->UnregisterComponent(Physics);
		}
		Physics->ReleaseFieldControllers();
	}
}

// Capture the pre-fracture manifold while the source still exists. Do
// not wake anything until the cut has committed. Discard on rollback.
struct FSupportEvent
{
    TArray<TWeakObjectPtr<AActor>> Receivers;
    TerraActivity::FCascadeStats WakeStats;
    double CapturedAt=0.;
    explicit FSupportEvent(AActor* Source)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("TerraSupportWake"));
        if(!Enabled || !Source->HasAuthority() || !FTerraWorldFrame::Get(Source->GetWorld())) return;
        auto* Contacts=Source->GetWorld()->GetSubsystem<UThermalPropagationSubsystem>();
        if(!Contacts) return;
        const auto Epoch=uint64(GFrameCounter);
        CapturedAt=FPlatformTime::Seconds();
        const bool Fair=FParse::Param(FCommandLine::Get(),TEXT("TerraFairWake"));
        TerraActivity::FCascade Graph(64,Epoch,Fair);
        TMap<AActor*,int32> Slots;
        TArray<AActor*> Actors;
        auto Slot=[&](AActor* A)
        {
            if(const auto* Id=Slots.Find(A)) return *Id;
            const int32 Id=Actors.Add(A);
            Slots.Add(A,Id);
            return Id;
        };
        Slot(Source);
        TArray<FIntPoint> Arcs;
        for(const auto& Edge:Contacts->GetContactEdges())
        {
            auto* A=Edge.A?Edge.A->GetOwner():nullptr;
            auto* B=Edge.B?Edge.B->GetOwner():nullptr;
            if(!IsValid(A) || !IsValid(B) || A==B || A->IsHidden() || B->IsHidden() ||
               FMath::Abs(Edge.Normal.Z)<.5 || !(Edge.AreaM2>0.f)) continue;
            const auto Add=[&](AActor* Below,AActor* Above)
            {
                auto* Body=Cast<UPrimitiveComponent>(Above->GetRootComponent());
                if(Body && Body->IsSimulatingPhysics() && Above->GetActorLocation().Z>=Below->GetActorLocation().Z)
                    Arcs.Add(FIntPoint(Slot(Below),Slot(Above)));
            };
            Add(A,B);
            Add(B,A);
        }
        Graph.Resize(Actors.Num());
        for(const auto& Arc:Arcs) Graph.Connect(Arc.X,Arc.Y);
        Graph.Request(0,TerraActivity::Mechanical|TerraActivity::Structural,Epoch);
        // All requests share one event and one mask. Drain all batches at
        // this synchronous commit boundary, before save or another tick.
        while(Graph.Backlog()) Graph.Drain(64);
        WakeStats=Graph.Stats();
        for(int32 I=1;I<Actors.Num();++I)
            if(Graph.Mask(I)&TerraActivity::Mechanical) Receivers.Add(Actors[I]);
    }
    void Publish() const
    {
        if(!WakeStats.Requests) return;
        int32 Delivered=0;
        for(const auto& Weak:Receivers)
        {
            auto* A=Weak.Get();
            if(!A || A->IsHidden()) continue;
            auto* Body=Cast<UPrimitiveComponent>(A->GetRootComponent());
            if(!Body || !Body->IsSimulatingPhysics()) continue;
            if(auto* Clock=A->FindComponentByClass<URunePhysicsComponent>()) Clock->MarkInteracted();
            Body->WakeAllRigidBodies();
            ++Delivered;
        }
        UE_LOG(LogTemp,Display,TEXT("CE1_SUPPORT vertices=%llu targets=%d delivered=%d edges=%llu resumes=%llu wait=%llu"),
            WakeStats.Unique,Receivers.Num(),Delivered,WakeStats.FairEdges,WakeStats.Resumes,WakeStats.MaxWaitPops);
        // Unique includes the source. Delivered counts live recipients after commit.
        UE_LOG(LogTemp,Verbose,TEXT("K5_SUPPORT requests=%llu vertices=%llu duplicate_masks=%llu served=%llu hot_peak=%llu reserve_peak=%llu reserve_push=%llu max_wait_pops=%llu targets=%d delivered=%d stale=%d capture_to_publish_us=%.1f"),
            WakeStats.Requests,WakeStats.Unique,WakeStats.DuplicateMasks,WakeStats.Served,
            WakeStats.PeakReady,WakeStats.PeakReserve,WakeStats.ReserveEnqueues,WakeStats.MaxWaitPops,
            Receivers.Num(),Delivered,Receivers.Num()-Delivered,(FPlatformTime::Seconds()-CapturedAt)*1.e6);
    }
};

static bool FinishCut(FVector P, FVector N, AActor* Target, UPrimitiveComponent* Root, const TSet<AActor*>& Before,
    TArray<AActor*>* OutNewPieces, MaterialLabSliceBody::FSliceCutLedger& Ledger,SliceRouter::FCutWork* Work)
{
    TArray<AActor*> Children;
    for (TActorIterator<AActor> It(Target->GetWorld()); It; ++It)
    {
        if (It->ActorHasTag(TEXT("MaterialLabSlicePiece")) && !Before.Contains(*It))
        {
            SliceContinuation::Transfer(Target, *It);
            Children.Add(*It);
        }
    }
    const FSupportEvent Event(Target);
    Ledger.CutLimitJ=Work?Work->LimitJ:-1.;
    if (!SliceContinuation::BalanceMotion(Target,Children,Ledger.MDustKg,&Ledger.KineticBeforeJ,&Ledger.KineticAfterJ,Ledger.CutLimitJ) ||
        !ZoneBodyPersistence::CommitCut(Target, Children, Ledger))
    {
        if(Work) Work->bRejected=true;
        for (AActor* Child : Children) { Child->Destroy(); }
        return false;
    }
    RetireSource(Target);
    Event.Publish();
    if (Ledger.MDustKg > 0.)
        SliceDust::Burst(Target->GetWorld(), FVector::PointPlaneProject(Ledger.CSrc, P, N), N, Ledger.MDustKg);
    Root->SetSimulatePhysics(false);
    Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SliceRouterRegistry.Remove(Target);
    if (OutNewPieces) { OutNewPieces->Append(Children); }
    return true;
}

static bool SliceRouterHullPoly(AActor* Target, SliceGeometry::FConvexPoly& Out)
{
	UStaticMeshComponent* Mesh = Target->FindComponentByClass<UStaticMeshComponent>();
	UBodySetup* BS = Mesh ? Mesh->GetBodySetup() : nullptr;
	if (!BS)
	{
		return false;
	}
	if (BS->AggGeom.ConvexElems.Num() == 0)
	{
		// Engine basic shapes (Cube) carry a box elem, not a cooked convex hull.
		const FKBoxElem* BestBox = nullptr;
		double BestV = -1.0;
		for (const FKBoxElem& Box : BS->AggGeom.BoxElems)
		{
			const double V = static_cast<double>(Box.X) * Box.Y * Box.Z;
			if (V > BestV)
			{
				BestV = V;
				BestBox = &Box;
			}
		}
		if (!BestBox)
		{
			return false;
		}
		const FTransform Xf = Mesh->GetComponentTransform() * BestBox->GetTransform();
		const FVector E(BestBox->X, BestBox->Y, BestBox->Z);
		const FVector Local[8] = {
			FVector(-E.X, -E.Y, -E.Z), FVector(E.X, -E.Y, -E.Z),
			FVector(E.X, E.Y, -E.Z), FVector(-E.X, E.Y, -E.Z),
			FVector(-E.X, -E.Y, E.Z), FVector(E.X, -E.Y, E.Z),
			FVector(E.X, E.Y, E.Z), FVector(-E.X, E.Y, E.Z) };
		for (const FVector& V : Local)
		{
			Out.V.Add(Xf.TransformPosition(V));
		}
		const int32 Tris[36] = {
			0, 2, 1, 0, 3, 2,
			4, 5, 6, 4, 6, 7,
			0, 1, 5, 0, 5, 4,
			3, 7, 6, 3, 6, 2,
			0, 4, 7, 0, 7, 3,
			1, 2, 6, 1, 6, 5 };
		for (int32 Idx : Tris)
		{
			Out.I.Add(Idx);
		}
		Out.TriSlot.Init(0, 12);
		return SliceGeometry::IsWatertight(Out) && SliceGeometry::Volume(Out) > 0.0;
	}
	FKConvexElem* Best = nullptr;
	double BestV = -1.0;
	for (FKConvexElem& Elem : BS->AggGeom.ConvexElems)
	{
		const FVector Sz = Elem.ElemBox.GetSize();
		const double V = Sz.X * Sz.Y * Sz.Z;
		if (V > BestV)
		{
			BestV = V;
			Best = &Elem;
		}
	}
	if (!Best)
	{
		return false;
	}
	if (Best->IndexData.Num() < 12)
	{
		Best->ComputeChaosConvexIndices();
	}
	if (Best->IndexData.Num() < 12 || Best->IndexData.Num() % 3 != 0)
	{
		return false;
	}
	const FTransform Xf = Mesh->GetComponentTransform() * Best->GetTransform();
	Out.V.Reserve(Best->VertexData.Num());
	for (const FVector& V : Best->VertexData)
	{
		Out.V.Add(Xf.TransformPosition(V));
	}
	Out.I = Best->IndexData;
	Out.TriSlot.Init(0, Out.I.Num() / 3);
	if (!SliceGeometry::IsWatertight(Out))
	{
		return false;
	}
	double Vol = SliceGeometry::Volume(Out);
	if (Vol < 0.0)
	{
		for (int32 t = 0; t + 2 < Out.I.Num(); t += 3)
		{
			Swap(Out.I[t + 1], Out.I[t + 2]);
		}
		Vol = -Vol;
	}
	return Vol > 0.0;
}

static void SliceRouterField(const UMaterialStateComponent* State, const UMaterialData* Data,
	const SliceGeometry::FConvexPoly& Poly, const FVector& Axis, SliceField::FMaterialField& Out)
{
	const FMaterialProfile& P = State->Profile;
	const float Rho = FMath::Max(1.f, P.Density_kgm3);
	const float Cp = FMath::Max(1.f, P.HeatCapacity_JkgK);
	const float L = FMath::Max(0.f, P.LatentHeatFusion_JPerKg);
	Out.Origin = FBox(Poly.V).GetCenter();
	Out.Axis = Axis.GetSafeNormal();
	Out.ScaleCm = 10.f;
	if (Data->PhysicalType == EMaterialType::Wood)
	{
		Out.Family = FName(TEXT("Wood"));
		// SLICE-3 probe ring ratio (500/900 at rho 700): the mean stays catalog rho.
		SliceGeometry::FCompositionEntry Early;
		Early.CatalogId = Data->MaterialId;
		Early.Fraction = 0.5f;
		Early.Rho = Rho * (5.f / 7.f);
		Early.Cp = Cp;
		Early.L = L;
		SliceGeometry::FCompositionEntry Late;
		Late.CatalogId = Data->MaterialId;
		Late.Fraction = 0.5f;
		Late.Rho = Rho * (9.f / 7.f);
		Late.Cp = Cp;
		Late.L = L;
		// Cap contrast (SLICE-3-F accepted look): late rings wear the stone MI.
		const FName Contrast = UMaterialLabFixture::FirstStoneId();
		if (!Contrast.IsNone())
		{
			Late.CatalogId = Contrast;
		}
		Out.Entries.Add(Early);
		Out.Entries.Add(Late);
		return;
	}
	Out.Family = Data->SliceFamily();
	SliceGeometry::FCompositionEntry E;
	E.CatalogId = Data->MaterialId;
	E.Fraction = 1.f;
	E.Rho = Rho;
	E.Cp = Cp;
	E.L = L;
	Out.Entries.Add(E);
}
}

namespace SliceRouter
{
static TMap<TWeakObjectPtr<AActor>, CompoundGeometry::FCompound> SliceRouterCompounds;
static uint64 CompoundEpoch=1;
uint64 VisualMembershipEpoch() { return CompoundEpoch; }
static TMap<TWeakObjectPtr<AActor>,uint64> SliceVisualVersions;

static bool SliceRouterCutCompound(AActor* Target, UMaterialStateComponent* State,
	UPrimitiveComponent* Root, const UMaterialData* Data, FVector P, FVector N, float R,
	MaterialLabSliceBody::FSliceCutLedger* OutLedger, TArray<AActor*>* OutNewPieces,FCutWork* Work)
{
	const CompoundGeometry::FCompound* Local = SliceRouterCompounds.Find(Target);
	UWorld* World = Target->GetWorld();
	if (!Local || !Root || !World || !CompoundGeometry::IsBounded(*Local))
	{
		return false;
	}
	CompoundGeometry::FCompound C = *Local;
	const FTransform Xf = Root->GetComponentTransform();
	const double Kerf = SliceField::KerfWidthCm(R);
	const double Half = 0.5 * Kerf;
	bool bCrosses = false;
	for (CompoundGeometry::FCompoundPart& Part : C.Parts)
	{
		double MinD = TNumericLimits<double>::Max(), MaxD = TNumericLimits<double>::Lowest();
		for (FVector& V : Part.Poly.V)
		{
			V = Xf.TransformPosition(V);
			const double D = FVector::DotProduct(V - P, N);
			MinD = FMath::Min(MinD, D);
			MaxD = FMath::Max(MaxD, D);
		}
		bCrosses = bCrosses || (MaxD > Half && MinD < -Half);
	}
	if (!bCrosses)
	{
		return false;
	}
	const bool bStoredFields = C.Fields.Num() == C.Parts.Num();
	if (bStoredFields)
	{
		for (auto& Field : C.Fields)
		{
			Field.Origin = Xf.TransformPosition(Field.Origin);
			Field.Axis = Xf.TransformVectorNoScale(Field.Axis);
		}
	}
	else { C.Fields.Reset(); }
	if (!bStoredFields)
	for (const CompoundGeometry::FCompoundPart& Part : C.Parts)
	{
		SliceField::FMaterialField F;
		UMaterialData* PartData = UMaterialLabFixture::FindDataById(Part.MaterialId);
		if (!PartData)
		{
			return false;
		}
		if (PartData == Data)
		{
			SliceRouterLocal::SliceRouterField(State, PartData, Part.Poly, Root->GetUpVector(), F);
		}
		else
		{
			const FMaterialProfile Prof = PartData->ToProfile();
			F.Origin = FBox(Part.Poly.V).GetCenter();
			F.Axis = Root->GetUpVector();
			F.ScaleCm = 10.f;
			F.Family = FName(TEXT("Wood"));
			SliceGeometry::FCompositionEntry E;
			E.CatalogId = Part.MaterialId;
			E.Fraction = 1.f;
			E.Rho = FMath::Max(1.f, Prof.Density_kgm3);
			E.Cp = FMath::Max(1.f, Prof.HeatCapacity_JkgK);
			E.L = FMath::Max(0.f, Prof.LatentHeatFusion_JPerKg);
			F.Entries.Add(E);
		}
		C.Fields.Add(F);
	}
	TSet<AActor*> Before;
	int32 Chips = 0;
	if (!SliceRouterLocal::ReservePieces(World, 2, Before, &Chips)) { return false; }
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	const int32 Count = MaterialLabSliceBody::CutCompoundAndSpawn(
		World, C, P, N, R, C.Parts[0].MaterialId, State->Profile.InternalEnergy_J, &Ledger, Chips);
	if (Count - Ledger.ChipCount != 2)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))) && !Before.Contains(*It))
			{
				It->Destroy();
			}
		}
		return false;
	}
	if (!SliceRouterLocal::FinishCut(P, N, Target, Root, Before, OutNewPieces, Ledger,Work)) { return false; }
	SliceRouterCompounds.Remove(Target);
    ++CompoundEpoch;
	SliceRouterLocal::SliceRouterLastLedger = Ledger;
	SliceRouterLocal::bSliceRouterHasLedger = true;
	if (OutLedger)
	{
		*OutLedger = Ledger;
	}
	UE_LOG(LogTemp, Display,
		TEXT("SLICE4 cut target=%s compound=1 parts=%d pieces=%d chips=%d gc=0 m_src=%.3f m_sum=%.3f kerf=%.3f"),
		*Target->GetName(), C.Parts.Num(), 2, Ledger.ChipCount,
		Ledger.MSrcKg, Ledger.MPiecesKg + Ledger.MChipsKg + Ledger.MDustKg, Ledger.KerfCm);
	return true;
}

void RegisterSliceable(AActor* Actor)
{
	if (IsValid(Actor))
	{
		SliceRouterLocal::SliceRouterRegistry.Add(Actor);
	}
}

void RegisterCompound(AActor* Actor, const CompoundGeometry::FCompound& PartsInRootFrame)
{
	if (IsValid(Actor))
	{
		static uint32 Registrations = 0;
		if (++Registrations % 32 == 0)
		{
			for (auto It = SliceVisualVersions.CreateIterator(); It; ++It)
				if (!It.Key().IsValid()) It.RemoveCurrent();
			for (auto It = SliceRouterCompounds.CreateIterator(); It; ++It)
				if (!It.Key().IsValid()) { It.RemoveCurrent(); }
			for (auto It = SliceRouterLocal::SliceRouterRegistry.CreateIterator(); It; ++It)
				if (!It->IsValid()) { It.RemoveCurrent(); }
		}
		SliceRouterCompounds.Add(Actor, PartsInRootFrame);
        ++CompoundEpoch;
		++SliceVisualVersions.FindOrAdd(Actor);
		RegisterSliceable(Actor);
	}
}

uint64 VisualRevision(AActor* Actor)
{
    return SliceRouterCompounds.Contains(Actor)?SliceVisualVersions.FindRef(Actor):0;
}

void CollectVisualBodies(const UWorld* World, TArray<TWeakObjectPtr<AActor>>& Out)
{
    Out.Reset();
    for (const auto& Pair : SliceRouterCompounds)
    {
        AActor* Actor=Pair.Key.Get();
        if (Actor && Actor->GetWorld()==World && !Pair.Value.Parts.IsEmpty())
            Out.Add(Pair.Key);
    }
}

bool GetRegisteredCompound(AActor* Actor, CompoundGeometry::FCompound& Out)
{
	const CompoundGeometry::FCompound* Found = SliceRouterCompounds.Find(Actor);
	if (!Found) { return false; }
	Out = *Found;
	return true;
}

bool IsCompound(AActor* Actor)
{
	return SliceRouterCompounds.Contains(Actor);
}

bool IsProcedural(AActor* Actor)
{
	return IsValid(Actor) && IsCompound(Actor) && Cast<UProceduralMeshComponent>(Actor->GetRootComponent());
}

bool TryImpact(AActor* Target, FVector Normal)
{
	if (!IsProcedural(Target) || Target->IsHidden() || !Target->GetWorld()) { return false; }
    const auto* Frame=FTerraWorldFrame::Get(Target->GetWorld());
    if(Frame && !Frame->CanSimulate()) return false;
    FWmsWriteScope Admission(Target);
    if(!Admission.Allowed()) return false;
	const auto* Material = Target->FindComponentByClass<UMaterialStateComponent>();
	if (!Material || Material->GetPhase() != EMaterialPhase::Solid || Material->Profile.SolidFraction <= 0.f) return false;
	TSet<AActor*> Before;
	if (!SliceRouterLocal::ReservePieces(Target->GetWorld(), 2, Before)) { return false; }
    const SliceRouterLocal::FSupportEvent Event(Target);
	if (!SliceContinuation::BreakAtImpact(Target, SliceRouterCompounds.FindChecked(Target), Normal)) { return false; }
	SliceRouterLocal::RetireSource(Target);
    Event.Publish();
	auto* Root = CastChecked<UProceduralMeshComponent>(Target->GetRootComponent());
	Root->SetSimulatePhysics(false);
	Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SliceRouterLocal::SliceRouterRegistry.Remove(Target);
	SliceRouterCompounds.Remove(Target);
    ++CompoundEpoch;
	return true;
}

bool TrySlice(AActor* Target, FVector P, FVector N, float R,
	MaterialLabSliceBody::FSliceCutLedger* OutLedger, TArray<AActor*>* OutNewPieces,FCutWork* Work)
{
    FWmsWriteScope WmsAdmission(Target);
    const auto* Frame=Target ? FTerraWorldFrame::Get(Target->GetWorld()) : nullptr;
    if(Work) Work->bRejected=false;
    if (!WmsAdmission.Allowed() || (Frame && !Frame->CanSimulate()) ||
        (Work && (!FMath::IsFinite(Work->LimitJ) || Work->LimitJ<0.)))
    {
        if(Work) Work->bRejected=true;
        return false;
    }
	if (!Target || Target->IsHidden()
		|| !SliceRouterLocal::SliceRouterRegistry.Contains(TWeakObjectPtr<AActor>(Target)))
	{
		return false;
	}
	UWorld* World = Target->GetWorld();
	UMaterialStateComponent* State = Target->FindComponentByClass<UMaterialStateComponent>();
	// TREE-REBUILD: a compound source may be ONE procedural mesh (the tree root);
	// simple carriers keep the static-mesh lookup.
	UPrimitiveComponent* Mesh = SliceRouterCompounds.Contains(Target)
		? Cast<UPrimitiveComponent>(Target->GetRootComponent())
		: Cast<UPrimitiveComponent>(Target->FindComponentByClass<UStaticMeshComponent>());
	// Keep registration across melting so a re-solidified body can be cut.
	if (!World || !State || !Mesh || State->GetPhase() != EMaterialPhase::Solid || State->Profile.SolidFraction <= 0.f)
	{
		return false;
	}
	UMaterialData* Data = UMaterialLabFixture::FindDataById(State->Profile.MaterialName);
	if (!Data)
	{
		return false;
	}
	N = N.GetSafeNormal();
	if (N.IsNearlyZero())
	{
		return false;
	}
	if (SliceRouterCompounds.Contains(Target))
	{
		return SliceRouterCutCompound(Target, State, Cast<UPrimitiveComponent>(Mesh), Data, P, N, R, OutLedger, OutNewPieces,Work);
	}

	SliceGeometry::FConvexPoly Poly;
	if (!SliceRouterLocal::SliceRouterHullPoly(Target, Poly))
	{
		return false;
	}
	// The plane must split the hull beyond the kerf on BOTH sides; otherwise
	// refuse before spawning anything (the GC path stays available).
	const double Kerf = SliceField::KerfWidthCm(R);
	double MinD = TNumericLimits<double>::Max(), MaxD = TNumericLimits<double>::Lowest();
	for (const FVector& V : Poly.V)
	{
		const double D = FVector::DotProduct(V - P, N);
		MinD = FMath::Min(MinD, D);
		MaxD = FMath::Max(MaxD, D);
	}
	if (MinD > -Kerf * 0.5 || MaxD < Kerf * 0.5)
	{
		return false;
	}
	TSet<AActor*> Before;
	int32 Chips = 0;
	if (!SliceRouterLocal::ReservePieces(World, 2, Before, &Chips)) { return false; }
	SliceField::FMaterialField Field;
	SliceRouterLocal::SliceRouterField(State, Data, Poly, Mesh->GetUpVector(), Field);
	MaterialLabSliceBody::FSliceCutLedger Ledger;
	const int32 Count = MaterialLabSliceBody::CutAndSpawnEx(
		World, Poly, P, N, R, Data->MaterialId, Field, State->Profile.InternalEnergy_J, &Ledger, Chips);
	const int32 Halves = Count - Ledger.ChipCount;
	if (Halves != 2)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->Tags.Contains(FName(TEXT("MaterialLabSlicePiece"))) && !Before.Contains(*It))
			{
				It->Destroy();
			}
		}
		return false;
	}
	if (!SliceRouterLocal::FinishCut(P, N, Target, Mesh, Before, OutNewPieces, Ledger,Work)) { return false; }
	SliceRouterLocal::SliceRouterLastLedger = Ledger;
	SliceRouterLocal::bSliceRouterHasLedger = true;
	if (OutLedger)
	{
		*OutLedger = Ledger;
	}
	// Gate diagnostics: exact clip volumes separate geometry loss from field
	// sampling error when the ledger does not close (SLICE-4 tree finding).
	SliceGeometry::FConvexPoly DiagA, DiagB;
	TArray<FVector> DiagCap;
	double VA = 0.0, VB = 0.0;
	if (SliceGeometry::ClipByPlane(Poly, P, N, static_cast<float>(Kerf), DiagA, DiagB, DiagCap))
	{
		VA = SliceGeometry::Volume(DiagA);
		VB = SliceGeometry::Volume(DiagB);
	}
	UE_LOG(LogTemp, Display,
		TEXT("SLICE4 cut target=%s pieces=%d chips=%d gc=0 m_src=%.3f m_sum=%.3f kerf=%.3f Vsrc=%.0f VA=%.0f VB=%.0f"),
		*Target->GetName(), Halves, Ledger.ChipCount,
		Ledger.MSrcKg, Ledger.MPiecesKg + Ledger.MChipsKg + Ledger.MDustKg, Ledger.KerfCm,
		SliceGeometry::Volume(Poly), VA, VB);
	return true;
}

bool GetLastCutLedger(MaterialLabSliceBody::FSliceCutLedger& Out)
{
	if (!SliceRouterLocal::bSliceRouterHasLedger)
	{
		return false;
	}
	Out = SliceRouterLocal::SliceRouterLastLedger;
	return true;
}
}