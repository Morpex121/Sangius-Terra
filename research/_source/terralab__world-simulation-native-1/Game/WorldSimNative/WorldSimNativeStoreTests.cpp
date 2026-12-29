// WORLD-SIMULATION-NATIVE-1: test-only crash-safe store automation tests.
// Uses only OS temp roots with prefix worldsim-rd-store-; never production Saved.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeStore.h"

#include <cstdio>
#include <filesystem>
#include <string>

namespace WsNativeStoreTest
{
    FString WsT(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

    WorldSimNative::FWsJson Payload(const char* Name, int32_t Value)
    {
        using namespace WorldSimNative;
        FWsJson P = FWsJson::MakeObject();
        P.Set("generation_name", FWsJson::MakeString(Name));
        P.Set("value", FWsJson::MakeInt(Value));
        return P;
    }

    void WriteRaw(const std::string& Path, const char* Text)
    {
        FILE* F = nullptr;
#if defined(_WIN32)
        if (fopen_s(&F, Path.c_str(), "wb") != 0) F = nullptr;
#else
        F = std::fopen(Path.c_str(), "wb");
#endif
        if (F) { std::fputs(Text, F); std::fclose(F); }
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeStoreCommitRecoverTest,
    "Game.WorldSim.Store.CommitAndRecover",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeStoreCommitRecoverTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeStoreTest;
    const std::string Root = WsStoreMakeTestRoot();
    TestFalse(TEXT("temp root created"), Root.empty());
    const std::string Leaf = std::filesystem::path(Root).filename().string();
    TestTrue(TEXT("root prefix"), Leaf.rfind("worldsim-rd-store-", 0) == 0);
    TestTrue(TEXT("no Saved"), Root.find("Saved") == std::string::npos && Root.find("saved") == std::string::npos);
    FWsTestStore Store(Root);
    TestTrue(TEXT("commit A"), Store.Commit(Payload("A", 1)).bOk);
    const FWsStoreRecoverResult R1 = Store.Recover();
    TestTrue(TEXT("recover A"), R1.bOk && R1.Payload.Find("generation_name")->StringValue == "A");
    TestTrue(TEXT("commit B"), Store.Commit(Payload("B", 2)).bOk);
    const FWsStoreRecoverResult R2 = Store.Recover();
    TestTrue(TEXT("recover B"), R2.bOk && R2.Generation == 2
        && R2.Payload.Find("generation_name")->StringValue == "B");
    TestTrue(TEXT("prev manifest exists"), std::filesystem::exists(Store.GetPrevManifestPath()));
    Store.Cleanup();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeStoreCrashPointsTest,
    "Game.WorldSim.Store.CrashPointsRecoverLastCommitted",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeStoreCrashPointsTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeStoreTest;
    const char* Points[6] = {"before_temp", "mid_temp", "after_temp_fsync",
        "after_gen_replace", "mid_manifest", "after_manifest"};
    int32_t OkTrials = 0;
    for (const char* Point : Points)
    {
        for (int32_t Trial = 0; Trial < 5; ++Trial)
        {
            const std::string Root = WsStoreMakeTestRoot();
            FWsTestStore Store(Root);
            TestTrue(TEXT("commit A"), Store.Commit(Payload("A", 1)).bOk);
            const FWsStoreCommitResult Crash = Store.Commit(Payload("B", 2), Point);
            TestTrue(TEXT("crash reported"), Crash.bCrashed);
            TestEqual(TEXT("crash point reported"), WsT(Crash.CrashPoint), WsT(Point));
            FWsTestStore Fresh(Root);
            const FWsStoreRecoverResult Rev = Fresh.Recover();
            const std::string Expected = std::string(Point) == "after_manifest" ? "B" : "A";
            const bool bGood = Rev.bOk && Rev.Payload.Find("generation_name")
                && Rev.Payload.Find("generation_name")->StringValue == Expected;
            TestTrue(TEXT("recovered expected generation"), bGood);
            if (bGood) ++OkTrials;
            Fresh.Cleanup();
        }
    }
    TestEqual(TEXT("all 30 crash trials ok"), OkTrials, 30);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeStoreCorruptTest,
    "Game.WorldSim.Store.CorruptLatestFallsBackOrFailsClosed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeStoreCorruptTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeStoreTest;
    {
        const std::string Root = WsStoreMakeTestRoot();
        FWsTestStore Store(Root);
        TestTrue(TEXT("commit A"), Store.Commit(Payload("A", 1)).bOk);
        WriteRaw(Store.GetGenerationPath(1), "{corrupt");
        const FWsStoreRecoverResult R = Store.Recover();
        TestFalse(TEXT("corrupt without fallback fails closed"), R.bOk);
        TestTrue(TEXT("StoreCorrupt error"), R.Error.find("StoreCorrupt") != std::string::npos);
        Store.Cleanup();
    }
    {
        const std::string Root = WsStoreMakeTestRoot();
        FWsTestStore Store(Root);
        Store.Commit(Payload("A", 1));
        Store.Commit(Payload("B", 2));
        WriteRaw(Store.GetGenerationPath(2), "{\"tampered\": true}");
        const FWsStoreRecoverResult R = Store.Recover();
        TestTrue(TEXT("fallback to previous A"), R.bOk && R.Generation == 1
            && R.Payload.Find("generation_name")->StringValue == "A");
        WriteRaw(Store.GetManifestPath(), "{broken");
        const FWsStoreRecoverResult R2 = Store.Recover();
        TestTrue(TEXT("corrupt manifest falls back to previous A"), R2.bOk && R2.Generation == 1
            && R2.Payload.Find("generation_name")->StringValue == "A");
        Store.Cleanup();
    }
    return true;
}

#endif
