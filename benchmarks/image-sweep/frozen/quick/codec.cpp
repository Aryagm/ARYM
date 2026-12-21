// images/next/fused: the images/next/predict bitstream with the images/next/fast pipeline.
// See NOTES.md for the choices. Output is byte-identical to predict.
#include "common.h"
#include <future>
#include <sstream>
#include <arm_neon.h>
using namespace std;

static constexpr U SCALE=14,TOTAL=1<<SCALE,BASE=1<<23,CTX=24;

struct Bias {
 int sum=0,count=1;
 void learn(int e){ sum+=e; if(++count==64){sum/=2;count=32;} }
};

// Encoder: collect symbols, normalize exactly like predict/ans.h, then rANS backwards.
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

// Decoder: per slot one word freq<<14|(slot-start) plus a byte symbol table.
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

// Exact weight table: predict computes (1<<28)/(E*E) with E = 1 + pe_W + po_N + po_NW
// + po_NE + pe_W/2. Candidate b+((a-d+r-b)>>1) lies in [-128,382], so each |error|
// is <= 383 and E <= 1+4*383+191 = 1724 (fits u16 lanes; table is 2048 entries).
static constexpr int EMAX=2047;
static U WT[EMAX+1];
static void initWeights(){ WT[0]=0; for(int E=1;E<=EMAX;E++)WT[E]=U((L(1)<<28)/(L(E)*E)); }

// Six sub-predictor errors per pixel, padded to 8 uint16 lanes (one NEON q-register).
constexpr int NP=6,PS=8;

template<bool dec>
void plane(Byte *px,int w,int h,Bytes &stream,const Byte *src,size_t srcn){
 unique_ptr<Enc> enc; unique_ptr<Dec> de;
 if constexpr(dec)de=make_unique<Dec>(src,srcn); else enc=make_unique<Enc>(stream,w*h);
 vector<Bias> biases(CTX*64);
 int stride=w+4;
 vector<int> row(3*stride),errors(2*stride);
 vector<uint16_t> perr(2*size_t(stride)*PS);
 for(int y=0;y<h;y++){
   auto cur=&row[(y%3)*stride+2],prev=&row[((y+2)%3)*stride+2],up=&row[((y+1)%3)*stride+2];
   auto err=&errors[(y%2)*stride+2],old=&errors[((y+1)%2)*stride+2];
   uint16_t *pr=&perr[((y%2)*size_t(stride)+2)*PS],*orow=&perr[(((y+1)%2)*size_t(stride)+2)*PS];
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
     int cand[PS]={pred,med,b+((a-d+r-b)>>1),(a+r+1)>>1,a,b,0,0};
     // E for all predictors at once: W + N + NW + NE + W/2 (NEON, 8 x u16, no overflow).
     uint16x8_t W=vld1q_u16(pr+(x-1)*PS),N=vld1q_u16(orow+x*PS);
     uint16x8_t NW=vld1q_u16(orow+(x-1)*PS),NE=vld1q_u16(orow+(x+1)*PS);
     uint16x8_t E=vaddq_u16(vaddq_u16(vaddq_u16(W,N),vaddq_u16(NW,NE)),vaddq_u16(vshrq_n_u16(W,1),vdupq_n_u16(1)));
     uint16_t e16[PS]; vst1q_u16(e16,E);
     U wsum=0; L acc=0;   // sum of 6 weights <= 6*2^28 < 2^32
     for(int i=0;i<NP;i++){ U wt=WT[e16[i]]; wsum+=wt; acc+=L(wt)*U(cand[i]*16+4096); }
     pred=clamp(int(((acc+wsum/2)/wsum-4096+8)>>4),0,255);
     int texture=(a>pred)+2*(b>pred)+4*(d>pred)+8*(r>pred)+16*(cur[x-2]>pred)+32*(up[x]>pred);
     Bias &bias=biases[64*ctx+texture];
     pred=clamp(pred+bias.sum/bias.count,0,255);
     int e;
     if constexpr(dec){ int s=de->next(ctx); e=(s>>1)^-(s&1); }
     else { e=int8_t(line[x]-pred); enc->add(ctx,2*abs(e)-(e<0)); }
     Byte v=Byte(pred+e);
     cur[x]=v; err[x]=e; bias.learn(e);
     // New sub-predictor errors |v - cand| (NEON); lanes 6,7 hold |v| but are never read.
     int32x4_t vv=vdupq_n_s32(v);
     int32x4_t c0=vld1q_s32(cand),c1=vld1q_s32(cand+4);
     uint16x8_t ne=vcombine_u16(vmovn_u32(vreinterpretq_u32_s32(vabdq_s32(vv,c0))),vmovn_u32(vreinterpretq_u32_s32(vabdq_s32(vv,c1))));
     vst1q_u16(pr+x*PS,ne);
     if constexpr(dec)line[x]=v;
   }
   cur[-1]=cur[0];cur[w]=cur[w-1];
 }
 if constexpr(!dec)enc->finish();
 else if(de->p!=de->end||de->state!=BASE)throw runtime_error("invalid stream");
}

