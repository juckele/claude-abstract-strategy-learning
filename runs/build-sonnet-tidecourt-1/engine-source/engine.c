#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

typedef uint64_t u64;
typedef struct { int8_t b[64]; int8_t side; uint8_t castle; int8_t ep; int16_t hm; int8_t ksq[2]; u64 hash; } Pos;

#define INF 32000
#define MATE 31000
#define MAXPLY 96
enum { M=1,C=2,E=3,B=4,S=5,L=6 };
static const int vals[7]={0,100,320,330,500,950,0};
static const int phw[7]={0,0,1,1,2,4,0};

static int dist[64][8], kn[64][8], knn[64], kg[64][8], kgn[64];
static const int dstep[8]={8,-8,1,-1,9,7,-7,-9};
static const int ddc[8]={0,0,1,-1,1,-1,1,-1}, ddr[8]={1,-1,0,0,1,1,-1,-1};
static u64 zp[13][64], zside, zcast[16], zep[65];
static uint8_t cmask[64];

static u64 rs=88172645463325252ULL;
static u64 rnd(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return rs; }
static int sgn(int x){ return x>0?1:(x<0?-1:0); }

static void init(void){
  for(int s=0;s<64;s++){
    int c=s&7,r=s>>3;
    for(int d=0;d<8;d++){ int n=0,cc=c+ddc[d],rr=r+ddr[d]; while(cc>=0&&cc<8&&rr>=0&&rr<8){n++;cc+=ddc[d];rr+=ddr[d];} dist[s][d]=n; }
    static const int kdc[8]={1,2,2,1,-1,-2,-2,-1}, kdr[8]={2,1,-1,-2,-2,-1,1,2};
    knn[s]=0; for(int i=0;i<8;i++){int cc=c+kdc[i],rr=r+kdr[i]; if(cc>=0&&cc<8&&rr>=0&&rr<8) kn[s][knn[s]++]=rr*8+cc;}
    kgn[s]=0; for(int d=0;d<8;d++) if(dist[s][d]>0) kg[s][kgn[s]++]=s+dstep[d];
  }
  for(int i=0;i<13;i++)for(int s=0;s<64;s++) zp[i][s]=rnd();
  zside=rnd(); for(int i=0;i<16;i++) zcast[i]=rnd(); for(int i=0;i<65;i++) zep[i]=rnd();
  memset(cmask,0,64); cmask[0]=1; cmask[7]=2; cmask[4]=3; cmask[56]=4; cmask[63]=8; cmask[60]=12;
}

static u64 comphash(const Pos*p){
  u64 h=0; for(int s=0;s<64;s++) if(p->b[s]) h^=zp[p->b[s]+6][s];
  if(p->side<0) h^=zside; h^=zcast[p->castle]; h^=zep[p->ep<0?64:p->ep]; return h;
}

static int parse(const char*s,Pos*p){
  memset(p,0,sizeof *p); p->ep=-1;
  int row=7,col=0; const char*q=s;
  for(;*q&&*q!=' ';q++){
    if(*q=='/'){row--;col=0;continue;}
    if(*q=='.'){col++;continue;}
    int t=0; char ch=*q; int lower=(ch>='a'&&ch<='z'); if(lower) ch-=32;
    switch(ch){case 'M':t=M;break;case 'C':t=C;break;case 'E':t=E;break;case 'B':t=B;break;case 'S':t=S;break;case 'L':t=L;break;default:return 0;}
    if(row<0||col>7) return 0;
    p->b[row*8+col]=lower?-t:t; col++;
  }
  while(*q==' ')q++;
  p->side=(*q=='P')?1:-1; q++; while(*q==' ')q++;
  p->castle=0;
  while(*q&&*q!=' '){ if(*q=='A')p->castle|=1; if(*q=='H')p->castle|=2; if(*q=='a')p->castle|=4; if(*q=='h')p->castle|=8; q++; }
  while(*q==' ')q++;
  if(*q=='-') q++; else if(*q>='1'&&*q<='8'){ p->ep=(q[1]-'1')*8+(q[0]-'1'); q+=2; }
  while(*q==' ')q++;
  p->hm=atoi(q);
  for(int s2=0;s2<64;s2++) if(abs(p->b[s2])==L) p->ksq[p->b[s2]>0?0:1]=s2;
  p->hash=comphash(p);
  return 1;
}

