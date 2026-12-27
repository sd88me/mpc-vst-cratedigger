// the plugin's own analysis of a record: its bars, its pads (first choice and four re-rolls per named pad)
#include "analysis.h"
#include <cstdio>
#include <vector>
#include <chrono>
int main(int,char**v){FILE*f=fopen(v[1],"rb");std::vector<float>x;float b[4096];size_t n;while((n=fread(b,4,4096,f)))x.insert(x.end(),b,b+n);
auto t=std::chrono::steady_clock::now();auto a=cd::analyze(x.data(),x.size(),11025);auto P=cd::pick_pads(a,{});double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
printf("{\"ms\":%.0f,\"bpm\":%.2f,\"bars\":[",ms,a.bpm);for(size_t i=0;i<a.bars.size();i++)printf("%s[%.4f,%.4f,%d]",i?",":"",a.bars[i].start,a.bars[i].end,(int)a.bars[i].valid);
printf("],\"pads\":[");for(size_t i=0;i<P.size();i++)printf("%s[\"%s\",%d,%d]",i?",":"",cd::role_name(P[i].role),P[i].bar,P[i].bars);printf("]}\n");}
