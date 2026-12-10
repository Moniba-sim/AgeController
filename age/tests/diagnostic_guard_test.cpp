#include "diagnostic_guard.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
int main(){unsigned long long n=0;
 for(int l=-1;l<=80;++l)for(int r=-1;r<=80;++r)for(int b=-1;b<=80;++b)for(int op=-1;op<=6;++op)for(int credit=0;credit<2;++credit){
  int t=diagnostic::Target(op,l,r,b,credit);int limit=b>=8&&b<18?17:b>=18&&b<=74?74:0;bool valid=(limit==17&&l>=8&&l<=17)||(limit==74&&l>=18&&l<=74);
  int expected=-1;if(op==0)expected=l;else if(valid&&op==3)expected=l;else if(valid&&(op==1||op==2||op==4||op==5)&&l==r&&!credit){expected=l+(op==1?1:op==2?10:op==4?-1:-10);if(expected>limit)expected=limit;int min=limit==17?8:18;if(expected<min)expected=min;}
  assert(t==expected);++n;
 }
 for(unsigned tree=4300;tree<=4320;++tree)for(unsigned p=4299;p<=4307;++p)for(int pc=-1;pc<=2;++pc)for(unsigned guid:{0u,diagnostic::kGuid,0xac060a01u}){assert(diagnostic::Site(tree,p,pc,guid)==(tree>=4310&&tree<=4315&&p==tree-10+(tree>=4314?1:0)&&pc==0&&guid==diagnostic::kGuid));++n;}
 assert(diagnostic::Fresh(100,110));assert(!diagnostic::Fresh(100,111));assert(!diagnostic::Fresh(1439,1440));assert(!diagnostic::Fresh(100,99));n+=4;
 std::printf("PASS diagnostic guard: %llu assertions\n",n);
}
