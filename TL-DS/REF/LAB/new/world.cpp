#include "world_remote.hpp"
#include "time_causality.hpp"
#include "rune_engine.hpp"
#include "check.hpp"
#include <limits>
using std::to_string;
static w7::WorldRegions world(){
    w7::WorldRegions w(778); w7::WorldObject o; o.id=42;o.region=10;o.qty=1;
    need(w.add_object(o),"add");w.ensure(20);w.ensure(30);return w;
}
static int move(bool reverse){
    auto w=world();
    for(int id: {reverse?7:3, reverse?3:7})w.resolve_move(42,id==3?20:30,100,id);
    return w.region_of(42);
}
int main(){
    auto w=world();w7::WorldObject o;o.id=42;o.region=99;
    auto before=w.canonical();
    check(!w.add_object(o)&&w.canonical()==before,"W01","duplicate did not create an empty region");
    auto a=move(false),b=move(true);
    check(a==20&&b==20,"W02","winner must be event 3 per comment; 3,7 -> "+to_string(a)+"; 7,3 -> "+to_string(b));
    auto x=w.transfer(42,20,"k1"),y=w.transfer(42,20,"k1");
    check(x.ok&&y.ok&&w.transfers()==1&&w.region_of(42)==20,"W03","same payload retry once");
    auto z=w.transfer(42,30,"k1");
    check(!z.ok&&w.region_of(42)==20,"W04","same key, different destination result="+z.status+" region="+to_string(w.region_of(42)));
    auto q=world();need(q.deactivate(20),"remote");
    auto r=q.transfer(42,20,"k2");need(!r.ok&&q.activate(20),"wake");auto t=q.transfer(42,20,"k2");
    std::cout<<"INFO W-RETRY remote->active same key cached="<<t.status<<" region="<<q.region_of(42)<<"\n";
    tc::EventQueue eq; tc::Event e;e.seq=1;e.amount=1;need(eq.push(e),"explicit seq");e.seq=0;e.kind=2;
    bool ok=eq.push(e);
    check(!ok||eq.items.at(0).seq!=eq.items.at(1).seq,"W05","explicit 1 then auto, last seq="+to_string(eq.items.back().seq));
    tc::EventQueue aq;tc::Event m;m.amount=std::numeric_limits<double>::max();m.additive=true;
    need(aq.push(m),"finite input");ok=aq.push(m);
    check(!ok&&aq.items.size()==1&&aq.items.at(0).amount==m.amount,"W06","finite additions accepted="+to_string(ok)+" stored="+to_string(aq.items[0].amount));
    std::vector<tc::Owner> owners(3);for(int i=0;i<3;i++)owners[i].id=i;
    owners[0].value=100;int calls=0; auto sink=[&](double){calls++;return true;};
    tc::TimeGateway g;std::string why;
    need(g.exchange(owners,0,1,0,5,4,sink),"exchange");
    check(g.exchange(owners,0,1,0,5,4,sink)&&calls==1&&owners[1].value==5,"W07","same exchange retry once");
    ok=g.exchange(owners,0,2,0,5,4,sink,&why);
    check(!ok&&calls==1&&owners[2].value==0,"W08","same tick,seq,amount different recipient result="+why+" recipient2="+to_string(owners[2].value));
    tc::TimeGateway h;owners[1].value=m.amount;owners[0].value=m.amount;int prev=calls;
    ok=h.exchange(owners,0,1,0,m.amount,5,sink,&why);
    check(!ok&&prev==calls&&owners[1].value==m.amount,"W09","overflow checked before sink, returned="+why+" sink_calls="+to_string(calls-prev)+" recipient="+to_string(owners[1].value));
    rune::FieldState f;double R=10;auto id=rune::FindRune("Raidho");need(id>=0,"rune");
    auto res=rune::ApplyChain(f,{{id,1.}},R,false,std::numeric_limits<double>::quiet_NaN(),0.,0.);
    check(!res.accepted&&R==10&&f.finite()&&f.vx==0,"W10","NaN direction accepted="+to_string(res.accepted)+" vx="+to_string(f.vx)+" R="+to_string(R));
    rune::FieldState u;double rr=200;
    auto ritual=rune::ApplyChain(u,std::vector<rune::RuneInstance>(15,{id,1.}),rr,true);
    check(ritual.accepted&&ritual.speed==rune::Speed::Ritual&&rr==215&&u.finite(),"W11","ritual 15, R=200 -> "+to_string(rr));
    return report();
}
