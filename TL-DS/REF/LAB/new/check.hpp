#pragma once
#include <iostream>
#include <stdexcept>
#include <string>
inline int nfail=0, ntotal=0;
inline void check(bool b, const char* id, const std::string& msg){
    ++ntotal; if(!b) ++nfail;std::cout<<(b?"PASS ":"FAIL ")<<id<<" "<<msg<<"\n";
}
inline void need(bool b,const std::string& msg){if(!b)throw std::runtime_error("setup: "+msg);}
inline int report(){std::cout<<"NEW total="<<ntotal<<" fail="<<nfail<<std::endl;return nfail?1:0;}
