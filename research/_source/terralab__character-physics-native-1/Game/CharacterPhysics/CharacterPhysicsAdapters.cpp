#include "CharacterPhysicsAdapters.h"
#include "Combat/SwordComponent.h"
#include "Engine/StaticMesh.h"

namespace CharacterPhysicsNative
{
	bool FEventStream::TryAccept(uint64 InBodyId, uint64 InGeneration, uint64 Sequence)
	{
		if (InBodyId == 0 || InGeneration == 0)
		{
			return false;
		}
		if (!bHasAccepted)
		{
			BodyId = InBodyId; Generation = InGeneration; LastSequence = Sequence; bHasAccepted = true;
			return true;
		}
		if (InBodyId != BodyId || InGeneration < Generation)
		{
			return false;
		}
		if (InGeneration == Generation)
		{
			if (Sequence <= LastSequence)
			{
				return false;
			}
			LastSequence = Sequence;
			return true;
		}
		Generation = InGeneration;
		LastSequence = Sequence;
		return true;
	}

	void FBodyLifetime::Spawn(uint64 InBodyId)
	{
		if (InBodyId == 0)
		{
			return;
		}
		if (InBodyId == BodyId)
		{
			Generation = Generation >= 1 ? Generation + 1 : 1;
		}
		else
		{
			BodyId = InBodyId;
			Generation = 1;
		}
		bAlive = true;
	}

	void FBodyLifetime::Respawn()
	{
		if (BodyId != 0)
		{
			++Generation;
			bAlive = true;
		}
	}

	void FBodyLifetime::Retire()
	{
		bAlive = false;
	}

	bool BuildVisualPoseSnapshot(const FAuthoritativeBodyPose& Authoritative,
		uint64 CharacterId, uint64 BodyId, uint64 Sequence, double BlendWeight,
		FVisualPoseSnapshot& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Authoritative.bValid || CharacterId == 0 || BodyId == 0
			|| Authoritative.Generation == 0 || Sequence == 0
			|| !IsFiniteVector(Authoritative.COMWorldM) || !FMath::IsFinite(BlendWeight)
			|| BlendWeight < 0.0 || BlendWeight > 1.0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FVisualPoseSnapshot Snap;
		Snap.CharacterId = CharacterId;
		Snap.BodyId = BodyId;
		Snap.Generation = Authoritative.Generation;
		Snap.Sequence = Sequence;
		Snap.BlendWeight = BlendWeight;
		FVisualPoseSample Sample;
		Sample.PositionM = Authoritative.COMWorldM;
		Sample.Orientation = Authoritative.Orientation;
		Snap.Samples.Add(Sample);
		Snap.bReadOnly = true;
		Out = Snap;
		return true;
	}

	bool ConsumeVisualPose(const FVisualPoseSnapshot& Snapshot, uint64 ExpectedGeneration,
		TArray<FVisualPoseSample>& OutPose, double& OutBlendWeight, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Snapshot.bReadOnly || Snapshot.Generation == 0 || ExpectedGeneration == 0
			|| Snapshot.Samples.Num() == 0 || !FMath::IsFinite(Snapshot.BlendWeight)
			|| Snapshot.BlendWeight < 0.0 || Snapshot.BlendWeight > 1.0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		if (Snapshot.Generation != ExpectedGeneration)
		{
			Failure = EFailure::OutOfRange;
			return false;
		}
		OutPose = Snapshot.Samples;
		OutBlendWeight = Snapshot.BlendWeight;
		return true;
	}

	bool ValidateStructuralContactRequest(const FStructuralContactRequest& Request, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (Request.Contract.IsEmpty() || Request.CharacterId == 0 || Request.BodyId == 0
			|| Request.Generation == 0 || Request.EventSequence == 0 || Request.MaterialToken == 0
			|| Request.Frame < 0 || !IsFiniteVector(Request.PointWorldM)
			|| !IsFiniteVector(Request.NormalAToB) || !FMath::IsFinite(Request.NormalImpulseNs)
			|| !FMath::IsFinite(Request.TangentImpulseNs) || !FMath::IsFinite(Request.WorkJ)
			|| !FMath::IsFinite(Request.DissipationJ) || !FMath::IsFinite(Request.SourceMassKg)
			|| Request.NormalImpulseNs < 0.0 || Request.TangentImpulseNs < 0.0
			|| Request.DissipationJ < 0.0 || !IsPositiveFinite(Request.SourceMassKg)
			|| !Request.bRequestOnly || Request.bCharacterDamageComputed)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const double NormalLength = Request.NormalAToB.Size();
		if (!FMath::IsFinite(NormalLength) || FMath::Abs(NormalLength - 1.0) > 1.e-6)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		return true;
	}

