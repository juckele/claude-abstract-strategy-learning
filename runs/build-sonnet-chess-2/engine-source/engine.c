#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef uint64_t u64;
typedef struct { signed char b[64]; int side, castle, ep, half; u64 hash; } Pos;
#define INF 32500
#define MATE 32000
static u64 Z[13][64], Zside, Zcast[16], Zep[65];
static int cmask[64];
static int knT[64][9], kiT[64][9];
static const int vals[7]={0,100,320,330,500,900,0};
static const int pst[6][64]={
{0,0,0,0,0,0,0,0,50,50,50,50,50,50,50,50,10,10,20,30,30,20,10,10,5,5,10,25,25,10,5,5,0,0,0,20,20,0,0,0,5,-5,-10,0,0,-10,-5,5,5,10,10,-20,-20,10,10,5,0,0,0,0,0,0,0,0},
{-50,-40,-30,-30,-30,-30,-40,-50,-40,-20,0,0,0,0,-20,-40,-30,0,10,15,15,10,0,-30,-30,5,15,20,20,15,5,-30,-30,0,15,20,20,15,0,-30,-30,5,10,15,15,10,5,-30,-40,-20,0,5,5,0,-20,-40,-50,-40,-30,-30,-30,-30,-40,-50},
{-20,-10,-10,-10,-10,-10,-10,-20,-10,0,0,0,0,0,0,-10,-10,0,5,10,10,5,0,-10,-10,5,5,10,10,5,5,-10,-10,0,10,10,10,10,0,-10,-10,10,10,10,10,10,10,-10,-10,5,0,0,0,0,5,-10,-20,-10,-10,-10,-10,-10,-10,-20},
{0,0,0,0,0,0,0,0,5,10,10,10,10,10,10,5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,0,0,0,5,5,0,0,0},
{-20,-10,-10,-5,-5,-10,-10,-20,-10,0,0,0,0,0,0,-10,-10,0,5,5,5,5,0,-10,-5,0,5,5,5,5,0,-5,0,0,5,5,5,5,0,-5,-10,5,5,5,5,5,0,-10,-10,0,5,0,0,0,0,-10,-20,-10,-10,-5,-5,-10,-10,-20},
{-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-20,-30,-30,-40,-40,-30,-30,-20,-10,-20,-20,-20,-20,-20,-20,-10,20,20,0,0,0,0,20,20,20,30,10,0,0,10,30,20}};
static const int kend[64]={-50,-40,-30,-20,-20,-30,-40,-50,-30,-20,-10,0,0,-10,-20,-30,-30,-10,20,30,30,20,-10,-30,-30,-10,30,40,40,30,-10,-30,-30,-10,30,40,40,30,-10,-30,-30,-10,20,30,30,20,-10,-30,-30,-30,0,0,0,0,-30,-30,-50,-30,-30,-30,-30,-30,-30,-50};
static u64 rs=88172645463325252ULL;
static u64 rnd(void){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return rs;}
static inline int ptype(int pc){return (pc-1)%6+1;}
static void init(void){
  for(int i=0;i<13;i++)for(int j=0;j<64;j++)Z[i][j]=rnd();
  Zside=rnd();for(int i=0;i<16;i++)Zcast[i]=rnd();for(int i=0;i<65;i++)Zep[i]=rnd();
  for(int i=0;i<64;i++)cmask[i]=15;
  cmask[4]&=~3;cmask[0]&=~2;cmask[7]&=~1;cmask[60]&=~12;cmask[56]&=~8;cmask[63]&=~4;
  static const int kd[8][2]={{1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1}};
  static const int kg[8][2]={{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1}};
  for(int s=0;s<64;s++){int n=0,m=0,r=s/8,f=s%8;
    for(int i=0;i<8;i++){int rr=r+kd[i][0],ff=f+kd[i][1];if(rr>=0&&rr<8&&ff>=0&&ff<8)knT[s][n++]=rr*8+ff;}knT[s][n]=-1;
    for(int i=0;i<8;i++){int rr=r+kg[i][0],ff=f+kg[i][1];if(rr>=0&&rr<8&&ff>=0&&ff<8)kiT[s][m++]=rr*8+ff;}kiT[s][m]=-1;}
}
static const int bd[4][2]={{1,1},{1,-1},{-1,1},{-1,-1}}, rd[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
static int attacked(const Pos*p,int sq,int by){ // by: 0 white,1 black
  int r=sq/8,f=sq%8,off=by*6;
  int pr=by==0?r-1:r+1;
  if(pr>=0&&pr<8){ if(f>0&&p->b[pr*8+f-1]==1+off)return 1; if(f<7&&p->b[pr*8+f+1]==1+off)return 1;}
  for(int*t=(int*)knT[sq];*t>=0;t++)if(p->b[*t]==2+off)return 1;
  for(int*t=(int*)kiT[sq];*t>=0;t++)if(p->b[*t]==6+off)return 1;
  for(int d=0;d<4;d++){int rr=r+bd[d][0],ff=f+bd[d][1];
    while(rr>=0&&rr<8&&ff>=0&&ff<8){int c=p->b[rr*8+ff];if(c){if(c==3+off||c==5+off)return 1;break;}rr+=bd[d][0];ff+=bd[d][1];}}
  for(int d=0;d<4;d++){int rr=r+rd[d][0],ff=f+rd[d][1];
    while(rr>=0&&rr<8&&ff>=0&&ff<8){int c=p->b[rr*8+ff];if(c){if(c==4+off||c==5+off)return 1;break;}rr+=rd[d][0];ff+=rd[d][1];}}
  return 0;
}
static int ksq(const Pos*p,int c){for(int i=0;i<64;i++)if(p->b[i]==6+6*c)return i;return -1;}
static inline int incheck(const Pos*p){int k=ksq(p,p->side);return k>=0&&attacked(p,k,!p->side);}
static void make(const Pos*p,Pos*n,int m){
  *n=*p;int from=m&63,to=(m>>6)&63,pr=(m>>12)&7;int pc=p->b[from],cap=p->b[to],t=ptype(pc),s=p->side;
  u64 h=p->hash;
  h^=Z[pc][from];
  if(cap)h^=Z[cap][to];
  n->b[from]=0;
  if(t==1&&to==p->ep&&!cap){int cs=s==0?to-8:to+8;h^=Z[n->b[cs]][cs];n->b[cs]=0;}
  int np=pc;if(pr)np=pr+6*s;
  n->b[to]=np;h^=Z[np][to];
  if(t==6&&(to-from==2||from-to==2)){int rf,rt;if(to>from){rf=from+3;rt=from+1;}else{rf=from-4;rt=from-1;}
    int rk=n->b[rf];n->b[rf]=0;n->b[rt]=rk;h^=Z[rk][rf]^Z[rk][rt];}
  h^=Zcast[p->castle];n->castle=p->castle&cmask[from]&cmask[to];h^=Zcast[n->castle];
  h^=Zep[p->ep<0?64:p->ep];
  n->ep=-1;if(t==1&&(to-from==16||from-to==16))n->ep=(from+to)/2;
  h^=Zep[n->ep<0?64:n->ep];
  n->half=(t==1||cap)?0:p->half+1;
  n->side=!s;h^=Zside;n->hash=h;
}
static u64 fullhash(const Pos*p){u64 h=0;for(int i=0;i<64;i++)if(p->b[i])h^=Z[(int)p->b[i]][i];
  if(p->side)h^=Zside;h^=Zcast[p->castle];h^=Zep[p->ep<0?64:p->ep];return h;}
static int parse(const char*s,Pos*p){
  memset(p,0,sizeof*p);int r=7,f=0;
  for(;*s&&*s!=' ';s++){char c=*s;if(c=='/'){r--;f=0;}else if(c>='1'&&c<='8')f+=c-'0';else{
    const char*pcs="PNBRQKpnbrqk";const char*q=strchr(pcs,c);if(!q)return 0;if(r>=0&&f<8)p->b[r*8+f]=q-pcs+1;f++;}}
  while(*s==' ')s++;p->side=(*s=='b');while(*s&&*s!=' ')s++;while(*s==' ')s++;
  p->castle=0;for(;*s&&*s!=' ';s++){if(*s=='K')p->castle|=1;if(*s=='Q')p->castle|=2;if(*s=='k')p->castle|=4;if(*s=='q')p->castle|=8;}
  while(*s==' ')s++;p->ep=-1;if(*s>='a'&&*s<='h'&&s[1]){p->ep=(s[1]-'1')*8+(*s-'a');}
  while(*s&&*s!=' ')s++;while(*s==' ')s++;p->half=atoi(s);
  p->hash=fullhash(p);return 1;
}
static int gen(const Pos*p,int*mv,int caponly){
  int n=0,s=p->side;int lo=s?7:1,hi=s?12:6;
  for(int sq=0;sq<64;sq++){int pc=p->b[sq];if(pc<lo||pc>hi)continue;int t=ptype(pc),r=sq/8,f=sq%8;
    if(t==1){int dir=s?-8:8,pr=s?0:7,st=s?6:1;int to=sq+dir;
      #define ADDP(T) if(T/8==pr){mv[n++]=sq|(T<<6)|(5<<12);if(!caponly){mv[n++]=sq|(T<<6)|(2<<12);mv[n++]=sq|(T<<6)|(3<<12);mv[n++]=sq|(T<<6)|(4<<12);}}else if(!caponly)mv[n++]=sq|(T<<6);
      if(!p->b[to]){ if(to/8==pr||!caponly){ int T=to; ADDP(T)
          if(r==st&&!p->b[to+dir]&&!caponly)mv[n++]=sq|((to+dir)<<6);} }
      for(int d=-1;d<=1;d+=2){int ff=f+d;if(ff<0||ff>7)continue;int T=to+d;int c=p->b[T];
        if((c&&(c>6)!=s)){ if(T/8==pr){mv[n++]=sq|(T<<6)|(5<<12);mv[n++]=sq|(T<<6)|(2<<12);mv[n++]=sq|(T<<6)|(3<<12);mv[n++]=sq|(T<<6)|(4<<12);} else mv[n++]=sq|(T<<6);}
        else if(!c&&T==p->ep)mv[n++]=sq|(T<<6);}
    } else if(t==2||t==6){int*tb=t==2?(int*)knT[sq]:(int*)kiT[sq];
      for(;*tb>=0;tb++){int c=p->b[*tb];if(c&&(c>6)==s)continue;if(caponly&&!c)continue;mv[n++]=sq|(*tb<<6);}
      if(t==6&&!caponly){int e=s?60:4;if(sq==e){int o=!s;
        if((p->castle&(s?4:1))&&!p->b[e+1]&&!p->b[e+2]&&p->b[e+3]==(s?10:4)&&!attacked(p,e,o)&&!attacked(p,e+1,o)&&!attacked(p,e+2,o))mv[n++]=sq|((e+2)<<6);
        if((p->castle&(s?8:2))&&!p->b[e-1]&&!p->b[e-2]&&!p->b[e-3]&&p->b[e-4]==(s?10:4)&&!attacked(p,e,o)&&!attacked(p,e-1,o)&&!attacked(p,e-2,o))mv[n++]=sq|((e-2)<<6);}}
    } else {
      for(int d=0;d<8;d++){ if(t==3&&d>=4)break; if(t==4&&d<4)continue;
        int dr=d<4?bd[d][0]:rd[d-4][0],df=d<4?bd[d][1]:rd[d-4][1];
        if(t==4)continue_label:;
        int rr=r+dr,ff=f+df;
        while(rr>=0&&rr<8&&ff>=0&&ff<8){int T=rr*8+ff,c=p->b[T];
          if(c){if((c>6)!=s)mv[n++]=sq|(T<<6);break;}
          if(!caponly)mv[n++]=sq|(T<<6);rr+=dr;ff+=df;}
      }
    }
  }
  return n;
}
// eval
static int eval(const Pos*p){
  int sc[2]={0,0},phase=0,bish[2]={0,0},maxB[10],minW[10];
  int pawnsf[2][8]={{0}};
  for(int i=0;i<10;i++){maxB[i]=0;minW[i]=8;}
  int wk=0,bk=0,nonp=0;
  for(int sq=0;sq<64;sq++){int pc=p->b[sq];if(!pc)continue;int c=pc>6,t=ptype(pc),r=sq/8,f=sq%8;
    sc[c]+=vals[t];int idx=c?sq^56:sq^56; /* table rank8 top: white idx=(7-r)*8+f = sq^56 */
    if(c) idx=(r)*8+f; else idx=(7-r)*8+f;
    if(t<6)sc[c]+=pst[t-1][idx]; else {if(c)bk=idx;else wk=idx;}
    if(t==1){pawnsf[c][f]++;if(c){if(r<minW[f+1])minW[f+1]=r;}else{if(r>maxB[f+1])maxB[f+1]=r;}}
    else if(t==3){bish[c]++;phase+=1;nonp++;} else if(t==2){phase+=1;nonp++;} else if(t==4){phase+=2;nonp++;} else if(t==5){phase+=4;nonp++;}
  }
  if(phase>24)phase=24;
  sc[0]+=(pst[5][wk]*phase+kend[wk]*(24-phase))/24;
  sc[1]+=(pst[5][bk]*phase+kend[bk]*(24-phase))/24;
  for(int c=0;c<2;c++){if(bish[c]>=2)sc[c]+=30;
    for(int f=0;f<8;f++)if(pawnsf[c][f]>1)sc[c]-=12*(pawnsf[c][f]-1);}
  static const int pp[8]={0,5,10,20,35,60,100,0};
  for(int sq=8;sq<56;sq++){int pc=p->b[sq];if(pc!=1&&pc!=7)continue;int r=sq/8,f=sq%8;
    if(pc==1){if(maxB[f]<=r&&maxB[f+1]<=r&&maxB[f+2]<=r)sc[0]+=pp[r];}
    else{if(minW[f]>=r&&minW[f+1]>=r&&minW[f+2]>=r)sc[1]+=pp[7-r];}}
  // rooks on open files
  for(int sq=0;sq<64;sq++){int pc=p->b[sq];if(pc==4&&!pawnsf[0][sq%8])sc[0]+=pawnsf[1][sq%8]?10:20;
    if(pc==10&&!pawnsf[1][sq%8])sc[1]+=pawnsf[0][sq%8]?10:20;}
  int v=sc[0]-sc[1];
  return (p->side?-v:v)+10;
}
static int insuff(const Pos*p){int m=0;for(int i=0;i<64;i++){int t=p->b[i]?ptype(p->b[i]):0;if(t==1||t==4||t==5)return 0;if(t==2||t==3)m++;}return m<=1;}
// TT
typedef struct{u64 key;short score;unsigned short move;signed char depth;unsigned char flag;}TT;
static TT*tt;static u64 ttmask;
static struct timespec t0;static double limit;static int stopped;static u64 nodes;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (t.tv_sec-t0.tv_sec)*1000.0+(t.tv_nsec-t0.tv_nsec)/1e6;}
static u64 path[256];static int killers[256][2];static int hist[2][64][64];
static int mvvlva(const Pos*p,int m){int to=(m>>6)&63,from=m&63;int c=p->b[to];int v=0;
  if(c)v=10*vals[ptype(c)]-vals[ptype(p->b[from])]/10+100000;
  else if(ptype(p->b[from])==1&&to==p->ep)v=100000+1000;
  if((m>>12)&7)v+=((m>>12)&7)==5?90000:0;return v;}
