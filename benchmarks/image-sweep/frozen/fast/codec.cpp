// Fast variant of images/quad: identical ARYM rANS bitstream, faster pipeline.
// See README.md for the choices.
#include "common.h"
#include <future>
#include <sstream>
using namespace std;

static constexpr U SCALE=14,TOTAL=1<<SCALE,BASE=1<<23,CTX=24;

struct Bias {
 int sum=0,count=1;
 void learn(int e){ sum+=e; if(++count==64){sum/=2;count=32;} }
};

// Encoder: collect symbols, normalize exactly like quad, then rANS backwards.
struct Enc {
 U freq[CTX][256]{},start[CTX][256]{};
 vector<uint16_t> tokens;
 Bytes &buf;
 Enc(Bytes &b,int n):buf(b){tokens.reserve(n);buf.reserve(n);}
 void add(int c,int s){tokens.push_back(c*256+s);freq[c][s]++;}
 void finish(){
  for(U c=0;c<CTX;c++){
   U *f=freq[c],sum=0,n=0;
   for(int i=0;i<256;i++){sum+=f[i];n+=f[i]!=0;}
   if(!n){f[0]=sum=n=1;}
   U st=0,bi=0,bf=0;
   for(int i=0;i<256;i++)if(f[i]){
    U q=1+U(L(f[i])*(TOTAL-n)/sum); f[i]=q; st+=q;
    if(q>bf){bf=q;bi=i;}   // first maximum, as max_element
   }
   f[bi]+=TOTAL-st;
   st=0;
   for(int i=0;i<256;i++)if(U q=f[i]){
    start[c][i]=st;st+=q;buf.push_back(i);
    if(q<128)buf.push_back(q);
    else{buf.push_back(128+(q&127));buf.push_back(q>>7);}
   }
  }
  size_t offset=buf.size(); put(buf,0);
  U state=BASE;
  // Precompute per-symbol renorm bounds to avoid recomputing in the loop.
  for(auto it=tokens.rbegin();it!=tokens.rend();++it){
   U c=*it>>8,s=*it&255,f=freq[c][s];
   U lim=((BASE>>SCALE)<<8)*f;
   while(state>=lim){buf.push_back(Byte(state));state>>=8;}
   U q=state/f;
   state=(q<<SCALE)+(state-q*f)+start[c][s];
  }
  for(int i=0;i<4;i++)buf[offset+i]=state>>(i*8);
  reverse(buf.begin()+offset+4,buf.end());
 }
};

// Decoder: one packed slot table per context: sym | (slot-start)<<8 | freq<<22? no:
// freq needs 15 bits and slot-start 14 bits, so pack freq<<14|(slot-start) in a
// 32-bit word next to a byte symbol table; one cache line pair per lookup.
struct Dec {
 vector<U> slot; vector<Byte> sym;
 const Byte *p,*end;
 U state;
 Dec(const Byte *b,size_t n):p(b),end(b+n){
  slot.resize(CTX*TOTAL); sym.resize(CTX*TOTAL);
  auto rd=[&]()->U{ if(p>=end)throw runtime_error("truncated stream"); return *p++; };
  for(U c=0;c<CTX;c++){
   U sum=0; bool seen[256]{};
   while(sum<TOTAL){
    U i=rd(),f=rd(); if(f>=128)f=(f-128)+(rd()<<7);
    if(!f||sum+f>TOTAL||seen[i])throw runtime_error("bad frequency");
    seen[i]=true;
    U *s=slot.data()+c*TOTAL+sum;
    for(U k=0;k<f;k++)s[k]=(f<<14)|k;
    memset(sym.data()+c*TOTAL+sum,i,f);
    sum+=f;
   }
  }
  if(end-p<4)throw runtime_error("truncated stream");
  state=p[0]|p[1]<<8|p[2]<<16|U(p[3])<<24; p+=4;
 }
 inline int next(int c){
  U idx=c*TOTAL+(state&(TOTAL-1)),e=slot[idx];
  state=(e>>14)*(state>>SCALE)+(e&(TOTAL-1));
  while(state<BASE){ if(p>=end)throw runtime_error("truncated stream"); state=state<<8|*p++; }
  return sym[idx];
 }
};

// Predict one contiguous plane (row-major bytes). Same model as quad.
template<bool dec>
void plane(Byte *px,int w,int h,Bytes &stream,const Byte *src,size_t srcn){
 unique_ptr<Enc> enc; unique_ptr<Dec> de;
 if constexpr(dec)de=make_unique<Dec>(src,srcn); else enc=make_unique<Enc>(stream,w*h);
 vector<Bias> biases(CTX*64);
 int stride=w+4;
 vector<int> row(3*stride),errors(2*stride);
 for(int y=0;y<h;y++){
   auto cur=&row[(y%3)*stride+2],prev=&row[((y+2)%3)*stride+2],up=&row[((y+1)%3)*stride+2];
   auto err=&errors[(y%2)*stride+2],old=&errors[((y+1)%2)*stride+2];
   Byte *line=px+size_t(y)*w;
   cur[-2]=cur[-1]=prev[0];
   for(int x=0;x<w;x++){
     int a=cur[x-1],b=prev[x],d=prev[x-1],r=prev[x+1];
     int dx=abs(a-cur[x-2])+abs(d-b)+abs(b-r);
     int dy=abs(d-a)+abs(b-up[x])+abs(r-up[x+1]);
     int activity=dx+dy+4*abs(err[x-1])+3*abs(old[x])+abs(old[x+1])+abs(old[x-1]);
     int level=31-__builtin_clz(unsigned(activity+1));
     int ctx=min(23,level*2+(((activity+1)*2>>level)&1));
     int delta=clamp(dy-dx,-32,32);
     int pred=(32*(a+b)+delta*(a-b)+16*(r-d)+32)>>6;
     int med=clamp(a+b-d,min(a,b),max(a,b));
     pred=(pred+med+1)>>1;
     int texture=(a>pred)+2*(b>pred)+4*(d>pred)+8*(r>pred)+16*(cur[x-2]>pred)+32*(up[x]>pred);
     Bias &bias=biases[64*ctx+texture];
     pred=clamp(pred+bias.sum/bias.count,0,255);
     int e;
     if constexpr(dec){ int s=de->next(ctx); e=(s>>1)^-(s&1); }
     else { e=int8_t(line[x]-pred); enc->add(ctx,2*abs(e)-(e<0)); }
     Byte v=Byte(pred+e);
     cur[x]=v; err[x]=e; bias.learn(e);
     if constexpr(dec)line[x]=v;
   }
   cur[-1]=cur[0];cur[w]=cur[w-1];
 }
 if constexpr(!dec)enc->finish();
 else if(de->p!=de->end||de->state!=BASE)throw runtime_error("invalid stream");
}

