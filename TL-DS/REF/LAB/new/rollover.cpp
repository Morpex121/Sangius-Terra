#include "persist_store.hpp"
#include "check.hpp"
#include <string>
using namespace h6;
int main(){
    need(std::filesystem::create_directory("roll"),"empty workspace");
    MutableWorld w;WorldState prev;std::string hash;
    int rollovers=0,passed=0;
    for(int i=1;i<=100;i++){
        Body b;b.id="player";b.owner=owner_index("Systems");b.generation=1;b.mass_kg=80;b.temperature_K=273+i;
        need(w.BeginTransaction()&&w.UpsertBody(b)&&w.CommitTransaction(),"txn");
        auto c=i==1?w.Capture():w.CaptureDelta(prev,prev.revision,prev.generation,hash);
        need(c.ok(),"capture");
        FileStore st("roll");
        auto publish=[&](){return st.commit(*c.snapshot,serialize_snapshot(*c.snapshot).payload);};
        auto r=publish();std::string why;
        if(!r.ok()&&r.code=="NEED_FULL"){
            auto l=st.load();
            need(l.status==LoadStatus::Ok&&state_equal(l.state,prev,why),"old version before full");
            ++rollovers;c=w.Capture();need(c.ok(),"full");r=publish();
        }
        if(!r.ok())break;
        auto l=FileStore("roll").load();prev=w.CommittedCopy();hash=r.payload_sha256;
        if(l.status!=LoadStatus::Ok||!state_equal(l.state,prev,why))break;
        ++passed;
    }
    check(passed==100,"D01","reopen exact revisions="+std::to_string(passed)+"/100 full_retries="+std::to_string(rollovers));
    return report();
}