static int attacked(const Pos*p,int sq,int by){ /* by=+1/-1 */
  int c=sq&7;
  if(by>0){ if(c<7&&sq>=7&&p->b[sq-7]==M) return 1; if(c>0&&sq>=9&&p->b[sq-9]==M) return 1; }
  else { if(c>0&&sq<57&&p->b[sq+7]==-M) return 1; if(c<7&&sq<55&&p->b[sq+9]==-M) return 1; }
  for(int i=0;i<knn[sq];i++) if(p->b[kn[sq][i]]==by*C) return 1;
  for(int i=0;i<kgn[sq];i++) if(p->b[kg[sq][i]]==by*L) return 1;
  for(int d=0;d<8;d++){
    int s=sq; for(int k=dist[sq][d];k>0;k--){ s+=dstep[d]; int pc=p->b[s]; if(!pc) continue;
      if(sgn(pc)==by){ int t=abs(pc); if(t==S||(d<4&&t==B)||(d>=4&&t==E)) return 1; }
      break; }
  }
  return 0;
}
static inline int incheck(const Pos*p){ return attacked(p,p->ksq[p->side>0?0:1],-p->side); }

#define MV(f,t,pr,fl) ((f)|((t)<<6)|((pr)<<12)|((fl)<<15))
#define FROM(m) ((m)&63)
#define TO(m) (((m)>>6)&63)
#define PROMO(m) (((m)>>12)&7)
#define FLAG(m) (((m)>>15)&3)
enum { FEP=1, FCAS=2, FDBL=3 };

static void domove(Pos*p,int m){
  int f=FROM(m),t=TO(m),pr=PROMO(m),fl=FLAG(m),us=p->side;
  int pc=p->b[f], cap=p->b[t];
  p->hash^=zep[p->ep<0?64:p->ep]; p->hash^=zcast[p->castle];
  p->hash^=zp[pc+6][f]; if(cap) p->hash^=zp[cap+6][t];
  p->b[f]=0;
  if(fl==FEP){ int cs=t-us*8; p->hash^=zp[p->b[cs]+6][cs]; p->b[cs]=0; cap=1; }
  if(pr) pc=us*pr;
  p->b[t]=pc; p->hash^=zp[pc+6][t];
  if(abs(pc)==L) p->ksq[us>0?0:1]=t;
  if(fl==FCAS){ int bf,bt; if(t>f){bf=f+3;bt=f+1;}else{bf=f-4;bt=f-1;}
    int br=p->b[bf]; p->hash^=zp[br+6][bf]; p->b[bf]=0; p->b[bt]=br; p->hash^=zp[br+6][bt]; }
  p->ep=(fl==FDBL)?(f+t)/2:-1;
  p->castle&=~(cmask[f]|cmask[t]);
  p->hash^=zep[p->ep<0?64:p->ep]; p->hash^=zcast[p->castle];
  if(abs(p->b[t])==M||cap) p->hm=0; else p->hm++;
  p->side=-us; p->hash^=zside;
}

static inline int addm(int*ml,int n,int m){ ml[n]=m; return n+1; }

