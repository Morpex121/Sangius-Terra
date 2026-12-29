#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runes/CompoundGeometry.h"
#include "Levels/SliceCanopy.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSTCrownSilhouette, "Game.Levels.CompoundGeometry.CrownSilhouette",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSTCrownSilhouette::RunTest(const FString& Parameters)
{
    auto Inside = [](const SliceGeometry::FConvexPoly& P, const FVector& Point)
    {
        for (int32 I = 0; I < P.I.Num(); I += 3)
        {
            const FVector A = P.V[P.I[I]];
            const FVector N = ((P.V[P.I[I+1]]-A) ^ (P.V[P.I[I+2]]-A)).GetSafeNormal();
            if ((N | (Point-A)) > .001) { return false; }
        }
        return true;
    };
    for (float H : {445.f, 535.f, 600.f, 670.f})
    {
        const FVector Base(620,-290,23);
        const auto Tree = CompoundGeometry::MakeTreeCompound(Base, H, NAME_None, NAME_None);
        if (!TestEqual(TEXT("one trunk, six clusters, six limbs"), Tree.Parts.Num(), 13)) { return false; }
        const auto& Trunk = Tree.Parts[0].Poly;
        for (int32 I = 20; I < 40; ++I)
        {
            TestTrue(TEXT("entire trunk tip inside canopy"), Inside(Tree.Parts[1].Poly, Trunk.V[I]));
        }
        double Top = 0.;
        int32 RenderVerts = 0;
        for (int32 I = 0; I < Tree.Parts.Num(); ++I)
        {
            const auto& P = Tree.Parts[I].Poly;
            auto V = P.V;
            if (I >= 1 && I <= 6)
            {
                auto T = P.I;
                for (int32 K = 0; K < T.Num(); K += 3) { Swap(T[K+1], T[K+2]); }
                TArray<FVector> Normals;
                Normals.Init(FVector::UpVector, V.Num());
                SliceCanopy::FoldLeaves(P, V, T, Normals);
                TestEqual(TEXT("render vertex budget"), V.Num(), 64);
                TestEqual(TEXT("normal count"), Normals.Num(), V.Num());
                TestEqual(TEXT("physical hull unchanged"), P.V.Num(), 50);
                TestEqual(TEXT("foliage triangles"), T.Num(), 124*3);
                for (int32 Index : T) { if (!V.IsValidIndex(Index)) { AddError(TEXT("bad index")); return false; } }
            }
            if (I >= 7)
            {
                FVector End = FVector::ZeroVector;
                for (int32 K = 12; K < 24; ++K) { End += V[K]; }
                TestTrue(TEXT("branch reaches foliage"), Inside(Tree.Parts[FMath::Max(2,I-6)].Poly, End / 12.));
            }
            RenderVerts += V.Num();
            for (const FVector& Point : V) { Top = FMath::Max(Top, Point.Z - Base.Z); }
        }
        TestTrue(TEXT("overall height"), FMath::Abs(Top-H) <= 5.);
        TestEqual(TEXT("full render budget"), RenderVerts, 568);
        UE_LOG(LogTemp, Display, TEXT("CROWN silhouette h=%.1f top=%.2f vertices=%d"), H, Top, RenderVerts);
    }
    return true;
}
#endif
