#include "Remediation2Contracts.h"
#if WITH_DEV_AUTOMATION_TESTS


#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>

namespace CrossSystemRemediation2
{
namespace
{
std::string FmtDouble(double V)
{
    std::ostringstream S;
    S << std::setprecision(17) << V;
    return S.str();
}

std::string FmtVec(const FVec3& V)
{
    return FmtDouble(V.X) + "," + FmtDouble(V.Y) + "," + FmtDouble(V.Z);
}

void AddVec(FVec3& A, const FVec3& B, double Scale)
{
    A.X += B.X * Scale;
    A.Y += B.Y * Scale;
    A.Z += B.Z * Scale;
}

bool FiniteObject(const FObject& O)
{
    if (!std::isfinite(O.Mass) || !std::isfinite(O.EnthalpyJ) || !std::isfinite(O.VolumeM3))
    {
        return false;
    }
    if (!std::isfinite(O.MomentumKgMps.X) || !std::isfinite(O.MomentumKgMps.Y)
        || !std::isfinite(O.MomentumKgMps.Z) || !std::isfinite(O.AngularMomentumKgM2ps.X)
        || !std::isfinite(O.AngularMomentumKgM2ps.Y) || !std::isfinite(O.AngularMomentumKgM2ps.Z))
    {
        return false;
    }
    for (const auto& Kv : O.SpeciesMol)
    {
        if (!std::isfinite(Kv.second)) return false;
    }
    return true;
}

void AddObjectState(FObject& Dst, const FObject& Src, double Frac)
{
    Dst.Mass += Src.Mass * Frac;
    Dst.EnthalpyJ += Src.EnthalpyJ * Frac;
    Dst.VolumeM3 += Src.VolumeM3 * Frac;
    AddVec(Dst.MomentumKgMps, Src.MomentumKgMps, Frac);
    AddVec(Dst.AngularMomentumKgM2ps, Src.AngularMomentumKgM2ps, Frac);
    for (const auto& Kv : Src.SpeciesMol)
    {
        Dst.SpeciesMol[Kv.first] += Kv.second * Frac;
    }
}

void SubtractFraction(FObject& Src, double Frac)
{
    Src.Mass *= (1.0 - Frac);
    Src.EnthalpyJ *= (1.0 - Frac);
    Src.VolumeM3 *= (1.0 - Frac);
    Src.MomentumKgMps.X *= (1.0 - Frac);
    Src.MomentumKgMps.Y *= (1.0 - Frac);
    Src.MomentumKgMps.Z *= (1.0 - Frac);
    Src.AngularMomentumKgM2ps.X *= (1.0 - Frac);
    Src.AngularMomentumKgM2ps.Y *= (1.0 - Frac);
    Src.AngularMomentumKgM2ps.Z *= (1.0 - Frac);
    for (auto& Kv : Src.SpeciesMol)
    {
        Kv.second *= (1.0 - Frac);
    }
}
} // namespace

std::string CanonicalTransfers(const std::vector<FTransfer>& Transfers)
{
    std::ostringstream S;
    S << std::setprecision(17);
    for (const FTransfer& T : Transfers)
    {
        S << T.Object << '|' << T.FromOwner << '|' << T.ToOwner << '|' << T.ToObject
          << '|' << FmtDouble(T.Fraction) << '|' << FmtDouble(T.MassKg) << ';';
    }
    return S.str();
}

double SumSpecies(const FObject& Object)
{
    double Sum = 0.0;
    for (const auto& Kv : Object.SpeciesMol) Sum += Kv.second;
    return Sum;
}

void FStateStore::AddObject(const FObject& InObject)
{
    TryAddObject(InObject);
}

bool FStateStore::TryAddObject(const FObject& InObject)
{
    if (InObject.Id.empty() || Objects.find(InObject.Id) != Objects.end() || !FiniteObject(InObject))
        return false;
    FObject O = InObject;
    O.Id = InObject.Id;
    Objects[O.Id] = O;
    return true;
}

bool FStateStore::HasObject(const std::string& Id) const
{
    return Objects.find(Id) != Objects.end();
}

EStatus FStateStore::SubmitRegionMove(const std::string& Key, const std::string& Object,
    const std::string& ToOwner, uint64_t ExpectedEpoch, int64_t Tick, uint64_t EventId,
    bool* bOutReplayed)
{
    if (bOutReplayed) *bOutReplayed = false;
    const auto ValidId = [](const std::string& Id) {
        return !Id.empty() && Id.find_first_of("\t\r\n|;,") == std::string::npos;
    };
    if (!ValidId(Key) || !ValidId(Object) || !ValidId(ToOwner) || Tick < 0 || EventId == 0)
        return EStatus::InvalidInput;
    auto Receipt = MoveReceipts.find(Key);
    if (Receipt != MoveReceipts.end())
    {
        const FRegionMoveOutcome& Old = Receipt->second;
        if (Old.Object != Object || Old.ToOwner != ToOwner || Old.ExpectedEpoch != ExpectedEpoch ||
            Old.Tick != Tick || Old.EventId != EventId)
            return EStatus::IdemConflict;
        if (bOutReplayed) *bOutReplayed = true;
        return EStatus::Duplicate;
    }
    for (const FRegionMoveRequest& PendingMove : PendingMoves)
    {
        if (PendingMove.Key != Key) continue;
        if (PendingMove.Object != Object || PendingMove.ToOwner != ToOwner ||
            PendingMove.ExpectedEpoch != ExpectedEpoch || PendingMove.Tick != Tick || PendingMove.EventId != EventId)
            return EStatus::IdemConflict;
        if (bOutReplayed) *bOutReplayed = true;
        return EStatus::Duplicate;
    }
    FRegionMoveRequest Request;
    Request.Key = Key;
    Request.Object = Object;
    Request.ToOwner = ToOwner;
    Request.ExpectedEpoch = ExpectedEpoch;
    Request.Tick = Tick;
    Request.EventId = EventId;
    const auto Obj = Objects.find(Object);
    const uint64_t Generation = Obj != Objects.end() ? Obj->second.Version : 0;
    Request.Signature = std::to_string(ExpectedEpoch) + "#" + Object + "@" +
        std::to_string(Generation) + "->" + ToOwner + "|" + std::to_string(Tick) + "|" +
        std::to_string(EventId);
    PendingMoves.push_back(Request);
    return EStatus::Ok;
}

bool FStateStore::GetRegionMoveOutcome(const std::string& Key, FRegionMoveOutcome& Out) const
{
    auto It = MoveReceipts.find(Key);
    if (It == MoveReceipts.end()) return false;
    Out = It->second;
    return true;
}

std::vector<FStateStore::FRegionMoveOutcome> FStateStore::ResolveRegionMoves(int64_t ConfirmedTick)
{
    std::vector<FRegionMoveOutcome> Outcomes;
    if (ConfirmedTick < 0) return Outcomes;
    std::vector<FRegionMoveRequest> Due;
    std::vector<FRegionMoveRequest> Later;
    for (const FRegionMoveRequest& Request : PendingMoves)
        (Request.Tick <= ConfirmedTick ? Due : Later).push_back(Request);
    PendingMoves.swap(Later);
    std::stable_sort(Due.begin(), Due.end(), [](const FRegionMoveRequest& A, const FRegionMoveRequest& B) {
        if (A.Tick != B.Tick) return A.Tick < B.Tick;
        if (A.EventId != B.EventId) return A.EventId < B.EventId;
        return A.Key < B.Key;
    });
    for (const FRegionMoveRequest& Request : Due)
    {
        FRegionMoveOutcome Outcome;
        Outcome.Key = Request.Key;
        Outcome.Object = Request.Object;
        Outcome.ToOwner = Request.ToOwner;
        Outcome.ExpectedEpoch = Request.ExpectedEpoch;
        Outcome.Tick = Request.Tick;
        Outcome.EventId = Request.EventId;
        auto It = Objects.find(Request.Object);
        if (It == Objects.end())
        {
            Outcome.Code = EStatus::NotFound;
            Outcomes.push_back(Outcome);
            continue;
        }
        FObject& Object = It->second;
        const std::string ClaimKey = Request.Object + "|" + std::to_string(Request.Tick);
        const auto Claim = MoveClaims.find(ClaimKey);
        if (Claim != MoveClaims.end())
        {
            Outcome.Code = EStatus::IdemConflict;
            Outcomes.push_back(Outcome);
            continue;
        }
        if (Request.ExpectedEpoch != Epoch)
        {
            Outcome.Code = EStatus::StaleEpoch;
            Outcomes.push_back(Outcome);
            continue;
        }
        if (Object.Owner == Request.ToOwner)
        {
            Outcome.Code = EStatus::InvalidInput;
            Outcomes.push_back(Outcome);
            continue;
        }
        if (Epoch == UINT64_MAX || Seq == UINT64_MAX || Object.Version == UINT64_MAX ||
            !FiniteObject(Object))
        {
            Outcome.Code = EStatus::InvalidInput;
            Outcomes.push_back(Outcome);
            continue;
        }
        std::map<std::string, FObject> Staged = Objects;
        FObject& Moved = Staged.at(Request.Object);
        Moved.Owner = Request.ToOwner;
        Moved.Version += 1;
        if (!FiniteObject(Moved))
        {
            Outcome.Code = EStatus::InvalidInput;
            Outcomes.push_back(Outcome);
            continue;
        }
        Objects = std::move(Staged);
        Epoch += 1;
        Seq += 1;
        MoveClaims[ClaimKey] = Request.EventId;
        Outcome.Code = EStatus::Ok;
        MoveReceipts[Request.Key] = Outcome;
        Outcomes.push_back(Outcome);
    }
    return Outcomes;
}

std::string FStateStore::CanonicalState() const
{
    std::ostringstream S;
    S << "E=" << Epoch << ";S=" << Seq << ";";
    for (const auto& Kv : Objects)
    {
        const FObject& O = Kv.second;
        S << "O[" << Kv.first << ':' << O.Owner << ':' << O.Version << ':'
          << FmtDouble(O.Mass) << ':' << FmtDouble(O.EnthalpyJ) << ':'
          << FmtDouble(O.VolumeM3) << ':' << FmtVec(O.MomentumKgMps) << ':'
          << FmtVec(O.AngularMomentumKgM2ps) << ':';
        for (const auto& Sp : O.SpeciesMol)
        {
            S << Sp.first << '=' << FmtDouble(Sp.second) << ',';
        }
        S << "];";
    }
    S << "J=" << Journal.size() << ";";
    for (const auto& J : Journal)
    {
        S << J.Seq << '/' << J.Epoch << '/' << J.OpId << '/' << J.IdemKey << '/'
          << J.CanonicalTransfers << ';';
    }
    S << "M=" << MoveReceipts.size() << ";";
    for (const auto& Kv : MoveReceipts)
    {
        const FRegionMoveOutcome& M = Kv.second;
        S << M.Key << '/' << M.Object << '/' << M.ToOwner << '/' << M.ExpectedEpoch << '/'
          << M.Tick << '/' << M.EventId << '/' << static_cast<int>(M.Code) << ';';
    }
    S << "P=";
    for (const auto& Kv : Pending)
    {
        S << Kv.first << "=[";
        for (const std::string& Id : Kv.second) S << Id << ',';
        S << "];";
    }
    return S.str();
}

uint64_t FStateStore::StateDigest() const
{
    const std::string T = CanonicalState();
    uint64_t H = 1469598103934665603ULL;
    for (unsigned char C : T)
    {
        H ^= static_cast<uint64_t>(C);
        H *= 1099511628211ULL;
    }
    return H;
}

FResult FStateStore::Execute(const FProposal& P, bool bInjectFailAfterReserve)
{
    const auto ValidId = [](const std::string& Id) {
        return !Id.empty() && Id.find_first_of("\t\r\n|;,") == std::string::npos;
    };
    if (!ValidId(P.OpId) || !ValidId(P.IdemKey)) return {EStatus::InvalidInput, false};
    for (const FTransfer& T : P.Transfers)
    {
        if (!ValidId(T.Object) || !ValidId(T.FromOwner) || !ValidId(T.ToOwner) ||
            (!T.ToObject.empty() && !ValidId(T.ToObject)) || !std::isfinite(T.MassKg))
            return {EStatus::InvalidInput, false};
    }
    const std::string PropSig = std::to_string(P.ExpectedEpoch) + "#" + CanonicalTransfers(P.Transfers);
    auto ItIdem = IdemResult.find(P.IdemKey);
    if (ItIdem != IdemResult.end())
    {
        auto ItSig = IdemSig.find(P.IdemKey);
        if (ItSig == IdemSig.end() || ItSig->second != PropSig)
        {
            return {EStatus::IdemConflict, false};
        }
        FResult R = ItIdem->second;
        R.bReplayed = true;
        return R;
    }
    if (P.ExpectedEpoch != Epoch)
    {
        return {EStatus::StaleEpoch, false};
    }
    if (P.Transfers.empty() || Epoch == UINT64_MAX || Seq == UINT64_MAX || Pending.count(P.OpId))
    {
        return {EStatus::InvalidInput, false};
    }
    std::set<std::string> Seen;
    std::set<std::string> Destinations;
    std::map<std::string, double> MoveMass;
    for (const FTransfer& T : P.Transfers)
    {
        if (T.Object.empty() || T.FromOwner.empty() || T.ToOwner.empty())
        {
            return {EStatus::InvalidInput, false};
        }
        if (!Seen.insert(T.Object).second || Destinations.count(T.Object))
        {
            return {EStatus::DuplicateObject, false};
        }
        auto It = Objects.find(T.Object);
        if (It == Objects.end() || It->second.Owner != T.FromOwner)
        {
            return {EStatus::OwnerConflict, false};
        }
        if (!FiniteObject(It->second) || It->second.Version == UINT64_MAX ||
            It->second.Mass <= 0.0 || (T.Fraction != 0 && T.MassKg != 0))
            return {EStatus::InvalidInput, false};
        const double Frac = T.Fraction;
        if (Frac < 0.0 || Frac > 1.0 || !std::isfinite(Frac))
        {
            return {EStatus::InvalidInput, false};
        }
        const double Mv = Frac > 0.0 ? It->second.Mass * Frac : T.MassKg;
        if (Mv <= 0.0 || !std::isfinite(Mv) || Mv > It->second.Mass)
        {
            return {EStatus::Overdraw, false};
        }
        MoveMass[T.Object] = Mv;
        const bool Generated = T.ToObject.empty() || T.ToObject == T.Object;
        const auto Destination = Generated ? P.OpId + ":" + T.Object + ":" + std::to_string(Seq + 1) : T.ToObject;
        if (Seen.count(Destination) || !Destinations.insert(Destination).second)
            return {EStatus::DuplicateObject, false};
        auto Target = Objects.find(Destination);
        if (Target != Objects.end())
        {
            if (Generated) return {EStatus::DuplicateObject, false};
            if (Target->second.Owner != T.ToOwner) return {EStatus::OwnerConflict, false};
            if (!FiniteObject(Target->second) || Target->second.Version == UINT64_MAX)
                return {EStatus::InvalidInput, false};
        }
    }
    auto Reservations = Pending;
    Reservations[P.OpId] = [&P]() {
        std::vector<std::string> Ids;
        for (const FTransfer& T : P.Transfers) Ids.push_back(T.Object);
        return Ids;
    }();
    if (bInjectFailAfterReserve)
    {
        return {EStatus::InjectedFailure, false};
    }
    std::map<std::string, FObject> Staged = Objects;
    for (const FTransfer& T : P.Transfers)
    {
        FObject& Src = Staged[T.Object];
        if (!FiniteObject(Src)) return {EStatus::InvalidInput, false};
        const double Frac = T.Fraction > 0.0 ? T.Fraction
            : (Src.Mass > 0.0 ? MoveMass[T.Object] / Src.Mass : 0.0);
        FObject Moved;
        Moved.Owner = T.ToOwner;
        Moved.Mass = Src.Mass * Frac;
        Moved.EnthalpyJ = Src.EnthalpyJ * Frac;
        Moved.VolumeM3 = Src.VolumeM3 * Frac;
        Moved.MomentumKgMps = {Src.MomentumKgMps.X * Frac, Src.MomentumKgMps.Y * Frac,
                               Src.MomentumKgMps.Z * Frac};
        Moved.AngularMomentumKgM2ps = {Src.AngularMomentumKgM2ps.X * Frac,
            Src.AngularMomentumKgM2ps.Y * Frac, Src.AngularMomentumKgM2ps.Z * Frac};
        for (const auto& Kv : Src.SpeciesMol) Moved.SpeciesMol[Kv.first] = Kv.second * Frac;
        SubtractFraction(Src, Frac);
        Src.Version += 1;
        if (!FiniteObject(Src)) return {EStatus::InvalidInput, false};
        if (!T.ToObject.empty() && T.ToObject != T.Object)
        {
            auto ItDst = Staged.find(T.ToObject);
            if (ItDst == Staged.end())
            {
                Moved.Id = T.ToObject;
                Staged[T.ToObject] = Moved;
            }
            else
            {
                AddObjectState(ItDst->second, Moved, 1.0);
                if (!FiniteObject(ItDst->second)) return {EStatus::InvalidInput, false};
                ItDst->second.Version += 1;
            }
        }
        else
        {
            // owner-only transfer of quanta into a new child object
            const std::string ChildId = P.OpId + ":" + T.Object + ":" + std::to_string(Seq + 1);
            Moved.Id = ChildId;
            Staged[ChildId] = Moved;
        }
    }
    Objects = Staged;
    Epoch += 1;
    Seq += 1;
    Reservations.erase(P.OpId);
    Pending.swap(Reservations);
    FJournalEntry J;
    J.Seq = Seq;
    J.Epoch = Epoch;
    J.OpId = P.OpId;
    J.IdemKey = P.IdemKey;
    J.CanonicalTransfers = CanonicalTransfers(P.Transfers);
    Journal.push_back(J);
    FResult R{EStatus::Ok, false};
    IdemResult[P.IdemKey] = R;
    IdemSig[P.IdemKey] = PropSig;
    return R;
}

bool FStateStore::Serialize(std::string& OutText) const
{
    std::ostringstream S;
    S << std::setprecision(17);
    S << "CANON=1\n";
    S << "META\t" << Epoch << '\t' << Seq << '\t' << SideEffects << '\n';
    for (const auto& Kv : Objects)
    {
        const FObject& O = Kv.second;
        S << "OBJ\t" << Kv.first << '\t' << O.Owner << '\t' << O.Version << '\t'
          << FmtDouble(O.Mass) << '\t' << FmtDouble(O.EnthalpyJ) << '\t'
          << FmtDouble(O.VolumeM3) << '\t' << FmtVec(O.MomentumKgMps) << '\t'
          << FmtVec(O.AngularMomentumKgM2ps) << '\t';
        bool bFirst = true;
        for (const auto& Sp : O.SpeciesMol)
        {
            if (!bFirst) S << ',';
            S << Sp.first << '=' << FmtDouble(Sp.second);
            bFirst = false;
        }
        if (bFirst) S << '-';
        S << '\n';
    }
    for (const auto& Kv : Pending)
    {
        S << "PEND\t" << Kv.first << '\t';
        for (const std::string& Id : Kv.second) S << Id << ',';
        S << '\n';
    }
    for (const auto& J : Journal)
    {
        S << "JOUR\t" << J.Seq << '\t' << J.Epoch << '\t' << J.OpId << '\t'
          << J.IdemKey << '\t' << J.CanonicalTransfers << '\n';
    }
    for (const auto& Kv : MoveReceipts)
    {
        const FRegionMoveOutcome& M = Kv.second;
        S << "MOVE\t" << M.Key << '\t' << M.Object << '\t' << M.ToOwner << '\t'
          << M.ExpectedEpoch << '\t' << M.Tick << '\t' << M.EventId << '\t'
          << static_cast<int>(M.Code) << '\n';
    }
    OutText = S.str();
    return true;
}

template<class T>
static bool ReadNumber(const std::string& Text, T& Value)
{
    const auto End = Text.data() + Text.size();
    const auto Parsed = std::from_chars(Text.data(), End, Value);
    return Parsed.ec == std::errc{} && Parsed.ptr == End;
}

bool FStateStore::Restore(const std::string& InText)
{
    std::istringstream In(InText);
    std::string Line;
    std::map<std::string, FObject> NewObjects;
    std::map<std::string, std::vector<std::string>> NewPending;
    std::vector<FJournalEntry> NewJournal;
    std::map<std::string, FRegionMoveOutcome> NewMoveReceipts;
    uint64_t NewEpoch = 0, NewSeq = 0, NewSide = 0;
    bool bMeta = false;
    while (std::getline(In, Line))
    {
        if (Line == "CANON=1" || Line.empty()) continue;
        std::istringstream L(Line);
        std::string Tag;
        std::getline(L, Tag, '\t');
        if (Tag == "META")
        {
            std::string E, S, X;
            if (!std::getline(L, E, '\t') || !std::getline(L, S, '\t') || !std::getline(L, X, '\t'))
                return false;
            if (!ReadNumber(E, NewEpoch) || !ReadNumber(S, NewSeq) || !ReadNumber(X, NewSide)) return false;
            bMeta = true;
        }
        else if (Tag == "OBJ")
        {
            std::vector<std::string> F;
            std::string Item;
            while (std::getline(L, Item, '\t')) F.push_back(Item);
            if (F.size() != 9) return false;
            FObject O;
            O.Id = F[0];
            O.Owner = F[1];
            if (!ReadNumber(F[2], O.Version) || !ReadNumber(F[3], O.Mass) ||
                !ReadNumber(F[4], O.EnthalpyJ) || !ReadNumber(F[5], O.VolumeM3)) return false;
            auto ParseVec = [](const std::string& T, FVec3& V) {
                std::istringstream VS(T);
                std::string A, B, C;
                if (!std::getline(VS, A, ',') || !std::getline(VS, B, ',') || !std::getline(VS, C, ','))
                    return false;
                return ReadNumber(A, V.X) && ReadNumber(B, V.Y) && ReadNumber(C, V.Z);
            };
            if (!ParseVec(F[6], O.MomentumKgMps) || !ParseVec(F[7], O.AngularMomentumKgM2ps))
                return false;
            if (F[8] != "-")
            {
                std::istringstream SS(F[8]);
                std::string Tok;
                while (std::getline(SS, Tok, ','))
                {
                    if (Tok.empty()) continue;
                    std::size_t Eq = Tok.find('=');
                    if (Eq == std::string::npos) return false;
                    if (!ReadNumber(Tok.substr(Eq + 1), O.SpeciesMol[Tok.substr(0, Eq)])) return false;
                }
            }
            if (!FiniteObject(O) || !NewObjects.emplace(O.Id, O).second) return false;
        }
        else if (Tag == "PEND")
        {
            std::string Id, List;
            if (!std::getline(L, Id, '\t') || !std::getline(L, List)) return false;
            std::istringstream LS(List);
            std::string Tok;
            std::vector<std::string> V;
            while (std::getline(LS, Tok, ','))
            {
                if (!Tok.empty()) V.push_back(Tok);
            }
            NewPending[Id] = V;
        }
        else if (Tag == "JOUR")
        {
            std::vector<std::string> F;
            std::string Item;
            while (std::getline(L, Item, '\t')) F.push_back(Item);
            if (F.size() != 5) return false;
            FJournalEntry J;
            if (!ReadNumber(F[0], J.Seq) || !ReadNumber(F[1], J.Epoch)) return false;
            J.OpId = F[2];
            J.IdemKey = F[3];
            J.CanonicalTransfers = F[4];
            NewJournal.push_back(J);
        }
        else if (Tag == "MOVE")
        {
            std::vector<std::string> F;
            std::string Item;
            while (std::getline(L, Item, '\t')) F.push_back(Item);
            if (F.size() != 7) return false;
            FRegionMoveOutcome M;
            M.Key = F[0];
            M.Object = F[1];
            M.ToOwner = F[2];
            if (!ReadNumber(F[3], M.ExpectedEpoch) || !ReadNumber(F[4], M.Tick) ||
                !ReadNumber(F[5], M.EventId)) return false;
            int Code = -1;
            if (!ReadNumber(F[6], Code) || Code < static_cast<int>(EStatus::Ok) ||
                Code > static_cast<int>(EStatus::RejectedTopology)) return false;
            M.Code = static_cast<EStatus>(Code);
            if (!NewMoveReceipts.emplace(M.Key, M).second) return false;
        }
    }
    size_t AppliedMoves = 0;
    for (const auto& Kv : NewMoveReceipts)
        if (Kv.second.Code == EStatus::Ok) ++AppliedMoves;
    if (!bMeta || NewSeq != NewJournal.size() + AppliedMoves || NewEpoch < NewSeq) return false;
    FStateStore Staged;
    uint64_t LastJournalSeq = 0;
    for (const auto& J : NewJournal)
    {
        if (J.Seq <= LastJournalSeq || J.Seq > NewSeq ||
            J.Epoch != NewEpoch - NewSeq + J.Seq ||
            !Staged.IdemResult.emplace(J.IdemKey, FResult{EStatus::Ok, false}).second) return false;
        LastJournalSeq = J.Seq;
        Staged.IdemSig[J.IdemKey] = std::to_string(J.Epoch - 1) + "#" + J.CanonicalTransfers;
    }
    Staged.Objects = std::move(NewObjects);
    Staged.Pending = std::move(NewPending);
    Staged.Journal = std::move(NewJournal);
    Staged.MoveReceipts = std::move(NewMoveReceipts);
    for (const auto& Kv : Staged.MoveReceipts)
    {
        if (Kv.second.Code == EStatus::Ok)
            Staged.MoveClaims[Kv.second.Object + "|" + std::to_string(Kv.second.Tick)] = Kv.second.EventId;
    }
    Staged.Epoch = NewEpoch;
    Staged.Seq = NewSeq;
    Staged.SideEffects = NewSide;
    std::string Canonical;
    if (!Staged.Serialize(Canonical) || Canonical != InText) return false;
    *this = std::move(Staged);
    return true;
}

EStatus FStateStore::SplitTopology(const std::string& ParentId,
    const std::vector<std::vector<std::string>>& Groups, std::string& OutError)
{
    auto It = Objects.find(ParentId);
    if (It == Objects.end())
    {
        OutError = "PARENT_NOT_FOUND";
        return EStatus::NotFound;
    }
    if (Groups.size() < 2)
    {
        OutError = "NEED_TWO_GROUPS";
        return EStatus::RejectedTopology;
    }
    std::set<std::string> AllNodes;
    double TotalWeight = 0.0;
    for (const auto& Group : Groups)
    {
        if (Group.empty())
        {
            OutError = "EMPTY_GROUP";
            return EStatus::RejectedTopology;
        }
        for (const std::string& Node : Group)
        {
            if (!AllNodes.insert(Node).second)
            {
                OutError = "DUPLICATE_NODE";
                return EStatus::RejectedTopology;
            }
            TotalWeight += 1.0;
        }
    }
    if (!(TotalWeight > 0.0) || !FiniteObject(It->second))
    {
        OutError = "INVALID_PARENT";
        return EStatus::InvalidInput;
    }
    const FObject Parent = It->second;
    std::map<std::string, FObject> Staged = Objects;
    Staged.erase(ParentId);
    for (std::size_t G = 0; G < Groups.size(); ++G)
    {
        const double Frac = static_cast<double>(Groups[G].size()) / TotalWeight;
        std::string Key = ParentId + "|" + std::to_string(G);
        for (const std::string& Node : Groups[G]) Key += "|" + Node;
        uint64_t H = 1469598103934665603ULL;
        for (unsigned char C : Key) { H ^= static_cast<uint64_t>(C); H *= 1099511628211ULL; }
        std::ostringstream Hex;
        Hex << std::hex << H;
        FObject Child;
        Child.Id = "frag_" + Hex.str();
        Child.Owner = Parent.Owner;
        Child.Mass = Parent.Mass * Frac;
        Child.EnthalpyJ = Parent.EnthalpyJ * Frac;
        Child.VolumeM3 = Parent.VolumeM3 * Frac;
        Child.MomentumKgMps = {Parent.MomentumKgMps.X * Frac, Parent.MomentumKgMps.Y * Frac,
                               Parent.MomentumKgMps.Z * Frac};
        Child.AngularMomentumKgM2ps = {Parent.AngularMomentumKgM2ps.X * Frac,
            Parent.AngularMomentumKgM2ps.Y * Frac, Parent.AngularMomentumKgM2ps.Z * Frac};
        for (const auto& Kv : Parent.SpeciesMol) Child.SpeciesMol[Kv.first] = Kv.second * Frac;
        if (!Staged.emplace(Child.Id, Child).second)
        {
            OutError = "CHILD_ID_CONFLICT";
            return EStatus::DuplicateObject;
        }
    }
    Objects = Staged;
    OutError.clear();
    return EStatus::Ok;
}

EStatus FEnergyEventLedger::CommitEvent(const std::string& EventId, const std::string& Producer,
    const std::string& PayloadSignature, double AmountJ)
{
    if (EventId.empty() || !std::isfinite(AmountJ)) return EStatus::InvalidInput;
    auto It = Entries.find(EventId);
    if (It != Entries.end())
    {
        if (It->second.PayloadSignature != PayloadSignature || It->second.AmountJ != AmountJ)
            return EStatus::IdemConflict;
        return EStatus::Duplicate;
    }
    Entries[EventId] = {Producer, PayloadSignature, AmountJ};
    return EStatus::Ok;
}

double FEnergyEventLedger::TotalJ() const
{
    double Sum = 0.0;
    for (const auto& Kv : Entries) Sum += Kv.second.AmountJ;
    return Sum;
}

EStatus FPortalClockState::TryCross(const std::string& EventId, uint64_t Epoch,
    uint64_t ExpectedEpoch, int CooldownTicks, bool bTopologyValid, bool bPolicySupported)
{
    if (!bPolicySupported) return EStatus::UnsupportedPolicy;
    if (!bTopologyValid) return EStatus::RejectedTopology;
    if (Epoch != ExpectedEpoch) return EStatus::StaleEpoch;
    if (EventId.empty() || CooldownTicks > 0) return EStatus::InvalidInput;
    if (CrossedSeq.find(EventId) != CrossedSeq.end()) return EStatus::Duplicate;
    NextSeq += 1;
    CrossedSeq[EventId] = NextSeq;
    ExternalWorkCount += 1;
    return EStatus::Ok;
}

EStatus FBudgetQueue::RunPhase(const std::vector<FBudgetEvent>& Input, int Budget,
    std::vector<FBudgetEvent>& OutCommitted, std::string& OutToken)
{
    if (Budget < 0 || &OutCommitted == &Backlog) return EStatus::InvalidInput;
    for (const FBudgetEvent& Event : Input)
    {
        if (Event.Cost < 0 || Event.Id.empty()) return EStatus::InvalidInput;
    }
    // Input may refer to either output from the previous phase.
    std::vector<FBudgetEvent> Ordered = Input;
    OutCommitted.clear();
    std::stable_sort(Ordered.begin(), Ordered.end(), [](const FBudgetEvent& A, const FBudgetEvent& B) {
        if (A.Cost != B.Cost) return A.Cost > B.Cost;
        return A.Id < B.Id;
    });
    int Remaining = Budget;
    Backlog.clear();
    for (const FBudgetEvent& E : Ordered)
    {
        if (E.Cost <= Remaining)
        {
            OutCommitted.push_back(E);
            Remaining -= E.Cost;
        }
        else
        {
            Backlog.push_back(E);
        }
    }
    OutToken = "token:" + std::to_string(OutCommitted.size()) + ":" + std::to_string(Backlog.size());
    return EStatus::Ok;
}
} // namespace CrossSystemRemediation2

#endif
