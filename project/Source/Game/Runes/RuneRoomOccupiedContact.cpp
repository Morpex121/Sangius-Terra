#include "RuneRoomOccupiedContact.h"

#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "HAL/UnrealMemory.h"
#include "Templates/UnrealTemplate.h"
#include "RuneRoomContact.h"
#include <cfenv>
#include <cmath>
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace RuneRoomOccupiedContact
{
namespace
{
constexpr uint64 AllocationAllowance = RuneRoomSparseVoxel::AllocationAllowance;
constexpr uint32 MembershipLimit = 64;
constexpr uint32 AuthorityUnits = 2 * 128 * 16 + 64 * 8 + 256 * 64 +
    256 * 16 + 256 * 4 + 1024 * 4 + 8192;
constexpr uint32 AdmissionUnits = 128;
constexpr uint32 AllocationUnits = 256;

bool Finite(const FVector3d& V)
{
    return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}
bool SetFailure(EFailure& Out, EFailure Reason)
{
    Out = Reason;
    return false;
}
struct FInterval
{
    double Lo, Hi;
    explicit FInterval(double V = 0) : Lo(V), Hi(V) {}
    FInterval(double L, double H) : Lo(L), Hi(H) {}
    bool Valid() const { return FMath::IsFinite(Lo) && FMath::IsFinite(Hi) && Lo <= Hi; }
};
double Down(double V) { return std::nextafter(V, -std::numeric_limits<double>::infinity()); }
double Up(double V) { return std::nextafter(V, std::numeric_limits<double>::infinity()); }
FInterval InvalidInterval()
{
    return FInterval(-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity());
}
FInterval Add(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return InvalidInterval(); }
    volatile double L = A.Lo + B.Lo, H = A.Hi + B.Hi;
    return FInterval(Down(L), Up(H));
}
FInterval Sub(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return InvalidInterval(); }
    volatile double L = A.Lo - B.Hi, H = A.Hi - B.Lo;
    return FInterval(Down(L), Up(H));
}
FInterval Mul(FInterval A, FInterval B)
{
    if (!A.Valid() || !B.Valid()) { return InvalidInterval(); }
    volatile double P0 = A.Lo * B.Lo, P1 = A.Lo * B.Hi;
    volatile double P2 = A.Hi * B.Lo, P3 = A.Hi * B.Hi;
    if (!FMath::IsFinite(double(P0)) || !FMath::IsFinite(double(P1)) ||
        !FMath::IsFinite(double(P2)) || !FMath::IsFinite(double(P3))) { return InvalidInterval(); }
    const double L = FMath::Min(FMath::Min(double(P0), double(P1)), FMath::Min(double(P2), double(P3)));
    const double H = FMath::Max(FMath::Max(double(P0), double(P1)), FMath::Max(double(P2), double(P3)));
    return FInterval(Down(L), Up(H));
}
bool IntervalEnvironment()
{
    volatile double Tiny = std::numeric_limits<double>::denorm_min();
    volatile double One = 1.0, Twice = Tiny + Tiny, Product = Tiny * One;
    return std::numeric_limits<double>::is_iec559 && std::numeric_limits<double>::digits == 53 &&
        std::fegetround() == FE_TONEAREST && Twice > Tiny && Product == Tiny;
}
constexpr int32 ExactLimbs = 32;
constexpr uint64 ExactCornerUnits = 524288;
struct FExact
{
    uint32 Digits[ExactLimbs] = {};
    int32 Exponent = 0;
    int32 Count = 0;
    int32 Sign = 0;
    bool Valid = true;
};
FExact BadExact()
{
    FExact R;
    R.Valid = false;
    return R;
}
void Normalize(FExact& A)
{
    while (A.Count && !A.Digits[A.Count - 1]) { --A.Count; }
    if (!A.Count) { A.Sign = 0; A.Exponent = 0; return; }
    int32 Words = 0;
    while (!A.Digits[Words]) { ++Words; }
    if (Words)
    {
        for (int32 I = 0; I < A.Count - Words; ++I) { A.Digits[I] = A.Digits[I + Words]; }
        A.Count -= Words;
        for (int32 I = A.Count; I < ExactLimbs; ++I) { A.Digits[I] = 0; }
        A.Exponent += Words * 32;
    }
    uint32 Low = A.Digits[0];
    int32 Bits = 0;
    while (!(Low & 1)) { Low >>= 1; ++Bits; }
    if (Bits)
    {
        for (int32 I = 0; I < A.Count; ++I)
        {
            A.Digits[I] = (A.Digits[I] >> Bits) |
                (I + 1 < A.Count ? A.Digits[I + 1] << (32 - Bits) : 0);
        }
        A.Exponent += Bits;
        if (!A.Digits[A.Count - 1]) { --A.Count; }
    }
}
FExact ExactInput(double Value)
{
    uint64 Bits = 0;
    FMemory::Memcpy(&Bits, &Value, sizeof(Bits));
    const uint32 Field = uint32((Bits >> 52) & 2047);
    if (Field == 2047) { return BadExact(); }
    uint64 Mantissa = Bits & ((uint64(1) << 52) - 1);
    if (Field) { Mantissa |= uint64(1) << 52; }
    FExact R;
    if (!Mantissa) { return R; }
    R.Sign = (Bits >> 63) ? -1 : 1;
    R.Exponent = Field ? int32(Field) - 1023 - 52 : -1074;
    R.Digits[0] = uint32(Mantissa);
    R.Digits[1] = uint32(Mantissa >> 32);
    R.Count = R.Digits[1] ? 2 : 1;
    Normalize(R);
    int32 HighBit = 0;
    for (uint32 V = R.Digits[R.Count - 1]; V >>= 1;) { ++HighBit; }
    if (R.Exponent < -128 || R.Exponent + (R.Count - 1) * 32 + HighBit > 64)
    { return BadExact(); }
    return R;
}
bool AlignExact(const FExact& A, int32 Exponent, uint32* Out)
{
    const int32 Shift = A.Exponent - Exponent;
    if (Shift < 0 || Shift > ExactLimbs * 32) { return false; }
    const int32 Words = Shift / 32, Bits = Shift % 32;
    for (int32 I = 0; I < A.Count; ++I)
    {
        const uint64 V = uint64(A.Digits[I]) << Bits;
        const int32 J = I + Words;
        if (J >= ExactLimbs) { if (V) { return false; } }
        else { Out[J] |= uint32(V); }
        if (V >> 32)
        {
            if (J + 1 >= ExactLimbs) { return false; }
            Out[J + 1] |= uint32(V >> 32);
        }
    }
    return true;
}
FExact ExactAdd(const FExact& A, const FExact& B)
{
    if (!A.Valid || !B.Valid) { return BadExact(); }
    if (!A.Sign) { return B; }
    if (!B.Sign) { return A; }
    FExact R;
    R.Exponent = FMath::Min(A.Exponent, B.Exponent);
    uint32 Left[ExactLimbs] = {}, Right[ExactLimbs] = {};
    if (!AlignExact(A, R.Exponent, Left) || !AlignExact(B, R.Exponent, Right)) { return BadExact(); }
    R.Count = ExactLimbs;
    if (A.Sign == B.Sign)
    {
        uint64 Carry = 0;
        for (int32 I = 0; I < ExactLimbs; ++I)
        {
            const uint64 V = uint64(Left[I]) + Right[I] + Carry;
            R.Digits[I] = uint32(V);
            Carry = V >> 32;
        }
        if (Carry) { return BadExact(); }
        R.Sign = A.Sign;
    }
    else
    {
        int32 Compare = 0;
        for (int32 I = ExactLimbs - 1; I >= 0; --I)
        {
            if (Left[I] != Right[I]) { Compare = Left[I] > Right[I] ? 1 : -1; break; }
        }
        if (!Compare) { return FExact(); }
        R.Sign = Compare > 0 ? A.Sign : B.Sign;
        uint64 Borrow = 0;
        for (int32 I = 0; I < ExactLimbs; ++I)
        {
            const uint64 L = Compare > 0 ? Left[I] : Right[I];
            const uint64 S = uint64(Compare > 0 ? Right[I] : Left[I]) + Borrow;
            R.Digits[I] = uint32(L - S);
            Borrow = L < S ? 1 : 0;
        }
        if (Borrow) { return BadExact(); }
    }
    Normalize(R);
    return R;
}
FExact ExactSub(const FExact& A, FExact B)
{
    B.Sign = -B.Sign;
    return ExactAdd(A, B);
}
FExact ExactMul(const FExact& A, const FExact& B)
{
    if (!A.Valid || !B.Valid) { return BadExact(); }
    FExact R;
    if (!A.Sign || !B.Sign) { return R; }
    R.Sign = A.Sign * B.Sign;
    R.Exponent = A.Exponent + B.Exponent;
    for (int32 I = 0; I < A.Count; ++I)
    {
        uint64 Carry = 0;
        for (int32 J = 0; J < B.Count; ++J)
        {
            const int32 K = I + J;
            if (K >= ExactLimbs)
            {
                if (Carry || (A.Digits[I] && B.Digits[J])) { return BadExact(); }
                continue;
            }
            const uint64 V = uint64(A.Digits[I]) * B.Digits[J] + R.Digits[K] + Carry;
            R.Digits[K] = uint32(V);
            Carry = V >> 32;
        }
        const int32 K = I + B.Count;
        if (Carry)
        {
            if (K >= ExactLimbs) { return BadExact(); }
            R.Digits[K] = uint32(Carry);
        }
    }
    R.Count = FMath::Min(ExactLimbs, A.Count + B.Count);
    Normalize(R);
    return R;
}
bool ExactCornerSigns(const FVector3d& O, const FVector3d& S, const FVector3d& COM,
    const FIntVector& K, const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* Planes, int32* Signs)
{
    FExact Local[3], T[3], World[3];
    const FExact Q[3] = { ExactInput(Pose.QBodyToWorld.X), ExactInput(Pose.QBodyToWorld.Y),
        ExactInput(Pose.QBodyToWorld.Z) };
    const FExact W = ExactInput(Pose.QBodyToWorld.W), Two = ExactInput(2);
    for (int32 A = 0; A < 3; ++A)
    {
        Local[A] = ExactSub(ExactAdd(ExactInput(O[A]), ExactMul(ExactInput(double(K[A])),
            ExactInput(S[A]))), ExactInput(COM[A]));
    }
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        T[A] = ExactMul(Two, ExactSub(ExactMul(Q[B], Local[C]), ExactMul(Q[C], Local[B])));
    }
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        World[A] = ExactAdd(ExactInput(Pose.COMWorldM[A]), ExactAdd(ExactAdd(Local[A],
            ExactMul(W, T[A])), ExactSub(ExactMul(Q[B], T[C]), ExactMul(Q[C], T[B]))));
        if (!World[A].Valid) { return false; }
    }
    for (int32 P = 0; P < 6; ++P)
    {
        FExact Gap;
        for (int32 A = 0; A < 3; ++A)
        { Gap = ExactAdd(Gap, ExactMul(ExactInput(Planes[P].Inward[A]), World[A])); }
        Gap = ExactSub(Gap, ExactInput(Planes[P].Offset));
        if (!Gap.Valid) { return false; }
        Signs[P] = Gap.Sign;
    }
    return true;
}
constexpr uint64 AxisSignsUnits = 65536;
struct FAxisSigns
{
    int32 Axes[6] = {};
    int32 Extremes[6] = {};
    int32 Signs[6] = {};
};
bool AxisEligible(const RuneRoomRigidBody::FState& Pose, const RuneRoomContact::FPlane* Planes)
{
    const FQuat4d& Q = Pose.QBodyToWorld;
    if (Q.X != 0 || Q.Y != 0 || Q.Z != 0 || (Q.W != 1 && Q.W != -1)) { return false; }
    for (int32 P = 0; P < 6; ++P)
    {
        int32 Nonzero = 0;
        for (int32 A = 0; A < 3; ++A)
        {
            const double N = Planes[P].Inward[A];
            if (N != 0)
            {
                if (N != 1 && N != -1) { return false; }
                ++Nonzero;
            }
        }
        if (Nonzero != 1) { return false; }
    }
    return true;
}
bool ExactAxisSigns(const FVector3d& O, const FVector3d& S, const FVector3d& COM,
    const FIntVector& Minimum, const FIntVector& Maximum, const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* Planes, FAxisSigns& Out)
{
    for (int32 A = 0; A < 3; ++A)
    {
        if (!ExactInput(O[A]).Valid || !ExactInput(S[A]).Valid || !ExactInput(COM[A]).Valid ||
            !ExactInput(Pose.COMWorldM[A]).Valid || Minimum[A] < 0 || Maximum[A] <= Minimum[A])
        { return false; }
    }
    FAxisSigns Candidate;
    for (int32 P = 0; P < 6; ++P)
    {
        int32 Axis = 0;
        while (Planes[P].Inward[Axis] == 0) { ++Axis; }
        const double Normal = Planes[P].Inward[Axis];
        const int32 K = Normal > 0 ? Minimum[Axis] : Maximum[Axis];
        const FExact Local = ExactSub(ExactAdd(ExactInput(O[Axis]),
            ExactMul(ExactInput(double(K)), ExactInput(S[Axis]))), ExactInput(COM[Axis]));
        const FExact World = ExactAdd(ExactInput(Pose.COMWorldM[Axis]), Local);
        const FExact Gap = ExactSub(ExactMul(ExactInput(Normal), World), ExactInput(Planes[P].Offset));
        if (!Gap.Valid) { return false; }
        Candidate.Axes[P] = Axis;
        Candidate.Extremes[P] = K;
        Candidate.Signs[P] = Gap.Sign;
    }
    Out = Candidate;
    return true;
}