// Branch-free, auto-vectorized (NEON) colour transform + deinterleave, same as fast.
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


#include "libbsc.h"
#include <unordered_map>
template<bool dec> static void planes3(Byte *px,int w,int h,array<Bytes,3> &s){
 initWeights();
 size_t n=size_t(w)*h;
 Bytes planes(3*n);
 Byte *p=planes.data();
 if(!dec)forward(px,p,p+n,p+2*n,n);
 auto work=[&](int c){
   if constexpr(dec)plane<true>(p+n*c,w,h,s[c],s[c].data(),s[c].size());
   else plane<false>(p+n*c,w,h,s[c],nullptr,0);
 };
 auto t0=async(launch::async,work,0),t1=async(launch::async,work,1);
 work(2);t0.get();t1.get();
 if(dec)inverse(p,p+n,p+2*n,px,n);
}
static Bytes bscPack(const Bytes &in){
 Bytes out(in.size()+LIBBSC_HEADER_SIZE);
 int n=bsc_compress(in.data(),out.data(),int(in.size()),LIBBSC_DEFAULT_LZPHASHSIZE,
   LIBBSC_DEFAULT_LZPMINLEN,LIBBSC_BLOCKSORTER_BWT,LIBBSC_CODER_QLFC_ADAPTIVE,LIBBSC_FEATURE_FASTMODE);
 if(n==LIBBSC_NOT_COMPRESSIBLE)n=bsc_store(in.data(),out.data(),int(in.size()),LIBBSC_FEATURE_FASTMODE);
 if(n<0)throw runtime_error("bsc compress failed");
 out.resize(n);return out;
}
static Bytes bscUnpack(const Byte *in,size_t size,size_t expect){
 int block=0,data=0;
 if(size<LIBBSC_HEADER_SIZE||bsc_block_info(in,LIBBSC_HEADER_SIZE,&block,&data,LIBBSC_FEATURE_FASTMODE)!=LIBBSC_NO_ERROR
    ||size_t(block)!=size||size_t(data)!=expect)throw runtime_error("invalid bsc block");
 Bytes out(expect);
 if(bsc_decompress(in,int(size),out.data(),int(expect),LIBBSC_FEATURE_FASTMODE)!=LIBBSC_NO_ERROR)
   throw runtime_error("bsc decompress failed");
 return out;
}

