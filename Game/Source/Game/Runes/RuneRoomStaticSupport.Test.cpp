#include "RuneRoomStaticSupport.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using namespace RuneRoomStaticSupport;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStaticSupportLoads, "Game.Runes.Physics.FullRoom.StaticSupport.Loads", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStaticSupportLoads::RunTest(const FString&)
{
    using RuneRoomStaticSupport::EFailure;
    const FVector3d Square[4] = { FVector3d(-1,-1,0), FVector3d(1,-1,0), FVector3d(1,1,0), FVector3d(-1,1,0) };
    FLoadSet Result; EFailure Failure;
    TestTrue(TEXT("centered center-of-pressure has feasible positive loads"), SolveNormalLoads(Square, 4, FVector3d::ZeroVector, 10, Result, Failure));
    TestEqual(TEXT("failure clear"), uint8(Failure), uint8(EFailure::None));
    TestEqual(TEXT("fixed iteration work"), Result.WorkUnits, uint64(4 * SolverPasses));
    for (int32 I = 0; I < Result.Count; ++I) TestTrue(TEXT("loads nonnegative"), Result.LoadsN[I] >= 0);
    TestTrue(TEXT("normal force residual"), FMath::Abs(Result.ResidualForceN) <= 1.e-8);
    TestTrue(TEXT("moment residual"), Result.ResidualMomentNm <= 1.e-8);

    const FVector3d Edge[2] = { FVector3d(-1,0,0), FVector3d(1,0,0) };
    FLoadSet Sentinel; Sentinel.Count = 77;
    TestFalse(TEXT("outside support polygon rejects equilibrium"), SolveNormalLoads(Edge, 2, FVector3d(2,0,0), 10, Sentinel, Failure));
    TestEqual(TEXT("load failure code"), uint8(Failure), uint8(EFailure::Loads));
    TestEqual(TEXT("output unchanged on load failure"), Sentinel.Count, 77);

    const FVector3d Invalid[1] = { FVector3d(std::numeric_limits<double>::quiet_NaN(),0,0) };
    TestFalse(TEXT("nonfinite contact rejects"), SolveNormalLoads(Invalid, 1, FVector3d::ZeroVector, 10, Sentinel, Failure));
    TestEqual(TEXT("nonfinite failure code"), uint8(Failure), uint8(EFailure::NonFinite));
    TestEqual(TEXT("output unchanged on nonfinite"), Sentinel.Count, 77);
    TestFalse(TEXT("capacity rejects before work"), SolveNormalLoads(Square, MaxPatches + 1, FVector3d::ZeroVector, 10, Sentinel, Failure));
    TestEqual(TEXT("capacity failure code"), uint8(Failure), uint8(EFailure::InvalidInput));
    TestFalse(TEXT("solver-work cap rejects before fixed iterations"), SolveNormalLoads(Square, MaxLoadPoints + 1, FVector3d::ZeroVector, 10, Sentinel, Failure));
    TestEqual(TEXT("solver-work cap failure code"), uint8(Failure), uint8(EFailure::Capacity));
    TestEqual(TEXT("output unchanged after solver-work cap rejection"), Sentinel.Count, 77);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStaticSupportRoomPlanes, "Game.Runes.Physics.FullRoom.StaticSupport.RoomPlanes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStaticSupportRoomPlanes::RunTest(const FString&)
{
    using RuneRoomStaticSupport::EFailure;
    RuneRoomContact::FPlane Canonical[6] = {
        { FVector3d(1,0,0), -1.0 }, { FVector3d(-1,0,0), -1.0 },
        { FVector3d(0,1,0), -1.0 }, { FVector3d(0,-1,0), -1.0 },
        { FVector3d(0,0,1), -1.0 }, { FVector3d(0,0,-1), -1.0 }
    };
    const FVector3d Gravity(0, 0, -9.81);
    EFailure Failure = EFailure::InvalidInput;
    int32 Floor = 77;
    TestTrue(TEXT("canonical room with floor and ceiling accepted"), ValidateRoomPlanes(Canonical, Gravity, Floor, Failure));
    TestEqual(TEXT("upward floor selected"), Floor, 4);
    TestEqual(TEXT("plane validation clears failure"), uint8(Failure), uint8(EFailure::None));

    auto ExpectRejectedUnchanged = [this, &Gravity](RuneRoomContact::FPlane* Planes, const FVector3d& TestGravity, EFailure Expected, const TCHAR* Label)
    {
        int32 UnchangedFloor = 77;
        EFailure Why = EFailure::None;
        TestFalse(Label, ValidateRoomPlanes(Planes, TestGravity, UnchangedFloor, Why));
        TestEqual(TEXT("failure leaves selected floor unchanged"), UnchangedFloor, 77);
        TestEqual(TEXT("expected plane-validation failure"), uint8(Why), uint8(Expected));
    };
    RuneRoomContact::FPlane Invalid[6];
    FMemory::Memcpy(Invalid, Canonical, sizeof(Canonical));
    Swap(Invalid[0], Invalid[1]);
    ExpectRejectedUnchanged(Invalid, Gravity, EFailure::InvalidInput, TEXT("noncanonical plane order rejected"));
    FMemory::Memcpy(Invalid, Canonical, sizeof(Canonical));
    Invalid[1].Offset = 1.0;
    ExpectRejectedUnchanged(Invalid, Gravity, EFailure::InvalidInput, TEXT("nonpositive room extent rejected"));
    FMemory::Memcpy(Invalid, Canonical, sizeof(Canonical));
    Invalid[2].Offset = std::numeric_limits<double>::quiet_NaN();
    ExpectRejectedUnchanged(Invalid, Gravity, EFailure::NonFinite, TEXT("nonfinite plane offset rejected"));
    ExpectRejectedUnchanged(Canonical, FVector3d(0, 0, 0), EFailure::InvalidInput, TEXT("zero gravity rejected"));
    ExpectRejectedUnchanged(Canonical, FVector3d(1, 0, -9.81), EFailure::InvalidInput, TEXT("nonvertical gravity rejected"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStaticSupportUnsupportedRegime, "Game.Runes.Physics.FullRoom.StaticSupport.Domain", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStaticSupportUnsupportedRegime::RunTest(const FString&)
{
    using RuneRoomStaticSupport::EFailure;
    const FVector3d Centered[1] = { FVector3d::ZeroVector };
    FLoadSet Out; Out.Count = 23; EFailure Failure;
    TestFalse(TEXT("zero support load rejects"), SolveNormalLoads(Centered, 1, FVector3d::ZeroVector, 0, Out, Failure));
    TestEqual(TEXT("undefined load failure code"), uint8(Failure), uint8(EFailure::Loads));
    TestEqual(TEXT("output unchanged after load rejection"), Out.Count, 23);
    return true;
}
#endif
