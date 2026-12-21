#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include "fl2/fast-lzma2.h"
#include "ham/include/lzham.h"
int main(int argc,char**argv){
 bool c=argv[1][0]=='c',fl=argv[1][1]=='f';
 FILE*f=fopen(argv[2],"rb"); if(!f)return 1;
 fseek(f,0,2);size_t n=ftell(f);rewind(f);
 auto a=new unsigned char[n];if(fread(a,1,n,f)!=n)return 2;fclose(f);
 unsigned len=n;if(!c){if(n<4)return 3;memcpy(&len,a,4);a+=4;n-=4;}
 size_t m=c?std::max(FL2_compressBound(n),n*2+65536):len;
 auto b=new unsigned char[m];int level=atoi(argv[1]+2);
 unsigned dict=15;while(dict<24 && (1u<<dict)<len)++dict;
 if(fl){
 m=c?FL2_compressMt(b,m,a,n,level,4):FL2_decompressMt(b,m,a,n,4);
 if(FL2_isError(m))return 4;
 }else if(c){
 lzham_compress_params p{};p.m_struct_size=sizeof p;p.m_dict_size_log2=dict;p.m_level=(lzham_compress_level)level;p.m_max_helper_threads=3;
 if(lzham_compress_memory(&p,b,&m,a,n,nullptr)!=LZHAM_COMP_STATUS_SUCCESS)return 5;
 }else{
 lzham_decompress_params p{};p.m_struct_size=sizeof p;p.m_dict_size_log2=dict;
 if(lzham_decompress_memory(&p,b,&m,a,n,nullptr)!=LZHAM_DECOMP_STATUS_SUCCESS)return 6;}
 f=fopen(argv[3],"wb");if(!f)return 7;if(c)fwrite(&len,1,4,f);return fwrite(b,1,m,f)!=m||fclose(f);}
