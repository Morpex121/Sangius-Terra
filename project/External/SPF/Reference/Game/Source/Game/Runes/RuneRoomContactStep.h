#pragma once

#include "CoreMinimal.h"
#include "RuneRoomContact.h"
#include "RuneRoomOccupiedContact.h"

/** Pure candidate construction; never publication/commit authority. */
namespace RuneRoomContactStep
{
constexpr uint64 IntegrationWorkLimit = 16777216;
constexpr uint64 AdmissionAndMotionUnits = 65536;
constexpr uint64 AdvanceFreeUnits = 1048576;
constexpr uint64 EnergyAuditUnits = 32768;
constexpr uint64 PublicationUnits = 4096;

enum class EFailure : uint8
{
    None, InvalidInput, WorkLimit, Geometry, ContactRequired, TemporalResolution,
    UnsupportedMotion, Conditioning, Convergence, Conservation,
    PairNotImplemented, ImpactNotImplemented, SustainedNotImplemented, Accuracy, Capacity
};
enum class EBranch : uint8 { SeparatedFlight, Pair, Impact, Sustained };

struct FScalarEnclosure
{
    double Lower = 0, Upper = 0;
};
struct FVectorEnclosure
{
    FVector3d Lower = FVector3d::ZeroVector, Upper = FVector3d::ZeroVector;
};
struct FInverseEnclosure
{
    FScalarEnclosure Entries[3][3];
    double InducedOneNormUpper = 0;
    FVectorEnclosure Solution;
    uint64 IntegrationUnits = 0;
    bool bHasSolution = false;
};
constexpr uint64 InverseEnclosureUnits = 65536;

/** IMPLEMENTED_UNVERIFIED fixed full-tensor primitive, not an impact admission/caller certificate.
 * A is the exact real symmetric matrix [[XX,XY,XZ],[XY,YY,YZ],[XZ,YZ,ZZ]] whose six
 * supplied binary64 values are promoted exactly, NOT a diagonal approximation or an estimate
 * of an unrounded inertia construction. Entries enclose every exact entry of A^-1 and
 * 0 < InducedOneNormUpper < infinity bounds its induced 1-norm. Optional RHS specifies the
 * closed Cartesian box of real vectors [Lower,Upper]; Solution encloses A^-1*b for EVERY b
 * in that box. Null RHS leaves bHasSolution false and Solution zero. No rounded solve used.
 * Strict positive lower bounds on A00, det(A[0:2,0:2]) and det(A) certify SPD by Sylvester.
 * Outward cofactors/determinant then adjugate division enclose the inverse; denominators must
 * exclude zero. Outward ||A||1*||A^-1||1 must not exceed unchanged RigidBody::MaxCondition.
 * Overflow, uncertain positivity, near singularity or nonfinite enclosure rejects; no epsilon,
 * tolerance widening, iteration, exception fallback or hidden exact-construction assertion.
 * Requires IEEE binary64 nearest rounding, gradual underflow, strict scalar evaluation honoring
 * volatile stores (no reassociation/contraction); rejects advertised fast math and probes rounding,
 * underflow and adjacent values. Native/compiler parity remains unverified, not established by
 * these runtime probes. The primitive does not certify rotated-inertia construction uncertainty,
 * physical inertia SPD, coupled impact/heat/state error, stone fit or authority. A later caller
 * must separately enclose rotation/construction uncertainty or restrict its construction regime.
 * Precharge 65536 on SAME monotonic IntegrationUsed<=16777216, checked subtraction before add;
 * no reset. <=128 interval primitives at256 logical units (including all endpoint arithmetic,
 * validation, finite checks, nextafter, min/max and dispatch) +32768 scalar/loop/copy/gate units.
 * Actual maximum: 27 cofactor, 5 determinant, 9 division, 18 norm-add, 1 condition-multiply,
 * 18 optional RHS primitives =78; <=128 also covers fixed environment probes. Fixed stack 3x3,
 * bounded loops only, no allocations/UObjects/source or authority scans; tariff is not time.
 * Tensor, optional RHS pointee, Out, IntegrationUsed and Failure must be pairwise disjoint,
 * stable and caller-serialized. No alias recovery; these are caller preconditions. On failure
 * only Failure and reserved work debit may change; Out is published once on complete success.
 * No StageStep wiring, impact/grid admission change, geometry debit or commit authority.
 */
GAME_API bool EncloseTensorInverse(const RuneRoomRigidBody::FTensor& Tensor,
    const FVectorEnclosure* RHS, uint64& IntegrationUsed, FInverseEnclosure& Out, EFailure& Failure);
struct FFixedImpulsePoint
{
    FVectorEnclosure PositionM;
    FVector3d ImpulseNs = FVector3d::ZeroVector;
    FVector3d TangentImpulseNs = FVector3d::ZeroVector;
};
struct FFixedImpulsePointBounds
{
    FVectorEnclosure InitialVelocityMs, FinalVelocityMs;
    FScalarEnclosure MidpointWorkJ, TangentMidpointWorkJ;
};
struct FFixedImpulseBounds
{
    FVectorEnclosure FinalVelocityMs, FinalAngularMomentumNms, InitialOmegaRadS, FinalOmegaRadS;
    FVectorEnclosure VelocityResidualMs, AngularMomentumResidualNms, OmegaResidualRadS;
    FVectorEnclosure ShellImpulseNs, ShellAngularImpulseNms;
    FScalarEnclosure KineticBeforeJ, KineticAfterJ, KineticChangeJ;
    FScalarEnclosure MidpointWorkJ, TangentMidpointWorkJ, WorkKineticResidualJ;
    uint64 IntegrationUnits = 0;
};
constexpr int32 MaxFixedImpulsePoints = 14;
constexpr uint64 FixedImpulseBoundsUnits = 262144, FixedImpulsePointBoundsUnits = 131072;

/** IMPLEMENTED_UNVERIFIED pure enclosure primitive, NOT an impact admission or policy gate.
 * For identity Q and exact supplied binary64 BodyInertia/mass/initial state, encloses the real
 * fixed-impulse construction for EVERY independent point in each supplied closed box. All
 * impulses (including the caller-declared tangential portion) are fixed exact binary64 vectors.
 * L*=L0+sum((x-COM) cross J), v*=v0+sum(J)/m, omega*=A^-1 L*. I64 inverse
 * is called once on the SAME ledger. Every final point velocity uses the SAME aggregate L*
 * box, retaining cross-point uncertainty (dependency loss may enlarge but never narrow it).
 * Midpoint J dot (v0+v*+(omega0+omega*) cross (x-COM))/2 and kinetic energy
 * are recomputed outward. Residual boxes are Rounded minus exact construction, NOT corrections.
 * Does not validate geometry/provenance/complete set, exact predicate zero, material, impulse
 * decomposition, restitution/slip/complementarity, exchange tolerances, energy sign or heat.
 * No success here authorizes admission; SolveImpact separately owns all admission/policy gates.
 * Up to14 points; Points and PointBounds are caller-reserved arrays of Count entries, no heap.
 * All input/output arrays, states, ledger and Failure must be disjoint, stable, serialized.
 * PointBounds is disposable scratch, may be dirty on failure; Out unchanged on failure.
 * Precharge262144+Count*131072 plus I64's65536, shared16777216 ceiling, no geometry debit.
 * Each point across both traversals uses <256 interval primitives at256 units plus65536
 * scalar/loop/copy units. Fixed allowance covers <512 interval primitives and131072 scalar
 * units; I64 work additional. All interval assumptions and unverified native parity of I64 apply.
 */
GAME_API bool EncloseFixedImpulseConstruction(const RuneRoomRigidBody::FMassProperties& Mass,
    const RuneRoomRigidBody::FState& Initial, const RuneRoomRigidBody::FState& Rounded,
    const FVector3d& RoundedOmegaRadS, const FVector3d& ReferenceM,
    const FFixedImpulsePoint* Points, int32 Count, FFixedImpulsePointBounds* PointBounds,
    uint64& IntegrationUsed, FFixedImpulseBounds& Out, EFailure& Failure);

struct FInput
{
    const RuneRoomOccupiedContact::FBoundary* Boundary = nullptr;
    RuneRoomRigidBody::FState Initial;
    RuneRoomContact::FPlane Planes[6];
    int32 BodyCount = 1;
    EBranch Branch = EBranch::SeparatedFlight;
};
struct FSettings
{
    double H = 0;
    FVector3d GravityMs2 = FVector3d::ZeroVector;
};
struct FResult
{
    RuneRoomRigidBody::FState End;
    double AdvancedSeconds = 0, FreeFlightResidualJ = 0;
    double ImpactDissipationJ = 0, FrictionWorkJ = 0, SustainedResidualJ = 0;
    double HeatJ = 0, ConstraintJ = 0, CorrectionReservationJ = 0, ShellWorkJ = 0;
    FVector3d ShellImpulseNs = FVector3d::ZeroVector;
    FVector3d ShellAngularImpulseNms = FVector3d::ZeroVector;
    double WholeIntervalLowerGap[6] = {};
    double TranslationTravelUpperM = 0, OrientationTravelUpperM = 0;
    uint64 GeometryUnits = 0, IntegrationUnits = 0;
    bool bWholeIntervalSeparated = false, bFullStep = false;
    bool bNoSpinIdentityRegime = false, bUniversalRotationRegime = false, bEnergyAudited = false;
    bool bCommitAuthority = false;
};

enum class EEventStatus : uint8 { NoEventCertified, InitiallyContacting, EventBracket };
struct FEventMotionEnclosure
{
    FVectorEnclosure COMWorldM;
    FVectorEnclosure VelocityMs;
    FScalarEnclosure PlaneGapM[6];
};
struct FEventBracket
{
    EEventStatus Status = EEventStatus::NoEventCertified;
    RuneRoomOccupiedContact::FShellSeparation InitialBinding;
    RuneRoomRigidBody::FState Initial;
    RuneRoomContact::FPlane Planes[6];
    FSettings Settings;
    FEventMotionEnclosure Motion;
    double LowerSeconds = 0, UpperSeconds = 0;
    uint8 PossiblePlaneMask = 0, CertifiedUpperPlaneMask = 0;
    uint32 Refinements = 0, IntervalEvaluations = 0;
    uint64 GeometryUnits = 0, IntegrationUnits = 0;
    EFailure ImpactConsumption = EFailure::ImpactNotImplemented;
    EFailure SustainedIntegration = EFailure::SustainedNotImplemented;
    bool bCommitAuthority = false;
};

/** IMPLEMENTED_UNVERIFIED event evidence ONLY; does not advance or consume contact.
 * Motion encloses COM, velocity and six minimum gaps throughout [LowerSeconds,UpperSeconds]
 * using the same outward ballistic polynomial. It is not a contact point/manifold or permission
 * to choose an endpoint as touching. No time is consumed by constructing this evidence.
 * Event means the first nonpositive exact binary-input shell polynomial under identity/no-spin
 * ballistic translation. This is not a rounded AdvanceFree state, exact zero, patch or manifold.
 * Group translation as COM + (v*t + g*((0.5*t)*t)); interval operations round outward.
 * InitialBinding encloses the real occupied topology minimum, not a box replacement. Uniform
 * translation adds the same plane polynomial to every corner; hence the minimum translates too.
 * Initial contact requires ClassifyNonpenetratingShell exact classification, not interval equality.
 * InitiallyContacting: lower=upper=0, masks identify exactly touching initial planes, no overlap.
 * NoEventCertified: lower=upper=H and every plane strictly positive throughout [0,H].
 * EventBracket: every plane strictly positive on [0,lower], at least one plane certified
 * nonpositive at upper. PossiblePlaneMask retains ALL planes not excluded on [lower,upper];
 * it is NOT an exact simultaneous mask. CertifiedUpperPlaneMask identifies upper sign proofs.
 * Left-first interval subdivision excludes every earlier interval, including reversal/interior
 * minima; same-sign endpoints are never a no-event certificate. Uncertain tangencies fail.
 * At most 48 splits / 64 interval evaluations, fixed 49-entry stack; no source rescan or
 * AdvanceFree in refinement. Width <= H/65536 is required, not permission to guess a root.
 * Precharge 4194304 units: <=128 six-plane evaluations, each <=64 interval primitives at
 * 96 units plus 8192 scalar/dispatch units (<2097152); admission, stack, provenance copies
 * and publication allowance <2097152. Geometry charges its single classification separately
 * on the SAME external ledger. No ledger reset, allocation, authority recheck or state changes.
 * One evidence search performs zero event transitions (32-event room cap remains caller-owned).
 * Requires the same strict binary64 environment as StageStep; native parity remains unverified.
 * Failure leaves Out unchanged, except Failure and external work debits. Inputs/Out/ledgers
 * must be disjoint and serialized. Impact consumption and sustained integration NOT_IMPLEMENTED.
 */
GAME_API bool FindFirstEvent(const FInput& Input, const FSettings& Settings,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FEventBracket& Out, EFailure& Failure);

struct FImpactPoint
{
    double NormalNs = 0, TangentUNs = 0, TangentVNs = 0, TargetMs = 0;
};
struct FImpactScratch
{
    RuneRoomOccupiedContact::FShellQueryScratch Query;
    RuneRoomOccupiedContact::FShellPatchBlock Patches[RuneRoomOccupiedContact::MaxShellBlocks];
    FImpactPoint Points[RuneRoomOccupiedContact::MaxShellPointSlots];
    FFixedImpulsePoint FixedPoints[MaxFixedImpulsePoints];
    FFixedImpulsePointBounds FixedPointBounds[MaxFixedImpulsePoints];
    FFixedImpulseBounds FixedBounds;
};
constexpr SIZE_T ImpactScratchBytes = sizeof(FImpactScratch);
constexpr SIZE_T ImpactScratchAlignment = alignof(FImpactScratch);
struct FImpactResult
{
    RuneRoomRigidBody::FState End;
    RuneRoomOccupiedContact::FShellSeparation Binding;
    FVector3d ReferenceM = FVector3d::ZeroVector;
    FVector3d ShellImpulseNs = FVector3d::ZeroVector, ShellAngularImpulseNms = FVector3d::ZeroVector;
    double KineticBeforeJ = 0, KineticAfterJ = 0, ImpulseWorkJ = 0;
    double DissipationJ = 0, UnroutedHeatJ = 0, FrictionWorkJ = 0, EnergyResidualJ = 0;
    double ConstraintJ = 0, CorrectionReservationJ = 0, AdvancedSeconds = 0;
    FScalarEnclosure ExactKineticChangeJ, ExactImpulseWorkJ, ExactFrictionWorkJ, UnassignedHeatJ;
    double MomentumErrorUpperNs = 0, AngularErrorUpperNms = 0, OmegaErrorUpperRadS = 0;
    int32 Blocks = 0, Points = 0, Passes = 0;
    uint64 GeometryUnits = 0, IntegrationUnits = 0;
    bool bExactConstructionAdmitted = false, bEnergyAudited = false;
    bool bFullStep = false, bCommitAuthority = false;
};
/** IMPLEMENTED_UNVERIFIED pure initial-contact candidate; no event bracket input or time consumed.
 * Complete QueryNonpenetratingShell on this supplied pose/six planes and SAME geometry ledger.
 * Admission requires Q=(0,0,0,+/-1) and fixed canonical axis plane order. Original canonical
 * SI O/S/ownCOM bits are retained; no grid, projection, offset change or coordinate epsilon.
 * Occupied query normals point outward from the admitted region; staging validates that binding
 * then negates normals in private scratch to get inward constraint impulse directions.
 * Query exact predicate zero/no overlap/full provenance is authoritative. PositionM is only the
 * rounded PGS representative, never an exact coordinate; every complete query point box feeds
 * I65 with final accumulated fixed J and separate JT. Nonidentity fails Accuracy.
 * I65 initial/final velocities plus rounded-candidate inverse/residual hulls must certify every
 * point's restitution branches (including both sides of -0.2), complementarity, Coulomb and slip.
 * Uncertain slip threshold straddles fail Accuracy. Norm sqrt guesses are accepted only after
 * outward squared endpoint inequalities prove the bracket; division requires positive lower bound.
 * All queried blocks/points retained; no geometric point coalescing across sections/stars.
 * Certified per-block friction/restitution used, including nonzero stone friction; eight accumulated
 * PGS passes share full tensor state. Final normal, Coulomb disk and slip direction gates apply.
 * Caller reserves ImpactScratchBytes/Alignment PLUS allocator overhead/primitive allowance in
 * existing pool and allocates outside call; scratch is disposable. No heap/source-sized stack.
 * ALL inputs, Out and ledgers must be disjoint from scratch and each other, caller serialized.
 * Precharge fixed 262144 integration units before admission/query dispatch; after query reject
 * unfitting count then precharge 1179648 per retained point before any response/copy loop.
 * Per point: eight visits *131072 (<=24 bounded SPD primitives at4096 plus32768 scalar units)
 * +131072 initialization/final residual/audit allowance. Kernel primitive includes validation,
 * factor/inverse/residual loops; ApplyImpulse includes its two energy calls. Fixed allowance
 * includes independent energy/omega/tensor audit, binding publication and six plane validation.
 * Additional certificate precharge262144+Count*262144 before response/copy loops covers <=512
 * interval primitives at256 and131072 scalar/branch/copy units per point; fixed allowance covers
 * <=512 interval primitives plus131072 scalar/validation/publication units. This includes all
 * norm square verification, threshold branches, residual hulls, shell exchange and heat gates.
 * I65 additionally charges262144+Count*131072 and its I64 inverse65536 on this SAME ledger;
 * rounded-candidate inverse adds65536. No old tariffs reduced. Total=917504+Count*1572864;
 * fresh ledger admits at most10 complete points (I65 itself retains its14-point hard bound).
 * Shared monotonic limits remain16777216 each; no retry/reset, no source count truncation.
 * Scratch contains actual sizeof(FFixedImpulsePoint)*14 + sizeof(FFixedImpulsePointBounds)*14
 * + sizeof(FFixedImpulseBounds) additional members, with actual padded sizeof/alignof exposed
 * by ImpactScratchBytes/Alignment, not a guessed ABI size. Caller pays those exact constants.
 * Logical tariff is not measured time/native compiler parity. No room/pair/rest wiring.
 * Shell exchange uses the same point boxes about ReferenceM. Supremum P/L errors must meet
 * unchanged policies using conservative lower activity bounds; original scalar gates also remain.
 * All-input work/kinetic/friction audits and true rounded-candidate energy require noncreation.
 * Additional energy residual gates use the conservative0.01J policy floor, never a larger gate.
 * Heat is at most the certified physical decrease; UnassignedHeatJ explicitly retains uncertainty
 * and must pass the unchanged energy policy (also checked for rounded state), not fake heat.
 * UnroutedHeatJ is NOT section temperature/uniform heat publication; routing remains caller work.
 * Failure leaves Out unchanged except Failure/external debits; StageStep impact stays NOT_IMPLEMENTED.
 */
/** Pure staging API for the supported initial, fixed-axis identity-impact candidate domain.
 * Delegates to the sole SolveImpact calculation path. Uses caller-owned pre-reserved Scratch and
 * monotonic ledgers; failure leaves Out unchanged (except Failure and charged work). The result
 * is private candidate data only: bCommitAuthority is always false and UnroutedHeatJ remains
 * explicitly unrouted. Caller must independently validate its own transaction before publication.
 * Event brackets, separated flight, sustained contact, pairs, nonidentity pose/regimes and all
 * failed physical, geometry, material, uncertainty or energy gates remain rejected. No routing,
 * live-state mutation, payer/room ledger consumption or atomic commit is performed here.
 */
GAME_API bool StageImpactCandidate(const FInput& Input, const FVector3d& ReferenceM, FImpactScratch& Scratch,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FImpactResult& Out, EFailure& Failure);

/** Compatibility entry point; identical behavior and signature, delegated to staged API. */
GAME_API bool SolveImpact(const FInput& Input, const FVector3d& ReferenceM, FImpactScratch& Scratch,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FImpactResult& Out, EFailure& Failure);

/** IMPLEMENTED_UNVERIFIED: whole-interval separated-flight candidate, not CCD or an ODE solution.
 * Tight branch retains exactly zero world L and Q=(0,0,0,+/-1): AdvanceFree normalization
 * leaves this pose unchanged, so canonical orientation travel is exactly zero.
 * Otherwise enclose every accepted AdvanceFree(t) orientation, not an interpolant or endpoint sample.
 * QValid checks rounded sum of four nonnegative squares within 1.e-8 of one; Normalize returns
 * only after QValid. Under the arithmetic assumptions below, exact squared norm is <1.00000002:
 * four products/three sums have relative error bounded by gamma(7)=7u/(1-7u), plus
 * subnormal absolute roundoffs; subtraction from one adds two u conservatively. With u=2^-53 this is below
 * the 1.e-8 slack to that upper bound. Thus each component lies in [-1.000001,1.000001].
 * This derives a deliberately loose component box, without assuming perfectly unit quaternions,
 * exact sqrt/reciprocal normalization, or continuity at t=0. Initial pose is validated by geometry.
 * Evaluate r+Q.w*(2*q cross r)+q cross (2*q cross r) with outward scalar intervals over this box
 * and separately the actual initial polynomial. Difference L1 bounds orientation chord, not speed.
 * All eight complete canonical lattice corners O+K*S-ownCOM are charged/evaluated; their hull
 * encloses all occupied corners (positive S, monotone operations). This is MOTION ONLY, never
 * contact geometry. The bound is much looser than 2R and does NOT tend to zero with H.
 * Require initial certified gap minus L1 plane length*(translation+orientation travel) >0 AND
 * direct interval evaluation of the future supplied-pose shell expression >0. The latter includes
 * rounded local coordinates, cross products, COM addition, dot and offset, not just ideal distance.
 * Interval COM polynomial uses AdvanceFree's grouping for every t, including final addition.
 * L1 travel and actual L1 plane length upper-bound Euclidean norms; planes are not normalized here.
 * Requires binary64 nearest rounding, gradual underflow, strict scalar/no contraction parity with
 * AdvanceFree/QValid and OccupiedContact polynomial. Native compiler parity remains unaccepted.
 * Shared external geometry ledger is passed unchanged to ShellSeparationBounds. IntegrationUsed
 * is a monotonic external room-step ledger, never reset here (including rejected candidates).
 * Before any validation loop/kernel, reserve 65536 admission/motion + 1048576 AdvanceFree +
 * 32768 independent energy audit + 4096 publication logical units. Advance tariff allows
 * 192 SPD primitives at 4096 each + 262144 scalar/dispatch units: actual maximum is <=151
 * SolveSPD calls (16*(1+8), 3 inverse columns, 4 energy/omega/final calls), plus validation;
 * each fixed 3x3 SPD primitive includes Factor, three inverse solves, residual/norm checks;
 * 4096 bounds its scalar operations, branches and fixed loop visits. Remaining allowance covers
 * 16 Jacobians/pivoted eliminations, 128 backtracks, quaternion/ballistic math and reductions.
 * Admission/motion tariff: <=512 interval primitives at 96 logical units each (endpoint arithmetic,
 * finite checks, nextafter, min/max and dispatch), plus 8192 scalar/loop/validation units <65536.
 * Includes 8*3 canonical extrema, two 3-axis rotations, chord/ballistic and six plane reductions;
 * each nextafter is one fixed IEEE adjacent-value primitive, not a CPU/library time guarantee.
 * Audit tariff covers two Energy calls and the unchanged SI energy policy; logical units, not time.
 * No allocation/source scan/authority recheck is hidden under integration work. Geometry owns its
 * declared scan tariff. Caller must separately recheck authority before any live commit.
 * Out is assigned only after full-H clearance, AdvanceFree and independent energy audit succeed.
 * All failures leave Out and input unchanged; Failure and shared budget debits are exceptions.
 * Input/Out/ledgers must be disjoint, caller serialized. No impact/event/rest fallback or clipping.
 */
GAME_API bool StageStep(const FInput& Input, const FSettings& Settings,
    RuneRoomOccupiedContact::FWorkBudget& GeometryWork, uint64& IntegrationUsed,
    FResult& Out, EFailure& Failure);
}
