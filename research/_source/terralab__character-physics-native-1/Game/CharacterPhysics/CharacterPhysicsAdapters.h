#pragma once

#include "CharacterPhysicsTypes.h"
#include "CharacterPhysicsContact.h"

class USwordComponent;

namespace CharacterPhysicsNative
{
	struct FCharacterPhysicsIdentity
	{
		uint64 CharacterId = 0;
		uint64 BodyId = 0;
		uint64 Generation = 0;
		bool IsValid() const { return CharacterId != 0 && BodyId != 0 && Generation != 0; }
	};

	struct FEventStream
	{
		uint64 BodyId = 0;
		uint64 Generation = 0;
		uint64 LastSequence = 0;
		bool bHasAccepted = false;
		void Reset() { BodyId = 0; Generation = 0; LastSequence = 0; bHasAccepted = false; }
		GAME_API bool TryAccept(uint64 InBodyId, uint64 InGeneration, uint64 Sequence);
	};

	struct FBodyLifetime
	{
		uint64 BodyId = 0;
		uint64 Generation = 0;
		bool bAlive = false;
		GAME_API void Spawn(uint64 InBodyId);
		GAME_API void Respawn();
		GAME_API void Retire();
		bool IsCurrent(uint64 InBodyId, uint64 InGeneration) const
		{
			return bAlive && InBodyId == BodyId && InGeneration == Generation;
		}
	};

	// --- Read-only visual pose snapshot (Control Rig/IK/AnimBP consumer only) ---
	struct FVisualPoseSample
	{
		FVector3d PositionM = FVector3d::ZeroVector;
		FQuat4d Orientation = FQuat4d::Identity;
	};

	struct FVisualPoseSnapshot
	{
		uint64 CharacterId = 0;
		uint64 BodyId = 0;
		uint64 Generation = 0;
		uint64 Sequence = 0;
		double BlendWeight = 0.0;
		TArray<FVisualPoseSample> Samples;
		bool bReadOnly = true;
	};

	GAME_API bool BuildVisualPoseSnapshot(const FAuthoritativeBodyPose& Authoritative,
		uint64 CharacterId, uint64 BodyId, uint64 Sequence, double BlendWeight,
		FVisualPoseSnapshot& Out, EFailure& Failure);
	GAME_API bool ConsumeVisualPose(const FVisualPoseSnapshot& Snapshot, uint64 ExpectedGeneration,
		TArray<FVisualPoseSample>& OutPose, double& OutBlendWeight, EFailure& Failure);

	// --- Proposed structural contact request (SMS candidate sms.structural.v1) ---
	struct FStructuralContactRequest
	{
		FString Contract = TEXT("sms.structural.v1.proposed");
		uint64 CharacterId = 0;
		uint64 BodyId = 0;
		uint64 Generation = 0;
		uint64 EventSequence = 0;
		uint64 MaterialToken = 0;
		int32 Frame = 0;
		FVector3d PointWorldM = FVector3d::ZeroVector;
		FVector3d NormalAToB = FVector3d(0.0, 0.0, 1.0);
		double NormalImpulseNs = 0.0;
		double TangentImpulseNs = 0.0;
		double WorkJ = 0.0;
		double DissipationJ = 0.0;
		double SourceMassKg = 0.0;
		bool bRequestOnly = true;
		bool bCharacterDamageComputed = false;
	};

	GAME_API bool ValidateStructuralContactRequest(const FStructuralContactRequest& Request,
		EFailure& Failure);
	GAME_API bool BuildStructuralContactRequest(const FPointContactResult& Contact,
		const FCharacterPhysicsIdentity& Identity, uint64 EventSequence, uint64 MaterialToken,
		int32 Frame, const FVector3d& NormalAToB, const FVector3d& PointWorldM,
		double SourceMassKg, FStructuralContactRequest& Out, EFailure& Failure);

	struct FAdapterState
	{
		FEventStream Stream;
		FBodyLifetime Lifetime;
		uint64 NextSequence = 1;
	};

	GAME_API bool PublishStructuralContact(FAdapterState& State,
		const FCharacterPhysicsIdentity& Identity, const FPointContactResult& Contact,
		uint64 MaterialToken, int32 Frame, const FVector3d& NormalAToB,
		const FVector3d& PointWorldM, double SourceMassKg,
		FStructuralContactRequest& Out, EFailure& Failure);

