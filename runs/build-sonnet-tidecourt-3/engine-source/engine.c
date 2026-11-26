#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <ctype.h>

typedef struct { int8_t b[64]; int8_t side; uint8_t rights; int8_t ep; int8_t ksq[2]; int clock; uint64_t hash; } Pos;
enum { M=1,C,E,B,S,L };
#define MATE 31500
#define MATEB 31000
#define INF 32500
#define MAXPLY 64

static uint64_t zob[13][64], zside, zrights[16], zep[65];
static uint64_t rs=88172645463325252ULL;
static uint64_t rnd(void){ rs^=rs<<13; rs^=rs>>7; rs^=rs<<17; return rs; }

static double now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec*1000.0+t.tv_nsec/1e6; }
static double t0, hardlim; static int stop; static long nodes;

static void initz(void){
  for(int i=0;i<13;i++)for(int j=0;j<64;j++)zob[i][j]=rnd();
  zside=rnd(); for(int i=0;i<16;i++)zrights[i]=rnd(); for(int i=0;i<65;i++)zep[i]=rnd();
}
static uint64_t fullhash(const Pos*p){
  uint64_t h=0; for(int i=0;i<64;i++) if(p->b[i]) h^=zob[p->b[i]+6][i];
  if(p->side) h^=zside; h^=zrights[p->rights]; h^=zep[p->ep<0?64:p->ep]; return h;
}

static const int kdx[8]={1,1,1,0,0,-1,-1,-1}, kdy[8]={1,0,-1,1,-1,1,0,-1};
static const int cdx[8]={1,1,-1,-1,2,2,-2,-2}, cdy[8]={2,-2,2,-2,1,-1,1,-1};
static const int odx[4]={1,-1,0,0}, ody[4]={0,0,1,-1};
static const int ddx[4]={1,1,-1,-1}, ddy[4]={1,-1,1,-1};

/* is sq attacked by side 'by' (0 Pearl, 1 Ink) */
static int attacked(const Pos*p,int sq,int by){
  int sc=by?-1:1, c=sq&7, r=sq>>3;
  int pr=r-sc;
  if(pr>=0&&pr<8){
    if(c>0&&p->b[pr*8+c-1]==sc*M) return 1;
    if(c<7&&p->b[pr*8+c+1]==sc*M) return 1;
  }
  for(int i=0;i<8;i++){
    int x=c+cdx[i], y=r+cdy[i];
    if(x>=0&&x<8&&y>=0&&y<8&&p->b[y*8+x]==sc*C) return 1;
    x=c+kdx[i]; y=r+kdy[i];
    if(x>=0&&x<8&&y>=0&&y<8&&p->b[y*8+x]==sc*L) return 1;
  }
  for(int i=0;i<4;i++){
    int x=c+odx[i], y=r+ody[i];
    while(x>=0&&x<8&&y>=0&&y<8){ int v=p->b[y*8+x]; if(v){ if(v==sc*B||v==sc*S) return 1; break;} x+=odx[i]; y+=ody[i]; }
    x=c+ddx[i]; y=r+ddy[i];
    while(x>=0&&x<8&&y>=0&&y<8){ int v=p->b[y*8+x]; if(v){ if(v==sc*E||v==sc*S) return 1; break;} x+=ddx[i]; y+=ddy[i]; }
  }
  return 0;
}

