#include "RuneCaptureOwnerReservation.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneCaptureOwnerReservationTest,
    "Game.Runes.Capture.OwnerReservation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneCaptureOwnerReservationTest::RunTest(const FString&)
{
    RuneCaptureOwnerBridge::FReservations Owners;
    RunePhysicsSceneIdentity::FCapturePermit P;
    P.Source.Handle = {FGuid::NewGuid(), 7, 1};
    P.FieldId = 2; P.Incarnation = 3;
    RuneCaptureOwnerBridge::FReservation A, B;
    TestTrue(TEXT("reserve"), Owners.Reserve(P, 1, A));
    TestFalse(TEXT("two fields cannot reserve same source"), Owners.Reserve(P, 2, B));
    auto Other = P; Other.Source.Handle.Body = 8;
    TestFalse(TEXT("operation cannot alias another source"), Owners.Reserve(Other, 1, B));
    Owners.InvalidateBody(7);
    TestFalse(TEXT("owner removal invalidates pending message"), Owners.IsCurrent(A));
    TestTrue(TEXT("new reservation"), Owners.Reserve(P, 2, B));
    TestFalse(TEXT("late release cannot retire new reservation"), Owners.Release(A));
    TestTrue(TEXT("new owner remains"), Owners.IsCurrent(B));
    Owners.InvalidateField(2);
    TestFalse(TEXT("field removal invalidates"), Owners.IsCurrent(B));
    TestTrue(TEXT("reserve before teardown"), Owners.Reserve(P, 3, A));
    Owners.Reset();
    TestFalse(TEXT("teardown invalidates"), Owners.IsCurrent(A));
    TestTrue(TEXT("reserve after reset"), Owners.Reserve(P, 4, B));
    TestTrue(TEXT("generation never recycled"), B.Generation > A.Generation);
    TestTrue(TEXT("release once"), Owners.Release(B));
    TestFalse(TEXT("duplicate release"), Owners.Release(B));
    return true;
}
#endif
