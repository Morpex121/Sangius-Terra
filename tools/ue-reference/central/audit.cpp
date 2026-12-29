#include <spf/StatefulFacade.h>
#include <iostream>

int main(int argc, char** argv) {
    using namespace spf::em;
    if (argc != 2) return 2;
    EmStatus s;
    CoupledE2Protocol p;
    p.ThermalCatalogCsv=argv[1];
    p.StateId="A"; p.ECapacityJ=p.EAvailableJ=1000;
    p.VocV=10; p.RintOhm=1; p.RcoilOhm=.2; p.RloadOhm=1;
    p.ImaxA=100; p.PterminalMaxW=100000; p.L0H=.5; p.LqHPerM=.1;
    p.MassKg=1; p.Q0=.1; p.QMin=0; p.QMax=1; p.VMax=100;
    p.ThermalMassKg=.2; p.ThermalInitialK=300; p.ThermalValidMaxK=400;
    CoupledE2Session a,b,candidate;
    if (!a.Init(p,s)) return 2;
    p.StateId="B"; p.EAvailableJ=500;
    if (!b.Init(p,s)) return 2;
    TxResult tx;
    std::string sig;
    bool replay=false;
    const auto before=b.SerializeSnapshot(s);
    if (before.empty() || !a.Prepare("req",.001,nullptr,tx,sig,candidate,replay,s) || replay) return 2;
    const bool committed=b.Commit("req",sig,candidate,tx,s);
    std::cout<<"cross accepted="<<committed<<" B->"<<b.Env.StateId<<" 500J->"<<b.EAvailableJ<<"J\n";
    bool ok=!committed && b.SerializeSnapshot(s)==before;
    ConductionTxProtocol g;
    g.Cells=10000;
    g.C_JPerK.assign(g.Cells,1000); g.T0K.assign(g.Cells,300);
    g.TMinK.assign(g.Cells,1); g.TMaxK.assign(g.Cells,2000);
    for(int i=1;i<g.Cells;++i){g.Edges.emplace_back(i-1,i); g.G_WPerK.push_back(10);}
    ConductionTxSession h;
    if(!h.Init(g,s)) return 2;
    const auto initial=h.T;
    const bool step=h.Step("heat",.001,nullptr,tx,s);
    auto code=s.Code;
    const auto saved=h.SerializeSnapshot(s);
    std::cout<<"heat accepted="<<step<<" code="<<code<<" bytes="<<tx.SnapshotJson.size()
             <<" revision="<<h.Env.Revision<<" save="<<s.Code<<"\n";
    ok &= step ? !saved.empty() && tx.SnapshotJson.size()<=kStateMaxSnapshotBytes :
        code=="REFUSED_BUDGET_EXCEEDED" && h.Env.Revision==1 && h.T==initial && h.Journal.empty();
    for(bool id : {false,true}) {
        ConductionTxProtocol tiny;
        tiny.StateId=id?"infinite":"small"; tiny.Cells=1;
        tiny.C_JPerK={1000}; tiny.T0K={300}; tiny.TMinK={1}; tiny.TMaxK={2000};
        if(!h.Init(tiny,s)) return 2;
        auto raw=h.SerializeSnapshot(s);
        const auto old=raw;
        if(!id){
            const auto pos=raw.find("\"revision\":1");
            if(pos==std::string::npos) return 2;
            raw.replace(pos+11,1,"9007199254740993");
        }
        bool read=h.DeserializeSnapshot(raw,s);
        std::cout<<tiny.StateId<<" restored="<<read<<" code="<<s.Code<<" revision="<<h.Env.Revision<<"\n";
        ok &= id ? read && h.SerializeSnapshot(s)==old :
            (read ? h.Env.Revision==9007199254740993LL : h.SerializeSnapshot(s)==old);
    }
    return ok?0:1;
}
