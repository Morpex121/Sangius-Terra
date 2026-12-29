#include "spf/StatefulFacade.h"
#include <cmath>
#include <iostream>
#include <string>
namespace
{
using namespace spf::em; int P=0,F=0; bool Near(double A,double B,double T=1e-8){return std::abs(A-B)<=T;}
void Check(bool b,const char* n){if(b){++P;std::cout<<"PASS "<<n<<"\n";}else{++F;std::cout<<"FAIL "<<n<<"\n";}}
CoupledE2Protocol Base(){CoupledE2Protocol p;p.StateId="c1";p.ECapacityJ=100;p.EAvailableJ=100;p.VocV=10;p.RintOhm=1;p.RcoilOhm=0;p.RloadOhm=1;p.ImaxA=10;p.PterminalMaxW=1000;p.L0H=1;p.LqHPerM=0.1;p.MassKg=1;p.Q0=0.1;p.V0=0;p.I0=0;p.QMin=0;p.QMax=1;p.VMax=10;p.ThermalMassKg=0.2;p.ThermalInitialK=300;p.ThermalValidMaxK=400;return p;}
}
int main()
{
    std::cout << std::unitbuf;
    EmStatus St; TxResult R;
    CoupledE2Protocol P0=Base(); CoupledE2Session S;
    Check(S.Init(P0,St)&&St.bOk,"SF_coupled_init");
    Check(S.Step("r1",0.001,nullptr,R,St)&&R.bOk&&R.Metrics["W_source_oc_J"]>0&&
        Near(R.Metrics["Q_internal_J"]+R.Metrics["Q_coil_J"]+R.Metrics["Q_load_J"],R.Metrics["Q_joule_J"],1e-12)&&
        Near(R.Metrics["E_before_J"]-R.Metrics["E_after_J"],R.Metrics["W_source_oc_J"],1e-9)&&
        Near(R.Metrics["residual_J"],0,1e-6),"SF_coupled_step_closed_ledger");
    Check(S.Step("r1",0.001,nullptr,R,St)&&R.bIdempotentReplay&&!R.bStateChanged,"SF_replay_idempotent");
    Check(!S.Step("r1",0.002,nullptr,R,St)&&St.Code=="REFUSED_REQUEST_ID_CONFLICT","SF_conflict_changed_payload");
    Check(!S.Step("r2",0.001,new std::string("1"),R,St)&&St.Code=="REFUSED_STALE_REVISION","SF_stale_revision");
    // prepare/commit/abort/stale prepared
    TxResult Prep; std::string Sg; CoupledE2Session Cand; bool Rep=false;
    Check(S.Prepare("p1",0.001,nullptr,Prep,Sg,Cand,Rep,St)&&!Rep&&Prep.bOk,"SF_prepare_no_side_effect");
    Check(S.Env.Revision==2&&S.Journal.size()==1,"SF_prepare_did_not_mutate_state");
    S.Step("other",0.001,nullptr,R,St);
    Check(!S.Commit("p1",Sg,Cand,R,St)&&St.Code=="REFUSED_STALE_PREPARED_REVISION","SF_stale_prepared_refused");
    // snapshot roundtrip and restart continuation
    std::string Snap=S.SerializeSnapshot(St); CoupledE2Session Rest;
    Check(!Snap.empty()&&Rest.DeserializeSnapshot(Snap,St)&&Rest.Env.Revision==S.Env.Revision&&
        Near(Rest.EAvailableJ,S.EAvailableJ,1e-9)&&Near(Rest.Q,S.Q,1e-9)&&Near(Rest.I,S.I,1e-9)&&
        Near(Rest.Thermal.TemperatureK,S.Thermal.TemperatureK,0.05),"SF_snapshot_roundtrip");
    TxResult RA,RB; CoupledE2Session S2=S;
    Check(S.Step("cont",0.001,nullptr,R,St)&&S2.Step("cont",0.001,nullptr,R,St)&&Near(S.EAvailableJ,S2.EAvailableJ,1e-9)&&
        Near(S.I,S2.I,1e-9),"SF_restart_continuation");
    Check(!Rest.DeserializeSnapshot("{\"schema_version\":\"bogus\"}",St)&&St.Code=="REFUSED_SNAPSHOT_INVALID","SF_snapshot_unknown_version_refused");
    // refusals / rollback / admissible
    CoupledE2Protocol P1=Base(); P1.ImaxA=0.001; CoupledE2Session OC; OC.Init(P1,St);
    CoupledE2Protocol P2=Base(); P2.PterminalMaxW=0.01; CoupledE2Session OP; OP.Init(P2,St);
    CoupledE2Protocol P3=Base(); P3.EAvailableJ=0.0; CoupledE2Session DEP; DEP.Init(P3,St);
    CoupledE2Protocol P4=Base(); P4.I0=-1.0; CoupledE2Session RCH;
    Check(!OC.Step("x",0.001,nullptr,R,St)&&St.Code=="REFUSED_SOURCE_OVERCURRENT"&&OC.Env.Revision==1,"SF_overcurrent_atomic");
    Check(!OP.Step("x",0.001,nullptr,R,St)&&St.Code=="REFUSED_SOURCE_OVERPOWER"&&OP.Env.Revision==1,"SF_overpower_atomic");
    Check(!DEP.Step("x",0.001,nullptr,R,St)&&St.Code=="REFUSED_SOURCE_DEPLETED","SF_depleted_refused");
    Check(!RCH.Init(P4,St)&&St.Code=="REFUSED_NUMERIC_DOMAIN","SF_negative_initial_current_refused");
    // thermal range failure rollback through huge heat
    CoupledE2Protocol P5=Base(); P5.ECapacityJ=10000; P5.EAvailableJ=10000; P5.ThermalValidMaxK=300.5; P5.VocV=100; P5.RintOhm=0.1; P5.RloadOhm=0.1; P5.PterminalMaxW=1e6; P5.ImaxA=1000; P5.MassKg=1e6; P5.L0H=0.01; P5.LqHPerM=0.0; P5.VMax=10; CoupledE2Session TH; TH.Init(P5,St);
    double E0=TH.EAvailableJ; int rev0=TH.Env.Revision;
    Check(!TH.Step("heat",0.05,nullptr,R,St)&&TH.Env.Revision==rev0&&Near(TH.EAvailableJ,E0,0.0),"SF_thermal_failure_rollback");
    // RLC state transaction snapshot/replay
    RlcTxProtocol R1; R1.StateId="rlc1"; R1.RCoil=1; R1.RLoad=0; R1.LH=1; R1.CF=1; R1.VSource=10; RlcTxSession RS;
    Check(RS.Init(R1,St)&&RS.Step("a",0.001,nullptr,R,St)&&R.bOk&&R.Metrics["final_q_C"]>0&&R.Metrics["flux_Wb"]==R.Metrics["final_i_A"]*1.0,"SF_rlc_transaction");
    Check(RS.Step("a",0.001,nullptr,R,St)&&R.bIdempotentReplay&&RS.Env.Revision==2,"SF_rlc_replay");
    RlcTxSession RR; std::string RSsnap=RS.SerializeSnapshot(St);
    Check(RR.DeserializeSnapshot(RSsnap,St)&&Near(RR.Q,RS.Q,1e-9)&&Near(RR.I,RS.I,1e-9)&&RR.Env.Revision==RS.Env.Revision,"SF_rlc_snapshot_roundtrip");
    // Magnetic hysteresis memory snapshot/restart
    MagneticTxProtocol M1; M1.StateId="mag1"; M1.Weights={0.5,1.0}; M1.Thresholds={2000,5000}; MagneticTxSession MS;
    bool Minit=MS.Init(M1,St); bool Mstep=MS.Step("h1",1e4,nullptr,R,St);
    Check(Minit&&Mstep&&R.bOk&&MS.History.size()==1&&Near(R.Metrics["thermal_update_count"],1,0.0),"SF_magnetic_transaction_memory");
    MagneticTxSession MRest; std::string MSsnap=MS.SerializeSnapshot(St);
    Check(MRest.DeserializeSnapshot(MSsnap,St)&&MRest.History==MS.History&&MRest.Env.Revision==MS.Env.Revision,"SF_magnetic_snapshot_hysteresis_memory");
    Check(MS.Step("h2",-1e4,nullptr,R,St)&&MRest.Step("h2",-1e4,nullptr,R,St)&&Near(MS.QDissCumulativeJ,MRest.QDissCumulativeJ,1e-9)&&Near(MS.History.back(),MRest.History.back(),1e-9),"SF_magnetic_restart_continuation");
    Check(MS.Step("h1",1e4,nullptr,R,St)&&R.bIdempotentReplay,"SF_magnetic_replay_no_double_heat");
    // Conduction constant-C transaction snapshot/rollback/restart
    ConductionTxProtocol C1; C1.StateId="cond1"; C1.Cells=2; C1.C_JPerK={1000,1000}; C1.T0K={300,400}; C1.TMinK={1,1}; C1.TMaxK={2000,2000}; C1.Edges={{0,1}}; C1.G_WPerK={10}; ConductionTxSession CS;
    Check(CS.Init(C1,St)&&CS.Step("s1",1.0,nullptr,R,St)&&R.bOk&&R.Metrics["total_internal_energy_J"]==700000.0,"SF_conduction_transaction_conservation");
    ConductionTxSession CRest; std::string CSsnap=CS.SerializeSnapshot(St);
    Check(CRest.DeserializeSnapshot(CSsnap,St)&&Near(CRest.T[0],CS.T[0],1e-9)&&CRest.Env.Revision==CS.Env.Revision,"SF_conduction_snapshot_roundtrip");
    Check(CS.Step("s1",1.0,nullptr,R,St)&&R.bIdempotentReplay&&Near(CS.T[0],CRest.T[0],1e-8),"SF_conduction_replay_no_evolution");
    Check(!CS.DeserializeSnapshot("{\"schema_version\":\"spf.state.v1\",\"model_id\":\"conduction_graph_const_c\",\"state_id\":\"cond1\",\"revision\":1,\"time_s\":0,\"units\":\"SI\",\"cells\":2,\"C\":[1000,1000],\"Tmin\":[1,1],\"Tmax\":[2000,2000],\"temperature\":[300,400],\"edges\":[0:1:10],\"journal_max_entries\":256}",St)&&St.Code=="REFUSED_SNAPSHOT_INVALID","SF_snapshot_invalid_edge_rejected");
    // bounded journal eviction
    CoupledE2Protocol P6=Base(); P6.JournalMaxEntries=2; CoupledE2Session BJ; BJ.Init(P6,St);
    BJ.Step("a",0.0001,nullptr,R,St); BJ.Step("b",0.0001,nullptr,R,St); BJ.Step("c",0.0001,nullptr,R,St);
    Check(BJ.Journal.size()==2&&BJ.Journal.front().RequestId=="b"&&BJ.Journal.back().RequestId=="c","SF_bounded_journal_eviction");
    std::cout<<(F==0?"ALL TESTS PASSED":"TESTS FAILED")<<"\n"; return F==0?0:1;
}
