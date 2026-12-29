#include "spf/StatefulFacade.h"
#include <chrono>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
using namespace spf::em; using Clock=std::chrono::high_resolution_clock;
static CoupledE2Protocol Base(){CoupledE2Protocol p;p.StateId="b";p.ECapacityJ=10000;p.EAvailableJ=10000;p.VocV=10;p.RintOhm=1;p.RloadOhm=1;p.ImaxA=100;p.PterminalMaxW=1e5;p.L0H=1;p.LqHPerM=0.1;p.MassKg=1;p.Q0=0.1;p.QMin=0;p.QMax=1;p.VMax=100;p.ThermalMassKg=0.2;p.ThermalInitialK=300;p.ThermalValidMaxK=400;return p;}
static long long Mem(bool pk){
#ifdef _WIN32
 PROCESS_MEMORY_COUNTERS_EX C{}; if(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&C),sizeof(C))) return (long long)(pk?C.PeakWorkingSetSize:C.WorkingSetSize);
#endif
 return -1;}
static double One(const std::string& stage,int n)
{
 double C=0; EmStatus St; TxResult R;
 if(stage=="coupled"){for(int k=0;k<n;++k){CoupledE2Session s;s.Init(Base(),St);s.Step("r",0.001,nullptr,R,St);C+=R.Metrics["E_after_J"];}}
 else if(stage=="snapshot"){CoupledE2Session s;s.Init(Base(),St);s.Step("r",0.001,nullptr,R,St);std::string J=s.SerializeSnapshot(St);for(int k=0;k<n;++k){CoupledE2Session q;q.DeserializeSnapshot(J,St);C+=q.EAvailableJ;}}
 else if(stage=="journal"){CoupledE2Protocol p=Base();p.JournalMaxEntries=256;CoupledE2Session s;s.Init(p,St);for(int k=0;k<n;++k){std::string id="r"+std::to_string(k);s.Step(id,0.0001,nullptr,R,St);s.Step(id,0.0001,nullptr,R,St);}C+=s.Journal.size();}
 else if(stage=="conduction"){ConductionTxProtocol p;p.StateId="c";p.Cells=n;for(int i=0;i<n;++i){p.C_JPerK.push_back(1000);p.T0K.push_back(300+0.01*(i%10));p.TMinK.push_back(1);p.TMaxK.push_back(2000);if(i+1<n){p.Edges.push_back({i,i+1});p.G_WPerK.push_back(1);}}ConductionTxSession s;s.Init(p,St);s.Step("s",1.0,nullptr,R,St);C+=R.Metrics["total_internal_energy_J"];}
 return C;
}
int main(){std::ios::sync_with_stdio(false);std::cout.precision(17);const int W=5,Rp=30;std::cout<<"{\"harness\":\"spf_stateful_facade_bench\",\"warmup\":5,\"repeats\":30,\"threads\":1,\"compiler_msvc\":"<<_MSC_VER<<",\"allocation_counter\":\"NOT_MEASURED_STDLIB\",\"process_peak_working_set_bytes_before\":"<<Mem(true)<<",\"cases\":{";bool first=true;
 auto Run=[&](const char* name,const char* stage,int n){double Ck=One(stage,n);auto T0=Clock::now();for(int i=0;i<W;++i)Ck+=One(stage,n);std::vector<double> raw;for(int r=0;r<Rp;++r){T0=Clock::now();Ck+=One(stage,n);raw.push_back(std::chrono::duration<double,std::milli>(Clock::now()-T0).count());}if(!first)std::cout<<",";first=false;std::cout<<"\""<<name<<"\":{\"raw_ms\":[";for(size_t i=0;i<raw.size();++i){if(i)std::cout<<",";std::cout<<raw[i];}std::cout<<"],\"checksum\":"<<Ck<<",\"loops\":"<<n<<"}";};
 for(int n:{1,10,100,1000}){std::string l="coupled_step_"+std::to_string(n)+"_loops";Run(l.c_str(),"coupled",n);}
 for(int n:{1,10,100}){std::string l="snapshot_roundtrip_"+std::to_string(n)+"_loops";Run(l.c_str(),"snapshot",n);}
 for(int n:{1,10,100,1000}){std::string l="journal_replay_steps_"+std::to_string(n);Run(l.c_str(),"journal",n);}
 for(int n:{1,10,100,1000}){std::string l="conduction_tx_"+std::to_string(n)+"_cells";Run(l.c_str(),"conduction",n);}
 std::cout<<"},\"process_peak_working_set_bytes_after\":"<<Mem(true)<<"}\n";return 0;}