FIntVector FaceCorner(const FIntVector& Cell, uint8 Face, uint8 Corner)
{
    FIntVector K = Cell;
    const int32 Axis = Face / 2;
    K[Axis] += Face % 2;
    K[(Axis + 1) % 3] += Corner & 1;
    K[(Axis + 2) % 3] += (Corner >> 1) & 1;
    return K;
}
bool Contains(const FShellFeatureKey& Outer, const FShellFeatureKey& Inner)
{
    for (int32 A = 0; A < 3; ++A)
    {
        if (Outer.Minimum[A] > Inner.Minimum[A] || Outer.Maximum[A] < Inner.Maximum[A]) { return false; }
    }
    return true;
}
FIntVector StarCell(const FShellFeatureKey& Key, uint8 Slot)
{
    FIntVector C = Key.Minimum;
    for (int32 A = 0; A < 3; ++A)
    {
        if (Key.Minimum[A] == Key.Maximum[A]) { C[A] += ((Slot >> A) & 1) - 1; }
    }
    return C;
}
bool InStar(const FShellReference& Ref, const FIntVector& Cell)
{
    for (uint8 Slot = 0; Slot < 8; ++Slot)
    {
        if ((Ref.StarMask & (1u << Slot)) && StarCell(Ref.Feature, Slot) == Cell) { return true; }
    }
    return false;
}
uint8 ConnectedStar(uint8 Available, uint8 Seed)
{
    uint8 Connected = Seed;
    for (uint8 Pass = 0; Pass < 7; ++Pass)
    {
        const uint8 AcrossX = uint8(((Connected & 0x55u) << 1) | ((Connected & 0xaau) >> 1));
        const uint8 AcrossY = uint8(((Connected & 0x33u) << 2) | ((Connected & 0xccu) >> 2));
        const uint8 AcrossZ = uint8((Connected << 4) | (Connected >> 4));
        Connected |= uint8(Available & (AcrossX | AcrossY | AcrossZ));
    }
    return Connected;
}
bool BuildStar(const RuneRoomSparseVoxel::FSource& Source, const FIntVector& Dimensions,
    FShellReference& Ref, const FIntVector& Owner)
{
    uint8 Available = 0, Seed = 0;
    for (uint8 Slot = 0; Slot < 8; ++Slot)
    {
        bool Unique = true;
        for (int32 A = 0; A < 3; ++A)
        {
            if (Ref.Feature.Minimum[A] != Ref.Feature.Maximum[A] && (Slot & (1u << A))) { Unique = false; }
        }
        if (!Unique) { continue; }
        const FIntVector C = StarCell(Ref.Feature, Slot);
        if (C.X < 0 || C.Y < 0 || C.Z < 0 || C.X >= Dimensions.X ||
            C.Y >= Dimensions.Y || C.Z >= Dimensions.Z) { continue; }
        RuneRoomSparseVoxel::FCell Cell;
        if (!Source->Read(C, Cell)) { return false; }
        if (Cell.bOccupied && Cell.Material == Ref.Section)
        {
            Available |= uint8(1u << Slot);
            if (C == Owner) { Seed = uint8(1u << Slot); }
        }
    }
    if (!Seed) { return false; }
    const uint8 Connected = ConnectedStar(Available, Seed);
    Ref.StarMask = Connected;
    Ref.Feature.ComponentCell = MAX_int32;
    for (uint8 Slot = 0; Slot < 8; ++Slot)
    {
        if (!(Connected & (1u << Slot))) { continue; }
        const FIntVector C = StarCell(Ref.Feature, Slot);
        const int32 Index = C.X + Dimensions.X * (C.Y + Dimensions.Y * C.Z);
        Ref.Feature.ComponentCell = FMath::Min(Ref.Feature.ComponentCell, Index);
    }
    return true;
}
bool ConstructPoint(const FVector3d& O, const FVector3d& S, const FVector3d& COM,
    const FIntVector& K, const RuneRoomRigidBody::FState& Pose, FShellPoint& Point)
{
    const FQuat4d& Q = Pose.QBodyToWorld;
    const double Components[3] = { Q.X, Q.Y, Q.Z };
    FInterval Local[3], T[3], World[3];
    for (int32 A = 0; A < 3; ++A)
    {
        Local[A] = Sub(Add(FInterval(O[A]), Mul(FInterval(double(K[A])), FInterval(S[A]))), FInterval(COM[A]));
    }
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        T[A] = Mul(FInterval(2), Sub(Mul(FInterval(Components[B]), Local[C]),
            Mul(FInterval(Components[C]), Local[B])));
    }
    const FVector3d RoundedLocal = O + FVector3d(K) * S - COM;
    Point.PositionM = Pose.COMWorldM + Q.RotateVector(RoundedLocal);
    if (!Finite(Point.PositionM)) { return false; }
    Point.LatticeCorner = K;
    Point.SignedGapM = 0;
    for (int32 A = 0; A < 3; ++A)
    {
        const int32 B = (A + 1) % 3, C = (A + 2) % 3;
        World[A] = Add(FInterval(Pose.COMWorldM[A]), Add(Add(Local[A], Mul(FInterval(Q.W), T[A])),
            Sub(Mul(FInterval(Components[B]), T[C]), Mul(FInterval(Components[C]), T[B]))));
        if (!World[A].Valid()) { return false; }
        Point.LowerM[A] = FMath::Min(World[A].Lo, Point.PositionM[A]);
        Point.UpperM[A] = FMath::Max(World[A].Hi, Point.PositionM[A]);
    }
    return true;
}
bool OverlapStorage(const void* A, SIZE_T NA, const void* B, SIZE_T NB)
{
    const UPTRINT PA = reinterpret_cast<UPTRINT>(A), PB = reinterpret_cast<UPTRINT>(B);
    if (PA > MAX_uint64 - NA || PB > MAX_uint64 - NB) { return true; }
    return PA < PB + NB && PB < PA + NA;
}
bool AdmissibleMembership(const ARunePhysicsTestRoom& Room)
{
    return Room.Items.Num() >= 0 && uint32(Room.Items.Num()) <= MembershipLimit;
}
}

