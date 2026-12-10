#include "head_logic.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
for(int n=2;n<=128;++n)for(int c=-1;c<n;++c)for(int s=1;s<=n;++s){int x=head::Next(c,n,s);CHECK(x>=0&&x<n);CHECK(x==(c+s)%n);}
CHECK(head::Next(-1,1,1)==-1);CHECK(head::Next(0,16385,1)==-1);CHECK(head::Next(-2,3,1)==-1);CHECK(head::Next(3,3,1)==-1);CHECK(head::Next(0,3,0)==-1);CHECK(head::Next(0,3,4)==-1);
for(int l=0;l<=80;++l)for(int r=0;r<=80;++r)for(int b=0;b<=80;++b)CHECK(head::Eligible(l,r,b)==(l==r&&((l>=8&&l<18&&b>=8&&b<18)||(l>=18&&l<75&&b>=18&&b<75))));
char out[256];CHECK(head::Copy(out,"head",4));CHECK(head::Eq(out,"HEAD"));CHECK(!head::Copy(out,"head",3));CHECK(!head::Copy(out,"head",5));CHECK(!head::Copy(out,"",0));CHECK(!head::Copy(out,nullptr,4));CHECK(!head::Copy(out,"a\nb",3));CHECK(!head::Copy(out,"head",256));
head::Pair a={"HeadA","SkinA"},b={"heada","skina"},c={"HeadA","SkinB"};CHECK(head::Equal(a,b));CHECK(!head::Equal(a,c));
CHECK(head::Vector(1000,1000+152*84,1000+152*128,152,84));CHECK(!head::Vector(0,0,0,152,0));CHECK(!head::Vector(1000,999,1000,152,0));CHECK(!head::Vector(1000,1153,1304,152,1));CHECK(!head::Vector(1000,1152,1151,152,1));CHECK(!head::Vector(1000,1152,1304,152,2));
for(int n=2;n<=256;++n)for(int i=0;i<n;++i){CHECK(head::WardrobeStep(i,n,1)==(i+1)%n);CHECK(head::WardrobeStep(i,n,-1)==(i+n-1)%n);CHECK(head::WardrobeStep(head::WardrobeStep(i,n,1),n,-1)==i);}
CHECK(head::WardrobeStep(0,1,1)==-1);CHECK(head::WardrobeStep(0,16385,1)==-1);CHECK(head::WardrobeStep(-1,5,1)==-1);CHECK(head::WardrobeStep(5,5,-1)==-1);CHECK(head::WardrobeStep(0,5,0)==-1);CHECK(head::WardrobeStep(0,5,2)==-1);
for(int bits=0;bits<64;++bits)for(unsigned low:{0u,0xfffeu,0xffffu,1u,3u}){bool accept=bits&1,bound=bits&2,failed=bits&4,removed=bits&8,gone=bits&16,intact=bits&32;CHECK(head::WardrobeCommit(int(0x002b0000u|low),accept,bound,failed,removed,gone,intact)==(low==0xfffeu&&bits==59));}
// Null render bindings may be transient during modal; cross-skeleton binding never allowed.
for(unsigned skel:{0u,11u,12u})for(unsigned mgr:{0u,21u,22u})for(unsigned hb:{0u,31u})for(unsigned ho:{0u,11u,12u})for(unsigned bb:{0u,41u})for(unsigned bo:{0u,11u,12u}){
    bool expect=(mgr==21u)&&(skel==0u||skel==11u)&&((hb==0u&&ho==0u)||(hb!=0u&&skel==11u&&ho==11u))&&((bb==0u&&bo==0u)||(bb!=0u&&skel==11u&&bo==11u));
    CHECK(head::ModalSourceGraph(11,skel,21,mgr,hb,ho,bb,bo)==expect);
}
CHECK(!head::ModalSourceGraph(0,0,21,21,0,0,0,0));CHECK(!head::ModalSourceGraph(11,11,0,0,0,0,0,0));
for(int bits=0;bits<8;++bits)for(unsigned low:{0u,0xfffeu,0xffffu,1u,3u})CHECK(head::WardrobeCancel(int(0x002b0000u|low),bits&1,bits&2,bits&4)==(low==0xffffu&&bits==7));
CHECK(head::WardrobeCancel(-1,true,true,true));
// Exhaustively check recognized hand values, including unexpected nonzero writes.
unsigned char before[512]={},after[512]={};
for(unsigned l=0;l<=5;++l)for(unsigned r=0;r<=5;++r)for(unsigned nl=0;nl<=5;++nl)for(unsigned nr=0;nr<=5;++nr){
    before[44]=l;before[46]=r;after[44]=nl;after[46]=nr;
    bool okL=l==nl||(nl==0&&l>=1&&l<=4),okR=r==nr||(nr==0&&r>=1&&r<=4);
    CHECK(head::HandResetMask(before,after)==(okL&&okR?((l!=nl?1:0)|(r!=nr?2:0)):-1));
}
before[44]=before[46]=2;after[44]=after[46]=0;
CHECK(head::HandResetMask(before,after)==3);
for(unsigned i=0;i<512;++i)if(i<44||i>=48){after[i]=1;CHECK(head::HandResetMask(before,after)==-1);after[i]=0;}
before[45]=1;CHECK(head::HandResetMask(before,after)==-1);before[45]=0;
CHECK(head::HandResetMask(nullptr,after)==-1);CHECK(head::HandResetMask(before,nullptr)==-1);
std::printf("PASS %u assertions\n",checks);}