	bool BuildStructuralContactRequest(const FPointContactResult& Contact,
		const FCharacterPhysicsIdentity& Identity, uint64 EventSequence, uint64 MaterialToken,
		int32 Frame, const FVector3d& NormalAToB, const FVector3d& PointWorldM,
		double SourceMassKg, FStructuralContactRequest& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Identity.IsValid() || MaterialToken == 0 || EventSequence == 0 || Frame < 0
			|| !IsFiniteVector(NormalAToB) || !IsFiniteVector(PointWorldM)
			|| !FMath::IsFinite(Contact.NormalImpulseNs) || !FMath::IsFinite(Contact.TangentImpulseNs)
			|| !FMath::IsFinite(Contact.EnergyBeforeJ) || !FMath::IsFinite(Contact.EnergyAfterJ)
			|| !FMath::IsFinite(Contact.DissipationJ) || Contact.NormalImpulseNs < 0.0
			|| Contact.TangentImpulseNs < 0.0 || Contact.DissipationJ < 0.0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const FVector3d N = SafeNormal(NormalAToB);
		if (N.IsNearlyZero())
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FStructuralContactRequest Req;
		Req.CharacterId = Identity.CharacterId;
		Req.BodyId = Identity.BodyId;
		Req.Generation = Identity.Generation;
		Req.EventSequence = EventSequence;
		Req.MaterialToken = MaterialToken;
		Req.Frame = Frame;
		Req.PointWorldM = PointWorldM;
		Req.NormalAToB = N;
		Req.NormalImpulseNs = Contact.NormalImpulseNs;
		Req.TangentImpulseNs = Contact.TangentImpulseNs;
		Req.WorkJ = FMath::Max(0.0, Contact.EnergyBeforeJ - Contact.EnergyAfterJ);
		Req.DissipationJ = Contact.DissipationJ;
		Req.SourceMassKg = SourceMassKg;
		Req.bRequestOnly = true;
		Req.bCharacterDamageComputed = false;
		if (!ValidateStructuralContactRequest(Req, Failure))
		{
			return false;
		}
		Out = Req;
		return true;
	}