// Generic statistics, one pass over the pixels.
struct Stats { size_t colours; double repeat; };
static inline U rgb(const Byte *p){return (U(p[0])<<16)|(U(p[1])<<8)|p[2];}
static Stats measure(const Byte *p,size_t w,size_t h){
 // Only a 257th distinct colour matters. Stop touching the table after that.
 array<U,1024> seen{};
 size_t colours=0,same=0,n=w*h;
 for(size_t i=0;i<n && colours<=256;i++){
   U key=1+rgb(p+3*i),slot=(key*2654435761u)>>22;
   while(seen[slot] && seen[slot]!=key)slot=(slot+1)&1023;
   if(!seen[slot]){seen[slot]=key;colours++;}
 }
 if(colours>256){
   // Flatten the interior rows, excluding the wraparound left neighbour at column 0.
   for(size_t x=1;x<w;x++)same+=rgb(p+3*x)==rgb(p+3*(x-1));
   for(size_t i=w;i<n;i+=w){
     same+=rgb(p+3*i)==rgb(p+3*(i-w));
     for(size_t j=i+1;j<i+w;j++){
       U c=rgb(p+3*j);
       same+=(c==rgb(p+3*(j-1))) | (c==rgb(p+3*(j-w)));
     }
   }
 }
 return {colours,double(same)/double(n)};
}
// Thresholds are fixed by reasoning, not fitted to any image set:
// - <=256 colours: a palette index stream is at most 1/3 of the raw bytes and
//   BWT models exact repeats; a predictor cannot beat that on flat/text art.
// - >=50% of pixels exactly equal to the left or upper neighbour: long exact
//   runs/copies, which BWT+LZP captures and per-pixel residual coding doesn't.
// - otherwise: photographic, use the adaptive predictor.
constexpr double REPEAT_THRESHOLD=0.5;
static int choose(const Stats &s){
 if(s.colours<=256)return 2;
 if(s.repeat>=REPEAT_THRESHOLD)return 3;
 return 0;
}

static Bytes paletteEncode(const Byte *p,size_t n){
 vector<U> cols;
 { vector<uint64_t> seen(1<<18);
   for(size_t i=0;i<n;i++){U c=rgb(p+3*i);uint64_t &wd=seen[c>>6],bit=uint64_t(1)<<(c&63);
     if(!(wd&bit)){wd|=bit;cols.push_back(c);}} }
 // Order by (G,R,B), a rough luminance order.
 auto key=[](U c){return ((c>>8)&255)<<16|((c>>16)&255)<<8|(c&255);};
 sort(cols.begin(),cols.end(),[&](U a,U b){return key(a)<key(b);});
 unordered_map<U,Byte> id;
 Bytes out{Byte(cols.size()-1)};
 for(size_t k=0;k<cols.size();k++){id[cols[k]]=Byte(k);out.push_back(cols[k]>>16);out.push_back(cols[k]>>8);out.push_back(cols[k]);}
 Bytes idx(n);
 for(size_t i=0;i<n;i++)idx[i]=id[rgb(p+3*i)];
 Bytes packed=bscPack(idx);
 out.insert(out.end(),packed.begin(),packed.end());
 return out;
}