bool FWorkBudget::Consume(uint64 Units)
{
    if (Units > GeometryWorkLimit || Used > GeometryWorkLimit - Units) { return false; }
    Used += Units;
    return true;
}

FPublished::FPublished() = default;
FPublished::~FPublished() { ResetAtMaintenanceBoundary(); }
FPublished::FPublished(FPublished&& Other)
    : Charge(MoveTemp(Other.Charge)), Value(MoveTemp(Other.Value)) {}
FPublished& FPublished::operator=(FPublished&& Other)
{
    if (this != &Other)
    {
        ResetAtMaintenanceBoundary();
        Charge = MoveTemp(Other.Charge);
        Value = MoveTemp(Other.Value);
    }
    return *this;
}
void FPublished::ResetAtMaintenanceBoundary()
{
    Value.Reset();
    Charge.Reset();
}
FJobOwner::FJobOwner() = default;
FJobOwner::~FJobOwner() { ResetAtMaintenanceBoundary(); }
void FJobOwner::ResetAtMaintenanceBoundary()
{
    Value.Reset();
    Charge.Reset();
}

FBoundary::~FBoundary()
{
    FMemory::Free(Packed);
}
uint8 FBoundary::Mask(int32 CellIndex) const
{
    if (CellIndex < 0 || CellIndex >= Cells || !Packed) { return 0; }
    const uint32 Bit = uint32(CellIndex) * 6;
    const uint32 Byte = Bit / 8, Shift = Bit % 8;
    uint16 Word = Packed[Byte];
    if (Shift > 2) { Word |= uint16(Packed[Byte + 1]) << 8; }
    return uint8((Word >> Shift) & 63);
}
bool FBoundary::ValidGeometry() const
{
    if (!Source || !Root || !Budget || !Certificate || !Source->HasRoot(Root) ||
        !Source->UsesBudget(Budget.ToSharedRef()) || !Root->UsesBudget(Budget.ToSharedRef())) { return false; }
    int32 Count = 0;
    if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(Canonical.Dimensions(), Count) ||
        Count != Cells || Source->Dimensions() != Canonical.Dimensions() ||
        Root->Dimensions() != Canonical.Dimensions() ||
        Canonical.Version() != RuneRoomVoxelSource::CanonicalLatticeVersion) { return false; }
    const FVector3d O = Canonical.OriginMeters(), S = Canonical.CellSizeMeters();
    const FVector3d End = O + FVector3d(Canonical.Dimensions()) * S;
    return Finite(O) && Finite(S) && S.X > 0 && S.Y > 0 && S.Z > 0 && Finite(End) &&
        Finite(CertifiedMass.COMLocalM) && Finite(O - CertifiedMass.COMLocalM) &&
        Finite(End - CertifiedMass.COMLocalM) &&
        FMath::IsFinite(CertifiedMass.MassKg) && CertifiedMass.MassKg > 0;
}
bool FBoundary::Authority() const
{
    check(IsInGameThread());
    const ARunePhysicsTestRoom* R = Room.Get();
    const ARunePhysicsTestItem* I = Item.Get();
    if (!R || !I || !AdmissibleMembership(*R) || !ValidGeometry() ||
        I->CertifiedSource != Certificate || I->RoomCells != Source ||
        Certificate->GetSnapshot() != Source || Certificate->GetOriginalRoot() != Root ||
        Certificate->GetMaterials().SourceAsset().Len() > 1024 ||
        !Certificate->IsIssuedFor(*R, *I)) { return false; }
    return Certificate->ValidateFracture(Source, Certificate->GetMaterials(),
        Canonical.OriginMeters(), Canonical.CellSizeMeters());
}
bool FBoundary::RecheckCurrentAuthority(FWorkBudget& Work, EFailure& Failure) const
{
    check(IsInGameThread());
    if (!Work.Consume(AuthorityUnits)) { return SetFailure(Failure, EFailure::WorkLimit); }
    if (!Authority()) { return SetFailure(Failure, EFailure::SourceMismatch); }
    Failure = EFailure::None;
    return true;
}
bool FBoundary::Provenance(int32 CellIndex, uint64& RootId, uint8& Section,
    RuneRoomSourceMaterial::FDeclaration& Material) const
{
    FIntVector C;
    RuneRoomSparseVoxel::FCell Owner;
    uint64 Id = 0;
    uint8 S = 0;
    RuneRoomSourceMaterial::FDeclaration D;
    if (!Source || !Certificate || !Source->Coordinates(CellIndex, C) || !Source->Read(C, Owner) ||
        !Owner.bOccupied || !Certificate->OriginalSection(C, Id, S) || Owner.Material != S ||
        !Certificate->GetMaterials().Resolve(S, D)) { return false; }
    RootId = Id;
    Section = S;
    Material = D;
    return true;
}
bool FBoundary::CellCenter(int32 CellIndex, FVector3d& Out) const
{
    FIntVector C;
    if (!Source || !Source->Coordinates(CellIndex, C)) { return false; }
    const FVector3d P = Canonical.OriginMeters() + (FVector3d(C) + FVector3d(0.5)) * Canonical.CellSizeMeters();
    if (!Finite(P)) { return false; }
    Out = P;
    return true;
}
bool FBoundary::CornerRelativeToCOM(const FIntVector& Corner, FVector3d& Out) const
{
    const FIntVector D = Canonical.Dimensions();
    if (Corner.X < 0 || Corner.Y < 0 || Corner.Z < 0 ||
        Corner.X > D.X || Corner.Y > D.Y || Corner.Z > D.Z) { return false; }
    const FVector3d P = Canonical.OriginMeters() + FVector3d(Corner) * Canonical.CellSizeMeters() - CertifiedMass.COMLocalM;
    if (!Finite(P)) { return false; }
    Out = P;
    return true;
}

