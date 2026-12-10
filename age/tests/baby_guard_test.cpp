#include "baby_guard.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
int main(){unsigned checks=0;
#define CHECK(x) do{assert(x);++checks;}while(0)
 unsigned char op[8]={4,3,5,0,0,0,0,0};
 for(unsigned g:{0x76f256c5u,0xc5f45aa3u,0x39e377cfu}){CHECK(baby::Creation(g,4112,3,op));CHECK(!baby::Creation(g,4111,3,op));CHECK(!baby::Creation(g,4112,2,op));for(int i=0;i<8;i++){op[i]^=1;CHECK(!baby::Creation(g,4112,3,op));op[i]^=1;}}
 CHECK(!baby::Creation(0,4112,3,op));CHECK(!baby::Creation(0x76f256c5u,4112,3,nullptr));
 for(unsigned i=0;i<65536;i++)CHECK(baby::BirthTree(i)==(i==4112||i==4123||i==4111));
 for(int t=0;t<2880;t++)for(int d=-1;d<63;d++){CHECK(baby::Window(t,t+d)==(d>=0&&d<=60));CHECK(baby::AgeWindow(t,t+d)==(d>=0&&d<=60&&(t+360)/1440==(t+d+360)/1440));}
 unsigned char occupied[4096]={};for(int i=1;i<=32767;i++){CHECK(baby::NewRecord(occupied,i,123,1));occupied[i>>3]|=1u<<(i&7);CHECK(!baby::NewRecord(occupied,i,123,1));}
 CHECK(!baby::NewRecord(occupied,0,1,1));CHECK(!baby::NewRecord(occupied,32768,1,1));CHECK(!baby::NewRecord(nullptr,1,1,1));CHECK(!baby::NewRecord(occupied,1,0,1));CHECK(!baby::NewRecord(occupied,1,1,0));
 for(int a=0;a<80;a++)for(int r=0;r<80;r++)for(int b=0;b<80;b++)for(int f=0;f<8;f++)CHECK(baby::Ready(a,r,b,f&1,f&2,f&4)==(a==9&&r==9&&b==9&&f==6));
 // Regression from real native birth: live=9, record=0, base=9.
 for(int initial=-1;initial<=10;++initial)for(int live=-1;live<=18;++live)
 for(int record=-1;record<=18;++record)for(int base=-1;base<=18;++base)
 for(int f=0;f<64;++f)CHECK(baby::InitializeRecord(initial,live,record,base,f&1,f&2,f&4,f&8,f&16,f&32)==(initial==0&&live==9&&record==0&&base==9&&f==60));
 std::printf("PASS %u baby guard assertions\n",checks);
}
