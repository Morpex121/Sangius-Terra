#include <spf/StatefulFacade.h>
#include <iostream>

int main(int argc, char** argv) {
    using namespace spf::em;
    if (argc != 2) return 2;
    CoupledE2Protocol p;
    p.ThermalCatalogCsv=argv[1];
    p.StateId="same"; p.ECapacityJ=p.EAvailableJ=1000;
    p.VocV=10; p.RintOhm=1; p.RcoilOhm=.2; p.RloadOhm=1;
    p.ImaxA=100; p.PterminalMaxW=100000; p.L0H=.5; p.LqHPerM=.1;
    p.MassKg=1; p.Q0=.1; p.QMin=0; p.QMax=1; p.VMax=100;
    p.ThermalMassKg=.2; p.ThermalInitialK=300; p.ThermalValidMaxK=400;
    EmStatus s;
    CoupledE2Session a,c;
    TxResult tx;
    std::string sig;
    bool replay=false;
    if (!a.Init(p,s)) return 2;
    auto b=a;
    if (!a.Step("left",.001,nullptr,tx,s) || !b.Step("right",.002,nullptr,tx,s)
        || !a.Prepare("old",.001,nullptr,tx,sig,c,replay,s) || replay) return 2;
    a=b;
    auto before=a.SerializeSnapshot(s);
    if (before.empty() || a.Commit("old",sig,c,tx,s) || before!=a.SerializeSnapshot(s)
        || a.Journal.size()!=1 || a.Journal.front().RequestId!="right") return 1;
    std::cout<<"PASS divergent copy refused unchanged\n";
    if(!a.Prepare("valid",.001,nullptr,tx,sig,c,replay,s) || replay) return 2;
    const auto expected=c.EAvailableJ;
    c.EAvailableJ=0;
    if(!a.Commit("valid",sig,c,tx,s) || a.EAvailableJ!=expected) return 1;
    std::cout<<"PASS sealed state\n";
    ConductionTxProtocol g;
    g.Cells=2; g.C_JPerK={1000,1000}; g.T0K={300,400};
    g.TMinK={1,1}; g.TMaxK={2000,2000}; g.Edges={{0,1}}; g.G_WPerK={10};
    g.JournalMaxEntries=10;
    ConductionTxSession h;
    if(!h.Init(g,s)) return 2;
    for(int i=0;i<12;++i) {
        if(!h.Step(std::to_string(i),.01,nullptr,tx,s) || tx.SnapshotJson!=h.SerializeSnapshot(s)) return 1;
    }
    if(h.Journal.size()!=10 || h.Journal.front().RequestId!="2") return 1;
    std::cout<<"PASS journal rollover and exact snapshot\n";
    auto raw=h.SerializeSnapshot(s);
    auto pos=raw.find("\"revision\":13");
    if(pos==std::string::npos) return 2;
    raw.replace(pos+11,2,"9223372036854775807");
    if(!h.DeserializeSnapshot(raw,s)) return 2;
    before=h.SerializeSnapshot(s);
    if(h.Step("overflow",.001,nullptr,tx,s) || s.Code!="REFUSED_BUDGET_EXCEEDED"
       || h.SerializeSnapshot(s)!=before) return 1;
    std::cout<<"PASS revision exhausted unchanged\n";
    raw.replace(pos+11,19,"9223372036854775808");
    if(h.DeserializeSnapshot(raw,s) || before!=h.SerializeSnapshot(s)) return 1;
    std::cout<<"PASS out of range revision refused\n";
    return 0;
}