#define ADD(f,t,pr,fl) mv[n++]=(f)|((t)<<6)|((pr)<<12)|((fl)<<16)
static int gen(const Pos*p,int*mv,int caps){
  int n=0, s=p->side?-1:1;
  for(int sq=0;sq<64;sq++){
    int pc=p->b[sq]; if(pc*s<=0) continue;
    int t=pc*s, c=sq&7, r=sq>>3;
    if(t==M){
      int fr=r+s, prom=(fr==7||fr==0), to=sq+8*s;
      if(!p->b[to]){
        if(prom){ for(int k=C;k<=S;k++) ADD(sq,to,k,0); }
        else if(!caps){
          ADD(sq,to,0,0);
          if(r==(s>0?1:6) && !p->b[to+8*s]) ADD(sq,to+8*s,0,0);
        }
      }
      for(int dc=-1;dc<=1;dc+=2){
        int nc=c+dc; if(nc<0||nc>7) continue;
        int tt=fr*8+nc; int v=p->b[tt]*s;
        if(v<0){ if(prom){ for(int k=C;k<=S;k++) ADD(sq,tt,k,0);} else ADD(sq,tt,0,0); }
        else if(v==0 && tt==p->ep && p->b[tt-8*s]==-s*M) ADD(sq,tt,0,1);
      }
    } else if(t==C||t==L){
      for(int i=0;i<8;i++){
        int x,y;
        if(t==C){x=c+cdx[i];y=r+cdy[i];} else {x=c+kdx[i];y=r+kdy[i];}
        if(x<0||x>7||y<0||y>7) continue;
        int v=p->b[y*8+x]*s; if(v>0) continue; if(caps&&v==0) continue;
        ADD(sq,y*8+x,0,0);
      }
    } else {
      int doO=(t==B||t==S), doD=(t==E||t==S);
      for(int pass=0;pass<2;pass++){
        if(pass==0&&!doO) continue; if(pass==1&&!doD) continue;
        const int*dx=pass?ddx:odx,*dy=pass?ddy:ody;
        for(int i=0;i<4;i++){
          int x=c+dx[i], y=r+dy[i];
          while(x>=0&&x<8&&y>=0&&y<8){
            int v=p->b[y*8+x]*s;
            if(v>0) break;
            if(v<0){ ADD(sq,y*8+x,0,0); break; }
            if(!caps) ADD(sq,y*8+x,0,0);
            x+=dx[i]; y+=dy[i];
          }
        }
      }
    }
  }
  if(!caps){
    int base=s>0?0:56, ka=s>0?1:4, kh=s>0?2:8, en=!p->side?1:0; (void)en;
    int ks=base+4;
    if(p->b[ks]==s*L && (p->rights&(ka|kh)) && !attacked(p,ks,!p->side)){
      if((p->rights&ka)&&p->b[base]==s*B&&!p->b[base+1]&&!p->b[base+2]&&!p->b[base+3]
         &&!attacked(p,base+3,!p->side)&&!attacked(p,base+2,!p->side)) ADD(ks,base+2,0,2);
      if((p->rights&kh)&&p->b[base+7]==s*B&&!p->b[base+5]&&!p->b[base+6]
         &&!attacked(p,base+5,!p->side)&&!attacked(p,base+6,!p->side)) ADD(ks,base+6,0,2);
    }
  }
  return n;
}

static const uint8_t rmask[64]={
 [0]=1,[7]=2,[4]=3,[56]=4,[63]=8,[60]=12};

static void make(const Pos*p,Pos*q,int m){
  *q=*p;
  int from=m&63,to=(m>>6)&63,pr=(m>>12)&15,fl=(m>>16)&3;
  int pc=p->b[from],cap=p->b[to],s=pc>0?1:-1;
  uint64_t h=p->hash^zrights[p->rights]^zep[p->ep<0?64:p->ep]^zside;
  h^=zob[pc+6][from]; if(cap) h^=zob[cap+6][to];
  int np=pr?s*pr:pc;
  q->b[from]=0; q->b[to]=np; h^=zob[np+6][to];
  int mover=pc>0?0:1;
  if(fl==1){ int cs=to-8*s; h^=zob[q->b[cs]+6][cs]; q->b[cs]=0; cap=1; }
  if(abs(pc)==L){
    q->ksq[mover]=to;
    if(fl==2){
      int rf,rt; if(to>from){rf=from+3;rt=from+1;} else {rf=from-4;rt=from-1;}
      int rp=q->b[rf]; h^=zob[rp+6][rf]; h^=zob[rp+6][rt]; q->b[rf]=0; q->b[rt]=rp;
    }
  }
  q->rights=p->rights&~(rmask[from]|rmask[to]);
  if(abs(pc)==M&&abs(to-from)==16) q->ep=(from+to)/2; else q->ep=-1;
  q->clock=(cap||abs(pc)==M)?0:p->clock+1;
  q->side=!p->side;
  h^=zrights[q->rights]^zep[q->ep<0?64:q->ep];
  q->hash=h;
}

