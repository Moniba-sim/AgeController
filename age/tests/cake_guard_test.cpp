#include "cake_guard.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
int main(){unsigned long long n=0;
 for(unsigned tree=4219;tree<=4222;tree++)for(unsigned parent:{4103u,4153u,4154u})for(int pc=0;pc<90;pc++)for(unsigned guid:{cake::kCakeGuid,0x813a5a6bu,0u}){
  assert(cake::StartNode(tree,parent,pc,guid)==(tree==4220&&parent==4103&&pc==22&&guid==cake::kCakeGuid));++n;
  assert(cake::CompleteNode(tree,parent,pc)==(tree==4221&&parent==4153&&pc==78));++n;
 }
 for(int l=-1;l<=75;l++)for(int r=-1;r<=75;r++)for(int b=0;b<=27;b++){
  assert(cake::Eligible(l,r,b)==(l==17&&r==17&&b>=8&&b<18));++n;
 }
 for(int d=0;d<5;d++)for(int m=0;m<1440;m++){
  int t=d*1440+m;assert(cake::BeforeCutoff(t)==(m<1080));++n;
  assert(cake::SameDay(t,t+1)==(m!=1439));++n;
  assert(!cake::SameDay(t,t-1));++n;
 }
 assert(!cake::BeforeCutoff(-1));++n;
 for(int c=0;c<2;c++)for(int r=0;r<2;r++)for(int s=0;s<2;s++){assert(cake::Dispatch(c,r,s)==(c&&!r&&s));++n;}
 for(int d=0;d<=32767;d++){
  const unsigned guid=0x9ea0120u;const int neighbor=487,family=8,home=6;
  auto key=cake::DayKey(guid,neighbor,family,home,d);
  assert(cake::KeyDay(key)==d);++n;
  assert(cake::KeyMatches(key,guid,neighbor,family,home,1));++n;
  assert(!cake::KeyMatches(key^0x80000000u,guid,neighbor,family,home,1));++n;
  assert(!cake::KeyMatches(key,guid,neighbor,family,home,2));++n;
  assert(cake::SkipDaily(18,18,18,d,cake::KeyDay(key)));++n;
  assert(!cake::SkipDaily(18,18,18,d+1,cake::KeyDay(key)));++n;
 }
 for(int a=8;a<=75;a++)for(int r=8;r<=75;r++)for(int b=8;b<=27;b++)for(int d=0;d<3;d++)for(int mark=-1;mark<3;mark++){
  assert(cake::SkipDaily(a,r,b,d,mark)==(a==18&&r==18&&b==18&&d==mark));++n;
 }
 // Integration model: pre-cutoff cake, other child advances, next day resumes.
 int birthday=18,other=16,adult=37;int day=3;
 if(!cake::SkipDaily(birthday,birthday,18,day,day))++birthday;
 ++other;++adult;assert(birthday==18&&other==17&&adult==38);++n;
 if(!cake::SkipDaily(birthday,birthday,18,day+1,day))++birthday;
 assert(birthday==19);++n;
 std::printf("PASS cake guard: %llu assertions\n",n);
}