bool FBoundary::ShellSeparationBounds(const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
    FShellSeparation& Out, EFailure& Failure) const
{
    if (SixPlanes && AxisEligible(Pose, SixPlanes))
    {
        FShellSeparation Candidate;
        if (!EvaluateShell(Pose, SixPlanes, Work, Candidate, Failure, true)) { return false; }
        for (int32 P = 0; P < 6; ++P)
        {
            if (Candidate.Planes[P].Status != EGapStatus::Separated || Candidate.Planes[P].LowerM <= 0)
            { return SetFailure(Failure, EFailure::Accuracy); }
        }
        Out = MoveTemp(Candidate);
        Failure = EFailure::None;
        return true;
    }
    return EvaluateShell(Pose, SixPlanes, Work, Out, Failure, false);
}
bool FBoundary::ClassifyNonpenetratingShell(const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
    FShellSeparation& Out, EFailure& Failure) const
{
    return EvaluateShell(Pose, SixPlanes, Work, Out, Failure, true);
}
bool FBoundary::EvaluateShell(const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* SixPlanes, FWorkBudget& Work,
    FShellSeparation& Out, EFailure& Failure, bool ExactClassification,
    FShellQueryScratch* Scratch, int32* ReferenceCount) const
{
    if (ExactClassification && !Scratch && SixPlanes && AxisEligible(Pose, SixPlanes))
    {
        if (!Work.Consume(AxisSignsUnits + 1024)) { return SetFailure(Failure, EFailure::WorkLimit); }
        const FVector3d O = Canonical.OriginMeters(), S = Canonical.CellSizeMeters();
        const FVector3d COM = CertifiedMass.COMLocalM;
        if (!IntervalEnvironment() || !ValidGeometry() || !Occupied || !Faces ||
            !Finite(Pose.COMWorldM) || !Finite(Pose.VelocityMs) || !Finite(Pose.AngularMomentumWorld))
        { return SetFailure(Failure, EFailure::InvalidInput); }
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
        return SetFailure(Failure, EFailure::Accuracy);
#else
        FAxisSigns Axis;
        if (!ExactAxisSigns(O, S, COM, MinimumCorner, MaximumCorner, Pose, SixPlanes, Axis))
        { return SetFailure(Failure, EFailure::Accuracy); }
        FShellSeparation Candidate;
        Candidate.Certificate = Certificate;
        Candidate.Snapshot = Source;
        Candidate.OriginalRoot = Root;
        Candidate.ReservedWork = AxisSignsUnits + 1024;
        for (int32 P = 0; P < 6; ++P)
        {
            if (Axis.Signs[P] < 0) { return SetFailure(Failure, EFailure::UnsupportedOverlap); }
            const int32 A = Axis.Axes[P];
            const FInterval Local = Sub(Add(FInterval(O[A]),
                Mul(FInterval(double(Axis.Extremes[P])), FInterval(S[A]))), FInterval(COM[A]));
            const FInterval World = Add(FInterval(Pose.COMWorldM[A]), Local);
            const FInterval Gap = Sub(Mul(FInterval(SixPlanes[P].Inward[A]), World), FInterval(SixPlanes[P].Offset));
            if (!Gap.Valid()) { return SetFailure(Failure, EFailure::Accuracy); }
            Candidate.Planes[P].LowerM = Gap.Lo;
            Candidate.Planes[P].UpperM = Gap.Hi;
            Candidate.Planes[P].Status = Axis.Signs[P] == 0 ? EGapStatus::Touching : EGapStatus::Separated;
        }
        Out = MoveTemp(Candidate);
        Failure = EFailure::None;
        return true;
#endif
    }
    const bool AxisCollection = ExactClassification && Scratch && SixPlanes && AxisEligible(Pose, SixPlanes);
    const uint64 FixedUnits = ExactClassification ? 512 : 256;
    constexpr uint64 CellUnits = 8;
    const uint64 FaceUnits = AxisCollection ? 256 : (ExactClassification ? 2433 : 2305);
    if (Cells <= 0 || Faces == 0 || uint64(Cells) > (MAX_uint64 - FixedUnits) / CellUnits)
    { return SetFailure(Failure, EFailure::NotReady); }
    const uint64 Base = FixedUnits + CellUnits * uint64(Cells);
    if (Faces > (MAX_uint64 - Base) / FaceUnits)
    { return SetFailure(Failure, EFailure::WorkLimit); }
    const uint64 Cost = Base + FaceUnits * Faces;
    if (!Work.Consume(Cost)) { return SetFailure(Failure, EFailure::WorkLimit); }
#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
    return SetFailure(Failure, EFailure::Accuracy);
#else
    if (!IntervalEnvironment()) { return SetFailure(Failure, EFailure::Accuracy); }
    const FIntVector D = Canonical.Dimensions();
    int32 Count = 0;
    if (!SixPlanes || !Packed || !Certificate || !Source || !Root ||
        !RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(D, Count) || Count != Cells ||
        Bytes != (uint64(Cells) * 6 + 7) / 8 || Faces > uint64(Cells) * 6 ||
        Canonical.Version() != RuneRoomVoxelSource::CanonicalLatticeVersion)
    { return SetFailure(Failure, EFailure::NotReady); }
    const FVector3d O = Canonical.OriginMeters(), S = Canonical.CellSizeMeters();
    const FVector3d COM = CertifiedMass.COMLocalM;
    const FQuat4d& Q = Pose.QBodyToWorld;
    if (!Finite(O) || !Finite(S) || !Finite(COM) || !Finite(Pose.COMWorldM) ||
        !Finite(Pose.VelocityMs) || !Finite(Pose.AngularMomentumWorld) ||
        !FMath::IsFinite(Q.X) || !FMath::IsFinite(Q.Y) || !FMath::IsFinite(Q.Z) ||
        !FMath::IsFinite(Q.W) || !FMath::IsFinite(Q.SizeSquared()) ||
        FMath::Abs(Q.SizeSquared() - 1) > RuneRoomRigidBody::QuaternionTolerance ||
        S.X <= 0 || S.Y <= 0 || S.Z <= 0)
    { return SetFailure(Failure, EFailure::InvalidInput); }
    for (int32 P = 0; P < 6; ++P)
    {
        const RuneRoomContact::FPlane& Plane = SixPlanes[P];
        if (!Finite(Plane.Inward) || !FMath::IsFinite(Plane.Offset) ||
            !FMath::IsFinite(Plane.Inward.SizeSquared()) ||
            FMath::Abs(Plane.Inward.SizeSquared() - 1) > RuneRoomRigidBody::QuaternionTolerance)
        { return SetFailure(Failure, EFailure::InvalidInput); }
    }
    FShellSeparation Candidate;
    Candidate.Certificate = Certificate;
    Candidate.Snapshot = Source;
    Candidate.OriginalRoot = Root;
    Candidate.ReservedWork = Cost;
    const bool UseAxis = ExactClassification && AxisEligible(Pose, SixPlanes);
    FAxisSigns AxisSigns;
    if (UseAxis)
    {
        if (!Work.Consume(AxisSignsUnits)) { return SetFailure(Failure, EFailure::WorkLimit); }
        Candidate.ReservedWork += AxisSignsUnits;
        if (!ExactAxisSigns(O, S, COM, MinimumCorner, MaximumCorner, Pose, SixPlanes, AxisSigns))
        { return SetFailure(Failure, EFailure::Accuracy); }
        for (int32 P = 0; P < 6; ++P)
        {
            if (AxisSigns.Signs[P] < 0) { return SetFailure(Failure, EFailure::UnsupportedOverlap); }
        }
    }
    if (AxisCollection)
    {
        FShellSeparation Bounds;
        if (!EvaluateShell(Pose, SixPlanes, Work, Bounds, Failure, true)) { return false; }
        for (int32 P = 0; P < 6; ++P) { Candidate.Planes[P] = Bounds.Planes[P]; }
        Candidate.ReservedWork += Bounds.ReservedWork;
    }
    const double Components[3] = { Q.X, Q.Y, Q.Z };
    uint64 VisitedFaces = 0;
    int32 Collected = 0;
    bool First = true;
    bool Touching[6] = {};
    for (int32 I = 0; I < Cells; ++I)
    {
        const uint8 Bits = Mask(I);
        const FIntVector Cell(I % D.X, (I / D.X) % D.Y, I / (D.X * D.Y));
        for (uint8 Face = 0; Face < 6; ++Face)
        {
            if (!(Bits & (1u << Face))) { continue; }
            if (++VisitedFaces > Faces) { return SetFailure(Failure, EFailure::Accuracy); }
            const int32 Axis = Face / 2, U = (Axis + 1) % 3, V = (Axis + 2) % 3;
            if (Scratch && !Work.Consume(128)) { return SetFailure(Failure, EFailure::WorkLimit); }
            uint8 ZeroMasks[6] = {};
            for (uint8 Corner = 0; Corner < 4; ++Corner)
            {
                FIntVector K = Cell;
                K[Axis] += Face % 2;
                K[U] += Corner & 1;
                K[V] += (Corner >> 1) & 1;
                if (AxisCollection)
                {
                    for (int32 P = 0; P < 6; ++P)
                    {
                        const bool Zero = AxisSigns.Signs[P] == 0 && K[AxisSigns.Axes[P]] == AxisSigns.Extremes[P];
                        Touching[P] |= Zero;
                        if (Zero) { ZeroMasks[P] |= uint8(1u << Corner); }
                    }
                    First = false;
                    continue;
                }
                FInterval Local[3], T[3], World[3];
                for (int32 A = 0; A < 3; ++A)
                {
                    Local[A] = Sub(Add(FInterval(O[A]), Mul(FInterval(double(K[A])), FInterval(S[A]))),
                        FInterval(COM[A]));
                    if (!Local[A].Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                }
                for (int32 A = 0; A < 3; ++A)
                {
                    const int32 B = (A + 1) % 3, C = (A + 2) % 3;
                    T[A] = Mul(FInterval(2), Sub(Mul(FInterval(Components[B]), Local[C]),
                        Mul(FInterval(Components[C]), Local[B])));
                    if (!T[A].Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                }
                for (int32 A = 0; A < 3; ++A)
                {
                    const int32 B = (A + 1) % 3, C = (A + 2) % 3;
                    const FInterval Cross = Sub(Mul(FInterval(Components[B]), T[C]),
                        Mul(FInterval(Components[C]), T[B]));
                    const FInterval Spin = Mul(FInterval(Q.W), T[A]);
                    const FInterval Rotated = Add(Add(Local[A], Spin), Cross);
                    if (!Cross.Valid() || !Spin.Valid() || !Rotated.Valid())
                    { return SetFailure(Failure, EFailure::NonFinite); }
                    World[A] = Add(FInterval(Pose.COMWorldM[A]), Rotated);
                    if (!World[A].Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                }
                bool HaveExact = false;
                int32 Signs[6] = {};
                for (int32 P = 0; P < 6; ++P)
                {
                    FInterval Gap(0);
                    for (int32 A = 0; A < 3; ++A)
                    {
                        const FInterval Term = Mul(FInterval(SixPlanes[P].Inward[A]), World[A]);
                        if (!Term.Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                        Gap = Add(Gap, Term);
                        if (!Gap.Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                    }
                    Gap = Sub(Gap, FInterval(SixPlanes[P].Offset));
                    if (!Gap.Valid()) { return SetFailure(Failure, EFailure::NonFinite); }
                    if (ExactClassification)
                    {
                        int32 Sign = Gap.Lo > 0 ? 1 : (Gap.Hi < 0 ? -1 : 0);
                        if (!Sign && UseAxis)
                        {
                            Sign = AxisSigns.Signs[P] == 0 && K[AxisSigns.Axes[P]] == AxisSigns.Extremes[P] ? 0 : 1;
                        }
                        else if (!Sign)
                        {
                            if (!HaveExact)
                            {
                                if (!Work.Consume(ExactCornerUnits))
                                { return SetFailure(Failure, EFailure::WorkLimit); }
                                Candidate.ReservedWork += ExactCornerUnits;
                                if (!ExactCornerSigns(O, S, COM, K, Pose, SixPlanes, Signs))
                                { return SetFailure(Failure, EFailure::Accuracy); }
                                HaveExact = true;
                            }
                            Sign = Signs[P];
                        }
                        if (Sign < 0) { return SetFailure(Failure, EFailure::UnsupportedOverlap); }
                        Touching[P] |= Sign == 0;
                        if (Scratch && Sign == 0) { ZeroMasks[P] |= uint8(1u << Corner); }
                    }
                    FPlaneSeparation& Bound = Candidate.Planes[P];
                    if (First || Gap.Hi < Bound.UpperM)
                    {
                        Bound.UpperM = Gap.Hi;
                        Bound.Witness.CellIndex = I;
                        Bound.Witness.Face = Face;
                        Bound.Witness.Corner = Corner;
                        Bound.Witness.LatticeCorner = K;
                    }
                    Bound.LowerM = First ? Gap.Lo : FMath::Min(Bound.LowerM, Gap.Lo);
                }
                First = false;
            }
            if (Scratch)
            {
                for (uint8 P = 0; P < 6; ++P)
                {
                    const uint8 Z = ZeroMasks[P];
                    if (!Z) { continue; }
                    const bool Vertex = Z == 1 || Z == 2 || Z == 4 || Z == 8;
                    const bool Edge = Z == 3 || Z == 5 || Z == 10 || Z == 12;
                    if (!Vertex && !Edge && Z != 15) { return SetFailure(Failure, EFailure::AmbiguousFeature); }
                    if (Collected >= MaxShellReferences) { return SetFailure(Failure, EFailure::Capacity); }
                    if (!Work.Consume(8192)) { return SetFailure(Failure, EFailure::WorkLimit); }
                    FShellReference& Ref = Scratch->References[Collected];
                    Ref = FShellReference();
                    Ref.CellIndex = I;
                    Ref.Face = Face;
                    Ref.Plane = P;
                    Ref.ZeroMask = Z;
                    Ref.Feature.Dimension = Vertex ? 0 : (Edge ? 1 : 2);
                    bool FirstCorner = true;
                    for (uint8 C = 0; C < 4; ++C)
                    {
                        if (!(Z & (1u << C))) { continue; }
                        const FIntVector K = FaceCorner(Cell, Face, C);
                        for (int32 A = 0; A < 3; ++A)
                        {
                            Ref.Feature.Minimum[A] = FirstCorner ? K[A] : FMath::Min(Ref.Feature.Minimum[A], K[A]);
                            Ref.Feature.Maximum[A] = FirstCorner ? K[A] : FMath::Max(Ref.Feature.Maximum[A], K[A]);
                        }
                        FirstCorner = false;
                    }
                    if (!Provenance(I, Ref.RootId, Ref.Section, Ref.Material) || Ref.RootId != Root->SourceId() ||
                        !BuildStar(Source, D, Ref, Cell)) { return SetFailure(Failure, EFailure::SourceMismatch); }
                    ++Collected;
                }
            }
        }
    }
    if (First || VisitedFaces != Faces) { return SetFailure(Failure, EFailure::Accuracy); }
    for (int32 P = 0; P < 6; ++P)
    {
        FPlaneSeparation& Bound = Candidate.Planes[P];
        if (ExactClassification)
        {
            Bound.Status = Touching[P] ? EGapStatus::Touching : EGapStatus::Separated;
            Bound.Witness = FShellWitness();
            continue;
        }
        Bound.Status = Bound.LowerM > 0 ? EGapStatus::Separated :
            (Bound.UpperM < 0 ? EGapStatus::Overlap : EGapStatus::Unresolved);
        if (Bound.Status == EGapStatus::Unresolved) { return SetFailure(Failure, EFailure::Accuracy); }
        if (Bound.Status != EGapStatus::Separated) { Bound.Witness = FShellWitness(); }
    }
    Out = MoveTemp(Candidate);
    if (ReferenceCount) { *ReferenceCount = Collected; }
    Failure = EFailure::None;
    return true;
#endif
}

bool FBoundary::QueryNonpenetratingShell(const RuneRoomRigidBody::FState& Pose,
    const RuneRoomContact::FPlane* SixPlanes, FShellQueryScratch& Scratch,
    FShellPatchBuffer& Out, FWorkBudget& Work, EFailure& Failure) const
{
    const uint64 Before = Work.Consumed();
    if (!Work.Consume(512)) { return SetFailure(Failure, EFailure::WorkLimit); }
    if (!Out.Blocks || Out.Capacity < 0 || Out.Capacity > MaxShellBlocks || !SixPlanes)
    { return SetFailure(Failure, EFailure::InvalidInput); }
    const SIZE_T PublicBytes = SIZE_T(Out.Capacity) * sizeof(FShellPatchBlock);
    if (OverlapStorage(&Scratch, sizeof(Scratch), Out.Blocks, PublicBytes) ||
        OverlapStorage(&Scratch, sizeof(Scratch), &Out, sizeof(Out)) ||
        OverlapStorage(&Scratch, sizeof(Scratch), &Pose, sizeof(Pose)) ||
        OverlapStorage(&Scratch, sizeof(Scratch), SixPlanes, 6 * sizeof(*SixPlanes)) ||
        OverlapStorage(&Scratch, sizeof(Scratch), &Work, sizeof(Work)) ||
        OverlapStorage(Out.Blocks, PublicBytes, &Pose, sizeof(Pose)) ||
        OverlapStorage(Out.Blocks, PublicBytes, SixPlanes, 6 * sizeof(*SixPlanes)) ||
        OverlapStorage(Out.Blocks, PublicBytes, &Out, sizeof(Out)) ||
        OverlapStorage(Out.Blocks, PublicBytes, &Work, sizeof(Work)))
    { return SetFailure(Failure, EFailure::InvalidInput); }
    FShellSeparation Binding;
    int32 References = 0;
    if (!EvaluateShell(Pose, SixPlanes, Work, Binding, Failure, true, &Scratch, &References)) { return false; }
    int32 Blocks = 0, Points = 0;
    const FIntVector D = Canonical.Dimensions();
    for (int32 I = 0; I < References; ++I)
    {
        if (!Work.Consume(128)) { return SetFailure(Failure, EFailure::WorkLimit); }
        const FShellReference& Ref = Scratch.References[I];
        bool Suppressed = false;
        for (int32 J = 0; J < References; ++J)
        {
            if (!Work.Consume(32)) { return SetFailure(Failure, EFailure::WorkLimit); }
            if (I == J) { continue; }
            const FShellReference& Other = Scratch.References[J];
            if (Ref.Plane != Other.Plane || Ref.RootId != Other.RootId || Ref.Section != Other.Section ||
                !Contains(Other.Feature, Ref.Feature)) { continue; }
            if (!Work.Consume(1024)) { return SetFailure(Failure, EFailure::WorkLimit); }
            if (Other.Feature.Dimension == Ref.Feature.Dimension)
            {
                if (J < I && Other.Feature.ComponentCell == Ref.Feature.ComponentCell)
                { Suppressed = true; break; }
            }
            else if (Other.Feature.Dimension > Ref.Feature.Dimension)
            {
                const FIntVector Owner(Other.CellIndex % D.X, (Other.CellIndex / D.X) % D.Y,
                    Other.CellIndex / (D.X * D.Y));
                if (InStar(Ref, Owner)) { Suppressed = true; break; }
            }
        }
        if (Suppressed) { continue; }
        if (Blocks >= Out.Capacity || Blocks >= MaxShellBlocks)
        { return SetFailure(Failure, EFailure::Capacity); }
        if (!Work.Consume(8192)) { return SetFailure(Failure, EFailure::WorkLimit); }
        FShellPatchBlock& Block = Scratch.Blocks[Blocks];
        Block = FShellPatchBlock();
        Block.Feature = Ref.Feature;
        Block.RootId = Ref.RootId;
        Block.PatchId = Blocks;
        Block.CellIndex = Ref.CellIndex;
        Block.Face = Ref.Face;
        Block.Plane = Ref.Plane;
        Block.Section = Ref.Section;
        Block.Material = Ref.Material;
        Block.Normal = -SixPlanes[Ref.Plane].Inward;
        Block.PlaneOffsetM = SixPlanes[Ref.Plane].Offset;
        const FIntVector Cell(Ref.CellIndex % D.X, (Ref.CellIndex / D.X) % D.Y,
            Ref.CellIndex / (D.X * D.Y));
        const uint8 Order[4] = { 0, 1, 3, 2 };
        for (uint8 C : Order)
        {
            if (!(Ref.ZeroMask & (1u << C))) { continue; }
            if (Block.Count >= 4 || Points >= MaxShellPointSlots)
            { return SetFailure(Failure, EFailure::Capacity); }
            if (!ConstructPoint(Canonical.OriginMeters(), Canonical.CellSizeMeters(),
                CertifiedMass.COMLocalM, FaceCorner(Cell, Ref.Face, C), Pose, Block.Points[Block.Count]))
            { return SetFailure(Failure, EFailure::Accuracy); }
            ++Block.Count;
            ++Points;
        }
        const uint8 Expected = Ref.Feature.Dimension == 2 ? 4 : (Ref.Feature.Dimension == 1 ? 2 : 1);
        if (Block.Count != Expected) { return SetFailure(Failure, EFailure::AmbiguousFeature); }
        ++Blocks;
    }
    const uint64 CopyUnits = 512 + uint64(Blocks) * (2 * sizeof(FShellPatchBlock) + 128);
    if (!Work.Consume(CopyUnits)) { return SetFailure(Failure, EFailure::WorkLimit); }
    Binding.ReservedWork = Work.Consumed() - Before;
    for (int32 I = 0; I < Blocks; ++I) { Out.Blocks[I] = Scratch.Blocks[I]; }
    Out.Binding = MoveTemp(Binding);
    Out.Count = Blocks;
    Out.PointCount = Points;
    Failure = EFailure::None;
    return true;
}

FBoundaryJob::FBoundaryJob(ARunePhysicsTestRoom& InRoom, ARunePhysicsTestItem& InItem,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& InBudget, FWorkBudget& InWork)
    : Room(&InRoom), Item(&InItem), Budget(InBudget), Work(InWork) {}
FBoundaryJob::~FBoundaryJob() = default;

bool FBoundaryJob::Begin(ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item,
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FWorkBudget& Work,
    FJobOwner& Out, EFailure& Failure)
{
    check(IsInGameThread());
    if (Out.Get()) { return SetFailure(Failure, EFailure::InvalidInput); }
    if (!Work.Consume(AdmissionUnits)) { return SetFailure(Failure, EFailure::WorkLimit); }
    if (!IsValid(&Room) || !IsValid(&Item) || !AdmissibleMembership(Room))
    { return SetFailure(Failure, EFailure::InvalidInput); }
    RuneRoomSparseVoxel::FReservation Charge;
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
        sizeof(FBoundaryJob) + sizeof(FJobOwner) + AllocationAllowance, Charge) != RuneRoomSparseVoxel::EResult::Ok)
    { return SetFailure(Failure, EFailure::Capacity); }
    FBoundaryJob* Job = new FBoundaryJob(Room, Item, Budget, Work);
    Out.Charge = MoveTemp(Charge);
    Out.Value.Reset(Job);
    Failure = EFailure::None;
    return true;
}
bool FBoundaryJob::Fail(EFailure Failure, EDetail DetailValue)
{
    Reason = Failure;
    if (DetailValue != EDetail::None) { Detail = DetailValue; }
    Status = EState::Failed;
    return false;
}
const TCHAR* FBoundaryJob::FailureDetail() const
{
    switch (Detail)
    {
    case EDetail::RoomMissing: return TEXT("CaptureRoomMissing");
    case EDetail::ItemMissing: return TEXT("CaptureItemMissing");
    case EDetail::MembershipRejected: return TEXT("CaptureMembershipRejected");
    case EDetail::CertificateMissing: return TEXT("CaptureCertificateMissing");
    case EDetail::SnapshotMissing: return TEXT("CaptureSnapshotMissing");
    case EDetail::RootMissing: return TEXT("CaptureRootMissing");
    case EDetail::ItemSnapshotMismatch: return TEXT("CaptureItemSnapshotMismatch");
    case EDetail::SnapshotBudgetMismatch: return TEXT("CaptureSnapshotBudgetMismatch");
    case EDetail::RootBudgetMismatch: return TEXT("CaptureRootBudgetMismatch");
    case EDetail::AssetPathTooLong: return TEXT("CaptureAssetPathTooLong");
    case EDetail::IssuerMismatch: return TEXT("CaptureIssuerMismatch");
    case EDetail::DimensionsInvalid: return TEXT("CaptureDimensionsInvalid");
    case EDetail::CertificateInvalid:
        return RuneRoomSourcePreparation::FractureValidationFailureName(
            static_cast<RuneRoomSourcePreparation::EFractureValidationFailure>(CertificateFailureCode));
    case EDetail::CapturedAuthorityChanged: return TEXT("AllocateCapturedAuthorityChanged");
    default: return TEXT("None");
    }
}
void FBoundaryJob::Cancel()
{
    check(IsInGameThread());
    Room.Reset();
    Item.Reset();
    if (FBoundary* Boundary = Candidate.Value.Get())
    {
        Boundary->Room.Reset();
        Boundary->Item.Reset();
    }
    Status = EState::Cancelled;
    Reason = EFailure::Cancelled;
}
bool FBoundaryJob::TakePublished(FPublished& Out)
{
    check(IsInGameThread());
    if (Status != EState::Ready || Out || !Candidate) { return false; }
    if (!Work.Consume(AuthorityUnits)) { return Fail(EFailure::WorkLimit); }
    if (!Candidate.Value->Authority()) { return Fail(EFailure::SourceMismatch); }
    Out = MoveTemp(Candidate);
    return true;
}
bool FBoundaryJob::Pump(uint32 Limit, uint32& Used, EFailure& Failure)
{
    check(IsInGameThread());
    Used = 0;
    if (bPumping) { return SetFailure(Failure, EFailure::InvalidInput); }
    if (Status == EState::Failed || Status == EState::Cancelled)
    { return SetFailure(Failure, Reason); }
    if (Status == EState::Ready) { Failure = EFailure::None; return true; }
    if (!Limit || Limit > PumpLimit) { return SetFailure(Failure, EFailure::InvalidInput); }
    TGuardValue<bool> Guard(bPumping, true);
    while (Used < Limit && Status != EState::Ready && Status != EState::Failed)
    {
        uint32 Cost = 1;
        if (Phase == EPhase::CaptureCredit || Phase == EPhase::FinalCredit) { Cost = AuthorityUnits; }
        else if (Phase == EPhase::AllocateCredit) { Cost = AllocationUnits; }
        else if (Phase == EPhase::Provenance) { Cost = 3; }
        else if (Phase == EPhase::Summary) { Cost = 32; }
        const uint32 Take = FMath::Min(Limit - Used, Cost - Credit);
        if (!Work.Consume(Take)) { Fail(EFailure::WorkLimit); break; }
        Credit += Take;
        Used += Take;
        if (Credit == Cost)
        {
            Credit = 0;
            if (!Advance()) { break; }
        }
    }
    Failure = Reason;
    return Status != EState::Failed && Status != EState::Cancelled;
}
bool FBoundaryJob::Advance()
{
    FBoundary* B = Candidate.Value.Get();
    switch (Phase)
    {
    case EPhase::CaptureCredit:
    {
        ARunePhysicsTestRoom* R = Room.Get();
        ARunePhysicsTestItem* I = Item.Get();
        if (!R) { return Fail(EFailure::SourceMismatch, EDetail::RoomMissing); }
        if (!I) { return Fail(EFailure::SourceMismatch, EDetail::ItemMissing); }
        if (!AdmissibleMembership(*R)) { return Fail(EFailure::SourceMismatch, EDetail::MembershipRejected); }
        if (!I->CertifiedSource) { return Fail(EFailure::SourceMismatch, EDetail::CertificateMissing); }
        const auto& C = I->CertifiedSource;
        const auto& S = C->GetSnapshot();
        const auto& Root = C->GetOriginalRoot();
        int32 Count = 0;
        if (!S) { return Fail(EFailure::SourceMismatch, EDetail::SnapshotMissing); }
        if (!Root) { return Fail(EFailure::SourceMismatch, EDetail::RootMissing); }
        if (I->RoomCells != S) { return Fail(EFailure::SourceMismatch, EDetail::ItemSnapshotMismatch); }
        if (!S->UsesBudget(Budget)) { return Fail(EFailure::SourceMismatch, EDetail::SnapshotBudgetMismatch); }
        if (!Root->UsesBudget(Budget)) { return Fail(EFailure::SourceMismatch, EDetail::RootBudgetMismatch); }
        if (C->GetMaterials().SourceAsset().Len() > 1024) { return Fail(EFailure::SourceMismatch, EDetail::AssetPathTooLong); }
        if (!C->IsIssuedFor(*R, *I)) { return Fail(EFailure::SourceMismatch, EDetail::IssuerMismatch); }
        if (!RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(S->Dimensions(), Count))
        { return Fail(EFailure::SourceMismatch, EDetail::DimensionsInvalid); }
        const auto CertificateFailure=C->ValidateFractureFailure(S,C->GetMaterials(),
            C->GetCanonicalLatticeSI().OriginMeters(),C->GetCanonicalLatticeSI().CellSizeMeters());
        if (CertificateFailure!=RuneRoomSourcePreparation::EFractureValidationFailure::None)
        {
            CertificateFailureCode=static_cast<uint8>(CertificateFailure);
            return Fail(EFailure::SourceMismatch,EDetail::CertificateInvalid);
        }
        CapturedCertificate = C;
        Phase = EPhase::AllocateCredit;
        return true;
    }
    case EPhase::AllocateCredit:
    {
        ARunePhysicsTestRoom* R = Room.Get();
        ARunePhysicsTestItem* I = Item.Get();
        if (!R || !I || !CapturedCertificate || I->CertifiedSource != CapturedCertificate)
        { return Fail(EFailure::SourceMismatch, EDetail::CapturedAuthorityChanged); }
        const auto& C = CapturedCertificate;
        const auto& S = C->GetSnapshot();
        int32 Count = 0;
        if (!S || !RuneRoomSparseVoxel::FSnapshot::ValidateDimensions(S->Dimensions(), Count))
        { return Fail(EFailure::InvalidInput); }
        const uint64 Bytes = (uint64(Count) * 6 + 7) / 8;
        const uint64 ChargeBytes = sizeof(FBoundary) + Bytes + 2 * AllocationAllowance;
        if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel, ChargeBytes, Candidate.Charge) !=
            RuneRoomSparseVoxel::EResult::Ok) { return Fail(EFailure::Capacity); }
        Candidate.Value.Reset(new FBoundary());
        B = Candidate.Value.Get();
        B->Room = Room;
        B->Item = Item;
        B->Budget = Budget;
        B->Certificate = C;
        B->Source = S;
        B->Root = C->GetOriginalRoot();
        B->Canonical = C->GetCanonicalLatticeSI();
        B->CertifiedMass = C->GetMassProperties();
        B->Cells = Count;
        B->Bytes = uint32(Bytes);
        B->Packed = static_cast<uint8*>(FMemory::Malloc(Bytes));
        if (!B->Packed) { return Fail(EFailure::Capacity); }
        if (!B->ValidGeometry()) { return Fail(EFailure::InvalidInput); }
        Phase = EPhase::Clear;
        return true;
    }
    case EPhase::Clear:
        B->Packed[ClearCursor++] = 0;
        if (ClearCursor == B->Bytes) { Phase = EPhase::Coordinate; }
        return true;
    case EPhase::Coordinate:
        if (!B->Source->Coordinates(Cursor, Cell)) { return Fail(EFailure::InvalidInput); }
        Expected = 0;
        Face = 0;
        Phase = EPhase::Owner;
        return true;
    case EPhase::Owner:
        if (!B->Source->Read(Cell, OwnerCell)) { return Fail(EFailure::InvalidInput); }
        Phase = OwnerCell.bOccupied ? EPhase::Provenance : EPhase::PackedLow;
        return true;
    case EPhase::Provenance:
    {
        uint64 SnapshotRoot = 0;
        uint8 SnapshotSection = 0;
        if (!B->Certificate->OriginalSection(Cell, RootId, Section) ||
            !B->Source->MaterialIdentity(Cell, SnapshotRoot, SnapshotSection) ||
            RootId != SnapshotRoot || Section != SnapshotSection || OwnerCell.Material != Section ||
            RootId != B->Root->SourceId()) { return Fail(EFailure::SourceMismatch); }
        Phase = EPhase::Material;
        return true;
    }
    case EPhase::Material:
    {
        RuneRoomSourceMaterial::FDeclaration D;
        if (!B->Certificate->GetMaterials().Resolve(Section, D) || !D.Profile.Valid() ||
            !D.FractureId || !uint16(D.Physical)) { return Fail(EFailure::SourceMismatch); }
        Phase = EPhase::Neighbor;
        return true;
    }
    case EPhase::Neighbor:
        bNeighborInside = B->Source->Neighbor(Cell, RuneRoomSparseVoxel::EFace(Face), Adjacent);
        Phase = EPhase::NeighborRead;
        return true;
    case EPhase::NeighborRead:
    {
        RuneRoomSparseVoxel::FCell N;
        if (bNeighborInside && !B->Source->Read(Adjacent, N)) { return Fail(EFailure::InvalidInput); }
        if (!bNeighborInside || !N.bOccupied) { Expected |= uint8(1u << Face); }
        ++Face;
        Phase = Face == 6 ? EPhase::PackedLow : EPhase::Neighbor;
        return true;
    }
    case EPhase::PackedLow:
    case EPhase::PackedHigh:
    {
        const uint32 Bit = uint32(Cursor) * 6, Shift = Bit % 8;
        const bool High = Phase == EPhase::PackedHigh;
        if (!High || Shift > 2)
        {
            const uint32 Byte = Bit / 8 + (High ? 1 : 0);
            const uint16 Bits = uint16(Expected) << Shift, Mask = uint16(63) << Shift;
            const uint8 M = High ? uint8(Mask >> 8) : uint8(Mask);
            const uint8 V = High ? uint8(Bits >> 8) : uint8(Bits);
            if (Status == EState::Verifying)
            {
                if ((B->Packed[Byte] & M) != V) { return Fail(EFailure::Accuracy); }
            }
            else { B->Packed[Byte] = uint8((B->Packed[Byte] & ~M) | V); }
        }
        Phase = High ? EPhase::Summary : EPhase::PackedHigh;
        return true;
    }
    case EPhase::Summary:
    {
        uint8 V = Expected;
        const uint64 Count = uint64(V & 1) + uint64((V >> 1) & 1) + uint64((V >> 2) & 1) +
            uint64((V >> 3) & 1) + uint64((V >> 4) & 1) + uint64((V >> 5) & 1);
        uint64& Faces = Status == EState::Verifying ? VerifyFaces : B->Faces;
        uint64& Occupied = Status == EState::Verifying ? VerifyOccupied : B->Occupied;
        if (Faces > MAX_uint64 - Count || Occupied == MAX_uint64) { return Fail(EFailure::Capacity); }
        Faces += Count;
        Occupied += OwnerCell.bOccupied ? 1 : 0;
        if (OwnerCell.bOccupied)
        {
            FIntVector& Minimum = Status == EState::Verifying ? VerifyMinimum : B->MinimumCorner;
            FIntVector& Maximum = Status == EState::Verifying ? VerifyMaximum : B->MaximumCorner;
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                Minimum[Axis] = FMath::Min(Minimum[Axis], Cell[Axis]);
                Maximum[Axis] = FMath::Max(Maximum[Axis], Cell[Axis] + 1);
            }
        }
        ++Cursor;
        if (Cursor < B->Cells) { Phase = EPhase::Coordinate; return true; }
        if (Status == EState::Building)
        {
            Cursor = 0;
            Status = EState::Verifying;
            Phase = EPhase::Coordinate;
            return true;
        }
        const uint32 Tail = uint32(B->Cells) * 6 % 8;
        if (VerifyMinimum != B->MinimumCorner || VerifyMaximum != B->MaximumCorner ||
            VerifyFaces != B->Faces || VerifyOccupied != B->Occupied || !VerifyOccupied || !VerifyFaces ||
            (Tail && (B->Packed[B->Bytes - 1] >> Tail))) { return Fail(EFailure::Accuracy); }
        Phase = EPhase::FinalCredit;
        return true;
    }
    case EPhase::FinalCredit:
        if (!B->Authority()) { return Fail(EFailure::SourceMismatch); }
        Phase = EPhase::Done;
        Status = EState::Ready;
        return true;
    case EPhase::Done:
        return true;
    }
    return Fail(EFailure::InvalidInput);
}
}

