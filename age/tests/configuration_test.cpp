#include "configuration.h"
#include "aging_clock.h"
#include "diagnostic_guard.h"
#include "head_logic.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){unsigned long long n=0;
#define CHECK(x) do{assert(x);++n;}while(0)
 auto d=config::Defaults();CHECK(d.enabled&&d.deathAge==75&&d.protectLastHuman&&d.editorAfterGrowingUp&&d.editorAfterCradle&&d.birthday&&d.oldAge&&!d.verbose);
 for(auto s:{"","-1","+40","39","121","75x","75.0"," 75","75 ","999999999999999999999","true","0x4b"})CHECK(config::Parse(s,75,40,120)==75);
 CHECK(config::Parse(nullptr,75,40,120)==75);
 CHECK(config::Parse("40",75,40,120)==40);CHECK(config::Parse("120",75,40,120)==120);CHECK(config::Parse("090",75,40,120)==90);
 CHECK(config::Parse("0",1,0,1)==0);CHECK(config::Parse("1",0,0,1)==1);CHECK(config::Parse("2",1,0,1)==1);
 for(int en=0;en<2;++en)for(int armed=0;armed<2;++armed)CHECK(config::DiscoverAllowed(en,armed)==(en&&armed));
 for(int death=40;death<=120;++death){
  char value[8];std::snprintf(value,sizeof(value),"%d",death);CHECK(config::Parse(value,75,40,120)==death);
  for(int age=0;age<=125;++age){
   CHECK(NoticeKind(age-1,age,true,death)==(age==17?1:age==death-1?2:0));CHECK(NoticeKind(age-1,age,false,death)==0);CHECK(NoticeKind(age,age,true,death)==0);
   for(int base:{0,9,17,18,27,74,119,120}){
    int lim=base>=8&&base<=17?17:base>=18&&base<death?death-1:0;CHECK(diagnostic::Limit(base,death)==lim);
    bool valid=lim==17?(age>=8&&age<=17):lim>17?(age>=18&&age<=lim):false;
    CHECK(head::Eligible(age,age,base,death)==valid);CHECK(!head::Eligible(age,age+1,base,death));
    for(int credit=0;credit<2;++credit)for(int op=0;op<6;++op){int target=-1;if(op==0)target=age;else if(valid&&op==3)target=age;else if(valid&&!credit){target=age+(op==1?1:op==2?10:op==4?-1:-10);if(target>lim)target=lim;int min=lim==17?8:18;if(target<min)target=min;}CHECK(diagnostic::Target(op,age,age,base,credit,death)==target);}
    CHECK(diagnostic::Target(1,age,age+1,base,false,death)==-1);
   }
  }
 }
 CHECK(kAgingHour==18);CHECK(AgingEdge(true,0,17,59,0,18,0));CHECK(!AgingEdge(true,0,11,59,0,12,0));
 std::printf("PASS configuration: %llu assertions\n",n);
}
