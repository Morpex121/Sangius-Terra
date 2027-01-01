// Independent accounting for the archived K5 generator, per-entity semantics.
#include "check.hpp"
#include <vector>
#include <cstdint>
#include <algorithm>
int main(){
    std::vector<unsigned> needById(200000,0), first,over;
    std::vector<bool>seen(200000,false);
    std::uint64_t s=12345;
    for(int n=0;n<200000;++n){
        s=s*6364136223846793005ULL+1442695040888963407ULL;
        unsigned i=(s>>33)%200000;
        ++needById.at(i);(first.size()<1024?first:over).push_back(i);
    }
    for(auto id:first)seen.at(id)=true;
    for(auto id:over)seen.at(id)=true;
    auto count_missing=[&](){int lost=0;for(unsigned i=0;i<seen.size();++i)if(needById[i]&&!seen[i])++lost;return lost;};
    int distinct=std::count(seen.begin(),seen.end(),true),missing=count_missing();
    std::cout<<"INFO requests=200000 queue="<<first.size()<<" overflow="<<over.size()<<" distinct="<<distinct<<" repeats="<<200000-distinct<<" missing_ids="<<missing<<"\n";
    check(missing==0&&distinct==126491&&over.size()==198976,"K501","target set complete");
    seen.at(first.at(0))=false;
    check(count_missing()==1,"K502","negative control: one simulated missing id is detected");
    return report();
}