static int gen(const Pos*p,int*ml,int caps){
  int n=0,us=p->side;
  for(int sq=0;sq<64;sq++){
    int pc=p->b[sq]; if(!pc||sgn(pc)!=us) continue; int t=abs(pc);
    if(t==M){
      int fwd=us*8,r=sq>>3,c=sq&7; int prom=(us>0?r==6:r==1);
      int to=sq+fwd;
      if(!p->b[to]){
        if(prom){ for(int q=S;q>=C;q--){ if(caps&&q!=S) continue; n=addm(ml,n,MV(sq,to,q,0)); } }
        else if(!caps){ n=addm(ml,n,MV(sq,to,0,0));
          if((us>0?r==1:r==6)&&!p->b[to+fwd]) n=addm(ml,n,MV(sq,to+fwd,0,FDBL)); }
      }
      for(int dc=-1;dc<=1;dc+=2){ int cc=c+dc; if(cc<0||cc>7) continue; to=sq+fwd+dc;
        if(p->b[to]*us<0){
          if(prom){ for(int q=S;q>=C;q--) n=addm(ml,n,MV(sq,to,q,0)); } else n=addm(ml,n,MV(sq,to,0,0));
        } else if(to==p->ep&&p->b[to-fwd]==-us*M&&!p->b[to]) n=addm(ml,n,MV(sq,to,0,FEP));
      }
    } else if(t==C||t==L){
      const int*tb=(t==C)?kn[sq]:kg[sq]; int cnt=(t==C)?knn[sq]:kgn[sq];
      for(int i=0;i<cnt;i++){ int to=tb[i]; int o=p->b[to]; if(o*us>0) continue; if(caps&&!o) continue; n=addm(ml,n,MV(sq,to,0,0)); }
    } else {
      int d0=(t==E)?4:0,d1=(t==B)?4:8;
      for(int d=d0;d<d1;d++){ int s=sq; for(int k=dist[sq][d];k>0;k--){ s+=dstep[d]; int o=p->b[s];
        if(!o){ if(!caps) n=addm(ml,n,MV(sq,s,0,0)); continue; }
        if(o*us<0) n=addm(ml,n,MV(sq,s,0,0)); break; } }
    }
  }
  if(!caps){
    int k=us>0?4:60, sh=us>0?0:2; /* flags */
    if(p->b[k]==us*L && p->castle&(3<<sh)){
      if(!attacked(p,k,-us)){
        if((p->castle&(1<<sh))&&p->b[k-4]==us*B&&!p->b[k-1]&&!p->b[k-2]&&!p->b[k-3]&&!attacked(p,k-1,-us)&&!attacked(p,k-2,-us))
          n=addm(ml,n,MV(k,k-2,0,FCAS));
        if((p->castle&(2<<sh))&&p->b[k+3]==us*B&&!p->b[k+1]&&!p->b[k+2]&&!attacked(p,k+1,-us)&&!attacked(p,k+2,-us))
          n=addm(ml,n,MV(k,k+2,0,FCAS));
      }
    }
  }
  return n;
}

static int legal(const Pos*p,int m,Pos*np){
  *np=*p; domove(np,m);
  return !attacked(np,np->ksq[p->side>0?0:1],np->side);
}

/* ---------- eval ---------- */
static int cdist(int s){ int c=s&7,r=s>>3; int a=c<7-c?c:7-c, b=r<7-r?r:7-r; return a+b; }