	// --- Proposed SPF read-only audit export ---
	struct FSPFPhysicsAudit
	{
		FString Contract = TEXT("spf.character-audit.v1.proposed");
		uint64 CharacterId = 0;
		uint64 BodyId = 0;
		uint64 Generation = 0;
		uint64 EventSequence = 0;
		int32 Frame = 0;
		double MassKg = 0.0;
		FVector3d LinearMomentumKgMs = FVector3d::ZeroVector;
		FVector3d AngularMomentumKgM2s = FVector3d::ZeroVector;
		double LinearKineticEnergyJ = 0.0;
		bool bSpinEnergyKnown = false;
		bool bReadOnlyExport = true;
		bool bGameLinksSPF = false;
	};

	GAME_API bool ExportSPFAudit(const FAuthoritativeBodyPose& Pose, double MassKg,
		const FCharacterPhysicsIdentity& Identity, uint64 EventSequence, int32 Frame,
		FSPFPhysicsAudit& Out, EFailure& Failure);

	// --- Proposed WMS durable request (no provider in baseline) ---
	struct FWMSCharacterDurableRequest
	{
		FString Contract = TEXT("wms.character.v1.proposed");
		FString SchemaTag = TEXT("character.durable.v1");
		uint64 CharacterId = 0;
		uint64 BodyId = 0;
		uint64 GenerationRevision = 0;
		double Health = 0.0;
		bool bAlive = false;
		bool bProviderPresent = false;
		bool bTransientRagdollPersisted = false;
	};

	GAME_API bool BuildWMSCharacterDurableRequest(uint64 CharacterId, uint64 BodyId,
		uint64 GenerationRevision, double Health, bool bAlive,
		FWMSCharacterDurableRequest& Out, EFailure& Failure);

	// --- Budget/LOD proposal and lossless impulse transfer ---
	struct FCharacterLodProposal
	{
		int32 CharacterCount = 0;
		int32 ActiveBodyBudget = 0;
		int32 FullBodiesPerCharacter = 8;
		int32 FullRequiredBodies = 0;
		bool bExceedsBudget = false;
		int32 MaxFullBodiesPerCharacterThatFit = 0;
		int32 ProposedNearBodiesPerCharacter = 3;
		int32 ProposedMidBodiesPerCharacter = 2;
		int32 ProposedFarBodiesPerCharacter = 1;
		int32 ProposedNearTotalBodies = 0;
		bool bNearFitsBudget = false;
		int32 RemainingWorldReserveBodies = 0;
	};

	GAME_API FCharacterLodProposal ProposeCharacterLod(int32 CharacterCount, int32 ActiveBodyBudget,
		int32 FullBodiesPerCharacter = 8);

	GAME_API bool TransferImpulseLossless(const TArray<FVector3d>& SourceImpulsesKgMs,
		const TArray<double>& SourceMassesKg, const TArray<int32>& TargetGroups,
		int32 TargetBodyCount, TArray<FVector3d>& OutTargetImpulsesKgMs,
		TArray<double>& OutTargetMassesKg, double& OutResidualNs, EFailure& Failure);

	// --- SwordComponent adapter (reads real public types; proposed/default-OFF) ---
	struct FSwordContactConfig
	{
		double MassKg = 2.0;
		double Restitution = 0.2;
		double Friction = 0.5;
		uint64 MaterialToken = 1;
	};

	struct FSwordGeometry
	{
		double MassKg = 0.0;
		FVector3d COMLocalM = FVector3d::ZeroVector;
		FVector3d HalfExtentsM = FVector3d::ZeroVector;
		uint64 MaterialToken = 0;
		double Restitution = 0.0;
		double Friction = 0.0;
		bool bValid = false;
	};

	GAME_API bool ExtractSwordGeometry(const USwordComponent& Sword, const FSwordContactConfig& Config,
		FSwordGeometry& Out, EFailure& Failure);

	struct FSwordSwingState
	{
		bool bHasContact = false;
		FVector3d ContactPointWorldM = FVector3d::ZeroVector;
		FVector3d ContactNormalWorld = FVector3d(0.0, 0.0, 1.0);
		FVector3d WeaponTipVelocityMs = FVector3d::ZeroVector;
		FVector3d TargetVelocityMs = FVector3d::ZeroVector;
		double ClosingSpeedMs = 0.0;
	};

	GAME_API bool BuildSwordContactRequest(const FSwordGeometry& Geometry,
		const FSwordSwingState& Swing, const FCharacterPhysicsIdentity& Identity,
		uint64 EventSequence, FStructuralContactRequest& Out, EFailure& Failure);
}
