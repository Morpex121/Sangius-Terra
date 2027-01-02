// IMP2-01A (R-04): bounded streaming compaction. Same workload as IMP-01A 1M baseline.
#include "WorldSimNative/WorldSimDedupIndex.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
using namespace WorldSimNative;
static int Pass=0, Fail=0;
static void Check(const char* N, bool Ok, const std::string& D=""){
  if(Ok){++Pass; std::printf("PASS %s%s%s\n", N, D.empty()?"":" | ", D.c_str());}
  else {++Fail; std::printf("FAIL %s%s%s\n", N, D.empty()?"":" | ", D.c_str());}
}
static long HwmKiB(){ FILE* f=fopen("/proc/self/status","r"); char L[256]; long V=-1;
  while(f&&fgets(L,sizeof L,f)) if(strncmp(L,"VmHWM:",6)==0){ sscanf(L+6,"%ld",&V); break; }
  if(f)fclose(f); return V; }
static long RssKiB(){ FILE* f=fopen("/proc/self/statm","r"); long Sz=0,R=0;
  if(f){ if(fscanf(f,"%ld %ld",&Sz,&R)!=2) R=0; fclose(f);} return R*4; } // pages*4KiB approx
static uint64_t DirBytes(const std::string& D){ DIR* d=opendir(D.c_str()); if(!d) return 0; uint64_t T=0; dirent* e;
  while((e=readdir(d))){ if(e->d_name[0]=='.') continue; std::string P=D+"/"+e->d_name; struct stat S; if(stat(P.c_str(),&S)==0) T+=S.st_size; }
  closedir(d); return T; }
static int CountSegs(const std::string& D){ DIR* d=opendir(D.c_str()); if(!d) return 0; int T=0; dirent* e;
  while((e=readdir(d))){ std::string N=e->d_name; if(N.rfind("seg-",0)==0 && N.size()>6 && N.substr(N.size()-6)==".dedup") ++T; }
  closedir(d); return T; }
static bool ManifestHas(const std::string& D, const std::string& Needle){ FILE* f=fopen((D+"/dedup.manifest").c_str(),"rb"); if(!f)return false;
  std::string B; char X[4096]; size_t N; while((N=fread(X,1,sizeof X,f))>0) B.append(X,N); fclose(f);
  return B.find(Needle)!=std::string::npos; }

