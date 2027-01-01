// Run only in an empty scratch directory. All stores are created by this program.
#include "persist_queue.hpp"
#include "check.hpp"
#include <fstream>
using namespace h6;
using std::string;
using std::to_string;
using Ptr=std::shared_ptr<const Snapshot>;
static Ptr put(MutableWorld& w,int i,Ptr base={}){
    auto old=w.CommittedCopy();
    Body b; b.id="fir";b.owner=owner_index("Forest");b.generation=1;
    b.mass_kg=10+i; b.temperature_K=280+i;
    need(w.BeginTransaction()&&w.UpsertBody(b)&&w.CommitTransaction(),"txn");
    auto c=base?w.CaptureDelta(old,old.revision,old.generation,serialize_snapshot(*base).payload_sha256):w.Capture();
    need(c.ok()&&bool(c.snapshot)&&c.snapshot->data().is_delta==bool(base),"snapshot");
    return c.snapshot;
}
static CommitResult save(FileStore& st,Ptr p){return st.commit(*p,serialize_snapshot(*p).payload);}
static string desc(const LoadResult& r){return string(load_status_name(r.status))+" rev="+to_string(r.revision);}
static bool exact(const LoadResult& r,const WorldState& w){
    string why;return r.status==LoadStatus::Ok&&state_equal(r.state,w,why);
}
int main(){
    need(std::filesystem::create_directory("probe"),"new scratch directory");
    {
        MutableWorld w;FileStore st("probe/short");
        auto a=put(w,1);need(save(st,a).ok(),"full");auto old=w.CommittedCopy();
        auto b=put(w,2,a);auto c=save(st,b);auto r=st.load();
        check(c.ok()&&exact(r,w.CommittedCopy()),"S01","full+delta "+desc(r));
        auto stale=save(st,a);
        check(stale.status==CommitStatus::StaleRevision&&exact(st.load(),w.CommittedCopy()),"S02",stale.code);
        need(c.ok(),"positive control");std::ofstream(st.dir()+"/"+c.file)<<"truncated\n";
        auto f=st.load();string why;
        check(f.status==LoadStatus::DegradedPrevious&&state_equal(f.state,old,why),"S03","truncated current "+desc(f));
    }
    {
        MutableWorld w;FileStore st("probe/long");auto p=put(w,1);
        need(save(st,p).ok(),"long full");int first=0,accepted=0;string at;
        auto good=w.CommittedCopy();
        for(int i=1;i<=34;i++){
            p=put(w,i+1,p); auto c=save(st,p); auto l=st.load();
            if(!c.ok()){std::cout<<"INFO delta="<<i<<" rejected="<<c.code<<"\n";break;}
            ++accepted;good=w.CommittedCopy();
            if(!exact(l,good)&&!first){first=i;at=desc(l);}
        }
        check(!first&&exact(st.load(),good),"S04","accepted_deltas="+to_string(accepted)+" first_bad_delta="+to_string(first)+" "+at+" final="+desc(st.load()));
    }
    {
        MutableWorld w,v;FileStore st("probe/mismatch");
        auto a=put(w,1),b=put(v,8);
        auto r=st.commit(*a,serialize_snapshot(*b).payload);auto l=st.load();
        double got=l.ok()?l.state.bodies.at("fir").mass_kg:-1;
        check((!r.ok()&&!l.ok())||exact(l,w.CommittedCopy()),"S05","snapshot=11kg payload=18kg "+r.code+" reload_kg="+to_string(got));
    }
    {
        MutableWorld w,v("other","TT5");FileStore st("probe/ids");
        need(save(st,put(w,1)).ok(),"first world");put(v,1);
        auto r=save(st,put(v,2));auto l=st.load();
        check(!r.ok()&&exact(l,w.CommittedCopy()),"S06","single-world slot, same epoch, "+r.code+" loaded_world="+l.state.world_id);
    }
    {
        MutableWorld w;FileStore st("probe/queue");auto a=put(w,1);auto b=put(w,2,a);auto c=put(w,3,b);
        AsyncSaver q(&st,1,1);SubmitOptions slow;slow.delay_before_commit_ms=500;
        need(q.submit(a,{},slow).accepted(),"enqueue full");
        for(int i=0;i<200&&q.pending();++i)std::this_thread::sleep_for(std::chrono::milliseconds(1));
        need(!q.pending()&&q.counters().completed==0,"full in flight");
        need(q.submit(b,{}).accepted(),"enqueue d2");SubmitOptions co;co.coalesce_latest=true;
        auto sr=q.submit(c,{},co);q.stop();
        auto l=st.load();string codes;
        for(auto& j:q.results())codes+=to_string(j.revision)+"="+j.commit_code+" ";
        check(sr.accepted()?exact(l,w.CommittedCopy()):(!sr.dropped&&l.revision==2&&l.status==LoadStatus::Ok),"S07","capacity=1 workers=1 dropped="+to_string(sr.dropped)+" "+codes+desc(l));
    }
    {
        MutableWorld w;Body b;b.id="bad";b.generation=80;b.mass_kg=1;b.temperature_K=300;b.owner=-1;
        need(w.BeginTransaction()&&!w.UpsertBody(b),"bad owner rejected");
        b.id="ok";b.generation=0;b.owner=0;need(w.UpsertBody(b)&&w.CommitTransaction(),"valid body");
        auto g=w.CommittedCopy().bodies.at("ok").generation;
        check(g==WorldState{}.next_body_generation,"S08","after rejected body, first_auto_generation="+to_string(g));
    }
    {
        MutableWorld w;FileStore st("probe/ancestor");auto a=put(w,1);auto c=save(st,a);need(c.ok(),"full");
        auto b=put(w,2,a);need(save(st,b).ok(),"delta");std::ofstream(st.dir()+"/"+c.file)<<"broken ancestor\n";
        auto d=save(st,put(w,3,b));auto l=st.load();
        check(!d.ok()||exact(l,w.CommittedCopy()),"S09","damaged ancestor, new_delta="+d.code+" "+desc(l));
    }
    return report();
}
