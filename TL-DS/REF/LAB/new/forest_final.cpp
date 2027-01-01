// CPU gameplay fixture for Haiku 06. All distances, heat and thresholds are synthetic.
// The reference pulls from four neighbours. The candidate pushes only from burning cells.
// The return path is launched as a separate process; all state comes from h6.
#include "persist_store.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <cstdint>
using namespace h6;
namespace fs = std::filesystem;
static void require(bool b, const std::string& msg) { if (!b) throw std::runtime_error(msg); }
// Adapter only. Final 06 takes the canonical payload separately and no longer
// returns a delta flag. Check the actual record type on disk after each load.
static CommitResult commit_final(FileStore& st,const Snapshot& snap) {
    auto sr=serialize_snapshot(snap);
    require(sr.ok,"serialize failed: "+sr.error);
    return st.commit(snap,sr.payload);
}
static bool is_delta(const FileStore& st,const LoadResult& r) {
    std::ifstream in(fs::path(st.dir())/r.file,std::ios::binary);
    require(bool(in),"cannot read generation");
    std::string bytes((std::istreambuf_iterator<char>(in)),{});
    auto uw=unwrap_file(bytes);
    require(uw.ok && uw.payload_sha256==r.payload_sha256,"generation mismatch");
    auto pr=parse_snapshot_payload(uw.payload);
    require(pr.ok,"parse generation");
    return pr.data.is_delta;
}
constexpr int W=100, H=100, FUEL=8, LEAVE=3, SAVE=9, BACK=64;
constexpr int FIRE=50*W+43, TREE=50*W+49, TARGET=50*W+64;
constexpr int OWNER=1;
static std::string key(int i){return "t"+std::to_string(i);}
struct Tree {
    int fuel=FUEL, heat=0;
    bool burning=false, cut=false;
    bool operator==(const Tree&) const = default;
};
struct Grid {
    int w,h,tick=0;
    unsigned seed;
    std::vector<Tree> a;
    Grid(int width=W,int height=H,unsigned s=71): w(width),h(height),seed(s),a(w*h){}
    int source()const {return (h/2)*w+w/2-7;}
    int bridge()const {return (h/2)*w+w/2-1;}
    int limit(int i)const{
        unsigned z=(unsigned(i)+seed)*2654435761u;
        return 5+int(((z>>16)^z)%6);
    }
    void ignite(){a[source()].burning=true;}
    void fell(){
        require(tick==LEAVE && !a[bridge()].burning, "late intervention");
        a[bridge()]=Tree{0,0,false,true};
    }
    bool operator==(const Grid&) const = default;
};

// Control implementation. Reads the old frame, closes the road between columns.
// The single opening is traversable only if the tree on the west bank remains.
static void dense(Grid& g){
    auto old=g.a;
    for(int i=0;i<g.w*g.h;++i){
        auto& v=g.a[i]; int x=i%g.w,y=i/g.w;
        if(!v.fuel || v.cut) continue;
        if(v.burning){v.burning=--v.fuel>0;continue;}
        if(x>0 && (x!=g.w/2 || y==g.h/2) && old[i-1].burning) v.heat+=3;
        if(x+1<g.w && (x!=g.w/2-1 || y==g.h/2) && old[i+1].burning) v.heat+=1;
        if(y>0 && old[i-g.w].burning) v.heat+=2;
        if(y+1<g.h && old[i+g.w].burning) v.heat+=2;
        v.burning=v.heat>=g.limit(i);
    }
    ++g.tick;
}

struct Front {
    Grid g;
    std::vector<int> active, scratch, next, touched;
    uint64_t visits=0;
    explicit Front(Grid start):g(std::move(start)),scratch(g.a.size(),0){
        for(int i=0;i<(int)g.a.size();++i) if(g.a[i].burning) active.push_back(i);
    }
    void step(){
        touched.clear(); next.clear();
        auto emit=[&](int i,int strength){
            const auto& v=g.a[i];
            if(v.burning||v.cut||!v.fuel) return;
            if(!scratch[i]) touched.push_back(i);
            scratch[i]+=strength;
        };
        for(int i:active){
            int x=i%g.w, y=i/g.w;
            bool gap=y==g.h/2;
            if(x+1<g.w && (gap || x+1!=g.w/2)) emit(i+1,3);
            if(x>0 && (gap || x!=g.w/2)) emit(i-1,1);
            if(y+1<g.h) emit(i+g.w,2);
            if(y>0) emit(i-g.w,2);
        }
        visits+=active.size()+touched.size();
        for(int i:active) {
            Tree& v=g.a[i];
            if(--v.fuel>0) next.push_back(i); else v.burning=false;
        }
        for(int i:touched) {
            auto& v=g.a[i]; v.heat+=scratch[i]; scratch[i]=0;
            if(v.heat>=g.limit(i)) {v.burning=true; next.push_back(i);}
        }
        active.swap(next); ++g.tick;
    }
};