#if WITH_DEV_AUTOMATION_TESTS
namespace RuneRoomOccupiedContact
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneOccupiedAxisSigns, "Game.Runes.Physics.Occupied.AxisSignsOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneOccupiedAxisSigns::RunTest(const FString&)
{
    for (int32 Mask = 0; Mask < 256; ++Mask)
    for (int32 Seed = 0; Seed < 8; ++Seed)
    {
        if (!(Mask & (1 << Seed))) { continue; }
        uint8 Expected = uint8(1 << Seed);
        for (int32 Pass = 0; Pass < 8; ++Pass)
        for (int32 Slot = 0; Slot < 8; ++Slot)
        {
            if (!(Expected & (1 << Slot))) { continue; }
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                const int32 Neighbor = Slot ^ (1 << Axis);
                if (Mask & (1 << Neighbor)) { Expected |= uint8(1 << Neighbor); }
            }
        }
        TestEqual(TEXT("bit-parallel star equals reference closure"),
            ConnectedStar(uint8(Mask), uint8(1 << Seed)), Expected);
    }
    const FVector3d O(-.25, .5, -.75), S(.125, .25, .5), COM(.25, .75, .5);
    const FIntVector Minimum(1, 2, 3), Maximum(4, 5, 6);
    RuneRoomRigidBody::FState Pose;
    Pose.COMWorldM = FVector3d(1, 2, 3);
    RuneRoomContact::FPlane Planes[6];
    for (int32 P = 0; P < 6; ++P)
    {
        const int32 Axis = P / 2;
        const double N = P % 2 ? -1 : 1;
        Planes[P].Inward = FVector3d::ZeroVector;
        Planes[P].Inward[Axis] = N;
        const int32 K = N > 0 ? Minimum[Axis] : Maximum[Axis];
        Planes[P].Offset = N * (Pose.COMWorldM[Axis] + O[Axis] + K * S[Axis] - COM[Axis]);
    }
    for (int32 QuaternionSign : {-1, 1})
    {
        Pose.QBodyToWorld = FQuat4d(-0.0, 0, -0.0, double(QuaternionSign));
        TestTrue(TEXT("strict identity eligible"), AxisEligible(Pose, Planes));
        for (int32 Variant = -1; Variant <= 1; ++Variant)
        {
            RuneRoomContact::FPlane Changed[6];
            for (int32 P = 0; P < 6; ++P)
            {
                Changed[P] = Planes[P];
                if (Variant)
                {
                    Changed[P].Offset = std::nextafter(Planes[P].Offset,
                        Variant > 0 ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::infinity());
                }
            }
            FAxisSigns Axis;
            TestTrue(TEXT("scalar exact signs"), ExactAxisSigns(O, S, COM, Minimum, Maximum, Pose, Changed, Axis));
            for (int32 P = 0; P < 6; ++P)
            {
                TestEqual(TEXT("one-bit sign oracle"), Axis.Signs[P], -Variant);
            }
            for (int32 X = Minimum.X; X <= Maximum.X; ++X)
            for (int32 Y = Minimum.Y; Y <= Maximum.Y; ++Y)
            for (int32 Z = Minimum.Z; Z <= Maximum.Z; ++Z)
            {
                const FIntVector K(X, Y, Z);
                int32 General[6] = {};
                TestTrue(TEXT("general exact expression"), ExactCornerSigns(O, S, COM, K, Pose, Changed, General));
                if (Variant <= 0)
                {
                    for (int32 P = 0; P < 6; ++P)
                    {
                        const int32 Specialized = Axis.Signs[P] == 0 && K[Axis.Axes[P]] == Axis.Extremes[P] ? 0 : 1;
                        TestEqual(TEXT("complete integer-corner signs agree"), Specialized, General[P]);
                    }
                }
            }
        }
    }
    Pose.QBodyToWorld = FQuat4d(FVector3d(0, 0, 1), .001);
    TestFalse(TEXT("rotation uses general path"), AxisEligible(Pose, Planes));
    Pose.QBodyToWorld = FQuat4d::Identity;
    Planes[0].Inward.Y = 1.e-12;
    TestFalse(TEXT("oblique normal uses general path"), AxisEligible(Pose, Planes));
    return true;
}
}
#endif
