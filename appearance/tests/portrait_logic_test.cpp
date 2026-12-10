#include "portrait_logic.h"
#include <cassert>
#include <cstdio>
#include <vector>
using V=std::vector<unsigned char>;
static void put(V& v,unsigned offset,unsigned value,unsigned count=4){for(unsigned i=0;i<count;++i)v[offset+i]=static_cast<unsigned char>(value>>(i*8));}
static V bitmap(unsigned w,unsigned h){V v(54+((w*3+3)&~3u)*h);put(v,0,0x4d42,2);put(v,10,54);put(v,14,40);put(v,18,w);put(v,22,h);put(v,26,1,2);put(v,28,24,2);return v;}
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
CHECK(portrait::variantCount==6);CHECK(portrait::renderMask==31);
const int masks[]={1,8,2,4,4,16}, slots[]={0,2,3,4,5,6};
const unsigned labels[]={0x6c9e08,0x6c9dfc,0x6c9df0,0x6c9de4,0x6c9dd4,0x6c9dc8};
unsigned usedSlots=0;int mask=0;
for(unsigned i=0;i<portrait::variantCount;++i){const auto& v=portrait::variants[i];
 CHECK(v.chunk==2002+int(i));CHECK(v.mask==masks[i]);CHECK(v.slot==slots[i]);CHECK(v.label==labels[i]);
 CHECK(portrait::SlotOffset(v)==0xc+8*unsigned(slots[i]));CHECK(portrait::SlotOffset(v)+4<0x44);
 CHECK((usedSlots&(1u<<v.slot))==0);usedSlots|=1u<<v.slot;mask|=v.mask;
}
CHECK(usedSlots==0x7d);CHECK(mask==31);
for(int m=-2;m<=64;++m)CHECK(portrait::LiveRenderMask(m)==(m>=1&&m<=31&&m!=16));
CHECK(!portrait::NativeBitmap(nullptr,54));
for(unsigned w:{1u,2u,3u,4u,45u,46u,75u,128u,200u})for(unsigned h:{1u,2u,80u,128u,200u}){
 auto v=bitmap(w,h);CHECK(portrait::NativeBitmap(v.data(),v.size()));CHECK(!portrait::NativeBitmap(v.data(),v.size()-1));
 put(v,2,v.size());CHECK(portrait::NativeBitmap(v.data(),v.size()));
 for(auto off:{0u,10u,14u,18u,22u,26u,28u,30u}){auto d=v;d[off]^=0x80;CHECK(!portrait::NativeBitmap(d.data(),d.size()));}
 v.push_back(0);CHECK(!portrait::NativeBitmap(v.data(),v.size()));
}
for(unsigned n=0;n<54;++n){auto v=bitmap(3,3);CHECK(!portrait::NativeBitmap(v.data(),n));}
std::printf("PASS %u portrait bitmap validation assertions\n",checks);}