// The forest owner holds the rule version and seed. Body ids encode grid positions.
// Existing h6 BurnTick accounts for 25 J and 0.5 K per consumed unit.
// The additional heat accumulator is a fixture field, not conservation evidence.
static const std::string SPEC="FS1.w100.h100.seed71.east3.west1.cross2.fuel8";
static void checkpoint(MutableWorld& w,const Grid& g,bool remote){
    auto prev=w.CommittedCopy();
    std::string e;
    require(w.BeginTransaction(),"begin");
    require(w.SetOwnerPart(OWNER,SPEC),"owner");
    Clocks clk; clk.tick=g.tick; clk.last_dt_s=1;
    require(w.SetClocks(clk),"clock");
    bool dupe=false;
    if(g.tick==0) require(w.SetReplay(1,"ignite_A",&dupe) && !dupe, "ignite event");
    if(g.a[TREE].cut && g.tick==LEAVE)
        require(w.SetReplay(2,"fell_bridge",&dupe) && !dupe, "fell event");
    for(int i=0;i<W*H;++i){
        auto id=key(i); const auto& v=g.a[i];
        if(v.cut){
            if(!prev.tombstones.count(id))
                require(w.DestroyBody(id) && w.FinishDestruction(id),"fell");
            continue;
        }
        Body t;
        if(g.tick==0){
            t.id=id; t.owner=OWNER; t.mass_kg=30; t.temperature_K=290;
            t.solid_fraction=1; t.fuel_s=t.remaining_fuel_s=FUEL;
        }else t=prev.bodies.at(id);
        const int before=static_cast<int>(t.remaining_fuel_s);
        const int used=before-v.fuel;
        require(used>=0 && used<=g.tick-int(prev.clocks.tick),"bad consumption");
        int old_heat=static_cast<int>(t.internal_energy_J)-(FUEL-before)*25;
        if(g.tick && old_heat==v.heat && used==0 && t.burning==v.burning && t.residency==int(remote))
            continue;
        t.residency=remote; t.burning=v.burning||used>0;
        t.internal_energy_J=(FUEL-before)*25+v.heat;
        require(w.UpsertBody(t,&e),"body "+id);
        if(used) require(w.BurnTick(id,used,&e),"burn "+id);
    }
    require(w.CommitTransaction(&e),"commit");
}
static Grid read_grid(const WorldState& s,bool remote) {
    require(s.owner_parts[OWNER]==SPEC && s.bodies.size()+s.tombstones.size()==W*H,"layout");
    Grid g;
    g.tick=int(s.clocks.tick);
    for(int i=0;i<W*H;++i) {
        auto id=key(i);
        if(s.tombstones.count(id)){
            require(i==TREE && !s.bodies.count(id),"cut mismatch");
            g.a[i]=Tree{0,0,false,true};continue;
        }
        const Body& t=s.bodies.at(id);
        require(t.residency==int(remote) && t.owner==OWNER && t.fuel_s==FUEL,"residency");
        int left=int(t.remaining_fuel_s);
        require(t.remaining_fuel_s==left && t.temperature_K==290+(FUEL-left)*0.5,"burn state");
        auto heat=t.internal_energy_J-25*(FUEL-left);
        require(heat>=0 && heat<=100 && int(heat)==heat,"heat state");
        g.a[i]=Tree{left,int(heat),t.burning,false};
    }
    return g;
}
static void expect_exact(const WorldState& actual,const WorldState& expected) {
    std::string e; bool ok=state_equal(actual,expected,e); require(ok,"world mismatch: "+e);
}
static void no_replay(MutableWorld& w,bool cut) {
    auto before=w.CommittedCopy();
    bool dup=false;
    require(w.BeginTransaction() && w.SetReplay(1,"ignite_A",&dup) && dup,"repeat ignition");
    require(w.SetReplay(99,"ignite_A",&dup)&&dup,"duplicate event with new index");
    if(cut){
        require(w.SetReplay(2,"fell_bridge",&dup) && dup,"repeat fell");
        Body t; t.id=key(TREE);
        require(!w.UpsertBody(t),"resurrected cut tree");
    }
    w.Rollback();
    expect_exact(w.CommittedCopy(),before);
}
static void exact_step(Grid& control,Front& run) {
    dense(control); run.step();
    require(control==run.g,"dense and front diverged at "+std::to_string(control.tick));
}
static void prepare(const fs::path& dir,bool cut){
    require(fs::create_directories(dir),"need fresh directory");
    FileStore st(dir.string()); MutableWorld w("terra","road",1);
    Grid ref;ref.ignite();Front f(ref);
    checkpoint(w,f.g,false);
    require(commit_final(st,*w.Capture().snapshot).ok(),"initial full");
    while(f.g.tick<LEAVE) exact_step(ref,f);
    if(cut){ref.fell();f.g.fell();}
    checkpoint(w,f.g,true);
    auto base=w.CommittedCopy(); auto r=commit_final(st,*w.Capture().snapshot);
    require(r.ok(),"exit save");
    while(f.g.tick<SAVE) exact_step(ref,f);
    checkpoint(w,f.g,true);
    auto change=w.CaptureDelta(base,base.revision,base.generation,r.payload_sha256);
    require(change.ok(),"capture delta");
    auto d=commit_final(st,*change.snapshot);
    require(d.ok(),"save delta");
    auto lr=st.load();
    require(lr.status==LoadStatus::Ok && is_delta(st,lr) && !f.active.empty(),"reload delta");
    expect_exact(lr.state,w.CommittedCopy()); require(read_grid(lr.state,true)==ref,"saved forest");
    std::cout<<"SAVE cut="<<cut<<" remote="<<base.bodies.size()<<" delta_bodies="<<change.snapshot->data().bodies.size()
             <<" full_bytes="<<fs::file_size(dir/r.file)<<" delta_bytes="<<fs::file_size(dir/d.file)<<"\n";
}
static void finish(const fs::path& dir,bool cut){
    // No original world object, no in-memory fire queue. Only the test oracle knows the script.
    FileStore st(dir.string()); auto lr=st.load();
    require(lr.status==LoadStatus::Ok && is_delta(st,lr) && lr.state.clocks.tick==SAVE,"restart");
    MutableWorld w(lr.state); no_replay(w,cut);
    Front f(read_grid(lr.state,true));
    Grid ref;ref.ignite(); MutableWorld uninterrupted("terra","road",1);
    checkpoint(uninterrupted,ref,false);
    std::vector<int> lit(W*H,-1); lit[FIRE]=0;
    int peak=1;
    for(int tick=1;tick<=BACK;++tick) {
        if(tick<=SAVE) dense(ref); else exact_step(ref,f);
        if(tick==LEAVE && cut) ref.fell();
        if(tick==LEAVE||tick==SAVE) checkpoint(uninterrupted,ref,true);
        if(tick==SAVE) {
            require(ref==f.g,"lost front");
            expect_exact(lr.state,uninterrupted.CommittedCopy());
        }
        auto& row=tick<=SAVE ? ref : f.g;
        int n=0;
        for(int i=0;i<W*H;++i) if(row.a[i].burning) {
            ++n;if(lit[i]==-1)lit[i]=tick;
        }
        peak=std::max(peak,n);
    }
    checkpoint(w,f.g,false); checkpoint(uninterrupted,ref,false);
    auto out=w.Capture();require(out.ok() && commit_final(st,*out.snapshot).ok(),"return save");
    auto end=FileStore(dir.string()).load();
    require(end.status==LoadStatus::Ok && !is_delta(st,end) && read_grid(end.state,false)==ref,"return readback");
    expect_exact(end.state,uninterrupted.CommittedCopy());
    no_replay(w,cut);
    int east=0,all=0;
    for(int i=0;i<W*H;++i) if(lit[i]>=0){++all;east+=i%W>=W/2;}
    require((cut && east==0 && lit[TARGET]<0) || (!cut && east>0 && lit[TARGET]>SAVE),"road outcome");
    require(all>1 && f.visits<uint64_t(BACK-SAVE)*W*H,"no sparse saving");
    std::ofstream outlog(dir/"trace.json");
    outlog<<"{\"cut\":"<<(cut?"true":"false")<<",\"width\":100,\"height\":100,\"fuel\":8,\"leave\":3,\"save\":9,\"back\":64,"
          <<"\"ignition\":"<<FIRE<<",\"bridge\":"<<TREE<<",\"target\":"<<TARGET
          <<",\"peak_active\":"<<peak<<",\"ever_ignited\":"<<all<<",\"east_ignited\":"<<east
          <<",\"target_tick\":"<<lit[TARGET]<<",\"front_visits_after_resume\":"<<f.visits
          <<",\"dense_visits_after_resume\":"<<(BACK-SAVE)*W*H<<",\"state_equal\":true,\"first_ignition\":[";
    for(int i=0;i<W*H;++i)outlog<<(i?",":"")<<lit[i];
    outlog<<"]}\n"; outlog.close(); require(bool(outlog),"trace");
    std::cout<<"RETURN cut="<<cut<<" east="<<east<<" touched="<<all<<" target_t="<<lit[TARGET]
             <<" visits="<<f.visits<<" full_state_equal=1 replay_blocked=1\n";
}
static void scale(){
    for(auto count: {10000,100000}) for(auto seed:{13,71,991}) for(bool cut:{false,true}){
        Grid ref(count==10000?100:400,count==10000?100:250,seed);ref.ignite();Front f(ref);
        for(int t=1;t<=BACK;++t) {
            exact_step(ref,f);
            if(cut && t==LEAVE){ref.fell();f.g.fell();}
        }
        std::cout<<"SCALE n="<<count<<" seed="<<seed<<" cut="<<cut<<" dense="<<count*BACK
                 <<" front="<<f.visits<<" equivalent_ticks=64\n";
    }
}
int main(int argc,char**argv){
    try{
        if(argc!=3)return 2;
        std::string mode=argv[1];fs::path d(argv[2]);
        if(mode=="scale"){scale();return 0;}
        for(bool cut:{false,true}){
            auto dir=d/(cut?"cut":"open");
            if(mode=="save")prepare(dir,cut);
            else if(mode=="resume")finish(dir,cut);
            else return 2;
        }
    }catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
}