int main(int argc,char **argv)try{
 if(argc!=4||(string(argv[1])!="c"&&string(argv[1])!="d"))throw runtime_error("codec c|d input output");
 bool dec=*argv[1]=='d';
 if(bsc_init(LIBBSC_FEATURE_FASTMODE)!=LIBBSC_NO_ERROR)throw runtime_error("bsc init failed");
 ifstream f(argv[2],ios::binary|ios::ate);
 if(!f||f.tellg()<12||f.tellg()>256*1024*1024)throw runtime_error("invalid file size");
 Bytes in(f.tellg()),out; f.seekg(0);f.read((char*)in.data(),in.size());
 if(!f)throw runtime_error("read failed");
 constexpr U magic=0x25424752;
 U w=0,h=0;
 if(dec){
   if(in.size()<17||get(in,0)!=magic)throw runtime_error("invalid archive");
   w=get(in,4);h=get(in,8);
 }else{
   istringstream head(string(in.begin(),in.begin()+min(size_t(64),in.size())));
   string tag;int depth;
   if(!(head>>tag>>w>>h>>depth)||tag!="P6"||depth!=255)throw runtime_error("expected RGB8 PPM");
 }
 if(w==0||h==0||w>65536||h>65536||L(w)*h>40000000)throw runtime_error("image dimensions out of range");
 string hdr="P6\n"+to_string(w)+" "+to_string(h)+"\n255\n";
 size_t n=size_t(w)*h;
 if(!dec){
   if(in.size()!=hdr.size()+3*n||!equal(hdr.begin(),hdr.end(),in.begin()))throw runtime_error("noncanonical PPM");
   U crc=check(in);
   Byte *px=in.data()+hdr.size();
   Stats st=measure(px,w,h);
   int mode=choose(st);
   if(const char *e=getenv("AUTO_FORCE")){
     string s=e;
     if(s=="predict")mode=0;else if(s=="palette")mode=st.colours<=256?2:0;else if(s=="raw")mode=3;
     else throw runtime_error("AUTO_FORCE must be predict, palette or raw");
   }
   if(getenv("AUTO_VERBOSE"))fprintf(stderr,"colours=%zu%s repeat=%.3f mode=%d\n",
     st.colours,st.colours>256?"+":"",st.repeat,mode);
   put(out,magic);put(out,w);put(out,h);put(out,crc);out.push_back(Byte(mode));
   if(mode==0){
     
     
     array<Bytes,3> s; planes3<false>(px,w,h,s);
     size_t total=12+s[0].size()+s[1].size()+s[2].size();
     if(total>3*n+LIBBSC_HEADER_SIZE){
       // Incompressible (noise): a stored libbsc block costs a copy, not a second encode.
       Bytes b(3*n+LIBBSC_HEADER_SIZE);
       if(bsc_store(px,b.data(),int(3*n),LIBBSC_FEATURE_FASTMODE)<0)throw runtime_error("bsc store failed");
       out[16]=3; out.insert(out.end(),b.begin(),b.end());
       if(getenv("AUTO_VERBOSE"))fprintf(stderr,"predict expanded; stored as mode 3\n");
     }else{
       for(auto &b:s)put(out,b.size());
       for(auto &b:s)out.insert(out.end(),b.begin(),b.end());
     }
   }else{
     Bytes b=mode==2?paletteEncode(px,n):bscPack(Bytes(px,px+3*n));
     if(b.size()>3*n+LIBBSC_HEADER_SIZE){ // tiny images: table overhead exceeds the pixels
       b.assign(3*n+LIBBSC_HEADER_SIZE,0);
       if(bsc_store(px,b.data(),int(3*n),LIBBSC_FEATURE_FASTMODE)<0)throw runtime_error("bsc store failed");
       out[16]=3;
     }
     out.insert(out.end(),b.begin(),b.end());
   }
 }else{
   int mode=in[16]; size_t pos=17;
   Bytes pixels(3*n);
   if(mode==0){
     if(in.size()<pos+12)throw runtime_error("truncated");
     array<Bytes,3> s; size_t p=pos+12;
     for(int c=0;c<3;c++){
       size_t k=get(in,pos+4*c);
       if(k>in.size()-p)throw runtime_error("truncated plane");
       s[c].assign(in.begin()+p,in.begin()+p+k);p+=k;
     }
     if(p!=in.size())throw runtime_error("trailing data");
     planes3<true>(pixels.data(),w,h,s);
     
   }else if(mode==2){
     if(in.size()<pos+1)throw runtime_error("truncated");
     size_t k=size_t(in[pos])+1,base=pos+1;
     if(in.size()<base+3*k)throw runtime_error("truncated palette");
     Bytes idx=bscUnpack(in.data()+base+3*k,in.size()-base-3*k,n);
     for(size_t i=0;i<n;i++){
       if(idx[i]>=k)throw runtime_error("bad palette index");
       memcpy(&pixels[3*i],&in[base+3*idx[i]],3);
     }
   }else if(mode==3){
     pixels=bscUnpack(in.data()+pos,in.size()-pos,3*n);
   }else throw runtime_error("unknown mode");
   out.assign(hdr.begin(),hdr.end());
   out.insert(out.end(),pixels.begin(),pixels.end());
   if(check(out)!=get(in,12))throw runtime_error("checksum mismatch");
 }
 ofstream dest(argv[3],ios::binary);
 dest.write((char*)out.data(),out.size());
 dest.close();
 if(!dest)throw runtime_error("write failed");
 return 0;
}catch(const exception &e){fprintf(stderr,"%s\n",e.what());return 1;}
