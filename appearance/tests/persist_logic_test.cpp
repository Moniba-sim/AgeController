#include "persist_logic.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using V=std::vector<unsigned char>;
static V chunk(unsigned fmt,unsigned lang=1){V v={static_cast<unsigned char>(fmt),static_cast<unsigned char>(fmt>>8),14,0};for(int i=0;i<14;++i){if(fmt==0xfffd)v.push_back(static_cast<unsigned char>(lang));v.push_back('x');v.push_back(0);if(fmt!=0xffff)v.push_back(0);}return v;}
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
head::Pair p={};char raw[head::cap];std::strcpy(p.suit,"c814fa_unleashed");std::strcpy(p.skin,"HEAD-HEAD=c814famed_unleashedkim3");CHECK(persist::Join(p,raw));CHECK(persist::Exact(raw,"c814fa_unleashed,HEAD-HEAD=c814famed_unleashedkim3"));CHECK(!persist::Exact(raw,"C814fa_unleashed,HEAD-HEAD=c814famed_unleashedkim3"));
std::strcpy(p.suit,"a,b");CHECK(!persist::Join(p,raw));p.suit[0]=0;CHECK(!persist::Join(p,raw));std::memset(p.suit,'x',sizeof(p.suit));CHECK(!persist::Join(p,raw));
for(unsigned n=1;n<256;++n)for(unsigned m=1;m<256;++m){std::memset(p.suit,'a',n);p.suit[n]=0;std::memset(p.skin,'b',m);p.skin[m]=0;CHECK(persist::Join(p,raw)==(n+m+1<256));}
for(unsigned fmt:{0xffffu,0xfffeu,0xfffdu}){auto v=chunk(fmt);CHECK(persist::SimpleChunk(v.data(),v.size()));for(unsigned i=0;i<v.size();++i)CHECK(!persist::SimpleChunk(v.data(),i));v.push_back(0);CHECK(!persist::SimpleChunk(v.data(),v.size()));}
auto v=chunk(0xfffd);v[8]=2;CHECK(!persist::SimpleChunk(v.data(),v.size()));v=chunk(0xfffd,0);CHECK(persist::SimpleChunk(v.data(),v.size()));v[8]=1;CHECK(!persist::SimpleChunk(v.data(),v.size()));v=chunk(0xfffd);v[7]='c';CHECK(!persist::SimpleChunk(v.data(),v.size()));v=chunk(0xfffe);v[6]='c';CHECK(!persist::SimpleChunk(v.data(),v.size()));v=chunk(0xfffd);v[2]=13;CHECK(!persist::SimpleChunk(v.data(),v.size()));v=chunk(0xfffd);v[0]=0;CHECK(!persist::SimpleChunk(v.data(),v.size()));CHECK(!persist::SimpleChunk(nullptr,32));
// Diagnostic report does not change write eligibility.
for(unsigned fmt:{0xffffu,0xfffeu,0xfffdu}){auto d=chunk(fmt);auto r=persist::InspectChunk(d.data(),d.size());CHECK(!std::strcmp(r.reason,"simple"));CHECK(r.parsed==14&&r.position==d.size());for(unsigned n=0;n<d.size();++n){r=persist::InspectChunk(d.data(),n);CHECK(std::strcmp(r.reason,"simple")!=0);}d.push_back(0);r=persist::InspectChunk(d.data(),d.size());CHECK(!std::strcmp(r.reason,"trailing-bytes"));}
auto d=chunk(0xfffd);d.insert(d.begin()+7,'x');auto r=persist::InspectChunk(d.data(),d.size());CHECK(r.parsed==14&&r.firstComment==1&&r.commentCount==1&&!std::strcmp(r.reason,"nonempty-comments"));CHECK(!persist::SimpleChunk(d.data(),d.size()));
d=chunk(0xfffd);d[8]=16;r=persist::InspectChunk(d.data(),d.size());CHECK(r.firstLangConflict==2&&!std::strcmp(r.reason,"language-not-simple"));CHECK(r.languageMask==((1u<<1)|(1u<<16)));CHECK(!persist::SimpleChunk(d.data(),d.size()));
d=chunk(0xfffd);d[0]=0;r=persist::InspectChunk(d.data(),d.size());CHECK(!std::strcmp(r.reason,"unsupported-format"));CHECK(!std::strcmp(persist::InspectChunk(nullptr,0).reason,"size-or-null"));
// Observed native FFFD allocation padding: accept only count bytes (or no tail).
for(unsigned count=14;count<=256;++count){
    V t={0xfd,0xff,static_cast<unsigned char>(count),static_cast<unsigned char>(count>>8)};
    for(unsigned i=0;i<count;++i){t.push_back(1);t.push_back('x');t.push_back(0);t.push_back(0);}
    unsigned end=t.size();
    for(unsigned extra=0;extra<=count+2;++extra){t.resize(end+extra,0x3a);CHECK(persist::SimpleChunk(t.data(),t.size())==(extra==0||extra==count));}
    t.resize(end+count);CHECK(!std::strcmp(persist::InspectChunk(t.data(),t.size()).reason,"native-padding"));
    t[8]=2;CHECK(!persist::SimpleChunk(t.data(),t.size()));t[8]=1;t[7]='x';CHECK(!persist::SimpleChunk(t.data(),t.size()));
}
for(unsigned fmt:{0xffffu,0xfffeu}){auto t=chunk(fmt);t.resize(t.size()+14,0);CHECK(!persist::SimpleChunk(t.data(),t.size()));}
// Exact 690-byte diagnostic capture, stored as hex for reproducible regression.
FILE* f=std::fopen("tests/str_690_fixture.hex","r");assert(f);V fixture;unsigned byte;while(std::fscanf(f,"%2x",&byte)==1)fixture.push_back(static_cast<unsigned char>(byte));std::fclose(f);
CHECK(fixture.size()==690);r=persist::InspectChunk(fixture.data(),fixture.size());CHECK(r.count==35&&r.parsed==35&&r.position==655&&r.commentCount==0&&r.firstLang==1&&!std::strcmp(r.reason,"native-padding"));
CHECK(persist::SimpleChunk(fixture.data(),fixture.size()));fixture.pop_back();CHECK(!persist::SimpleChunk(fixture.data(),fixture.size()));fixture.resize(655);CHECK(persist::SimpleChunk(fixture.data(),fixture.size()));
std::printf("PASS %u persistence logic assertions\n",checks);}