int main(int argc, char** argv){
  const int N = argc>1 ? atoi(argv[1]) : 120000;
  const std::string Root = argc>2 ? argv[2] : "/tmp/imp2_run";
  setvbuf(stdout,nullptr,_IONBF,0);
  std::system(("rm -rf "+Root).c_str());
  FDedupConfig C; C.CacheCapacity=65536; C.PendingCapacity=8192; C.MaxSegments=8;
  C.CompactBufferBytes=32u*1024u*1024u; C.CompactFanIn=4; C.CompactSparseStride=64;
  std::string E;
  FExactDedupIndex X(Root,C);
  Check("open_fresh", X.Open(E), E);
  const long Rss0=HwmKiB(), RssStart=RssKiB();
  long PeakDuring=0;
  const auto T0=std::chrono::steady_clock::now();
  int Accepted=0;
  for(int I=0;I<N;++I){
    char K[64],G[64]; std::snprintf(K,sizeof K,"key-%08d",I); std::snprintf(G,sizeof G,"dig-%08d",I);
    const FDedupLookup L=X.CheckAndRecord(K,G,I,"e");
    if(L.Outcome==EDedupOutcome::Accepted) ++Accepted;
    if(X.Stats().PendingCount>=C.PendingCapacity){ std::string F; if(!X.Flush(F)){ Check("flush_mid",false,F); break; } }
    if((I%20000)==0){ const long R=HwmKiB(); if(R>PeakDuring) PeakDuring=R; }
  }
  std::string FE; const bool Flushed=X.Flush(FE);
  const auto T1=std::chrono::steady_clock::now();
  const long RssEnd=HwmKiB(), RssNow=RssKiB();
  Check("accepted_all", Accepted==N, "N="+std::to_string(N)+" accepted="+std::to_string(Accepted));
  Check("flush_ok", Flushed, FE);
  Check("caps", X.Stats().SegmentCount<=C.MaxSegments && X.Stats().CacheCount<=C.CacheCapacity && X.Stats().PendingCount<=C.PendingCapacity,
    "segs="+std::to_string(X.Stats().SegmentCount)+" cache="+std::to_string(X.Stats().CacheCount));
  Check("peak_delta_bounded_32mib", (RssEnd-Rss0) <= 32768,
    "rss_delta_kib="+std::to_string(RssEnd-Rss0)+" baseline_imp01a=403572");
  Check("peak_during_delta_bounded", (PeakDuring-Rss0) <= 32768,
    "peak_during_delta_kib="+std::to_string(PeakDuring-Rss0));
  std::printf("MEASURE N=%d write_ms=%lld rss_start_kib=%ld rss_end_kib=%ld rss_delta_kib=%ld segs=%zu disk_bytes=%llu merges=%llu passes=%llu emitted=%llu dup_removed=%llu\n",
    N, (long long)std::chrono::duration_cast<std::chrono::milliseconds>(T1-T0).count(),
    RssStart, RssEnd, RssEnd-Rss0, X.Stats().SegmentCount,
    (unsigned long long)DirBytes(Root), (unsigned long long)X.Stats().SegmentMerges,
    (unsigned long long)X.Stats().CompactionPasses, (unsigned long long)X.Stats().CompactionRecordsEmitted,
    (unsigned long long)X.Stats().CompactionDuplicatesRemoved);
  // reopen + exact duplicate from disk
  { std::string E2; FExactDedupIndex Y(Root,C); const bool Ok=Y.Open(E2);
    Check("reopen_ok", Ok, E2);
    int Dup=0; for(int I=0;I<2000;++I){ char K[64],G[64]; std::snprintf(K,sizeof K,"key-%08d",I); std::snprintf(G,sizeof G,"dig-%08d",I);
      if(Y.CheckAndRecord(K,G,I,"e").Outcome==EDedupOutcome::DuplicateSamePayload) ++Dup; }
    Check("dup_2000_after_reopen", Dup==2000, "dup="+std::to_string(Dup));
  }
  // negative controls: truncated segment, corrupt CRC, orphan without manifest
  {
    const std::string D2=Root+"_neg"; std::system(("rm -rf "+D2).c_str());
    FDedupConfig C2; C2.CacheCapacity=64; C2.PendingCapacity=32; C2.MaxSegments=2; C2.CompactFanIn=2;
    { FExactDedupIndex Z(D2,C2); std::string Ez; Z.Open(Ez);
      for(int I=0;I<100;++I){ char K[32],G[32]; std::snprintf(K,sizeof K,"k-%d",I); std::snprintf(G,sizeof G,"d-%d",I);
        if(Z.CheckAndRecord(K,G,I,"e").Outcome==EDedupOutcome::RefusedIO) Z.Flush(Ez); }
      Z.Flush(Ez); }
    // find a segment file
    std::string Seg;
    { FILE* mf=fopen((D2+"/dedup.manifest").c_str(),"rb"); if(mf){ char L[512]; while(fgets(L,sizeof L,mf)){
        if(strncmp(L,"segment ",8)==0){ char Nm[256]={0}; if(sscanf(L+8,"%255s",Nm)==1){ Seg=D2+"/"+Nm; break; } } } fclose(mf); } }
    Check("neg_setup_segment", !Seg.empty(), Seg);
    // truncation: strip trailer -> fail closed
    std::string Backup; { FILE* f=fopen(Seg.c_str(),"rb"); fseek(f,0,SEEK_END); long Sz=ftell(f); fseek(f,0,SEEK_SET);
      Backup.resize(Sz); if(fread(&Backup[0],1,Sz,f)!=(size_t)Sz){} fclose(f); }
    { std::string Trunc=Backup.substr(0, Backup.size()-10); FILE* f=fopen(Seg.c_str(),"wb"); fwrite(Trunc.data(),1,Trunc.size(),f); fclose(f);
      FExactDedupIndex Z(D2,C2); std::string Ez; Check("neg_truncated_fail_closed", !Z.Open(Ez), Ez); }
    { std::string Bad=Backup; Bad[30]^=0x01; FILE* f=fopen(Seg.c_str(),"wb"); fwrite(Bad.data(),1,Bad.size(),f); fclose(f);
      FExactDedupIndex Z(D2,C2); std::string Ez; Check("neg_corrupt_crc_fail_closed", !Z.Open(Ez), Ez); }
    { FILE* f=fopen(Seg.c_str(),"wb"); fwrite(Backup.data(),1,Backup.size(),f); fclose(f);
      FExactDedupIndex Z(D2,C2); std::string Ez; Check("restored_record_ok", Z.Open(Ez), Ez); }
    // orphan: remove manifest -> fail closed
    ::unlink((D2+"/dedup.manifest").c_str());
    { FExactDedupIndex Z(D2,C2); std::string Ez; Check("neg_orphan_fail_closed", !Z.Open(Ez), Ez); }
    std::system(("rm -rf "+D2).c_str());
  }
  // old generation remains until ack: after compaction manifest lists superseded, files exist;
  // reopen removes them.
  {
    const std::string D3=Root+"_gen"; std::system(("rm -rf "+D3).c_str());
    FDedupConfig C3; C3.CacheCapacity=64; C3.PendingCapacity=16; C3.MaxSegments=3; C3.CompactFanIn=2;
    { FExactDedupIndex Z(D3,C3); std::string Ez; Z.Open(Ez);
      for(int I=0;I<60;++I){ char K[32],G[32]; std::snprintf(K,sizeof K,"g-%d",I); std::snprintf(G,sizeof G,"gd-%d",I);
        Z.CheckAndRecord(K,G,I,"e"); if(Z.Stats().PendingCount>=C3.PendingCapacity) Z.Flush(Ez); }
      Z.Flush(Ez);
      const bool bSup=ManifestHas(D3,"superseded ");
      Check("old_gen_listed_in_manifest", bSup, bSup?"":"manifest has no superseded lines");
      const int Segs=CountSegs(D3);
      Check("old_gen_files_kept", Segs>=2, "segments_on_disk="+std::to_string(Segs));
    }
    { FExactDedupIndex Z(D3,C3); std::string Ez; const bool Ok=Z.Open(Ez);
      const int Segs=CountSegs(D3);
      Check("reopen_ack_removes_superseded", Ok && Segs==1, "open="+std::to_string(int(Ok))+" segs="+std::to_string(Segs)+" err="+Ez);
      int Dup=0; for(int I=0;I<60;++I){ char K[32],G[32]; std::snprintf(K,sizeof K,"g-%d",I); std::snprintf(G,sizeof G,"gd-%d",I);
        if(Z.CheckAndRecord(K,G,I,"e").Outcome==EDedupOutcome::DuplicateSamePayload) ++Dup; }
      Check("compaction_equivalence_60_of_60", Dup==60, "dup="+std::to_string(Dup)); }
    std::system(("rm -rf "+D3).c_str());
  }
  std::printf("SUMMARY pass=%d fail=%d\n",Pass,Fail);
  return Fail?1:0;
}