// Branch-free, auto-vectorized (NEON) colour transform + deinterleave.
static void forward(const Byte *__restrict rgb,Byte *__restrict P0,Byte *__restrict P1,Byte *__restrict P2,size_t n){
 for(size_t i=0;i<n;i++){
  Byte r=rgb[3*i],g=rgb[3*i+1],b=rgb[3*i+2];
  Byte u=r-g+128,v=b-g+128;
  P0[i]=u;P1[i]=g;P2[i]=Byte(v-((int(u)-128)>>1));
 }
}
static void inverse(const Byte *__restrict P0,const Byte *__restrict P1,const Byte *__restrict P2,Byte *__restrict rgb,size_t n){
 for(size_t i=0;i<n;i++){
  Byte u=P0[i],g=P1[i],v=Byte(P2[i]+((int(u)-128)>>1));
  rgb[3*i]=u+g-128;rgb[3*i+1]=g;rgb[3*i+2]=v+g-128;
 }
}

int main(int argc,char **argv)try{
 if(argc!=4||(string(argv[1])!="c"&&string(argv[1])!="d")) throw runtime_error("codec c|d input output");
 bool dec=*argv[1]=='d';
 ifstream f(argv[2],ios::binary|ios::ate);
 if(!f||f.tellg()<12||f.tellg()>256*1024*1024)throw runtime_error("invalid file size");
 Bytes in(f.tellg()); f.seekg(0);f.read((char*)in.data(),in.size());
 if(!f)throw runtime_error("read failed");
 U w=0,h=0; size_t off[3]{},len[3]{};
 if(dec){
   if(in.size()<28||get(in,0)!=0x05424752)throw runtime_error("invalid RGB archive");
   w=get(in,4);h=get(in,8);
   size_t pos=28;
   for(int c=0;c<3;c++){
     size_t n=get(in,16+4*c);
     if(n>in.size()-pos)throw runtime_error("truncated plane");
     off[c]=pos;len[c]=n;pos+=n;
   }
   if(pos!=in.size())throw runtime_error("trailing data");
 }else{
   istringstream head(string(in.begin(),in.begin()+min(size_t(64),in.size())));
   string tag;int depth;
   if(!(head>>tag>>w>>h>>depth)||tag!="P6"||depth!=255)throw runtime_error("expected RGB8 PPM");
 }
 if(w==0||h==0||w>65536||h>65536||L(w)*h>40000000)throw runtime_error("image dimensions out of range");
 string hdr="P6\n"+to_string(w)+" "+to_string(h)+"\n255\n";
 size_t n=size_t(w)*h;
 Bytes planes(3*n);
 Byte *P[3]={planes.data(),planes.data()+n,planes.data()+2*n};
 array<Bytes,3> streams;
 U crc=0;
 if(!dec){
   if(in.size()!=hdr.size()+3*n||!equal(hdr.begin(),hdr.end(),in.begin()))throw runtime_error("noncanonical PPM");
   crc=check(in);
   forward(in.data()+hdr.size(),P[0],P[1],P[2],n);
 }
 // Three workers: one per plane (decoder table build also runs per worker).
 auto work=[&](int c){
   if(dec)plane<true>(P[c],w,h,streams[c],in.data()+off[c],len[c]);
   else plane<false>(P[c],w,h,streams[c],nullptr,0);
 };
 auto a=async(launch::async,work,0),b=async(launch::async,work,1);
 work(2);a.get();b.get();
 Bytes out;
 if(dec){
   out.resize(hdr.size()+3*n);
   copy(hdr.begin(),hdr.end(),out.begin());
   inverse(P[0],P[1],P[2],out.data()+hdr.size(),n);
   if(check(out)!=get(in,12))throw runtime_error("checksum mismatch");
 }else{
   put(out,0x05424752);put(out,w);put(out,h);put(out,crc);
   for(auto &s:streams)put(out,s.size());
 }
 ofstream dest(argv[3],ios::binary);
 dest.write((char*)out.data(),out.size());
 if(!dec)for(auto &s:streams)dest.write((char*)s.data(),s.size());
 dest.close();
 if(!dest)throw runtime_error("write failed");
 return 0;
}catch(const exception &e){fprintf(stderr,"%s\n",e.what());return 1;}
