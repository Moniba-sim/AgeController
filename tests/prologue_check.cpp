// Build with SimsModLoader's x86len.cpp and its include directory.
#include "x86len.h"
#include <cstdio>
#include <initializer_list>
#include <cassert>
int main(int argc,char** argv){assert(argc==2);FILE* f=std::fopen(argv[1],"rb");assert(f);for(unsigned va:{0x5876acu,0x42db93u,0x46d461u,0x46dd08u,0x4749b7u,0x45cd1fu,0x4fc7b2u,0x588907u,0x45a399u,0x425316u,0x425ab3u,0x46daf2u,0x5e6125u,0x5098c2u,0x409377u,0x44ae48u}){unsigned char b[32];assert(!std::fseek(f,va-0x400000,SEEK_SET));assert(std::fread(b,1,sizeof(b),f)==sizeof(b));int n=0;while(n<5){X86Insn x{};int m=X86_Decode(b+n,x);assert(m>0&&!x.isRet&&!x.isLoop);n+=m;}std::printf("PASS VA=%08x stolen=%d\n",va,n);}std::fclose(f);}