static int parse(const char*str,Pos*p){
  memset(p,0,sizeof *p); p->ep=-1;
  const char*c=str; int row=7,col=0;
  while(*c&&*c!=' '){
    if(*c=='/'){row--;col=0;}
    else if(*c!='.'){
      int t=0; switch(tolower(*c)){case 'm':t=M;break;case 'c':t=C;break;case 'e':t=E;break;case 'b':t=B;break;case 's':t=S;break;case 'l':t=L;break;}
      int v=isupper(*c)?t:-t; p->b[row*8+col]=v; if(t==L)p->ksq[v<0]=row*8+col; col++;
    } else col++;
    c++;
  }
  while(*c==' ')c++; p->side=(*c=='I'); while(*c&&*c!=' ')c++; while(*c==' ')c++;
  while(*c&&*c!=' '){ if(*c=='A')p->rights|=1; if(*c=='H')p->rights|=2; if(*c=='a')p->rights|=4; if(*c=='h')p->rights|=8; c++; }
  while(*c==' ')c++;
  if(*c&&*c!='-'){ p->ep=(c[1]-'1')*8+(c[0]-'1'); } while(*c&&*c!=' ')c++; while(*c==' ')c++;
  p->clock=atoi(c);
  p->hash=fullhash(p); return 1;
}

static void mstr(int m,char*o){
  int f=m&63,t=(m>>6)&63,pr=(m>>12)&15;
  o[0]='1'+(f&7);o[1]='1'+(f>>3);o[2]='-';o[3]='1'+(t&7);o[4]='1'+(t>>3);
  if(pr){o[5]='=';o[6]="?MCEBSL"[pr]; o[6]=" MCEBSL"[pr]; o[7]=0;} else o[5]=0;
}

/* evaluation */
static const int advv[8]={0,0,6,14,28,50,90,0};
static int eval(const Pos*p){
  int sc[2]={0,0}, mat[2]={0,0}, nm=0, np=0;
  for(int sq=0;sq<64;sq++){
    int pc=p->b[sq]; if(!pc) continue;
    int si=pc<0, t=si?-pc:pc, c=sq&7, r=sq>>3, rr=si?7-r:r;
    int fd=c>3?c-4:3-c, cd=fd+(r>3?r-4:3-r), v=0;
    switch(t){
      case M: v=100+advv[rr]; if(rr<=4) v+=(3-fd)*2; nm++; break;
      case C: v=300+4*(6-cd); mat[si]+=300; np++; break;
      case E: v=280+2*(6-cd); mat[si]+=280; np++; break;
      case B: v=500; mat[si]+=500; np++; break;
      case S: v=900+(6-cd); mat[si]+=900; np++; break;
    }
    sc[si]+=v;
  }
  if(nm==0 && mat[0]+mat[1]<=300) return 0;
  int eg=(mat[0]+mat[1])<1800;
  int ks[2]={p->ksq[0],p->ksq[1]}, kcd[2];
  for(int i=0;i<2;i++){
    int c=ks[i]&7,r=ks[i]>>3,rr=i?7-r:r;
    int fd=c>3?c-4:3-c; kcd[i]=fd+(r>3?r-4:3-r);
    if(eg) sc[i]+=8*(6-kcd[i]);
    else { sc[i]-=25*rr; if(rr==0&&(c==2||c==6)) sc[i]+=30; }
  }
  if(eg){
    for(int i=0;i<2;i++){
      int o=!i;
      if(mat[i]>mat[o]+250){
        int dx=abs((ks[0]&7)-(ks[1]&7)), dy=abs((ks[0]>>3)-(ks[1]>>3));
        sc[i]+=10*kcd[o]+(14-dx-dy)*4;
      }
    }
  }
  int v=sc[0]-sc[1]+10;
  return p->side?-v:v;
}

/* TT */
typedef struct { uint64_t key; int16_t score; int8_t depth; uint8_t flag; int move; } TTE;
#define TTBITS 21
static TTE*tt;
static int killer[MAXPLY][2];
static int hist[2][4096];
static uint64_t path[MAXPLY+4];
static const int pv[7]={0,100,300,280,500,900,0};