static int eval(const Pos*p){
  int mg=0,eg=0,phase=0; int bishops[2]={0,0};
  for(int sq=0;sq<64;sq++){
    int pc=p->b[sq]; if(!pc) continue; int us=sgn(pc),t=abs(pc);
    int c=sq&7,r=sq>>3, rel=us>0?r:7-r, cd=cdist(sq);
    int m=vals[t],e=vals[t]; phase+=phw[t];
    switch(t){
    case M:{
      int fc=(c==3||c==4)?8:((c==2||c==5)?3:0);
      m+=rel*4+(rel<6?fc:0)+(rel==1&&(c<3||c>4)?0:0); e+=rel*10;
      int pas=1; for(int rr=r+us;rr>=0&&rr<8&&pas;rr+=us) for(int cc=c-1;cc<=c+1;cc++){ if(cc<0||cc>7) continue; if(p->b[rr*8+cc]==-us*M){pas=0;break;} }
      if(pas){ static const int pb[8]={0,5,10,20,35,60,100,0}; m+=pb[rel]; e+=pb[rel]*3/2; }
      /* doubled */
      for(int rr=r+us;rr>=0&&rr<8;rr+=us) if(p->b[rr*8+c]==us*M){ m-=10;e-=15;break; }
      break; }
    case C: m+=cd*8-20; e+=cd*6-15; break;
    case E:{ int mob=0; for(int d=4;d<8;d++){int s=sq; for(int k=dist[sq][d];k>0;k--){s+=dstep[d]; int o=p->b[s]; if(o*us>0)break; mob++; if(o)break;}}
      m+=mob*4-20+cd; e+=mob*4-20; bishops[us>0?0:1]++; break; }
    case B:{ int mob=0; for(int d=0;d<4;d++){int s=sq; for(int k=dist[sq][d];k>0;k--){s+=dstep[d]; int o=p->b[s]; if(o*us>0)break; mob++; if(o)break;}}
      m+=mob*2-14; e+=mob*4-28; if(rel==6){m+=20;e+=20;}
      { int open=1; for(int rr=r+us;rr>=0&&rr<8;rr+=us) if(p->b[rr*8+c]==us*M){open=0;break;} if(open){m+=12;e+=8;} }
      break; }
    case S:{ int mob=0; for(int d=0;d<8;d++){int s=sq; for(int k=dist[sq][d];k>0;k--){s+=dstep[d]; int o=p->b[s]; if(o*us>0)break; mob++; if(o)break;}}
      m+=mob*1+cd; e+=mob*2+cd*2; if(rel==0){} break; }
    case L:{ m+=-cd*6+(rel==0?12:0); e+=cd*14-30;
      if(rel<=1){ int sh=0; for(int k=1;k<=2;k++){ int rr=r+us*k; if(rr<0||rr>7) break; for(int cc=c-1;cc<=c+1;cc++){ if(cc<0||cc>7)continue; if(p->b[rr*8+cc]==us*M) sh+=(k==1?10:5);} } m+=sh; }
      break; }
    }
    mg+=us*m; eg+=us*e;
  }
  if(bishops[0]>=2){mg+=30;eg+=40;} if(bishops[1]>=2){mg-=30;eg-=40;}
  if(phase>24) phase=24;
  int v=(mg*phase+eg*(24-phase))/24;
  v=p->side>0?v:-v; v+=8;
  if(v>20000)v=20000; if(v<-20000)v=-20000;
  return v;
}

static int insufficient(const Pos*p){
  int minors=0,sqcol[2]={0,0},ec=0;
  for(int s=0;s<64;s++){ int t=abs(p->b[s]); if(!t||t==L) continue; if(t==M||t==B||t==S) return 0;
    minors++; if(t==E){ sqcol[((s&7)+(s>>3))&1]++; ec++; } }
  if(minors<=1) return 1;
  if(ec==minors && (sqcol[0]==0||sqcol[1]==0)) return 1;
  return 0;
}

/* ---------- search ---------- */
typedef struct { u64 key; int16_t score; int16_t move; int8_t depth; uint8_t flag; } TT;
#define TTBITS 21
static TT *tt;
static int killers[MAXPLY+4][2]; static int hist[2][64][64];
static u64 hstack[MAXPLY+8];
static u64 nodes, nodelimit; static int stopped; static double tstart, thard;
static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec*1000.0+ts.tv_nsec/1e6; }
static int canabort;

static inline void chk(void){
  if(!canabort) return;
  if((nodes&1023)==0){ if(now()>thard) stopped=1; }
  if(nodelimit&&nodes>=nodelimit) stopped=1;
}

static int score_to_tt(int s,int ply){ return s>MATE-500?s+ply:(s<-MATE+500?s-ply:s); }
static int score_from_tt(int s,int ply){ return s>MATE-500?s-ply:(s<-MATE+500?s+ply:s); }

