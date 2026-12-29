#include "Runes/WaterSphCore.h"
#include "Serialization/Archive.h"

namespace WaterSph
{
static bool ValidAttractor(const FLiquidAttractor& F)
{
    return !F.CenterCm.ContainsNaN() && F.RadiusCm>0. && FMath::IsFinite(F.RadiusCm)
        && FMath::IsFinite(F.MuM3S2);
}

void FCore::ClearFieldHistory()
{
    FieldHistory.Reset();
    HistoryHead=HistorySources=0;
    PendingLiquidS=LiquidFrameRemainingS=0.;
}

bool FCore::QueueFields(double Dt,TConstArrayView<FLiquidAttractor> Sources)
{
    if(!(Dt>0.) || !FMath::IsFinite(PendingLiquidS+Dt) || Sources.Num()>MaxHistorySources)
        return false;
    for(const auto& Field:Sources) if(!ValidAttractor(Field)) return false;
    if(HistoryHead<FieldHistory.Num())
    {
        auto& Tail=FieldHistory.Last();
        bool Same=Tail.Sources.Num()==Sources.Num();
        for(int32 I=0;Same && I<Sources.Num();++I)
        {
            const auto& A=Tail.Sources[I];
            const auto& B=Sources[I];
            Same=A.CenterCm==B.CenterCm && A.RadiusCm==B.RadiusCm && A.MuM3S2==B.MuM3S2;
        }
        if(Same)
        {
            Tail.Seconds+=Dt;
            PendingLiquidS+=Dt;
            return true;
        }
    }
    if(FieldHistory.Num()-HistoryHead>=MaxFieldSpans || HistorySources>MaxHistorySources-Sources.Num())
        return false;
    if(HistoryHead>0 && (HistoryHead*2>=FieldHistory.Num() || FieldHistory.Num()>=MaxFieldSpans))
    {
        FieldHistory.RemoveAt(0,HistoryHead,EAllowShrinking::No);
        HistoryHead=0;
    }
    auto& Span=FieldHistory.AddDefaulted_GetRef();
    Span.Seconds=Dt;
    if(Sources.Num()) Span.Sources.Append(Sources.GetData(),Sources.Num());
    HistorySources+=Sources.Num();
    PendingLiquidS+=Dt;
    return true;
}

bool FCore::ArchiveFields(FArchive& Ar,bool Legacy)
{
    if(Ar.IsLoading())
    {
        FieldHistory.Reset();
        HistoryHead=HistorySources=0;
        RejectedLiquidS=0.;
    }
    // Old frames have only the duration. Never apply a newly created well retroactively.
    if(Legacy)
    {
        if(PendingLiquidS>0.) FieldHistory.AddDefaulted_GetRef().Seconds=PendingLiquidS;
        return true;
    }
    int32 Count=FieldHistory.Num()-HistoryHead;
    Ar<<RejectedLiquidS<<Count;
    if(Ar.IsError() || !FMath::IsFinite(RejectedLiquidS) || RejectedLiquidS<0. ||
       Count<0 || Count>MaxFieldSpans) return false;
    if(Ar.IsLoading()) FieldHistory.SetNum(Count);
    double Sum=0.;
    int32 Total=0;
    for(int32 I=0;I<Count;++I)
    {
        auto& Span=FieldHistory[HistoryHead+I];
        int32 N=Span.Sources.Num();
        Ar<<Span.Seconds<<N;
        if(Ar.IsError() || !(Span.Seconds>0.) || !FMath::IsFinite(Span.Seconds) ||
           N<0 || N>MaxHistorySources-Total) return false;
        Total+=N;
        Sum+=Span.Seconds;
        if(Ar.IsLoading()) Span.Sources.SetNum(N);
        for(auto& F:Span.Sources)
        {
            Ar<<F.CenterCm<<F.RadiusCm<<F.MuM3S2;
            if(Ar.IsError() || !ValidAttractor(F)) return false;
        }
    }
    if(Ar.IsLoading()) HistorySources=Total;
    return Total==HistorySources && FMath::IsFinite(Sum) &&
        FMath::Abs(Sum-PendingLiquidS)<=1.e-9*FMath::Max(1.,Sum);
}
}
