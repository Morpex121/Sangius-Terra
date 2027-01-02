// Separate process. No writes outside a fresh scratch directory.
#include "WorldSimNative/WorldSimDedupIndex.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <fstream>
using namespace WorldSimNative;
int main(int argc,char** argv)
{
    if(argc!=3) return 1;
    const std::string dir=argv[1],mode=argv[2];
    FExactDedupIndex store(dir);
    std::string error;
    if(mode=="crash")
    {
        if(!std::filesystem::create_directory(dir) || !store.Open(error)) return 2;
        if(store.CheckAndRecord("a","first",1,"one").Outcome!=EDedupOutcome::Accepted || !store.Flush(error)) return 3;
        if(store.CheckAndRecord("b","staged",2,"two").Outcome!=EDedupOutcome::Accepted) return 4;
        std::ofstream(dir+"/dedup.manifest.tmp",std::ios::binary)<<"DEDUP_";
        std::_Exit(42); // no destructors, no staged flush
    }
    if(mode=="corrupt") return store.Open(error) || error.empty() ? 5 : 0;
    if(mode!="reopen" || !store.Open(error) || store.Stats().DiskRecords!=1) return 6;
    if(store.CheckAndRecord("a","first",3,"retry").Outcome!=EDedupOutcome::DuplicateSamePayload ||
       store.CheckAndRecord("b","staged",4,"retry").Outcome!=EDedupOutcome::Accepted) return 7;
    std::cout<<"Recovered committed prefix only"<<std::endl;
    return 0;
}
