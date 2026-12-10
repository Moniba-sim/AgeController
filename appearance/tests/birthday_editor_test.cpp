#include "birthday_editor.h"
#include <cassert>
#include <cstdio>
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
 birthday::Queue q={};
 CHECK(q.Push({0,1,1})==-1);CHECK(q.Push({1,0,1})==-1);CHECK(q.Push({1,1,0})==-1);
 for(int i=1;i<=64;++i)CHECK(q.Push({i,short(i),short(i+100)})==1);
 CHECK(q.count==64);CHECK(q.Push({65,65,165})==-1);CHECK(q.Push({1,1,101})==0);CHECK(q.Push({1,1,102})==-1);
 for(int i=1;i<=64;++i){CHECK(q.entries[0].guid==i);CHECK(!q.Settled());CHECK(q.Settled());q.Pop();CHECK(q.wait==0&&q.stable==0);}
 CHECK(q.count==0);q.Pop();CHECK(q.count==0);
 for(int i=1;i<=180;++i){CHECK(q.Expired()==(i==180));}q.Clear();CHECK(q.count==0&&q.wait==0&&q.stable==0);
 for(int a=0;a<80;++a)for(int r=0;r<80;++r)for(int b=0;b<80;++b)CHECK(birthday::Match({1,2,3},1,2,3,a,r,b)==(a==18&&r==18&&b==18));
 CHECK(!birthday::Match({1,2,3},2,2,3,18,18,18));CHECK(!birthday::Match({1,2,3},1,3,3,18,18,18));CHECK(!birthday::Match({1,2,3},1,2,4,18,18,18));
 CHECK(q.Push({11,12,13,9})==1);CHECK(q.Push({21,22,23,18})==1);CHECK(q.Push({11,12,13,9})==0);CHECK(q.Push({11,12,13,18})==-1);CHECK(q.Push({31,32,33,8})==-1);
 for(int a=0;a<80;++a)for(int r=0;r<80;++r)for(int b=0;b<80;++b)CHECK(birthday::Match(q.entries[0],11,12,13,a,r,b)==(a==9&&r==9&&b==9));
 q.Pop();CHECK(q.count==1&&q.entries[0].age==18);q.Clear();
 std::printf("PASS %u birthday queue/identity assertions\n",checks);
}
