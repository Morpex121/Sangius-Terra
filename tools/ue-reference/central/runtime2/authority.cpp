#include "ActivationRead.h"
#include <iostream>
#include <fstream>
#include <iterator>
#include <filesystem>

int main(int argc,char** argv) {
    if(argc<3) return 90;
    const std::string op=argv[1];
    wms::DurableStore store(argv[2],"L_TerraLab","TerraLab");
    if(op=="commit" && argc==5) {
        std::ifstream in(argv[3],std::ios::binary);
        if(!in) return 91;
        std::string bytes((std::istreambuf_iterator<char>(in)),{});
        const int fence=std::stoi(argv[4]);
        auto r=store.Commit(bytes,fence);
        std::cout<<r.code<<" "<<r.status<<" "<<r.detail<<" revision="<<r.current.revision<<std::endl;
        if(!r.has_receipt || !(r.committed||r.idempotent)) return 3;
        return store.VerifyReceipt(r.receipt,fence).ok?0:4;
    }
    auto before=store.Open();
    wms::SessionLease session;
    wms::HandoffLease handoff;
    std::string raw,code,detail;
    wms::OpenResult current;
    std::cout<<"BEFORE "<<before.code<<" revision="<<before.current.revision<<std::endl;
    if(op=="pause" || op=="legacy") {
        std::string ack;
        if(!std::getline(std::cin,ack)||ack!="continue") return 92;
    }
    if(op=="legacy") {
        // Exact branch predicate at WmsCopperRuntime.cpp:725, no UE publish.
        if(!store.AcquireSessionLease(0,session,code,detail)) return 5;
        if(before.kind==wms::RecoveryKind::BOOTSTRAP) {
            auto now=store.Open();
            std::cout<<"LEGACY_WOULD_BOOTSTRAP current="<<now.current.revision<<std::endl;
            return now.kind==wms::RecoveryKind::COMMITTED_OK?6:7;
        }
        return 8;
    }
    if(!TerraActivation::ReadCurrent(store,before,session,handoff,current,raw,code,detail)) {
        std::cout<<"REFUSED "<<code<<" "<<detail<<std::endl;
        return session.held()||handoff.held()?93:2;
    }
    if(!session.held()||!handoff.held()) return 94;
    if(current.has_current) {
        wms::ParsedEnvelope env;
        wms::ValidationResult result;
        if(!wms::ParseStoredEnvelope(raw,env,result)||env.canonical_complete!=raw||
            env.meta.checksum_sha256!=current.current.checksum_sha256 ||
            env.meta.revision!=current.current.revision || env.meta.epoch!=current.current.epoch ||
            env.meta.transaction_id!=current.current.transaction_id) return 95;
        std::cout<<"RESTORE revision="<<env.meta.revision<<" tombstones="<<env.tombstone_ids.size()
                 <<" checksum="<<env.meta.checksum_sha256<<std::endl;
    } else std::cout<<"EMPTY_UNDER_LOCK"<<std::endl;
    if(op=="publish") {
        std::string done;
        if(!std::getline(std::cin,done)||done!="close") return 97;
    }
    handoff.Close();
    if(op=="hold") {
        std::string done;
        if(!std::getline(std::cin,done)||done!="close") return 96;
    }
    session.Close();
    return 0;
}

