#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

typedef uint64_t u64;
typedef struct { signed char b[64]; signed char side, ksq[2]; int castle, ep, half; u64 h; } Pos;

#define MATE 32000
#define INF 32700
#define MAXPLY 96
static const char *PCH = ".LSBECM";
static const int PV[7] = {0, 0, 900, 500, 320, 300, 100};
static const int ROWDIR[2] = {8, -8};

static u64 zob[13][64], zside, zcast[16], zep[65];
static int cmask[64];
static u64 rng = 88172645463325252ULL;
static u64 rnd(void){ rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static const int DR[8] = {1,1,1,0,0,-1,-1,-1}, DC[8] = {-1,0,1,-1,1,-1,0,1};
static const int CR[8] = {2,2,-2,-2,1,1,-1,-1}, CC[8] = {1,-1,1,-1,2,-2,2,-2};

static void initz(void){
  for(int i=0;i<13;i++) for(int j=0;j<64;j++) zob[i][j]=rnd();
  zside=rnd(); for(int i=0;i<16;i++) zcast[i]=rnd(); for(int i=0;i<65;i++) zep[i]=rnd();
  for(int i=0;i<64;i++) cmask[i]=15;
  cmask[0]=14; cmask[7]=13; cmask[4]=12; cmask[56]=11; cmask[63]=7; cmask[60]=3;
}
static u64 hashof(const Pos *p){
  u64 h = 0;
  for(int i=0;i<64;i++) if(p->b[i]) h ^= zob[p->b[i]+6][i];
  if(p->side) h ^= zside;
  h ^= zcast[p->castle] ^ zep[p->ep<0?0:p->ep+1];
  return h;
}

static int attacked(const Pos *p, int sq, int by){
  int sg = by ? -1 : 1, r = sq>>3, c = sq&7;
  int mr = by ? r+1 : r-1;
  if(mr>=0 && mr<8){
    if(c>0 && p->b[mr*8+c-1]==sg*6) return 1;
    if(c<7 && p->b[mr*8+c+1]==sg*6) return 1;
  }
  for(int k=0;k<8;k++){
    int rr=r+CR[k], cc=c+CC[k];
    if(rr>=0&&rr<8&&cc>=0&&cc<8 && p->b[rr*8+cc]==sg*5) return 1;
    rr=r+DR[k]; cc=c+DC[k];
    if(rr>=0&&rr<8&&cc>=0&&cc<8 && p->b[rr*8+cc]==sg) return 1;
    int diag = DR[k]&&DC[k];
    rr=r+DR[k]; cc=c+DC[k];
    while(rr>=0&&rr<8&&cc>=0&&cc<8){
      int v=p->b[rr*8+cc];
      if(v){ if(v*sg>0){ int t=v*sg; if(t==2 || (diag? t==4 : t==3)) return 1; } break; }
      rr+=DR[k]; cc+=DC[k];
    }
  }
  return 0;
}

/* move: from | to<<6 | promo<<12 */
#define MFROM(m) ((m)&63)
#define MTO(m) (((m)>>6)&63)
#define MPRO(m) (((m)>>12)&7)

static int gen(const Pos *p, int *mv, int caps){
  int n=0, s=p->side, sg = s?-1:1;
  for(int sq=0;sq<64;sq++){
    int v=p->b[sq]*sg;
    if(v<=0) continue;
    int r=sq>>3, c=sq&7;
    if(v==6){
      int f=ROWDIR[s], to=sq+f, nr=r+(s?-1:1);
      int last = (nr==(s?0:7));
      if(!p->b[to]){
        if(last){ for(int pr=2;pr<=5;pr++) mv[n++]=sq|to<<6|pr<<12; }
        else if(!caps){
          mv[n++]=sq|to<<6;
          if(r==(s?6:1) && !p->b[to+f]) mv[n++]=sq|(to+f)<<6;
        }
      }
      for(int dc=-1;dc<=1;dc+=2){
        int cc=c+dc; if(cc<0||cc>7) continue;
        int t=nr*8+cc;
        int ok = p->b[t]*sg<0 || (p->b[t]==0 && t==p->ep);
        if(ok){
          if(last){ for(int pr=2;pr<=5;pr++) mv[n++]=sq|t<<6|pr<<12; }
          else mv[n++]=sq|t<<6;
        }
      }
    } else if(v==5 || v==1){
      for(int k=0;k<8;k++){
        int rr = r + (v==5?CR[k]:DR[k]), cc = c + (v==5?CC[k]:DC[k]);
        if(rr<0||rr>7||cc<0||cc>7) continue;
        int t=rr*8+cc, o=p->b[t]*sg;
        if(o>0) continue;
        if(caps && o==0) continue;
        mv[n++]=sq|t<<6;
      }
    } else {
      for(int k=0;k<8;k++){
        int diag=DR[k]&&DC[k];
        if(v==3 && diag) continue;
        if(v==4 && !diag) continue;
        int rr=r+DR[k], cc=c+DC[k];
        while(rr>=0&&rr<8&&cc>=0&&cc<8){
          int t=rr*8+cc, o=p->b[t]*sg;
          if(o>0) break;
          if(o==0){ if(!caps) mv[n++]=sq|t<<6; }
          else { mv[n++]=sq|t<<6; break; }
          rr+=DR[k]; cc+=DC[k];
        }
      }
    }
  }
  if(!caps){
    int base = s?56:0, k=base+4;
    if(p->b[k]==sg){
      int fa = s?4:1, fh = s?8:2;
      if((p->castle&fa) && p->b[base]==3*sg && !p->b[base+1] && !p->b[base+2] && !p->b[base+3]
         && !attacked(p,k,!s) && !attacked(p,base+3,!s) && !attacked(p,base+2,!s))
        mv[n++]=k|(base+2)<<6;
      if((p->castle&fh) && p->b[base+7]==3*sg && !p->b[base+5] && !p->b[base+6]
         && !attacked(p,k,!s) && !attacked(p,base+5,!s) && !attacked(p,base+6,!s))
        mv[n++]=k|(base+6)<<6;
    }
  }
  return n;
}

static void make(const Pos *p, int m, Pos *q){
  *q=*p;
  int from=MFROM(m), to=MTO(m), pr=MPRO(m), s=p->side, sg=s?-1:1;
  int pc=q->b[from], t=abs(pc);
  u64 h=p->h ^ zside ^ zcast[p->castle] ^ zep[p->ep<0?0:p->ep+1];
  int cap=q->b[to];
  if(t==6 && (from&7)!=(to&7) && !cap){
    int cs=to-ROWDIR[s]; cap=q->b[cs]; q->b[cs]=0; h^=zob[cap+6][cs];
  } else if(cap) h^=zob[cap+6][to];
  q->b[from]=0; h^=zob[pc+6][from];
  int np = pr? sg*pr : pc;
  q->b[to]=np; h^=zob[np+6][to];
  if(t==1){
    q->ksq[s]=to;
    if(abs(to-from)==2){
      int rf,rt;
      if(to>from){rf=from+3; rt=from+1;} else {rf=from-4; rt=from-1;}
      int rp=q->b[rf]; q->b[rf]=0; q->b[rt]=rp; h^=zob[rp+6][rf]^zob[rp+6][rt];
    }
  }
  q->castle = p->castle & cmask[from] & cmask[to];
  q->ep=-1;
  if(t==6 && abs(to-from)==16){
    int c=to&7;
    if((c>0 && q->b[to-1]==-sg*6) || (c<7 && q->b[to+1]==-sg*6)) q->ep=(from+to)/2;
  }
  q->half = (cap||t==6) ? 0 : p->half+1;
  q->side=!s;
  h^=zcast[q->castle]^zep[q->ep<0?0:q->ep+1];
  q->h=h;
}

static int eval(const Pos *p){
  int sc[2]={0,0}, npm=0, cnt[2][7]; memset(cnt,0,sizeof cnt);
  static const int mb[8]={0,0,5,12,25,45,80,0};
  for(int sq=0;sq<64;sq++){
    int v=p->b[sq]; if(!v) continue;
    int s=v<0, t=abs(v), r=sq>>3, c=sq&7, rel=s?7-r:r;
    int cd=(c<3?c:(c>4?7-c:3)) + (r<3?r:(r>4?7-r:3));
    cnt[s][t]++;
    int x=PV[t];
    switch(t){
      case 6: x+=mb[rel]+((c==3||c==4)?5:0); break;
      case 5: x+=6*cd; break;
      case 4: x+=3*cd; break;
      case 3: x+=(rel==6?20:0); break;
      case 2: x+=cd; break;
    }
    if(t>=2&&t<=5) npm+=PV[t];
    sc[s]+=x;
  }
  int eg=(2500-npm)*256/2500; if(eg<0)eg=0; if(eg>256)eg=256;
  for(int s=0;s<2;s++){
    int k=p->ksq[s], r=k>>3, c=k&7, rel=s?7-r:r, sg=s?-1:1;
    int shield=0;
    for(int dc=-1;dc<=1;dc++){ int cc=c+dc; if(cc<0||cc>7) continue;
      int rr=r+(s?-1:1); if(rr<0||rr>7) continue;
      if(p->b[rr*8+cc]==sg*6) shield++; }
    int cd=(c<3?c:(c>4?7-c:3)) + (r<3?r:(r>4?7-r:3));
    int mg=shield*12-rel*20, e=cd*12;
    sc[s]+=(mg*(256-eg)+e*eg)/256;
    if(cnt[s][4]>=2) sc[s]+=30;
  }
  /* insufficient material */
  if(!cnt[0][6]&&!cnt[1][6]&&!cnt[0][2]&&!cnt[1][2]&&!cnt[0][3]&&!cnt[1][3]
     && cnt[0][4]+cnt[0][5]+cnt[1][4]+cnt[1][5]<=1) return 0;
  int d=sc[0]-sc[1];
  return (p->side? -d : d) + 8;
}

/* TT */
typedef struct { u64 key; int32_t move; int16_t score; int8_t depth; uint8_t flag; } TT;
#define TTN (1<<21)
static TT *tt;
static u64 nodes; static double t0, softlim, hardlim; static int aborted;
static int killers[MAXPLY+2][2]; static int hist[2][64][64]; static u64 path[MAXPLY+8];

static double now(void){ struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts); return ts.tv_sec*1000.0+ts.tv_nsec/1e6; }

