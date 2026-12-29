// ARS-05 native scoped automation tests (pure contract, no world/assets).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ARS/ArsVisualCostContract.h"

namespace ArsCostTests
{
    using namespace ArsVisualCost;

    static FDescriptor MakeCostDescriptor()
    {
        FDescriptor D;
        D.GeometryKey = TEXT("stone_block_a");
        D.LodBoundsCm = FVector(120, 80, 60);
        D.MaterialIdentity = TEXT("M_Stone");
        D.MaterialSlots.Add(TEXT("M_Stone"));
        D.bInstancingEligible = true;
        D.bCastShadow = true;
        D.bVisible = true;
        D.Mobility = TEXT("Static");
        D.LodPolicy = TEXT("Auto");
        D.CostHints.Triangles = 24;
        D.CostHints.MaterialComplexity = 1;
        D.CostHints.DrawCallsHint = 1;
        D.Fallback.MeshPath = TEXT("/Engine/BasicShapes/Cube.Cube");
        D.Fallback.MaterialPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
        return D;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsCostDescriptorTest,
    "Game.ARS.Cost.DescriptorParseAndValidate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsCostDescriptorTest::RunTest(const FString& Parameters)
{
    using namespace ArsVisualCost;
    using namespace ArsCostTests;
    FCaps Caps;
    FString Reason;
    FDescriptor Good = MakeCostDescriptor();
    TestTrue(TEXT("valid descriptor"), ValidateDescriptor(Good, Caps, Reason));
    FDescriptor BadKey = Good; BadKey.GeometryKey.Reset();
    TestFalse(TEXT("missing geometry rejected"), ValidateDescriptor(BadKey, Caps, Reason));
    TestEqual(TEXT("missing geometry reason"), Reason, FString(TEXT("MISSING_GEOMETRY_KEY")));
    FDescriptor BadBounds = Good; BadBounds.LodBoundsCm = FVector(-1, 10, 10);
    TestFalse(TEXT("bad bounds rejected"), ValidateDescriptor(BadBounds, Caps, Reason));
    FDescriptor TooManySlots = Good;
    for (int32 i = 0; i < Caps.MaxMaterialSlots + 1; ++i) { TooManySlots.MaterialSlots.Add(FString::Printf(TEXT("M%d"), i)); }
    TestFalse(TEXT("material slot cap rejected"), ValidateDescriptor(TooManySlots, Caps, Reason));
    FDescriptor NoFallback = Good; NoFallback.Fallback.MaterialPath.Reset();
    TestFalse(TEXT("missing fallback rejected"), ValidateDescriptor(NoFallback, Caps, Reason));
    const FString Json = TEXT("{\"geometry_key\":\"stone_block_a\",\"lod_bounds_cm\":[120,80,60],\"material_identity\":\"M_Stone\",\"material_slots\":[\"M_Stone\"],\"instancing_eligible\":true,\"foliage\":false,\"cast_shadow\":true,\"visible\":true,\"mobility\":\"Static\",\"lod_policy\":\"Auto\",\"cost_hints\":{\"triangles\":24,\"material_complexity\":1,\"draw_calls_hint\":1},\"fallback\":{\"mesh_path\":\"/Engine/BasicShapes/Cube.Cube\",\"material_path\":\"/Game/SangiusTerra/Materials/M_Stone.M_Stone\"}}");
    FDescriptor Parsed;
    TestTrue(TEXT("json parse valid"), ParseDescriptorJson(Json, Parsed, Reason));
    TestEqual(TEXT("parsed geometry"), Parsed.GeometryKey, FString(TEXT("stone_block_a")));
    TestEqual(TEXT("parsed slots"), Parsed.MaterialSlots.Num(), 1);
    TestTrue(TEXT("parsed flags"), Parsed.bInstancingEligible && !Parsed.bFoliage && Parsed.bCastShadow && Parsed.bVisible);
    TestTrue(TEXT("parsed bounds"), Parsed.LodBoundsCm.Equals(FVector(120, 80, 60), 0.001));
    const FString UnknownJson = TEXT("{\"geometry_key\":\"x\",\"unknown_extra\":1}");
    TestFalse(TEXT("unknown field rejected"), ParseDescriptorJson(UnknownJson, Parsed, Reason));
    TestTrue(TEXT("unknown field reason"), Reason.StartsWith(TEXT("UNKNOWN_FIELD:")));
    TestFalse(TEXT("bad json rejected"), ParseDescriptorJson(TEXT("{not json"), Parsed, Reason));
    const FString WrongBoolJson = Json.Replace(TEXT("\"visible\":true"), TEXT("\"visible\":\"no\""));
    TestFalse(TEXT("wrong bool type rejected"), ParseDescriptorJson(WrongBoolJson, Parsed, Reason));
    TestTrue(TEXT("wrong bool reason"), Reason.StartsWith(TEXT("INVALID_FIELD_TYPE:")));
    const FString WrongMobilityJson = Json.Replace(TEXT("\"mobility\":\"Static\""), TEXT("\"mobility\":123"));
    TestFalse(TEXT("wrong string type rejected"), ParseDescriptorJson(WrongMobilityJson, Parsed, Reason));
    const FString UnknownNestedJson = Json.Replace(TEXT("\"triangles\":24"), TEXT("\"bogus\":1,\"triangles\":24"));
    TestFalse(TEXT("unknown nested field rejected"), ParseDescriptorJson(UnknownNestedJson, Parsed, Reason));
    TestTrue(TEXT("unknown nested reason"), Reason.StartsWith(TEXT("UNKNOWN_NESTED_FIELD:")));
    const FString BadNestedTypeJson = Json.Replace(TEXT("\"triangles\":24"), TEXT("\"triangles\":\"24\""));
    TestFalse(TEXT("wrong nested type rejected"), ParseDescriptorJson(BadNestedTypeJson, Parsed, Reason));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsCostCompatibilityTest,
    "Game.ARS.Cost.CompatibilityKeyIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsCostCompatibilityTest::RunTest(const FString& Parameters)
{
    using namespace ArsVisualCost;
    using namespace ArsCostTests;
    FDescriptor A = MakeCostDescriptor();
    FDescriptor B = MakeCostDescriptor();
    TestEqual(TEXT("identical descriptors share key"), BuildCompatibilityKey(A), BuildCompatibilityKey(B));
    FDescriptor DiffSlot = A; DiffSlot.MaterialSlots[0] = TEXT("M_Wood");
    TestFalse(TEXT("material slot differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffSlot));
    TestFalse(TEXT("override signature differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(A, TEXT("override:M_Wood")));
    FDescriptor DiffMobility = A; DiffMobility.Mobility = TEXT("Movable");
    TestFalse(TEXT("mobility differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffMobility));
    FDescriptor DiffLod = A; DiffLod.LodPolicy = TEXT("ForcedManual");
    TestFalse(TEXT("lod policy differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffLod));
    FDescriptor DiffShadow = A; DiffShadow.bCastShadow = false;
    TestFalse(TEXT("shadow differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffShadow));
    FDescriptor DiffVis = A; DiffVis.bVisible = false;
    TestFalse(TEXT("visibility differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffVis));
    FDescriptor DiffInst = A; DiffInst.bInstancingEligible = false;
    TestFalse(TEXT("instancing eligibility differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffInst));
    FDescriptor DiffFoliage = A; DiffFoliage.bFoliage = true;
    TestFalse(TEXT("foliage flag differs"), BuildCompatibilityKey(A) == BuildCompatibilityKey(DiffFoliage));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArsCostFallbackDecisionTest,
    "Game.ARS.Cost.FallbackAndBudgetPolicy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FArsCostFallbackDecisionTest::RunTest(const FString& Parameters)
{
    using namespace ArsVisualCost;
    using namespace ArsCostTests;
    FCaps Caps;
    FString Reason;
    FDescriptor Good = MakeCostDescriptor();
    TestTrue(TEXT("trial without evidence"), ClassifyDecision(Good, Caps, false, false, true, Reason) == EDecision::Trial);
    TestTrue(TEXT("adopt with measured budget"), ClassifyDecision(Good, Caps, true, true, true, Reason) == EDecision::Adopt);
    TestTrue(TEXT("defer over budget"), ClassifyDecision(Good, Caps, true, false, true, Reason) == EDecision::Defer);
    FDescriptor Incompatible = Good; Incompatible.Mobility = TEXT("Movable");
    TestTrue(TEXT("reject incompatible ownership"), ClassifyDecision(Incompatible, Caps, true, true, false, Reason) == EDecision::Reject);
    FDescriptor Invalid = Good; Invalid.MaterialIdentity.Reset();
    TestTrue(TEXT("reject invalid descriptor"), ClassifyDecision(Invalid, Caps, true, true, true, Reason) == EDecision::Reject);
    FDescriptor OverBudget = Good; OverBudget.CostHints.Triangles = Caps.MaxTriangles + 1;
    TestFalse(TEXT("triangle budget descriptor rejected"), ValidateDescriptor(OverBudget, Caps, Reason));
    TestTrue(TEXT("fallback is explicit"), !Good.Fallback.MeshPath.IsEmpty() && !Good.Fallback.MaterialPath.IsEmpty());
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