	bool PublishStructuralContact(FAdapterState& State,
		const FCharacterPhysicsIdentity& Identity, const FPointContactResult& Contact,
		uint64 MaterialToken, int32 Frame, const FVector3d& NormalAToB,
		const FVector3d& PointWorldM, double SourceMassKg,
		FStructuralContactRequest& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Identity.IsValid() || !State.Lifetime.IsCurrent(Identity.BodyId, Identity.Generation))
		{
			Failure = EFailure::OutOfRange;
			return false;
		}
		const uint64 Sequence = State.Stream.bHasAccepted ? State.Stream.LastSequence + 1 : 1;
		FStructuralContactRequest Req;
		if (!BuildStructuralContactRequest(Contact, Identity, Sequence, MaterialToken, Frame,
			NormalAToB, PointWorldM, SourceMassKg, Req, Failure))
		{
			return false;
		}
		if (!State.Stream.TryAccept(Identity.BodyId, Identity.Generation, Sequence))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		Out = Req;
		return true;
	}

	bool ExportSPFAudit(const FAuthoritativeBodyPose& Pose, double MassKg,
		const FCharacterPhysicsIdentity& Identity, uint64 EventSequence, int32 Frame,
		FSPFPhysicsAudit& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Pose.bValid || !IsPositiveFinite(MassKg) || !Identity.IsValid() || EventSequence == 0
			|| Frame < 0 || !IsFiniteVector(Pose.VelocityMs) || !IsFiniteVector(Pose.AngularMomentumWorld))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FSPFPhysicsAudit Audit;
		Audit.CharacterId = Identity.CharacterId;
		Audit.BodyId = Identity.BodyId;
		Audit.Generation = Identity.Generation;
		Audit.EventSequence = EventSequence;
		Audit.Frame = Frame;
		Audit.MassKg = MassKg;
		Audit.LinearMomentumKgMs = Pose.VelocityMs * MassKg;
		Audit.AngularMomentumKgM2s = Pose.AngularMomentumWorld;
		Audit.LinearKineticEnergyJ = 0.5 * MassKg * Pose.VelocityMs.SizeSquared();
		Audit.bSpinEnergyKnown = false;
		Audit.bReadOnlyExport = true;
		Audit.bGameLinksSPF = false;
		Out = Audit;
		return true;
	}

	bool BuildWMSCharacterDurableRequest(uint64 CharacterId, uint64 BodyId,
		uint64 GenerationRevision, double Health, bool bAlive,
		FWMSCharacterDurableRequest& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (CharacterId == 0 || BodyId == 0 || GenerationRevision == 0
			|| !IsNonNegativeFinite(Health))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FWMSCharacterDurableRequest Req;
		Req.CharacterId = CharacterId;
		Req.BodyId = BodyId;
		Req.GenerationRevision = GenerationRevision;
		Req.Health = Health;
		Req.bAlive = bAlive;
		Req.bProviderPresent = false;
		Req.bTransientRagdollPersisted = false;
		Out = Req;
		return true;
	}

	FCharacterLodProposal ProposeCharacterLod(int32 CharacterCount, int32 ActiveBodyBudget,
		int32 FullBodiesPerCharacter)
	{
		FCharacterLodProposal Out;
		if (CharacterCount <= 0 || ActiveBodyBudget <= 0 || FullBodiesPerCharacter <= 0)
		{
			return Out;
		}
		Out.CharacterCount = CharacterCount;
		Out.ActiveBodyBudget = ActiveBodyBudget;
		Out.FullBodiesPerCharacter = FullBodiesPerCharacter;
		const int64 FullRequired = static_cast<int64>(CharacterCount) * static_cast<int64>(FullBodiesPerCharacter);
		Out.FullRequiredBodies = FullRequired > 100000000 ? 100000000 : static_cast<int32>(FullRequired);
		Out.bExceedsBudget = FullRequired > static_cast<int64>(ActiveBodyBudget);
		Out.MaxFullBodiesPerCharacterThatFit = ActiveBodyBudget / CharacterCount;
		Out.ProposedNearBodiesPerCharacter = FMath::Min(3, FullBodiesPerCharacter);
		Out.ProposedMidBodiesPerCharacter = FMath::Min(2, FullBodiesPerCharacter);
		Out.ProposedFarBodiesPerCharacter = 1;
		const int64 NearTotal = static_cast<int64>(CharacterCount) * Out.ProposedNearBodiesPerCharacter;
		Out.ProposedNearTotalBodies = NearTotal > 100000000 ? 100000000 : static_cast<int32>(NearTotal);
		Out.bNearFitsBudget = NearTotal <= static_cast<int64>(ActiveBodyBudget);
		Out.RemainingWorldReserveBodies = static_cast<int32>(static_cast<int64>(ActiveBodyBudget) - NearTotal);
		return Out;
	}

	bool TransferImpulseLossless(const TArray<FVector3d>& SourceImpulsesKgMs,
		const TArray<double>& SourceMassesKg, const TArray<int32>& TargetGroups,
		int32 TargetBodyCount, TArray<FVector3d>& OutTargetImpulsesKgMs,
		TArray<double>& OutTargetMassesKg, double& OutResidualNs, EFailure& Failure)
	{
		Failure = EFailure::None;
		const int32 Count = SourceImpulsesKgMs.Num();
		if (Count <= 0 || SourceMassesKg.Num() != Count || TargetGroups.Num() != Count
			|| TargetBodyCount <= 0 || TargetBodyCount > 64)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		TArray<FVector3d> Targets;
		Targets.Init(FVector3d::ZeroVector, TargetBodyCount);
		TArray<double> Masses;
		Masses.Init(0.0, TargetBodyCount);
		FVector3d SumBefore = FVector3d::ZeroVector;
		for (int32 I = 0; I < Count; ++I)
		{
			const int32 Group = TargetGroups[I];
			if (Group < 0 || Group >= TargetBodyCount || !IsFiniteVector(SourceImpulsesKgMs[I])
				|| !IsPositiveFinite(SourceMassesKg[I]))
			{
				Failure = EFailure::InvalidInput;
				return false;
			}
			SumBefore += SourceImpulsesKgMs[I];
			Targets[Group] += SourceImpulsesKgMs[I];
			Masses[Group] += SourceMassesKg[I];
		}
		FVector3d SumAfter = FVector3d::ZeroVector;
		for (int32 T = 0; T < TargetBodyCount; ++T)
		{
			if (!IsFiniteVector(Targets[T]) || !FMath::IsFinite(Masses[T]))
			{
				Failure = EFailure::NonFinite;
				return false;
			}
			SumAfter += Targets[T];
		}
		const double Residual = (SumBefore - SumAfter).Size();
		if (!FMath::IsFinite(Residual))
		{
			Failure = EFailure::NonFinite;
			return false;
		}
		OutTargetImpulsesKgMs = Targets;
		OutTargetMassesKg = Masses;
		OutResidualNs = Residual;
		return true;
	}

	bool ExtractSwordGeometry(const USwordComponent& Sword, const FSwordContactConfig& Config,
		FSwordGeometry& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!IsPositiveFinite(Config.MassKg) || !FMath::IsFinite(Config.Restitution)
			|| Config.Restitution < 0.0 || Config.Restitution > 1.0 || !FMath::IsFinite(Config.Friction)
			|| Config.Friction < 0.0 || Config.MaterialToken == 0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const UStaticMesh* Mesh = Sword.SwordMesh.Get();
		if (!Mesh)
		{
			// Geometry is taken from the real SwordComponent mesh; absent mesh is not invented.
			Failure = EFailure::Unsupported;
			return false;
		}
		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		const FVector3d HalfExtentsM(
			PhysicalUnits::CmToM(Bounds.BoxExtent.X),
			PhysicalUnits::CmToM(Bounds.BoxExtent.Y),
			PhysicalUnits::CmToM(Bounds.BoxExtent.Z));
		const FVector3d COMLocalM(
			PhysicalUnits::CmToM(Bounds.Origin.X),
			PhysicalUnits::CmToM(Bounds.Origin.Y),
			PhysicalUnits::CmToM(Bounds.Origin.Z));
		if (!IsFiniteVector(HalfExtentsM) || !IsFiniteVector(COMLocalM)
			|| HalfExtentsM.X <= 0.0 || HalfExtentsM.Y <= 0.0 || HalfExtentsM.Z <= 0.0)
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		FSwordGeometry Geo;
		Geo.MassKg = Config.MassKg;
		Geo.COMLocalM = COMLocalM;
		Geo.HalfExtentsM = HalfExtentsM;
		Geo.MaterialToken = Config.MaterialToken;
		Geo.Restitution = Config.Restitution;
		Geo.Friction = Config.Friction;
		Geo.bValid = true;
		Out = Geo;
		return true;
	}

	bool BuildSwordContactRequest(const FSwordGeometry& Geometry,
		const FSwordSwingState& Swing, const FCharacterPhysicsIdentity& Identity,
		uint64 EventSequence, FStructuralContactRequest& Out, EFailure& Failure)
	{
		Failure = EFailure::None;
		if (!Geometry.bValid || !IsPositiveFinite(Geometry.MassKg) || Geometry.MaterialToken == 0
			|| !FMath::IsFinite(Geometry.Restitution) || Geometry.Restitution < 0.0
			|| Geometry.Restitution > 1.0 || !FMath::IsFinite(Geometry.Friction) || Geometry.Friction < 0.0
			|| !Swing.bHasContact || !IsFiniteVector(Swing.ContactPointWorldM)
			|| !IsFiniteVector(Swing.ContactNormalWorld) || !IsFiniteVector(Swing.WeaponTipVelocityMs)
			|| !IsFiniteVector(Swing.TargetVelocityMs) || !IsPositiveFinite(Swing.ClosingSpeedMs))
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		const FVector3d Normal = SafeNormal(Swing.ContactNormalWorld);
		if (Normal.IsNearlyZero())
		{
			Failure = EFailure::InvalidInput;
			return false;
		}
		// Structural contact event only: impulse/work come from weapon mass + closing speed.
		// No SMS damage is computed here and SwordComponent gameplay damage is never touched.
		const double NormalImpulse = (1.0 + Geometry.Restitution) * Geometry.MassKg * Swing.ClosingSpeedMs;
		const double Work = 0.5 * Geometry.MassKg * Swing.ClosingSpeedMs * Swing.ClosingSpeedMs;
		const double Dissipation = Work * (1.0 - Geometry.Restitution * Geometry.Restitution);
		FStructuralContactRequest Req;
		Req.CharacterId = Identity.CharacterId;
		Req.BodyId = Identity.BodyId;
		Req.Generation = Identity.Generation;
		Req.EventSequence = EventSequence;
		Req.MaterialToken = Geometry.MaterialToken;
		Req.Frame = 0;
		Req.PointWorldM = Swing.ContactPointWorldM;
		Req.NormalAToB = Normal;
		Req.NormalImpulseNs = NormalImpulse;
		Req.TangentImpulseNs = 0.0;
		Req.WorkJ = Work;
		Req.DissipationJ = Dissipation;
		Req.SourceMassKg = Geometry.MassKg;
		Req.bRequestOnly = true;
		Req.bCharacterDamageComputed = false;
		if (!ValidateStructuralContactRequest(Req, Failure))
		{
			return false;
		}
		Out = Req;
		return true;
	}
}