static int mscore(const Pos*p,int m,int ttm,int ply){
  if(m==ttm) return 1000000;
  int f=m&63,t=(m>>6)&63,pr=(m>>12)&15, v=abs(p->b[t]), a=abs(p->b[f]);
  int s=0;
  if(v||((m>>16)&3)==1) s=100000+pv[v?v:1]*16-pv[a]/16;
  if(pr) s+=90000+pv[pr];
  if(s) return s;
  if(m==killer[ply][0]) return 90000;
  if(m==killer[ply][1]) return 89000;
  return hist[p->side][f*64+t];
}

static void sortmoves(const Pos*p,int*mv,int*sc,int n,int ttm,int ply){
  for(int i=0;i<n;i++) sc[i]=mscore(p,mv[i],ttm,ply);
}
static inline void pick(int*mv,int*sc,int n,int i){
  int b=i; for(int j=i+1;j<n;j++) if(sc[j]>sc[b]) b=j;
  if(b!=i){int t=mv[i];mv[i]=mv[b];mv[b]=t;t=sc[i];sc[i]=sc[b];sc[b]=t;}
}

static void chk(void){ if(now()>hardlim) stop=1; }

static int qsearch(const Pos*p,int alpha,int beta,int ply){
  nodes++; if((nodes&2047)==0) chk(); if(stop) return 0;
  int st=eval(p);
  if(ply>=MAXPLY-1) return st;
  if(st>=beta) return st;
  if(st>alpha) alpha=st;
  int mv[256],sc[256]; int n=gen(p,mv,1);
  sortmoves(p,mv,sc,n,0,ply);
  int best=st;
  for(int i=0;i<n;i++){
    pick(mv,sc,n,i);
    Pos q; make(p,&q,mv[i]);
    if(attacked(&q,q.ksq[p->side],q.side)) continue;
    int v=-qsearch(&q,-beta,-alpha,ply+1);
    if(stop) return 0;
    if(v>best){best=v; if(v>alpha){alpha=v; if(v>=beta) return v;}}
  }
  return best;
}