static int mvscore(const Pos *p, int m, int ttm, int ply){
  if(m==ttm) return 1000000;
  int from=MFROM(m), to=MTO(m), pr=MPRO(m);
  int vic=abs(p->b[to]), att=abs(p->b[from]);
  int sc=0;
  if(vic) sc=100000+PV[vic]*10-PV[att]/10;
  else if(att==6 && (from&7)!=(to&7)) sc=100000+1000-10;
  if(pr) sc+=90000+PV[pr];
  if(!sc){
    if(m==killers[ply][0]) sc=80000; else if(m==killers[ply][1]) sc=79000;
    else sc=hist[p->side][from][to];
  }
  return sc;
}

static int qsearch(const Pos *p, int alpha, int beta, int ply){
  nodes++;
  if((nodes&2047)==0 && now()-t0>hardlim) aborted=1;
  if(aborted) return 0;
  int stand=eval(p);
  if(ply>=MAXPLY-1) return stand;
  if(stand>=beta) return stand;
  if(stand>alpha) alpha=stand;
  int mv[256], sc[256], n=gen(p,mv,1);
  for(int i=0;i<n;i++) sc[i]=mvscore(p,mv[i],0,ply);
  for(int i=0;i<n;i++){
    int b=i; for(int j=i+1;j<n;j++) if(sc[j]>sc[b]) b=j;
    int t=mv[i]; mv[i]=mv[b]; mv[b]=t; t=sc[i]; sc[i]=sc[b]; sc[b]=t;
    Pos q; make(p,mv[i],&q);
    if(attacked(&q,q.ksq[p->side],q.side)) continue;
    int v=-qsearch(&q,-beta,-alpha,ply+1);
    if(aborted) return 0;
    if(v>=beta) return v;
    if(v>alpha) alpha=v;
  }
  return alpha;
}

