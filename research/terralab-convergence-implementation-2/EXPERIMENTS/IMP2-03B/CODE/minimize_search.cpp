#include "TerraWakeCascade.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include <random>
using TerraActivity::FCascade;
static bool Fails(int V,int Bound,const std::vector<std::pair<int,int>>& E,
                  const std::vector<std::pair<int,uint8_t>>& Q,std::string& out){
  FCascade A(4,99); A.Resize(V); A.SetResidentBound(Bound);
  FCascade B(4,99); B.Resize(V);
  for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
  for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,99)){ if(++g>1000) return false; while(A.Residents()) A.Drain(1);} }
  for(auto&q:Q) B.Request(q.first,q.second,99);
  int g=0; while((A.Residents()||A.Missing()) && g++<20000) A.Drain(4);
  while(B.Backlog()) B.Drain(64);
  bool same=true;
  for(int i=0;i<V;++i) if(A.Mask(i)!=B.Mask(i)) same=false;
  if(same) return false;
  char b[256]; int o=snprintf(b,sizeof(b),"V=%d bound=%d edges=",V,Bound);
  for(auto&e:E) o+=snprintf(b+o,sizeof(b)-o,"%d>%d,",e.first,e.second);
  o+=snprintf(b+o,sizeof(b)-o," req="); for(auto&q:Q) o+=snprintf(b+o,sizeof(b)-o,"%d:%u,",q.first,unsigned(q.second));
  o+=snprintf(b+o,sizeof(b)-o," bounded="); for(int i=0;i<V;++i) o+=snprintf(b+o,sizeof(b)-o,"%u",unsigned(A.Mask(i)));
  o+=snprintf(b+o,sizeof(b)-o," unbounded="); for(int i=0;i<V;++i) o+=snprintf(b+o,sizeof(b)-o,"%u",unsigned(B.Mask(i)));
  out=b; return true;
}
int main(){
  std::mt19937 R(7);
  // search smallest V, bound, edge count
  for(int V=3;V<=5;++V) for(int Bound=1;Bound<=2;++Bound) for(int NE=1;NE<=6;++NE) for(int NQ=1;NQ<=2;++NQ){
    for(int T=0;T<4000;++T){
      std::vector<std::pair<int,int>> E; for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
      std::vector<std::pair<int,uint8_t>> Q; for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%2))});
      std::string d;
      if(Fails(V,Bound,E,Q,d)){ std::printf("MINIMAL FOUND: %s\n",d.c_str()); return 0; }
    }
  }
  std::printf("no minimal found in search space\n");
  return 0;
}
