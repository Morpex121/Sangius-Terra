#include "ARS/ArsMutableVisualBackend.h"

namespace ArsMutable
{
    namespace TerraSections
    {
        constexpr int32 MaxSlots=64;
        struct FUsage
        {
            int64 Vertices=0,Indices=0,Bytes=0;
            FBox Bounds=FBox(ForceInit);
            bool Visible=false;

            bool Include(const FProcMeshSection& S,const FCaps& C)
            {
                const int32 V=S.ProcVertexBuffer.Num(),I=S.ProcIndexBuffer.Num();
                if((V==0)!=(I==0) || I%3) return false;
                Vertices+=V;
                Indices+=I;
                Bytes+=sizeof(FProcMeshSection)+int64(V)*sizeof(FProcMeshVertex)+int64(I)*sizeof(uint32);
                if(Vertices>C.MaxVertices || Indices>3LL*C.MaxTriangles ||
                    Bytes>C.MaxMeshBytes || Bytes>C.MaxInFlightBytes) return false;
                if(!V) return true;
                Visible|=S.bSectionVisible;
                FBox Box(ForceInit);
                for(const auto& P:S.ProcVertexBuffer)
                {
                    if(P.Position.ContainsNaN() || P.Normal.ContainsNaN() ||
                       P.Tangent.TangentX.ContainsNaN() || P.UV0.ContainsNaN() ||
                       P.UV1.ContainsNaN() || P.UV2.ContainsNaN() || P.UV3.ContainsNaN()) return false;
                    Box+=P.Position;
                }
                for(uint32 Index:S.ProcIndexBuffer)
                    if(Index>=uint32(V)) return false;
                if(!S.SectionLocalBox.IsValid || !Box.Min.Equals(S.SectionLocalBox.Min,.01) ||
                   !Box.Max.Equals(S.SectionLocalBox.Max,.01)) return false;
                Bounds+=Box;
                return true;
            }
        };
    }

    bool FGeometryData::CaptureSections(UProceduralMeshComponent& Source,const FCaps& Limits)
    {
        if(!IsInGameThread() || !Vertices.IsEmpty() || !Triangles.IsEmpty() || !Normals.IsEmpty()) return false;
        const int32 Count=Source.GetNumSections();
        if(Count<1 || Count>TerraSections::MaxSlots) return false;
        TerraSections::FUsage Usage;
        TArray<FProcMeshSection> Pending;
        Pending.Reserve(Count);
        for(int32 I=0;I<Count;++I)
        {
            const auto* S=Source.GetProcMeshSection(I);
            if(!S || !Usage.Include(*S,Limits)) return false;
            Pending.Add(*S);
            Pending.Last().bEnableCollision=false;
        }
        if(!Usage.Visible || !Usage.Bounds.IsValid) return false;
        LocalBounds=Usage.Bounds;
        NumBytes=int32(Usage.Bytes);
        Sections=MoveTemp(Pending);
        return true;
    }

    bool FGeometryData::ValidateSections(const FCaps& Limits) const
    {
        if(Sections.IsEmpty() || Sections.Num()>TerraSections::MaxSlots ||
            !Vertices.IsEmpty() || !Normals.IsEmpty() || !Triangles.IsEmpty()) return false;
        TerraSections::FUsage Usage;
        for(const auto& S:Sections)
            if(S.bEnableCollision || !Usage.Include(S,Limits)) return false;
        return Usage.Visible && NumBytes==Usage.Bytes && LocalBounds.IsValid &&
            Usage.Bounds.Min.Equals(LocalBounds.Min,.01) && Usage.Bounds.Max.Equals(LocalBounds.Max,.01);
    }
}