static int qs(const Pos*p,int alpha,int beta,int ply){
  nodes++;if((nodes&2047)==0&&now()>limit)stopped=1;if(stopped)return 0;
  if(ply>=120)return eval(p);
  int st=eval(p);if(st>=beta)return st;if(st>alpha)alpha=st;
  int mv[256],sc[256];int n=gen(p,mv,1);
  for(int i=0;i<n;i++)sc[i]=mvvlva(p,mv[i]);
  for(int i=0;i<n;i++){int b=i;for(int j=i+1;j<n;j++)if(sc[j]>sc[b])b=j;
    int t=sc[i];sc[i]=sc[b];sc[b]=t;t=mv[i];mv[i]=mv[b];mv[b]=t;
    Pos q;make(p,&q,mv[i]);
    int k=ksq(p,p->side);(void)k;
    if(attacked(&q,ksq(&q,!q.side),q.side))continue;
    int v=-qs(&q,-beta,-alpha,ply+1);if(stopped)return 0;
    if(v>=beta)return v;if(v>alpha)alpha=v;}
  return alpha;
}
static int search(const Pos*p,int depth,int alpha,int beta,int ply,int nullok){
  nodes++;if((nodes&2047)==0&&now()>limit)stopped=1;if(stopped)return 0;
  path[ply]=p->hash;
  if(ply>0){
    if(p->half>=100)return 0;
    if(insuff(p))return 0;
    for(int i=ply-2;i>=0&&i>=ply-p->half;i-=2)if(path[i]==p->hash)return 0;
  }
  int chk=incheck(p);
  if(chk)depth++;
  if(depth<=0||ply>=100)return qs(p,alpha,beta,ply);
  int pv=beta-alpha>1;
  TT*e=&tt[p->hash&ttmask];int ttm=0;
  if(e->key==p->hash){ttm=e->move;
    if(e->depth>=depth&&!pv){int s=e->score;if(s>MATE-200)s-=ply;else if(s<-MATE+200)s+=ply;
      if(e->flag==0)return s;if(e->flag==1&&s>=beta)return s;if(e->flag==2&&s<=alpha)return s;}}
  int st=0;
  if(!chk&&!pv&&nullok&&depth>=3){st=eval(p);
    if(st>=beta){int np=0;for(int i=0;i<64;i++){int t=p->b[i]?ptype(p->b[i]):0;if(t>=2&&t<=5&&(p->b[i]>6)==p->side)np++;}
      if(np){Pos q=*p;q.side=!q.side;q.hash^=Zside;q.hash^=Zep[q.ep<0?64:q.ep];q.ep=-1;q.hash^=Zep[64];q.half=0;
        int v=-search(&q,depth-1-2-depth/6,-beta,-beta+1,ply+1,0);if(stopped)return 0;if(v>=beta)return v>MATE-200?beta:v;}}}
  int mv[256],sc[256];int n=gen(p,mv,0);
  for(int i=0;i<n;i++){int m=mv[i];
    if((m&0x7fff)==ttm&&ttm)sc[i]=10000000;else if(mvvlva(p,m)>0)sc[i]=mvvlva(p,m)+1000000;
    else if(m==killers[ply][0])sc[i]=900000;else if(m==killers[ply][1])sc[i]=800000;
    else sc[i]=hist[p->side][m&63][(m>>6)&63];}
  int best=-INF,bm=0,legal=0,oa=alpha,qc=0;
  for(int i=0;i<n;i++){int b=i;for(int j=i+1;j<n;j++)if(sc[j]>sc[b])b=j;
    int t=sc[i];sc[i]=sc[b];sc[b]=t;t=mv[i];mv[i]=mv[b];mv[b]=t;
    int m=mv[i];Pos q;make(p,&q,m);
    if(attacked(&q,ksq(&q,!q.side),q.side))continue;
    legal++;int quiet=!p->b[(m>>6)&63]&&!((m>>12)&7)&&!(ptype(p->b[m&63])==1&&((m>>6)&63)==p->ep);
    int v;
    if(legal==1)v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    else{int red=0;
      if(depth>=3&&legal>4&&quiet&&!chk){red=1+(legal>10)+(depth>6);if(red>depth-1)red=depth-1;}
      v=-search(&q,depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(!stopped&&v>alpha&&red)v=-search(&q,depth-1,-alpha-1,-alpha,ply+1,1);
      if(!stopped&&v>alpha&&v<beta)v=-search(&q,depth-1,-beta,-alpha,ply+1,1);}
    if(stopped)return 0;
    if(v>best){best=v;bm=m;if(v>alpha){alpha=v;if(v>=beta){
      if(quiet){if(killers[ply][0]!=m){killers[ply][1]=killers[ply][0];killers[ply][0]=m;}hist[p->side][m&63][(m>>6)&63]+=depth*depth;if(hist[p->side][m&63][(m>>6)&63]>700000)memset(hist,0,sizeof hist);}
      break;}}}
    (void)qc;}
  if(!legal)return chk?-MATE+ply:0;
  int fl=best>=beta?1:(best>oa?0:2);
  int s=best;if(s>MATE-200)s+=ply;else if(s<-MATE+200)s-=ply;
  e->key=p->hash;e->score=s;e->move=bm&0x7fff;e->depth=depth;e->flag=fl;
  return best;
}
static void mstr(int m,char*o){int f=m&63,t=(m>>6)&63,pr=(m>>12)&7;o[0]='a'+f%8;o[1]='1'+f/8;o[2]='a'+t%8;o[3]='1'+t/8;
  if(pr){o[4]="?pnbrq?"[pr];o[5]=0;}else o[4]=0;}
int main(int argc,char**argv){
  if(argc<3)return 1;clock_gettime(CLOCK_MONOTONIC,&t0);init();
  int an=!strcmp(argv[1],"analyze");double ms=argc>3?atof(argv[3]):1000;
  Pos root;if(!parse(argv[2],&root))return 1;
  size_t N=1<<21;tt=calloc(N,sizeof(TT));ttmask=N-1;
  limit=ms*0.8;
  int mv[256],rm[256],rs_[256],n=0;int g=gen(&root,mv,0);
  for(int i=0;i<g;i++){Pos q;make(&root,&q,mv[i]);if(attacked(&q,ksq(&q,!q.side),q.side))continue;rm[n++]=mv[i];}
  if(!n)return 0;
  for(int i=0;i<n;i++){rs_[i]=-mvvlva(&root,rm[i]);}
  // initial order by capture value
  for(int i=0;i<n;i++)rs_[i]=-rs_[i];
  for(int i=0;i<n;i++)for(int j=i+1;j<n;j++)if(rs_[j]>rs_[i]){int t=rs_[i];rs_[i]=rs_[j];rs_[j]=t;t=rm[i];rm[i]=rm[j];rm[j]=t;}
  for(int i=0;i<n;i++)rs_[i]=0;
  int done=0;
  for(int d=1;d<=60;d++){
    int ns[256],nm[256];memcpy(nm,rm,sizeof(int)*n);
    int best=-INF;int ok=1;
    for(int i=0;i<n&&ok;i++){Pos q;make(&root,&q,rm[i]);path[0]=root.hash;
      int v;
      if(i==0){v=-search(&q,d-1,-INF,INF,1,1);}
      else{ int rd_=d>2?d-2:1; v=-search(&q,rd_-1+(d>2?0:0),-INF,INF,1,1);
        if(!stopped&&rd_<d&&v>best-40)v=-search(&q,d-1,-INF,INF,1,1);}
      if(stopped){ok=0;break;}
      ns[i]=v;if(v>best)best=v;
      if(i==0&&0){}
    }
    if(!ok){
      // keep partial info: if first move was finished at this depth, nothing more
      break;}
    // sort
    for(int i=0;i<n;i++)rs_[i]=ns[i];
    for(int i=1;i<n;i++){int j=i,sv=rs_[i],mm=rm[i];while(j>0&&rs_[j-1]<sv){rs_[j]=rs_[j-1];rm[j]=rm[j-1];j--;}rs_[j]=sv;rm[j]=mm;}
    done=d;
    if(now()>ms*0.35)break;
    if(best>MATE-100&&d>=4)break;
    if(n==1&&d>=6)break;
  }
  (void)done;
  if(!an){char s[8];mstr(rm[0],s);printf("%s\n",s);return 0;}
  for(int i=0;i<n;i++){char s[8];mstr(rm[i],s);printf("%s %d\n",s,rs_[i]);}
  return 0;
}
