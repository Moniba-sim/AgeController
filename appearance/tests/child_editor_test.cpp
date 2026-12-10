#include "head_logic.h"
#include "birthday_editor.h"
#include <cassert>
#include <cstdio>
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
for(int a=-2;a<=80;++a){
 int expected=a>=8&&a<=17?1:a>=18&&a<=74?2:0;
 CHECK(head::Stage(a)==expected);
 for(int flag=-1;flag<=2;++flag)CHECK(head::NativeCatalogStage(a,flag)==(expected!=0&&flag==(expected==1?1:0)));
 for(int b=-2;b<=80;++b)CHECK(head::ObsoleteChildEdit(a,b)==(expected==1&&b==18));
}
for(int base=0;base<=75;++base)for(int previewBase=0;previewBase<=75;++previewBase)for(int age=0;age<=75;++age)for(int flags=0;flags<4;++flags){
 bool expected=base>=8&&base<=17&&previewBase==base&&age>=8&&age<=17&&flags==1;
 CHECK(head::ChildPreview(base,previewBase,age,flags&1,flags&2)==expected);
}
// Manual child support must not activate the adult-only birthday queue for a child.
birthday::Target t={123,4,5};
for(int age=8;age<18;++age)for(int base=8;base<18;++base){CHECK(head::Eligible(age,age,base));CHECK(!birthday::Match(t,123,4,5,age,age,base));}
CHECK(birthday::Match(t,123,4,5,18,18,18));
CHECK(!head::Eligible(17,17,18));CHECK(!head::Eligible(18,18,9));CHECK(!head::Eligible(7,7,9));CHECK(!head::Eligible(75,75,27));CHECK(!head::Eligible(12,9,9));
std::printf("PASS %u assertions\n",checks);
}
