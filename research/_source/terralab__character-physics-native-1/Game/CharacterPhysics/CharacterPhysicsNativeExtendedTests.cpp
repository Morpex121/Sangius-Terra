#include "Misc/AutomationTest.h"
#include "CharacterPhysicsTypes.h"
#include "CharacterPhysicsJoints.h"
#include "CharacterPhysicsContact.h"
#include "CharacterPhysicsBalance.h"
#include "CharacterPhysicsTransition.h"
#include "CharacterPhysicsAI.h"
#include "CharacterPhysicsAdapters.h"
#include "Physics/PhysicalUnits.h"
#include "Runes/RunePhysicsTypes.h"
#include "World/WorldRulesData.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtChainSubsteps,
	"Game.CharacterPhysics.Native.Extended.Chain.SubstepTorqueActuatorLedger",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtChainSubsteps::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FReducedChainSpec Spec;
	Spec.LinkCount = 2;
	Spec.Links[0].MassKg = 1.0; Spec.Links[0].LinkLengthM = 0.3; Spec.Links[0].InertiaKgM2 = 0.09;
	Spec.Links[1].MassKg = 1.0; Spec.Links[1].LinkLengthM = 0.3; Spec.Links[1].InertiaKgM2 = 0.09;
	Spec.Joints[0].Kp = 100000.0; Spec.Joints[0].Kd = 10.0;
	Spec.Joints[0].bTorqueLimited = true; Spec.Joints[0].TorqueMaxNm = 5.0;
	Spec.Joints[0].bLimitEnabled = true; Spec.Joints[0].LimitMinRad = -0.5; Spec.Joints[0].LimitMaxRad = 0.5;
	Spec.Joints[1].Kp = 20.0; Spec.Joints[1].Kd = 2.0;
	const double Desired[MaxLinks] = {2.0, 0.1};
	FSubstepPolicy Policy;
	Policy.FixedDt = 1.0 / 60.0;
	Policy.MaxSubstepDt = 1.0 / 240.0;
	Policy.MaxSubsteps = 4;
	Policy.MaxGlobalTorqueNm = 220.0;
	FReducedChainState State;
	FActuatorLedger Ledger;
	EFailure Failure = EFailure::None;
	int32 Substeps = 0;
	TestTrue(TEXT("substep count 4"), ComputeSubstepCount(Policy.FixedDt, Policy, Substeps, Failure) && Substeps == 4);
	bool bStepsOk = true;
	for (int32 I = 0; I < 30; ++I)
	{
		FReducedChainState Next;
		bStepsOk = bStepsOk && StepReducedChain(Spec, Desired, State, Policy, Next, Ledger, Failure);
		State = Next;
	}
	TestTrue(TEXT("chain steps succeed"), bStepsOk && Failure == EFailure::None);
	TestTrue(TEXT("substeps executed ledger"), Ledger.SubstepsExecuted == 30 * 4);
	TestTrue(TEXT("torque saturation recorded"), Ledger.SaturatedSteps > 0);
	TestTrue(TEXT("actuator work ledger finite"), Ledger.bFinite && FMath::IsFinite(Ledger.SignedWorkJ));
	TestTrue(TEXT("joint limit clamp honored"), State.Q[0] <= 0.5 + 1.e-9 && Ledger.LimitImpulseNs > 0.0);
	// Fail-closed capacity: 0.2 s needs 48 substeps > 8, outputs/ledger untouched.
	FSubstepPolicy TooCoarse = Policy;
	TooCoarse.FixedDt = 0.2;
	TooCoarse.MaxSubsteps = 8;
	const FReducedChainState SentinelState = State;
	const double SentinelWork = Ledger.SignedWorkJ;
	FReducedChainState BadNext = SentinelState;
	BadNext.Q[0] = 12345.0;
	TestTrue(TEXT("too many substeps rejected Capacity"),
		!StepReducedChain(Spec, Desired, State, TooCoarse, BadNext, Ledger, Failure) && Failure == EFailure::Capacity);
	TestTrue(TEXT("failure leaves output and ledger untouched"),
		BadNext.Q[0] == 12345.0 && Ledger.SignedWorkJ == SentinelWork);
	const double BadDesired[MaxLinks] = {FMath::Sqrt(-1.0), 0.0};
	TestTrue(TEXT("NaN desired rejected"), !StepReducedChain(Spec, BadDesired, State, Policy, BadNext, Ledger, Failure)
		&& Failure == EFailure::InvalidInput);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtContact3D,
	"Game.CharacterPhysics.Native.Extended.Contact.EffectiveMassImpulseBoundedCorrection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtContact3D::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPointContactInput In;
	In.A.MassKg = 10.0; In.A.InverseInertiaDiag = FVector3d(1.0, 1.0, 1.0);
	In.A.COMWorldM = FVector3d(0.0, 0.0, 0.0); In.A.VelocityMs = FVector3d(0.0, 0.0, 1.0);
	In.B.MassKg = 5.0; In.B.InverseInertiaDiag = FVector3d(1.0, 1.0, 1.0);
	In.B.COMWorldM = FVector3d(0.0, 0.0, 1.0);
	In.PointWorldM = FVector3d(0.2, 0.0, 0.5);
	In.NormalAToB = FVector3d(0.0, 0.0, 1.0);
	In.Restitution = 0.0;
	In.Friction = 0.5;
	In.PenetrationM = 0.02;
	In.MaxCorrectionM = 0.01;
	In.Dt = 1.0 / 60.0;
	In.CorrectionReservationJ = 1000.0;
	In.bCorrectPosition = true;
	FPointContactResult Out;
	EFailure Failure = EFailure::None;
	const double EffMass = EffectiveMassAtPoint(In.A, In.B, In.PointWorldM, In.NormalAToB);
	TestTrue(TEXT("effective mass finite positive"), EffMass > 0.0 && FMath::IsFinite(EffMass));
	TestTrue(TEXT("contact solve succeeds"), SolvePointContact(In, Out, Failure) && Failure == EFailure::None);
	TestTrue(TEXT("normal impulse positive"), Out.NormalImpulseNs > 0.0);
	TestTrue(TEXT("momentum/angular residual tiny"),
		Out.MomentumResidualKgMs < 1.e-9 && Out.AngularResidualKgM2s < 1.e-9);
	TestTrue(TEXT("energy noncreation"), Out.EnergyAfterJ <= Out.EnergyBeforeJ + 1.e-12);
	TestTrue(TEXT("equal opposite impulse linear"),
		((Out.AAfter.VelocityMs - In.A.VelocityMs) * In.A.MassKg
			+ (Out.BAfter.VelocityMs - In.B.VelocityMs) * In.B.MassKg).Size() < 1.e-9);
	const double CorrectionSum = (Out.CorrectionA - Out.CorrectionB).Size();
	TestTrue(TEXT("bounded correction depth"), Out.bPositionCorrected && FMath::Abs(CorrectionSum - 0.01) < 1.e-12);
	TestTrue(TEXT("correction work funded"), Out.CorrectionWorkJ > 0.0 && Out.CorrectionWorkJ <= In.CorrectionReservationJ);
	TestTrue(TEXT("first body decelerates"), Out.AAfter.VelocityMs.Z < In.A.VelocityMs.Z);
	// Unfunded correction rejects without publishing output.
	In.CorrectionReservationJ = 0.0;
	FPointContactResult SentinelOut;
	SentinelOut.NormalImpulseNs = 123.0;
	const FPointContactResult Copy = SentinelOut;
	TestTrue(TEXT("unfunded correction rejected"), !SolvePointContact(In, SentinelOut, Failure)
		&& Failure == EFailure::Unfunded && SentinelOut.NormalImpulseNs == Copy.NormalImpulseNs);
	// Invalid inputs reject.
	FPointContactInput Bad = In;
	Bad.NormalAToB = FVector3d::ZeroVector;
	TestTrue(TEXT("zero normal rejected"), !SolvePointContact(Bad, SentinelOut, Failure)
		&& Failure == EFailure::InvalidInput);
	Bad = In;
	Bad.A.VelocityMs = FVector3d(FMath::Sqrt(-1.0), 0.0, 0.0);
	TestTrue(TEXT("NaN velocity rejected"), !SolvePointContact(Bad, SentinelOut, Failure)
		&& Failure == EFailure::InvalidInput);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtCCDFallback,
	"Game.CharacterPhysics.Native.Extended.CCD.SweptFallbackExplicit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtCCDFallback::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FSweptSlabResult R;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("slow move short of slab reports no hit"),
		SweepSphereThroughThinSlab(0.0, 0.08, 0.05, 5.0, 0.02, R, Failure) && !R.bHit);
	// Place start just before slab and move across with substepping.
	TestTrue(TEXT("fast move hits through substepped fallback"),
		SweepSphereThroughThinSlab(4.8, 5.4, 0.05, 5.0, 0.02, R, Failure) && R.bHit
		&& R.Fallback == ECcdFallback::Substepped && !R.bTunnelingGuaranteed);
	// Extremely fast move exceeds bounded substep capacity: explicit rejection, no guarantee.
	TestTrue(TEXT("excess substeps rejected explicitly"),
		SweepSphereThroughThinSlab(0.0, 100000.0, 0.05, 5.0, 0.02, R, Failure) == false
		&& Failure == EFailure::Capacity && R.Fallback == ECcdFallback::Rejected && !R.bTunnelingGuaranteed);
	TestTrue(TEXT("invalid geometry rejected"),
		SweepSphereThroughThinSlab(0.0, 1.0, 0.0, 5.0, 0.02, R, Failure) == false && Failure == EFailure::InvalidInput);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtGravityUpProjection,
	"Game.CharacterPhysics.Native.Extended.Balance.ArbitraryGravityZeroUpProjection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtGravityUpProjection::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FVector3d Up;
	bool bHasGravity = false;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("earth gravity up"), ResolveUpDirection(FVector3d(0.0, 0.0, -9.81), FVector3d(0.0, 1.0, 0.0), Up, bHasGravity, Failure)
		&& bHasGravity && (Up - FVector3d(0.0, 0.0, 1.0)).Size() < 1.e-12);
	TestTrue(TEXT("sideways local gravity up"), ResolveUpDirection(FVector3d(3.0, 0.0, 0.0), FVector3d(0.0, 0.0, 1.0), Up, bHasGravity, Failure)
		&& bHasGravity && (Up - FVector3d(-1.0, 0.0, 0.0)).Size() < 1.e-12);
	TestTrue(TEXT("zero g keeps fallback up"), ResolveUpDirection(FVector3d::ZeroVector, FVector3d(0.0, 1.0, 0.0), Up, bHasGravity, Failure)
		&& !bHasGravity && (Up - FVector3d(0.0, 1.0, 0.0)).Size() < 1.e-12);
	TestTrue(TEXT("zero g zero fallback fails closed"), !ResolveUpDirection(FVector3d::ZeroVector, FVector3d::ZeroVector, Up, bHasGravity, Failure)
		&& Failure == EFailure::InvalidInput);
	double Z = 0.2, Vz = -2.0;
	FRecoveryProjectionResult Diag;
	TestTrue(TEXT("excess projection rejected without write"), !ProjectGroundContact(0.25, 75.0, 1.0 / 240.0, 0.01, Z, Vz, Diag, Failure)
		&& Failure == EFailure::Unfunded && FMath::Abs(Z - 0.2) < 1.e-12 && FMath::Abs(Vz + 2.0) < 1.e-12);
	TestTrue(TEXT("bounded projection clamps with nonnegative impulse"), ProjectGroundContact(0.25, 75.0, 1.0 / 240.0, 0.1, Z, Vz, Diag, Failure)
		&& FMath::Abs(Z - 0.25) < 1.e-12 && Vz == 0.0 && Diag.ProjectionCount == 1
		&& Diag.LastNormalImpulseNs > 0.0 && Diag.MaxPenetrationM == 0.05);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtHandoff3DAndMagicLedger,
	"Game.CharacterPhysics.Native.Extended.Transition.Handoff3DAndMagicFieldSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtHandoff3DAndMagicLedger::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FAuthoritativeBodyPose Pose;
	Pose.bValid = true; Pose.Generation = 7;
	Pose.COMWorldM = FVector3d(1.0, 2.0, 3.0);
	Pose.VelocityMs = FVector3d(2.0, 0.0, -1.0);
	Pose.AngularMomentumWorld = FVector3d(0.0, 0.0, 1.5);
	FHandoffContract Contract;
	FHandoff3DResult Handoff;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("correct 3D handoff accepted"),
		HandoffAnimationToPhysics(Pose, 70.0, FVector3d(1.0, 1.0, 1.0), Contract, false, Handoff, Failure)
		&& Handoff.bAccepted && Handoff.VelocityJumpMs <= 1.e-9 && Handoff.PositionJumpM <= 1.e-9
		&& Handoff.MomentumErrorKgMs <= 1.e-9);
	TestTrue(TEXT("naive zero velocity detected"),
		HandoffAnimationToPhysics(Pose, 70.0, FVector3d(1.0, 1.0, 1.0), Contract, true, Handoff, Failure)
		&& !Handoff.bAccepted && Handoff.VelocityJumpMs > 1.0);
	FVisualBlend3DResult Blend;
	TestTrue(TEXT("visual blend keeps authority"),
		BlendPhysicsToVisual(Pose, FVector3d(1.0, 2.0, 3.0), FVector3d(1.4, 2.0, 3.0), 70.0, 0.1, 1.0 / 240.0,
			FVector3d::ZeroVector, false, Blend, Failure)
		&& Blend.VisualPositionJumpM <= 1.e-9 && Blend.AuthoritativeMomentumChangeKgMs <= 1.e-9
		&& Blend.BlendEndpointErrorM <= 1.e-9 && !Blend.bAuthorityMutated);
	TestTrue(TEXT("missing pose capture detected"),
		BlendPhysicsToVisual(Pose, FVector3d(1.4, 2.0, 3.0), FVector3d(1.4, 2.0, 3.0), 70.0, 0.1, 1.0 / 240.0,
			FVector3d::ZeroVector, true, Blend, Failure) && Blend.VisualPositionJumpM > 1.e-6);
	TestTrue(TEXT("injected visual impulse measured"),
		BlendPhysicsToVisual(Pose, FVector3d(1.0, 2.0, 3.0), FVector3d(1.4, 2.0, 3.0), 70.0, 0.1, 1.0 / 240.0,
			FVector3d(0.0, 0.0, 5.0), false, Blend, Failure) && Blend.AuthoritativeMomentumChangeKgMs > 1.e-6);

	FImpulseLedger Ledger;
	TestTrue(TEXT("magic without explicit source rejected"),
		!Ledger.Record(EImpulseKind::MagicField, 70.0, FVector3d(0.0, 0.0, 70.0), FVector3d::ZeroVector, 5.0, Failure)
		&& Failure == EFailure::Unfunded && Ledger.Events.Num() == 0);
	FMagicFieldImpulse Field;
	Field.SourceFieldId = 42; Field.MaterialToken = 3; Field.ImpulseNs = FVector3d(0.0, 0.0, 70.0);
	Field.bExplicitSourceChannel = true;
	FImpulseEventData Ev;
	TestTrue(TEXT("magic field impulse recorded"),
		ApplyMagicFieldImpulse(Ledger, 70.0, FVector3d::ZeroVector, Field, 5.0, Ev, Failure)
		&& Ev.Kind == EImpulseKind::MagicField && Ev.SourceFieldId == 42
		&& Ev.MomentumErrorKgMs <= 1.e-9 && Ev.EnergyLedgerErrorJ <= 1.e-9 && Ev.bExplicitSourceEvent);
	Field.bExplicitSourceChannel = false;
	TestTrue(TEXT("magic field source flag required"),
		!ApplyMagicFieldImpulse(Ledger, 70.0, FVector3d::ZeroVector, Field, 5.0, Ev, Failure)
		&& Failure == EFailure::Unfunded && Ledger.Events.Num() == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtAIObservableAndSelection,
	"Game.CharacterPhysics.Native.Extended.AI.ObservableAdmissibilityDeterministicSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtAIObservableAndSelection::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FObservablePhysicsFeatures Obs;
	Obs.bGrounded = true;
	Obs.AvailableAbilitiesMask = AbilityBits::Move | AbilityBits::Jump | AbilityBits::Dash
		| AbilityBits::DoubleJump | AbilityBits::Grapple | AbilityBits::Attack
		| AbilityBits::Recover | AbilityBits::Block | AbilityBits::Teleport;
	Obs.bTargetObserved = true;
	Obs.TargetDistanceM = 1.0;
	Obs.TargetPositionM = FVector3d(1.0, 0.0, 0.0);
	Obs.TargetVelocityMs = FVector3d::ZeroVector;
	FAIActionRequest Attack; Attack.ActionId = 10; Attack.Kind = EPhysicsActionKind::Attack;
	const FAIActionEvaluation AttackEval = EvaluateAction(Obs, Attack);
	TestTrue(TEXT("observed target in reach -> attack admissible"), AttackEval.bAdmissible && AttackEval.bUseful && AttackEval.Utility > 2.0);
	FObservablePhysicsFeatures Unobserved = Obs;
	Unobserved.bTargetObserved = false;
	const FAIActionEvaluation UnobsEval = EvaluateAction(Unobserved, Attack);
	TestTrue(TEXT("unobserved target -> attack inadmissible"),
		!UnobsEval.bAdmissible && UnobsEval.Reason == TEXT("target_unobserved"));
	FObservablePhysicsFeatures Busy = Obs;
	Busy.bActionInProgress = true;
	TestTrue(TEXT("action not observed complete -> inadmissible"), !EvaluateAction(Busy, Attack).bAdmissible);
	Busy.bObservedActionCompleted = true;
	TestTrue(TEXT("observed complete -> admissible"), EvaluateAction(Busy, Attack).bAdmissible);
	FObservablePhysicsFeatures Unbalanced = Obs;
	Unbalanced.BalanceAngleRad = 0.8;
	const FAIActionEvaluation AttackOff = EvaluateAction(Unbalanced, Attack);
	FAIActionRequest Recover; Recover.ActionId = 1; Recover.Kind = EPhysicsActionKind::Recover;
	const FAIActionEvaluation RecoverEval = EvaluateAction(Unbalanced, Recover);
	TestTrue(TEXT("loss of balance blocks attack, enables recover"),
		!AttackOff.bAdmissible && RecoverEval.bAdmissible && RecoverEval.bUseful && RecoverEval.Utility > 5.0);
	FObservablePhysicsFeatures StrongField = Obs;
	StrongField.bFieldDangerKnown = true;
	StrongField.FieldMagnitudeMs2 = 50.0;
	StrongField.LocalFieldAccelMs2 = FVector3d(0.0, 0.0, 50.0);
	FAIActionRequest Dash; Dash.ActionId = 2; Dash.Kind = EPhysicsActionKind::Dash;
	FAIActionRequest Block; Block.ActionId = 3; Block.Kind = EPhysicsActionKind::Block;
	TestTrue(TEXT("strong field forbids dash"), !EvaluateAction(StrongField, Dash).bAdmissible);
	TestTrue(TEXT("strong field makes block useful"), EvaluateAction(StrongField, Block).bUseful);
	TArray<FAIActionRequest> FieldChoice;
	FieldChoice.Add(Dash); FieldChoice.Add(Block);
	FAISelectionConfig Cfg;
	FAISelectionResult Sel;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("strong field selection picks alternative"),
		SelectActionLimitedHorizon(StrongField, FieldChoice, Cfg, Sel, Failure)
		&& Sel.bFound && Sel.SelectedIndex == 1 && Sel.SelectedKind == EPhysicsActionKind::Block);
	// Unknown field must not be read: identical utility for hidden large magnitude.
	FObservablePhysicsFeatures UnknownField = Obs;
	UnknownField.bFieldDangerKnown = false;
	UnknownField.FieldMagnitudeMs2 = 999.0;
	TestTrue(TEXT("unknown field unavailable ignored"),
		EvaluateAction(UnknownField, Dash).Utility == EvaluateAction(Obs, Dash).Utility
		&& EvaluateAction(UnknownField, Dash).bAdmissible);
	// Deterministic tie-break: lower ActionId wins equal utility.
	FAIActionRequest MoveA; MoveA.ActionId = 5; MoveA.Kind = EPhysicsActionKind::Move;
	FAIActionRequest MoveB; MoveB.ActionId = 3; MoveB.Kind = EPhysicsActionKind::Move;
	TArray<FAIActionRequest> Ties;
	Ties.Add(MoveA); Ties.Add(MoveB);
	FAISelectionResult TieSel;
	TestTrue(TEXT("tie break deterministic lower ActionId"),
		SelectActionLimitedHorizon(Obs, Ties, Cfg, TieSel, Failure)
		&& TieSel.bFound && TieSel.SelectedIndex == 1 && TieSel.SelectedActionId == 3);
	FAISelectionResult SameSel;
	TestTrue(TEXT("same rules reproducible"),
		SelectActionLimitedHorizon(Obs, Ties, Cfg, SameSel, Failure)
		&& SameSel.SelectedIndex == TieSel.SelectedIndex && SameSel.SelectedUtility == TieSel.SelectedUtility);
	TArray<FAIActionRequest> TooMany;
	for (int32 I = 0; I < 9; ++I) { TooMany.Add(MoveA); }
	TestTrue(TEXT("bounded candidates rejected over cap"),
		!SelectActionLimitedHorizon(Obs, TooMany, Cfg, Sel, Failure) && Failure == EFailure::Capacity);
	TArray<FTrajectorySample> Traj;
	TestTrue(TEXT("short trajectory forecast finite"),
		ForecastShortTrajectory(FVector3d(0.0, 0.0, 10.0), FVector3d(1.0, 0.0, 0.0), FVector3d(0.0, 0.0, -G0),
			1.0 / 60.0, 4, Traj, Failure) && Traj.Num() == 4 && FMath::IsFinite(Traj[3].PositionM.Z));
	TestTrue(TEXT("forecast step cap rejected"),
		!ForecastShortTrajectory(FVector3d::ZeroVector, FVector3d::ZeroVector, FVector3d::ZeroVector,
			1.0 / 60.0, 65, Traj, Failure) && Failure == EFailure::Capacity);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtAdaptersLifecycle,
	"Game.CharacterPhysics.Native.Extended.Adapters.GenerationDedupVisualSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtAdaptersLifecycle::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FBodyLifetime Life;
	Life.Spawn(11);
	const uint64 Gen1 = Life.Generation;
	FEventStream Stream;
	TestTrue(TEXT("first event accepted"), Stream.TryAccept(11, Gen1, 1));
	TestFalse(TEXT("duplicate rejected"), Stream.TryAccept(11, Gen1, 1));
	TestTrue(TEXT("next sequence accepted"), Stream.TryAccept(11, Gen1, 2));
	TestFalse(TEXT("stale generation rejected"), Stream.TryAccept(11, Gen1 - 1, 3));
	TestFalse(TEXT("foreign body rejected"), Stream.TryAccept(99, Gen1, 3));
	Life.Respawn();
	TestTrue(TEXT("respawn increments generation"), Life.Generation == Gen1 + 1 && Life.IsCurrent(11, Life.Generation));
	TestFalse(TEXT("old generation no longer current"), Life.IsCurrent(11, Gen1));
	TestTrue(TEXT("new generation stream resets sequence"), Stream.TryAccept(11, Life.Generation, 1));
	Life.Retire();
	TestFalse(TEXT("retired body not current"), Life.IsCurrent(11, Life.Generation));
	FAuthoritativeBodyPose Pose;
	Pose.bValid = true; Pose.Generation = Gen1; Pose.COMWorldM = FVector3d(0.5, 0.0, 0.9);
	FVisualPoseSnapshot Snap;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("snapshot built read-only"), BuildVisualPoseSnapshot(Pose, 11, 11, 1, 0.25, Snap, Failure)
		&& Snap.bReadOnly && Snap.Samples.Num() == 1 && Snap.Generation == Gen1);
	TArray<FVisualPoseSample> Consumed;
	double Blend = 0.0;
	TestTrue(TEXT("consumer reads matching generation"), ConsumeVisualPose(Snap, Gen1, Consumed, Blend, Failure)
		&& Consumed.Num() == 1 && Blend == 0.25);
	TestTrue(TEXT("consumer rejects stale generation"), !ConsumeVisualPose(Snap, Gen1 + 1, Consumed, Blend, Failure)
		&& Failure == EFailure::OutOfRange);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtAdaptersRequests,
	"Game.CharacterPhysics.Native.Extended.Adapters.StructuralContactSPFWMSAndSword",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtAdaptersRequests::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	FPointContactInput In;
	In.A.MassKg = 10.0; In.A.InverseInertiaDiag = FVector3d(1.0, 1.0, 1.0);
	In.A.COMWorldM = FVector3d(0.0, 0.0, 0.0); In.A.VelocityMs = FVector3d(0.0, 0.0, 1.0);
	In.B.MassKg = 5.0; In.B.InverseInertiaDiag = FVector3d(1.0, 1.0, 1.0);
	In.B.COMWorldM = FVector3d(0.0, 0.0, 1.0);
	In.PointWorldM = FVector3d(0.2, 0.0, 0.5);
	In.NormalAToB = FVector3d(0.0, 0.0, 1.0);
	FPointContactResult Contact;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("contact prerequisite"), SolvePointContact(In, Contact, Failure));
	FAdapterState State;
	State.Lifetime.Spawn(7);
	FCharacterPhysicsIdentity Id;
	Id.CharacterId = 100; Id.BodyId = 7; Id.Generation = State.Lifetime.Generation;
	FStructuralContactRequest Req;
	TestTrue(TEXT("publish contact request"),
		PublishStructuralContact(State, Id, Contact, 1, 12, In.NormalAToB, In.PointWorldM, 10.0, Req, Failure)
		&& Req.EventSequence == 1 && Req.bRequestOnly && !Req.bCharacterDamageComputed
		&& Req.NormalImpulseNs > 0.0);
	const uint64 LastSeq = State.Stream.LastSequence;
	TestTrue(TEXT("first publish sequence is 1"), LastSeq == 1);
	State.Lifetime.Respawn();
	TestTrue(TEXT("stale identity rejected without sequence mutation"),
		!PublishStructuralContact(State, Id, Contact, 1, 13, In.NormalAToB, In.PointWorldM, 10.0, Req, Failure)
		&& State.Stream.LastSequence == LastSeq);
	FStructuralContactRequest BadReq = Req;
	BadReq.bCharacterDamageComputed = true;
	TestFalse(TEXT("double damage request rejected"), ValidateStructuralContactRequest(BadReq, Failure)
		&& Failure == EFailure::InvalidInput);
	FAuthoritativeBodyPose Pose;
	Pose.bValid = true; Pose.Generation = State.Lifetime.Generation; Pose.VelocityMs = FVector3d(2.0, 0.0, 0.0);
	FCharacterPhysicsIdentity ValidId;
	ValidId.CharacterId = 100; ValidId.BodyId = 7; ValidId.Generation = State.Lifetime.Generation;
	FSPFPhysicsAudit Audit;
	TestTrue(TEXT("SPF audit read-only"),
		ExportSPFAudit(Pose, 70.0, ValidId, 1, 12, Audit, Failure)
		&& Audit.bReadOnlyExport && !Audit.bGameLinksSPF && Audit.LinearMomentumKgMs.X == 140.0);
	FWMSCharacterDurableRequest Wms;
	TestTrue(TEXT("WMS durable request excludes transient ragdoll"),
		BuildWMSCharacterDurableRequest(100, 7, 2, 100.0, true, Wms, Failure)
		&& !Wms.bProviderPresent && !Wms.bTransientRagdollPersisted && Wms.SchemaTag == TEXT("character.durable.v1"));
	TestFalse(TEXT("WMS rejects invalid identity"), BuildWMSCharacterDurableRequest(0, 7, 2, 100.0, true, Wms, Failure)
		&& Failure == EFailure::InvalidInput);
	// Sword adapter: pure geometry -> structural request (no damage computed).
	FSwordGeometry Geo;
	Geo.bValid = true; Geo.MassKg = 2.0; Geo.HalfExtentsM = FVector3d(0.03, 0.03, 0.5);
	Geo.COMLocalM = FVector3d::ZeroVector;
	Geo.MaterialToken = 1; Geo.Restitution = 0.2; Geo.Friction = 0.5;
	FSwordSwingState Swing;
	Swing.bHasContact = true; Swing.ContactPointWorldM = FVector3d(1.0, 0.0, 1.0);
	Swing.ContactNormalWorld = FVector3d(0.0, 0.0, 1.0); Swing.ClosingSpeedMs = 5.0;
	FStructuralContactRequest SwordReq;
	TestTrue(TEXT("sword contact request built from real-type geometry"),
		BuildSwordContactRequest(Geo, Swing, ValidId, 1, SwordReq, Failure)
		&& SwordReq.bRequestOnly && !SwordReq.bCharacterDamageComputed
		&& FMath::Abs(SwordReq.NormalImpulseNs - 12.0) < 1.e-12
		&& FMath::Abs(SwordReq.WorkJ - 25.0) < 1.e-12
		&& FMath::Abs(SwordReq.DissipationJ - 24.0) < 1.e-12);
	Swing.bHasContact = false;
	TestFalse(TEXT("sword without contact rejected"), BuildSwordContactRequest(Geo, Swing, ValidId, 1, SwordReq, Failure)
		&& Failure == EFailure::InvalidInput);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtBudgetLod,
	"Game.CharacterPhysics.Native.Extended.Adapters.BudgetLodAndLosslessImpulseTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtBudgetLod::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	const FCharacterLodProposal P = ProposeCharacterLod(50, WorldRules::ActiveBodyBudget);
	TestTrue(TEXT("active budget is 350"), WorldRules::ActiveBodyBudget == 350);
	TestTrue(TEXT("50x8=400 exceeds budget"), P.FullRequiredBodies == 400 && P.bExceedsBudget);
	TestTrue(TEXT("near 3 bodies per character fits budget"), P.ProposedNearTotalBodies == 150 && P.bNearFitsBudget
		&& P.RemainingWorldReserveBodies == 200 && P.MaxFullBodiesPerCharacterThatFit == 7);
	TArray<FVector3d> Imps;
	Imps.Add(FVector3d(1.0, 0.0, 0.0)); Imps.Add(FVector3d(2.0, 0.0, 0.0));
	Imps.Add(FVector3d(0.0, 3.0, 0.0)); Imps.Add(FVector3d(0.0, 0.0, 4.0));
	TArray<double> Masses;
	Masses.Add(1.0); Masses.Add(2.0); Masses.Add(3.0); Masses.Add(4.0);
	TArray<int32> Groups;
	Groups.Add(0); Groups.Add(1); Groups.Add(0); Groups.Add(1);
	TArray<FVector3d> TargetImps;
	TArray<double> TargetMasses;
	double Residual = 0.0;
	EFailure Failure = EFailure::None;
	TestTrue(TEXT("lossless impulse transfer"),
		TransferImpulseLossless(Imps, Masses, Groups, 2, TargetImps, TargetMasses, Residual, Failure)
		&& Residual < 1.e-12 && TargetImps.Num() == 2
		&& FMath::Abs(TargetImps[0].X - 1.0) < 1.e-12 && FMath::Abs(TargetImps[0].Y - 3.0) < 1.e-12
		&& FMath::Abs(TargetImps[1].X - 2.0) < 1.e-12 && FMath::Abs(TargetImps[1].Z - 4.0) < 1.e-12
		&& FMath::Abs(TargetMasses[0] - 4.0) < 1.e-12 && FMath::Abs(TargetMasses[1] - 6.0) < 1.e-12);
	TArray<int32> BadGroups;
	BadGroups.Add(0); BadGroups.Add(2); BadGroups.Add(0); BadGroups.Add(1);
	const int32 SentinelNum = TargetImps.Num();
	TestTrue(TEXT("invalid group rejected untouched"),
		!TransferImpulseLossless(Imps, Masses, BadGroups, 2, TargetImps, TargetMasses, Residual, Failure)
		&& Failure == EFailure::InvalidInput && TargetImps.Num() == SentinelNum);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharPhysExtUnitsBoundary,
	"Game.CharacterPhysics.Native.Extended.Units.SIBoundaryAndParkourTuning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharPhysExtUnitsBoundary::RunTest(const FString&)
{
	using namespace CharacterPhysicsNative;
	TestTrue(TEXT("SI cm boundary"), PhysicalUnits::CmToM(100.0) == 1.0
		&& PhysicalUnits::MToCm(1.0) == 100.0 && PhysicalUnits::ImpulseToSI(100.0) == 1.0);
	TestTrue(TEXT("StandardGravity matches G0"), PhysicalUnits::StandardGravity == G0);
	TestTrue(TEXT("Shift dash 1200 cm/s == 12 m/s"), RunePhysicsTuning::ShiftDashUU == 1200.0f
		&& FMath::Abs(RunePhysicsTuning::MetersPerSecondToUECmPerSecond(12.0f) - RunePhysicsTuning::ShiftDashUU) < 1.e-3f);
	TestTrue(TEXT("jump 620 cm/s == 6.2 m/s"), FMath::Abs(RunePhysicsTuning::MetersPerSecondToUECmPerSecond(6.2f) - 620.0f) < 1.e-3f);
	TestTrue(TEXT("fixed step 1/60"), FMath::Abs(RunePhysicsTuning::FixedStepSeconds - 1.0f / 60.0f) < 1.e-7f);
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
