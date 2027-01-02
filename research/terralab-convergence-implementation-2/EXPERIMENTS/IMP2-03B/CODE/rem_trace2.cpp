#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
static void Req(FCascade&G,int Id,uint8_t M,uint64_t Gen){
  int g=0; while(!G.Request(Id,M,Gen)){ if(++g>1000) break; while(G.Residents()) G.Drain(1);} }
int main(){
  FCascade A(4,7); A.Resize(11); A.SetResidentBound(2);
  A.Connect(7,4);A.Connect(8,2);A.Connect(6,4);A.Connect(2,0);A.Connect(1,3);A.Connect(9,4);A.Connect(4,9);A.Connect(1,4);A.Connect(3,5);A.Connect(2,1);A.Connect(2,2);A.Connect(5,2);A.Connect(8,6);
  Req(A,1,2,7); Req(A,8,4,7); Req(A,6,1,7); Req(A,2,2,7);
  int g=0; while((A.Residents()||A.Missing()) && g++<100) A.Drain(4);
  std::printf("final masks:"); for(int i=0;i<11;++i) std::printf("%u",A.Mask(i)); std::printf(" drained=%llu res=%zu miss=%llu\n",(unsigned long long)A.DrainedCount(),A.Residents(),(unsigned long long)A.Missing());
  FCascade B(4,7); B.Resize(11);
  B.Connect(7,4);B.Connect(8,2);B.Connect(6,4);B.Connect(2,0);B.Connect(1,3);B.Connect(9,4);B.Connect(4,9);B.Connect(1,4);B.Connect(3,5);B.Connect(2,1);B.Connect(2,2);B.Connect(5,2);B.Connect(8,6);
  B.Request(1,2,7);B.Request(8,4,7);B.Request(6,1,7);B.Request(2,2,7);
  while(B.Backlog()) B.Drain(64);
  std::printf("unb masks:"); for(int i=0;i<11;++i) std::printf("%u",B.Mask(i)); std::printf(" drained=%llu\n",(unsigned long long)B.DrainedCount());
  return 0;
}
