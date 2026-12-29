// Line-protocol driver for SPF-COUPLED-NATIVE-STATE-AND-TRANSACTIONS-1 (Gate B).
#include "spf/StatefulFacade.h"
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
namespace
{
using namespace spf::em;
std::string Quote(const std::string& S){std::ostringstream O;O<<'"';for(char C:S){if(C=='"'||C=='\\')O<<'\\';O<<C;}O<<'"';return O.str();}
void PrintStatus(const EmStatus& S){std::cout<<"{\"status\":"<<Quote(S.Code)<<",\"ok\":"<<(S.bOk?"true":"false");if(!S.Message.empty())std::cout<<",\"reason\":"<<Quote(S.Message);}
bool ReadNumber(std::istringstream& In,double& Out){std::string T;if(!(In>>T))return false;if(T=="nan"||T=="NaN"){Out=std::numeric_limits<double>::quiet_NaN();return true;}if(T=="inf"||T=="Inf"){Out=std::numeric_limits<double>::infinity();return true;}char* E=nullptr;Out=std::strtod(T.c_str(),&E);return E!=T.c_str()&&*E=='\0';}
void Bad(){PrintStatus(EmStatus{false,"REFUSED_INVALID_PROTOCOL","invalid arguments"});std::cout<<"}\n";}
}
int main()
{
    std::ios::sync_with_stdio(false); std::cout<<std::setprecision(17); std::string Line;
    while(std::getline(std::cin,Line))
    {
        std::istringstream In(Line); std::string Cmd; if(!(In>>Cmd)||Cmd.empty()||Cmd[0]=='#') continue;
        if(Cmd!="coupled"){Bad();continue;}
        std::string StateId, RequestId, Exp; double Dur=0;
        if(!(In>>StateId>>RequestId)){Bad();continue;}
        if(!ReadNumber(In,Dur)||!(In>>Exp)){Bad();continue;}
        CoupledE2Protocol P; P.StateId=StateId;
        double* Fields[]={&P.ECapacityJ,&P.EAvailableJ,&P.VocV,&P.RintOhm,&P.RcoilOhm,&P.RloadOhm,&P.ImaxA,&P.PterminalMaxW,
            &P.L0H,&P.LqHPerM,&P.MassKg,&P.Q0,&P.V0,&P.I0,&P.QMin,&P.QMax,&P.VMax,&P.ThermalMassKg,&P.ThermalInitialK,&P.ThermalValidMaxK};
        bool Ok=true; for(double* F:Fields) if(!ReadNumber(In,*F)){Ok=false;break;}
        int Jm=256; if(!Ok||!(In>>Jm)){Bad();continue;}
        P.JournalMaxEntries=Jm;
        CoupledE2Session S; EmStatus St; TxResult R;
        if(!S.Init(P,St)){PrintStatus(St);std::cout<<"}\n";continue;}
        std::string ExpStr=Exp; const std::string* EP=(Exp=="none"?nullptr:&ExpStr);
        bool Good=S.Step(RequestId,Dur,EP,R,St);
        PrintStatus(St);
        if(!Good && R.bHasAdmissibleInterval) std::cout<<",\"admissible_interval_s\":"<<R.AdmissibleIntervalS;
        if(Good)
        {
            std::cout<<",\"idempotent_replay\":"<<(R.bIdempotentReplay?"true":"false")
                     <<",\"state_changed\":"<<(R.bStateChanged?"true":"false")
                     <<",\"revision\":"<<R.Envelope.Revision<<",\"time_s\":"<<R.Envelope.SimulationTimeS
                     <<",\"schema_version\":"<<Quote(R.Envelope.SchemaVersion)<<",\"state_id\":"<<Quote(R.Envelope.StateId)
                     <<",\"model_id\":"<<Quote(R.Envelope.ModelId)<<",\"units\":"<<Quote(R.Envelope.Units);
            for(const auto& KV:R.Metrics) std::cout<<","<<Quote(KV.first)<<":"<<KV.second;
        }
        std::cout<<"}\n"; std::cout.flush();
    }
    return 0;
}
