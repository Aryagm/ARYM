#include <stdio.h>
#include <stdlib.h>
#include "Ppmd8.h"
static Byte rd(const IByteIn *p){int c=getchar();return c==EOF?0:c;}
static void wr(const IByteOut *p,Byte c){putchar(c);}
int main(int argc,char**argv){
  IAlloc a={malloc,free}; CPpmd8 p={0}; IByteIn in={rd}; IByteOut out={wr};
  Ppmd8_Construct(&p);
  if(!Ppmd8_Alloc(&p,128<<20,&a))return 1;
  Ppmd8_Init(&p,6,PPMD8_RESTORE_METHOD_RESTART);
  int c;
  if(*argv[1]=='c'){
    p.Stream.Out=&out; Ppmd8_RangeEnc_Init(&p);
    while((c=getchar())!=EOF)Ppmd8_EncodeSymbol(&p,c);
    Ppmd8_EncodeSymbol(&p,-1);Ppmd8_RangeEnc_FlushData(&p);
  }else{
    p.Stream.In=&in;if(!Ppmd8_RangeDec_Init(&p))return 1;
    while((c=Ppmd8_DecodeSymbol(&p))>=0)putchar(c);
    if(c!=-1)return 1;
  }
  Ppmd8_Free(&p,&a); return ferror(stdin)||fflush(stdout);
}