static int search(const Pos*p,int depth,int alpha,int beta,int ply,int allownull){
  nodes++; if((nodes&2047)==0) chk(); if(stop) return 0;
  path[ply]=p->hash;
  if(ply>0){
    if(p->clock>=100) return 0;
    int lim=ply-p->clock; if(lim<0)lim=0;
    for(int i=ply-2;i>=lim;i-=2) if(path[i]==p->hash) return 0;
  }
  if(ply>=MAXPLY-1) return eval(p);
  int inchk=attacked(p,p->ksq[p->side],!p->side);
  if(inchk) depth++;
  if(depth<=0) return qsearch(p,alpha,beta,ply);
  int alpha0=alpha, ttm=0;
  TTE*e=&tt[p->hash&((1<<TTBITS)-1)];
  if(e->key==p->hash){
    ttm=e->move;
    if(e->depth>=depth && ply>0){
      int sc=e->score; if(sc>MATEB-100) sc-=ply; else if(sc<-MATEB+100) sc+=ply;
      if(e->flag==0) return sc;
      if(e->flag==1&&sc>=beta) return sc;
      if(e->flag==2&&sc<=alpha) return sc;
    }
  }
  if(!inchk&&allownull&&depth>=3&&beta<MATEB&&beta-alpha==1){
    int hasp=0; int s=p->side?-1:1;
    for(int i=0;i<64;i++){int v=p->b[i]*s; if(v>=C&&v<=S){hasp=1;break;}}
    if(hasp && eval(p)>=beta){
      Pos q=*p; q.side=!p->side; q.hash=p->hash^zside^zep[p->ep<0?64:p->ep]^zep[64]; q.ep=-1;
      int v=-search(&q,depth-3,-beta,-beta+1,ply+1,0);
      if(stop) return 0;
      if(v>=beta) return v<MATEB?v:beta;
    }
  }
  int mv[256],sc[256]; int n=gen(p,mv,0);
  sortmoves(p,mv,sc,n,ttm,ply);
  int legal=0,best=-INF,bm=0;
  for(int i=0;i<n;i++){
    pick(mv,sc,n,i);
    Pos q; make(p,&q,mv[i]);
    if(attacked(&q,q.ksq[p->side],q.side)) continue;
    legal++;
    int quiet=!p->b[(mv[i]>>6)&63]&&!(mv[i]>>12&15)&&((mv[i]>>16)&3)!=1;
    int v;
    if(legal==1) v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    else {
      int red=(legal>4&&depth>=3&&!inchk&&quiet)?1:0;
      v=-search(&q,depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(!stop&&v>alpha&&red) v=-search(&q,depth-1,-alpha-1,-alpha,ply+1,1);
      if(!stop&&v>alpha&&v<beta) v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    }
    if(stop) return 0;
    if(v>best){best=v;bm=mv[i]; if(v>alpha){alpha=v; if(v>=beta){
      if(quiet){ if(killer[ply][0]!=mv[i]){killer[ply][1]=killer[ply][0];killer[ply][0]=mv[i];}
        hist[p->side][(mv[i]&63)*64+((mv[i]>>6)&63)]+=depth*depth; if(hist[p->side][(mv[i]&63)*64+((mv[i]>>6)&63)]>80000) for(int k=0;k<4096;k++)hist[p->side][k]/=2; }
      break; }}}
  }
  if(!legal) return inchk?-(MATE-ply):0;
  int store=best; if(store>MATEB-100) store+=ply; else if(store<-MATEB+100) store-=ply;
  e->key=p->hash; e->score=store; e->depth=depth; e->move=bm;
  e->flag=best>=beta?1:(best<=alpha0?2:0);
  return best;
}

int main(int argc,char**argv){
  if(argc<4) return 1;
  int analyze=!strcmp(argv[1],"analyze");
  double ms=atof(argv[3]);
  t0=now(); hardlim=t0+ms*0.8-30; if(hardlim<t0+20) hardlim=t0+20;
  double soft=t0+ms*0.5;
  initz();
  Pos root; parse(argv[2],&root);
  tt=calloc((size_t)1<<TTBITS,sizeof(TTE));
  int mv[256],pm[256],n=gen(&root,pm,0),nl=0;
  for(int i=0;i<n;i++){ Pos q; make(&root,&q,pm[i]); if(!attacked(&q,q.ksq[root.side],q.side)) mv[nl++]=pm[i]; }
  if(!nl) return 0;
  int score[256],ns[256],order[256];
  {int sc[256]; sortmoves(&root,mv,sc,nl,0,0);
   for(int i=0;i<nl;i++){ pick(mv,sc,nl,i);} }
  for(int i=0;i<nl;i++) score[i]=0;
  path[0]=root.hash;
  for(int d=1;d<=60;d++){
    int done=1;
    for(int i=0;i<nl;i++){
      Pos q; make(&root,&q,mv[i]); int v;
      if(d>=4){
        int lo=score[i]-40, hi=score[i]+40;
        v=-search(&q,d-1,-hi,-lo,1,1);
        if(!stop&&(v<=lo||v>=hi)) v=-search(&q,d-1,-INF,INF,1,1);
      } else v=-search(&q,d-1,-INF,INF,1,1);
      if(stop){done=0;break;}
      ns[i]=v;
    }
    if(!done) break;
    memcpy(score,ns,sizeof(int)*nl);
    for(int i=1;i<nl;i++){ int m=mv[i],s=score[i],j=i-1; while(j>=0&&score[j]<s){mv[j+1]=mv[j];score[j+1]=score[j];j--;} mv[j+1]=m;score[j+1]=s; }
    if(d>=3) stop=0;
    if(now()>soft||nodes>(long)(ms*900)) break;
    if(score[0]>MATEB&&d>=6) break;
    if(nl==1&&d>=4) break;
    if(d>=3) hardlim=hardlim; 
  }
  (void)order; if(getenv("TD_DEBUG")) fprintf(stderr,"nodes %ld time %.0f\n",nodes,now()-t0);
  char o[16];
  for(int i=0;i<(analyze?nl:1);i++){
    mstr(mv[i],o);
    if(analyze) printf("%s %d\n",o,score[i]); else printf("%s\n",o);
  }
  return 0;
}