static int qs(const Pos*p,int alpha,int beta,int ply){
  nodes++; chk(); if(stopped) return 0;
  int inc=incheck(p);
  int ml[256],sc[256],n; int best=-INF;
  if(ply>=MAXPLY) return eval(p);
  if(!inc){
    int st=eval(p); if(st>=beta) return st; if(st>alpha) alpha=st; best=st;
    n=gen(p,ml,1);
    for(int i=0;i<n;i++){ int m=ml[i]; int v=abs(p->b[TO(m)]); if(FLAG(m)==FEP) v=M; sc[i]=v*16-abs(p->b[FROM(m)])+(PROMO(m)?100:0); }
  } else {
    n=gen(p,ml,0); for(int i=0;i<n;i++){ int m=ml[i]; sc[i]=abs(p->b[TO(m)])*16-abs(p->b[FROM(m)]); }
  }
  int legalc=0;
  for(int i=0;i<n;i++){
    int bi=i; for(int j=i+1;j<n;j++) if(sc[j]>sc[bi]) bi=j;
    int m=ml[bi]; ml[bi]=ml[i]; ml[i]=m; int s2=sc[bi]; sc[bi]=sc[i]; sc[i]=s2;
    Pos np; if(!legal(p,m,&np)) continue; legalc++;
    if(!inc){ int cv=vals[abs(p->b[TO(m)])]; if(FLAG(m)==FEP) cv=100; if(best+cv+200<alpha&&!PROMO(m)) continue; }
    int v=-qs(&np,-beta,-alpha,ply+1); if(stopped) return 0;
    if(v>best){ best=v; if(v>alpha){ alpha=v; if(v>=beta) return v; } }
  }
  if(inc&&!legalc) return -MATE+ply;
  return best;
}

