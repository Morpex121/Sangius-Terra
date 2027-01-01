// Contains the 100k copy of the exact 10k harness prepared by large.py.
#include <cstdlib>
#include "large.cpp"
int main(int argc,char**argv){
    if(argc!=3)return 2;
    std::string mode=argv[1];
    if(mode=="save"||mode=="resume"){
        for(bool cut:{false,true}){
            const auto dir=fs::path(argv[2])/(cut?"cut":"open");
            if(mode=="save")prepare(dir,cut);
            else finish(dir,cut);
        }
        return 0;
    }
    if(mode!="interrupt"&&mode!="recover")return 2;
    FileStore st(argv[2]);auto lr=st.load();
    require(lr.status==LoadStatus::Ok&&lr.revision==3&&is_delta(st,lr)&&lr.state.clocks.tick==SAVE,"durable delta must survive");
    if(mode=="recover"){
        std::cout<<"RECOVERED revision=3 tick="<<lr.state.clocks.tick<<" bodies="<<lr.state.bodies.size()<<std::endl;
        return 0;
    }
    MutableWorld w(lr.state);
    require(w.BeginTransaction()&&w.SetOwnerPart(OWNER,"uncommitted")&&w.CommitTransaction(),"prepare marker");
    auto c=w.Capture();require(c.ok(),"capture");
    auto enc=serialize_snapshot(*c.snapshot);require(enc.ok,"serialize");
    CommitOptions opts;opts.crash.point="after_current_fsync";
    auto interrupted=st.commit(*c.snapshot,enc.payload,opts);
    require(interrupted.status==CommitStatus::CrashInjected&&interrupted.crash_point==opts.crash.point,"injection");
    std::cout<<"INTERRUPT revision=4 point="<<opts.crash.point<<" before CURRENT rename"<<std::endl;
    std::_Exit(86);
}