static int search(const Pos *p, int depth, int alpha, int beta, int ply, int nullok){
  nodes++;
  if((nodes&2047)==0 && now()-t0>hardlim) aborted=1;
  if(aborted) return 0;
  path[ply]=p->h;
  if(ply>0){
    if(p->half>=100) return 0;
    for(int i=ply-2;i>=0 && i>=ply-p->half;i-=2) if(path[i]==p->h) return 0;
  }
  if(ply>=MAXPLY-1) return eval(p);
  int incheck=attacked(p,p->ksq[p->side],!p->side);
  if(incheck && depth<=0 && ply<MAXPLY-10) depth=1;
  if(depth<=0) return qsearch(p,alpha,beta,ply);
  int orig=alpha;
  TT *e=&tt[p->h&(TTN-1)]; int ttm=0;
  if(e->key==p->h){
    ttm=e->move;
    if(e->depth>=depth && ply>0){
      int s=e->score; if(s>30000) s-=ply; else if(s<-30000) s+=ply;
      if(e->flag==0) return s;
      if(e->flag==1 && s>=beta) return s;
      if(e->flag==2 && s<=alpha) return s;
    }
  }
  int st=0;
  if(!incheck && beta-alpha==1 && ply>0){
    st=eval(p);
    if(depth<=2 && st-150*depth>=beta && beta<30000) return st-150*depth;
    if(nullok && depth>=3 && st>=beta){
      int sg=p->side?-1:1, has=0;
      for(int i=0;i<64;i++){ int v=p->b[i]*sg; if(v>=2&&v<=5){has=1;break;} }
      if(has){
        Pos q=*p; q.side=!p->side; q.ep=-1; q.half++;
        q.h=p->h^zside^zep[p->ep<0?0:p->ep+1]^zep[0];
        int v=-search(&q,depth-3,-beta,-beta+1,ply+1,0);
        if(aborted) return 0;
        if(v>=beta) return v>30000?beta:v;
      }
    }
  }
  int mv[256], sc[256], n=gen(p,mv,0);
  for(int i=0;i<n;i++) sc[i]=mvscore(p,mv[i],ttm,ply);
  int best=-INF, bm=0, legal=0;
  for(int i=0;i<n;i++){
    int b=i; for(int j=i+1;j<n;j++) if(sc[j]>sc[b]) b=j;
    int t=mv[i]; mv[i]=mv[b]; mv[b]=t; t=sc[i]; sc[i]=sc[b]; sc[b]=t;
    int m=mv[i];
    Pos q; make(p,m,&q);
    if(attacked(&q,q.ksq[p->side],q.side)) continue;
    legal++;
    int quiet = !p->b[MTO(m)] && !MPRO(m) && !(abs(p->b[MFROM(m)])==6 && (MFROM(m)&7)!=(MTO(m)&7));
    int v;
    if(legal==1) v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    else {
      int red=0;
      if(depth>=3 && legal>4 && quiet && !incheck) red = legal>10?2:1;
      v=-search(&q,depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(!aborted && v>alpha && red) v=-search(&q,depth-1,-alpha-1,-alpha,ply+1,1);
      if(!aborted && v>alpha && v<beta) v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    }
    if(aborted) return 0;
    if(v>best){ best=v; bm=m; }
    if(v>alpha){ alpha=v; }
    if(alpha>=beta){
      if(quiet){
        if(killers[ply][0]!=m){ killers[ply][1]=killers[ply][0]; killers[ply][0]=m; }
        hist[p->side][MFROM(m)][MTO(m)]+=depth*depth;
        if(hist[p->side][MFROM(m)][MTO(m)]>60000) hist[p->side][MFROM(m)][MTO(m)]=60000;
      }
      break;
    }
  }
  if(!legal) return incheck ? -MATE+ply : 0;
  int s=best; if(s>30000) s+=ply; else if(s<-30000) s-=ply;
  e->key=p->h; e->move=bm; e->score=s; e->depth=depth;
  e->flag = best<=orig?2 : best>=beta?1 : 0;
  return best;
}

static int parse(const char *s, Pos *p){
  memset(p,0,sizeof *p);
  int r=7,c=0; const char *x=s;
  for(;*x && *x!=' ';x++){
    if(*x=='/'){ r--; c=0; continue; }
    if(*x=='.'){ c++; continue; }
    int sg = (*x>='A'&&*x<='Z')?1:-1; char u=*x&~32;
    const char *f=strchr(PCH+1,u); if(!f) return 0;
    int t=f-PCH; p->b[r*8+c]=sg*t; if(t==1) p->ksq[sg<0]=r*8+c; c++;
  }
  while(*x==' ') x++;
  p->side = (*x=='I'); x++;
  while(*x==' ') x++;
  p->castle=0;
  for(;*x && *x!=' ';x++){ if(*x=='A')p->castle|=1; if(*x=='H')p->castle|=2; if(*x=='a')p->castle|=4; if(*x=='h')p->castle|=8; }
  while(*x==' ') x++;
  p->ep=-1;
  if(*x>='1'&&*x<='8'){ p->ep=(x[1]-'1')*8+(x[0]-'1'); }
  while(*x && *x!=' ') x++;
  while(*x==' ') x++;
  p->half=atoi(x);
  p->h=hashof(p);
  return 1;
}

static void mstr(int m, char *o){
  int f=MFROM(m), t=MTO(m);
  o[0]='1'+(f&7); o[1]='1'+(f>>3); o[2]='-'; o[3]='1'+(t&7); o[4]='1'+(t>>3); o[5]=0;
  if(MPRO(m)){ o[5]='='; o[6]=PCH[MPRO(m)]; o[7]=0; }
}

int main(int argc, char **argv){
  if(argc<4) return 1;
  initz();
  int analyze = !strcmp(argv[1],"analyze");
  double ms=atof(argv[3]);
  Pos root; if(!parse(argv[2],&root)) return 1;
  tt=calloc(TTN,sizeof(TT));
  t0=now(); softlim=ms*0.33; hardlim=ms*0.85;
  int mv[256], n=gen(&root,mv,0), rm[256], rs[256], nr=0;
  for(int i=0;i<n;i++){
    Pos q; make(&root,mv[i],&q);
    if(attacked(&q,q.ksq[root.side],q.side)) continue;
    rm[nr]=mv[i]; rs[nr]=0; nr++;
  }
  if(!nr) return 0;
  /* initial order by static ordering */
  { int sc[256]; for(int i=0;i<nr;i++) sc[i]=mvscore(&root,rm[i],0,0);
    for(int i=0;i<nr;i++){ int b=i; for(int j=i+1;j<nr;j++) if(sc[j]>sc[b]) b=j;
      int t=rm[i];rm[i]=rm[b];rm[b]=t; t=sc[i];sc[i]=sc[b];sc[b]=t; } }
  for(int depth=1; depth<=60; depth++){
    int ns[256], done=1;
    if(depth>1) { /* enable abort only after depth 1 */ }
    for(int i=0;i<nr;i++){
      Pos q; make(&root,rm[i],&q);
      path[0]=root.h;
      int v=-search(&q,depth-1,-INF,INF,1,1);
      if(aborted){ done=0; break; }
      ns[i]=v;
    }
    if(!done) break;
    /* stable sort desc */
    for(int i=0;i<nr;i++) rs[i]=ns[i];
    for(int i=1;i<nr;i++){ int m=rm[i], s=rs[i], j=i-1;
      while(j>=0 && rs[j]<s){ rm[j+1]=rm[j]; rs[j+1]=rs[j]; j--; }
      rm[j+1]=m; rs[j+1]=s; }
    if(nr==1) break;
    if(now()-t0>softlim) break;
    if(rs[0]>30000 && depth>=6) break;
  }
  char o[16];
  if(analyze){ for(int i=0;i<nr;i++){ mstr(rm[i],o); printf("%s %d\n",o,rs[i]); } }
  else { mstr(rm[0],o); printf("%s\n",o); }
  return 0;
}