static int search(const Pos*p,int depth,int alpha,int beta,int ply,int nullok){
  nodes++; chk(); if(stopped) return 0;
  hstack[ply]=p->hash;
  if(ply>0){
    if(p->hm>=100) return 0;
    for(int i=ply-2,k=2;i>=0&&k<=p->hm;i-=2,k+=2) if(hstack[i]==p->hash) return 0;
    if(insufficient(p)) return 0;
  }
  int inc=incheck(p);
  if(inc) depth++;
  if(depth<=0||ply>=MAXPLY) return qs(p,alpha,beta,ply);
  int pv=(beta-alpha>1);
  TT*e=&tt[p->hash&((1<<TTBITS)-1)]; int ttm=0;
  if(e->key==p->hash){
    ttm=(uint16_t)e->move;
    if(e->depth>=depth&&ply>0){ int s=score_from_tt(e->score,ply);
      if(e->flag==0) return s; if(e->flag==1&&s>=beta) return s; if(e->flag==2&&s<=alpha) return s; }
  }
  int st=0;
  if(!inc){ st=eval(p);
    if(!pv&&depth<=3&&st-120*depth>=beta&&beta<MATE-500&&beta>-MATE+500) return st-120*depth;
    if(!pv&&nullok&&depth>=3&&st>=beta){
      int np_=0; for(int s=0;s<64;s++){int t=abs(p->b[s]); if(sgn(p->b[s])==p->side&&t>=C&&t<=S) {np_=1;break;}}
      if(np_){ Pos nn=*p; nn.hash^=zep[nn.ep<0?64:nn.ep]; nn.ep=-1; nn.hash^=zep[64]; nn.side=-nn.side; nn.hash^=zside; nn.hm++;
        int R=2+depth/4; int v=-search(&nn,depth-1-R,-beta,-beta+1,ply+1,0); if(stopped) return 0;
        if(v>=beta) return v>MATE-500?beta:v; }
    }
  }
  int ml[256],sc[256]; int n=gen(p,ml,0); int us=p->side>0?0:1;
  for(int i=0;i<n;i++){ int m=ml[i]; int cp=abs(p->b[TO(m)]); if(FLAG(m)==FEP) cp=M;
    if((m&0x7fff)==(ttm&0x7fff)&&ttm) sc[i]=1000000;
    else if(cp||PROMO(m)) sc[i]=100000+cp*16-abs(p->b[FROM(m)])+PROMO(m)*10;
    else if(m==killers[ply][0]) sc[i]=90000; else if(m==killers[ply][1]) sc[i]=80000;
    else sc[i]=hist[us][FROM(m)][TO(m)]; }
  int best=-INF,bestm=0,legalc=0,oa=alpha,qc=0;
  for(int i=0;i<n;i++){
    int bi=i; for(int j=i+1;j<n;j++) if(sc[j]>sc[bi]) bi=j;
    int m=ml[bi]; ml[bi]=ml[i]; ml[i]=m; int s2=sc[bi]; sc[bi]=sc[i]; sc[i]=s2;
    Pos np; if(!legal(p,m,&np)) continue; legalc++;
    int quiet=!(p->b[TO(m)]||PROMO(m)||FLAG(m)==FEP);
    int gives=0;
    if(quiet&&!inc&&!pv&&depth<=2&&legalc>1&&st+150*depth<alpha&&alpha>-MATE+500){ gives=incheck(&np); if(!gives) continue; }
    int v;
    if(legalc==1) v=-search(&np,depth-1,-beta,-alpha,ply+1,1);
    else {
      int red=0; if(quiet&&!inc&&depth>=3&&legalc>3){ red=1+(legalc>8)+(depth>6); if(red>depth-1) red=depth-1; }
      v=-search(&np,depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(!stopped&&v>alpha&&red) v=-search(&np,depth-1,-alpha-1,-alpha,ply+1,1);
      if(!stopped&&v>alpha&&v<beta) v=-search(&np,depth-1,-beta,-alpha,ply+1,1);
    }
    if(stopped) return 0;
    if(quiet){ if(qc<64) qc++; }
    if(v>best){ best=v; bestm=m; if(v>alpha){ alpha=v; if(v>=beta){
      if(quiet){ if(killers[ply][0]!=m){killers[ply][1]=killers[ply][0];killers[ply][0]=m;} hist[us][FROM(m)][TO(m)]+=depth*depth; if(hist[us][FROM(m)][TO(m)]>60000) for(int a=0;a<2;a++)for(int b=0;b<64;b++)for(int c=0;c<64;c++)hist[a][b][c]/=2; }
      break; } } }
  }
  if(!legalc) return inc?-MATE+ply:0;
  e->key=p->hash; e->move=(int16_t)bestm; e->depth=depth; e->score=score_to_tt(best,ply);
  e->flag=best>=beta?1:(best<=oa?2:0);
  return best;
}

static void mstr(int m,char*o){
  int f=FROM(m),t=TO(m);
  o[0]='1'+(f&7);o[1]='1'+(f>>3);o[2]='-';o[3]='1'+(t&7);o[4]='1'+(t>>3);o[5]=0;
  if(PROMO(m)){ o[5]='='; o[6]="?.CEBSL"[PROMO(m)]; o[7]=0; }
}

static int rootm[256],roots[256],rootn;
static Pos rootpos;

/* standard search; returns best move */
static int think(const Pos*p,double maxms,u64 nlimit,int*outscore){
  int best=0,bs=0; nodes=0; nodelimit=nlimit; stopped=0; thard=tstart+maxms;
  for(int d=1;d<=MAXPLY-8;d++){
    canabort=(d>=3);
    int alpha=-INF,beta=INF;
    int it_best=0,it_bs=-INF;
    /* order root: best first */
    for(int i=0;i<rootn;i++) if(rootm[i]==best&&i>0){ int t=rootm[0];rootm[0]=rootm[i];rootm[i]=t; }
    int cnt=0;
    for(int i=0;i<rootn;i++){
      Pos np; legal(p,rootm[i],&np); hstack[0]=p->hash;
      int v; int m=rootm[i];
      if(cnt==0) v=-search(&np,d-1,-beta,-alpha,1,1);
      else { v=-search(&np,d-1,-alpha-1,-alpha,1,1); if(!stopped&&v>alpha) v=-search(&np,d-1,-beta,-alpha,1,1); }
      if(stopped) break;
      cnt++;
      if(v>it_bs){ it_bs=v; it_best=m; if(v>alpha) alpha=v; }
    }
    if(it_best){ best=it_best; bs=it_bs; }
    if(getenv("DBG")) fprintf(stderr,"d%d nodes %llu sc %d t %.0f\n",d,(unsigned long long)nodes,bs,now()-tstart);
    if(stopped) break;
    if(abs(bs)>MATE-200&&d>=6) break;
    if(rootn==1&&d>=2) break;
    if(nlimit&&nodes>nlimit*0.45) break;
    if(!nlimit&&now()>tstart+maxms*0.5) break;
  }
  if(outscore) *outscore=bs;
  return best;
}

#define KN 1500.0
static int cmp_desc(const void*a,const void*b){ const int*x=a,*y=b; return y[1]-x[1]; }

int main(int argc,char**argv){
  if(argc<3){ fprintf(stderr,"usage\n"); return 1; }
  init(); tstart=now();
  Pos p; if(!parse(argv[2],&p)){ fprintf(stderr,"bad position\n"); return 1; }
  double ms=argc>3?atof(argv[3]):1000; if(ms<20) ms=20;
  int ml[256]; int n=gen(&p,ml,0); rootn=0;
  for(int i=0;i<n;i++){ Pos np; if(legal(&p,ml[i],&np)) rootm[rootn++]=ml[i]; }
  if(!strcmp(argv[1],"legal")){ for(int i=0;i<rootn;i++){ char s[16]; mstr(rootm[i],s); printf("%s\n",s);} return 0; }
  if(rootn==0){ printf("none\n"); return 0; }
  tt=calloc((size_t)1<<TTBITS,sizeof(TT));
  memset(killers,0,sizeof killers); memset(hist,0,sizeof hist);
  u64 nl=(u64)(ms*KN);
  int sc; int best=think(&p,ms*0.85,nl,&sc);
  if(!best) best=rootm[0];
  char s[16];
  if(!strcmp(argv[1],"move")){ mstr(best,s); printf("%s\n",s); return 0; }
  /* analyze */
  int res[256][2]; int cur[256][2]; int have=0;
  for(int i=0;i<rootn;i++){ cur[i][0]=rootm[i]; cur[i][1]=0; res[i][0]=rootm[i]; res[i][1]=0; }
  nodelimit=0; stopped=0; thard=tstart+ms*0.95;
  for(int d=1;d<=MAXPLY-8;d++){
    canabort=(d>=3); int ok=1;
    for(int i=0;i<rootn;i++){
      Pos np; legal(&p,cur[i][0],&np); hstack[0]=p.hash;
      int v=-search(&np,d-1,-INF,INF,1,1);
      if(stopped){ ok=0; break; }
      cur[i][1]=v;
    }
    if(!ok) break;
    memcpy(res,cur,sizeof(int)*2*rootn); have=1;
    qsort(cur,rootn,sizeof(int)*2,cmp_desc);
    if(now()>tstart+ms*0.6) break;
    if(d>=8&&abs(cur[0][1])>MATE-200&&abs(cur[1<rootn?1:0][1])>MATE-200) break;
  }
  (void)have;
  qsort(res,rootn,sizeof(int)*2,cmp_desc);
  int top=res[0][1];
  for(int i=0;i<rootn;i++) if(res[i][0]==best&&res[i][1]<top) res[i][1]=top;
  /* print best first, then the rest in order */
  mstr(best,s); for(int i=0;i<rootn;i++) if(res[i][0]==best){ printf("%s %d\n",s,res[i][1]); }
  for(int i=0;i<rootn;i++) if(res[i][0]!=best){ mstr(res[i][0],s); printf("%s %d\n",s,res[i][1]); }
  return 0;
}
