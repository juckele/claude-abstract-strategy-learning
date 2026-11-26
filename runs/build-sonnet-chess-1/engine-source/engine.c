#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef uint64_t U64;
typedef struct { int bd[64]; int side, castle, ep, half, ksq[2]; U64 hash; } Pos;
static U64 zp[16][64], zc[16], zep[65], zside;
static const int val[7]={0,100,320,330,500,900,0};
static const int dr[8]={1,1,-1,-1,2,2,-2,-2}, df[8]={2,-2,2,-2,1,-1,1,-1};
static const int kr[8]={1,1,1,0,0,-1,-1,-1}, kf[8]={1,0,-1,1,-1,1,0,-1};
static int castmask[64];
static U64 rng=88172645463325252ULL;
static U64 rnd(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}

static const int PST[7][64]={{0},
{0,0,0,0,0,0,0,0,50,50,50,50,50,50,50,50,10,10,20,30,30,20,10,10,5,5,10,25,25,10,5,5,0,0,0,20,20,0,0,0,5,-5,-10,0,0,-10,-5,5,5,10,10,-20,-20,10,10,5,0,0,0,0,0,0,0,0},
{-50,-40,-30,-30,-30,-30,-40,-50,-40,-20,0,0,0,0,-20,-40,-30,0,10,15,15,10,0,-30,-30,5,15,20,20,15,5,-30,-30,0,15,20,20,15,0,-30,-30,5,10,15,15,10,5,-30,-40,-20,0,5,5,0,-20,-40,-50,-40,-30,-30,-30,-30,-40,-50},
{-20,-10,-10,-10,-10,-10,-10,-20,-10,0,0,0,0,0,0,-10,-10,0,5,10,10,5,0,-10,-10,5,5,10,10,5,5,-10,-10,0,10,10,10,10,0,-10,-10,10,10,10,10,10,10,-10,-10,5,0,0,0,0,5,-10,-20,-10,-10,-10,-10,-10,-10,-20},
{0,0,0,0,0,0,0,0,5,10,10,10,10,10,10,5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,-5,0,0,0,0,0,0,-5,0,0,0,5,5,0,0,0},
{-20,-10,-10,-5,-5,-10,-10,-20,-10,0,0,0,0,0,0,-10,-10,0,5,5,5,5,0,-10,-5,0,5,5,5,5,0,-5,0,0,5,5,5,5,0,-5,-10,5,5,5,5,5,0,-10,-10,0,5,0,0,0,0,-10,-20,-10,-10,-5,-5,-10,-10,-20},
{-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-30,-40,-40,-50,-50,-40,-40,-30,-20,-30,-30,-40,-40,-30,-30,-20,-10,-20,-20,-20,-20,-20,-20,-10,20,20,0,0,0,0,20,20,20,30,10,0,0,10,30,20}};
static const int KEG[64]={-50,-40,-30,-20,-20,-30,-40,-50,-30,-20,-10,0,0,-10,-20,-30,-30,-10,20,30,30,20,-10,-30,-30,-10,30,40,40,30,-10,-30,-30,-10,30,40,40,30,-10,-30,-30,-10,20,30,30,20,-10,-30,-30,-30,0,0,0,0,-30,-30,-50,-30,-30,-30,-30,-30,-30,-50};

static void init(void){
  for(int i=0;i<16;i++)for(int j=0;j<64;j++)zp[i][j]=rnd();
  for(int i=0;i<16;i++)zc[i]=rnd();
  for(int i=0;i<65;i++)zep[i]=rnd();
  zside=rnd();
  for(int i=0;i<64;i++)castmask[i]=15;
  castmask[4]=~3&15;castmask[0]=~2&15;castmask[7]=~1&15;
  castmask[60]=~12&15;castmask[56]=~8&15;castmask[63]=~4&15;
}
static U64 calchash(const Pos*p){
  U64 h=0;for(int i=0;i<64;i++)if(p->bd[i])h^=zp[p->bd[i]][i];
  h^=zc[p->castle];h^=zep[p->ep<0?64:p->ep];if(p->side)h^=zside;return h;}

static int attacked(const Pos*p,int sq,int by){
  int r=sq>>3,f=sq&7,c=by<<3;
  // pawns
  int pr=by?r+1:r-1;
  if(pr>=0&&pr<8){ if(f>0&&p->bd[pr*8+f-1]==(c|1))return 1; if(f<7&&p->bd[pr*8+f+1]==(c|1))return 1;}
  for(int i=0;i<8;i++){
    int rr=r+dr[i],ff=f+df[i];
    if(rr>=0&&rr<8&&ff>=0&&ff<8&&p->bd[rr*8+ff]==(c|2))return 1;
    rr=r+kr[i];ff=f+kf[i];
    if(rr>=0&&rr<8&&ff>=0&&ff<8&&p->bd[rr*8+ff]==(c|6))return 1;
  }
  for(int i=0;i<8;i++){
    int rr=r,ff=f;
    for(;;){rr+=kr[i];ff+=kf[i];if(rr<0||rr>7||ff<0||ff>7)break;
      int x=p->bd[rr*8+ff];if(!x)continue;
      if((x>>3)==by){int t=x&7;
        if(t==5)return 1;
        if(t==4&&(kr[i]==0||kf[i]==0))return 1;
        if(t==3&&kr[i]!=0&&kf[i]!=0)return 1;}
      break;}
  }
  return 0;
}
static inline int incheck(const Pos*p){return attacked(p,p->ksq[p->side],p->side^1);}

#define MV(f,t,pr) ((f)|((t)<<6)|((pr)<<12))
static int gen(const Pos*p,int*mv,int caps){
  int n=0,s=p->side;
  for(int sq=0;sq<64;sq++){
    int x=p->bd[sq];if(!x||(x>>3)!=s)continue;
    int t=x&7,r=sq>>3,f=sq&7;
    if(t==1){
      int d=s?-8:8,st=s?6:1,pr=s?0:7;
      int to=sq+d;
      if(!p->bd[to]){
        if((to>>3)==pr){mv[n++]=MV(sq,to,5);if(!caps){mv[n++]=MV(sq,to,4);mv[n++]=MV(sq,to,3);mv[n++]=MV(sq,to,2);}}
        else if(!caps){mv[n++]=MV(sq,to,0);if(r==st&&!p->bd[to+d])mv[n++]=MV(sq,to+d,0);}
      }
      for(int k=-1;k<=1;k+=2){
        int ff=f+k;if(ff<0||ff>7)continue;int t2=to-f+ff;
        int y=p->bd[t2];
        if((y&&(y>>3)!=s)||t2==p->ep){
          if((to>>3)==pr){mv[n++]=MV(sq,t2,5);mv[n++]=MV(sq,t2,4);mv[n++]=MV(sq,t2,3);mv[n++]=MV(sq,t2,2);}
          else mv[n++]=MV(sq,t2,0);}
      }
    } else if(t==2||t==6){
      for(int i=0;i<8;i++){
        int rr,ff;
        if(t==2){rr=r+dr[i];ff=f+df[i];}else{rr=r+kr[i];ff=f+kf[i];}
        if(rr<0||rr>7||ff<0||ff>7)continue;
        int y=p->bd[rr*8+ff];
        if(y&&(y>>3)==s)continue;
        if(caps&&!y)continue;
        mv[n++]=MV(sq,rr*8+ff,0);
      }
      if(t==6&&!caps){
        int b=s?56:0,e=b+4;
        if(sq==e){
          if((p->castle&(s?4:1))&&!p->bd[b+5]&&!p->bd[b+6]&&p->bd[b+7]==((s<<3)|4)&&
             !attacked(p,e,s^1)&&!attacked(p,b+5,s^1)&&!attacked(p,b+6,s^1))mv[n++]=MV(e,b+6,0);
          if((p->castle&(s?8:2))&&!p->bd[b+3]&&!p->bd[b+2]&&!p->bd[b+1]&&p->bd[b]==((s<<3)|4)&&
             !attacked(p,e,s^1)&&!attacked(p,b+3,s^1)&&!attacked(p,b+2,s^1))mv[n++]=MV(e,b+2,0);
        }
      }
    } else {
      for(int i=0;i<8;i++){
        int diag=kr[i]&&kf[i];
        if(t==3&&!diag)continue; if(t==4&&diag)continue;
        int rr=r,ff=f;
        for(;;){rr+=kr[i];ff+=kf[i];if(rr<0||rr>7||ff<0||ff>7)break;
          int y=p->bd[rr*8+ff];
          if(y){ if((y>>3)!=s)mv[n++]=MV(sq,rr*8+ff,0); break;}
          if(!caps)mv[n++]=MV(sq,rr*8+ff,0);}
      }
    }
  }
  return n;
}
static int make(const Pos*p,Pos*q,int m){
  int from=m&63,to=(m>>6)&63,pr=m>>12;
  *q=*p;
  int x=p->bd[from],cap=p->bd[to],t=x&7,s=p->side;
  U64 h=p->hash^zc[p->castle]^zep[p->ep<0?64:p->ep];
  h^=zp[x][from];if(cap)h^=zp[cap][to];
  q->bd[from]=0;
  int nx=pr?((s<<3)|pr):x;
  q->bd[to]=nx;h^=zp[nx][to];
  q->half=p->half+1;if(t==1||cap)q->half=0;
  q->ep=-1;
  if(t==1){
    if(to==p->ep&&!cap){int cs=s?to+8:to-8;h^=zp[q->bd[cs]][cs];q->bd[cs]=0;}
    if(abs(to-from)==16)q->ep=(from+to)/2;
  }
  if(t==6){q->ksq[s]=to;
    if(to-from==2){int rf=from+3,rt=from+1;int rk=q->bd[rf];h^=zp[rk][rf]^zp[rk][rt];q->bd[rt]=rk;q->bd[rf]=0;}
    else if(from-to==2){int rf=from-4,rt=from-1;int rk=q->bd[rf];h^=zp[rk][rf]^zp[rk][rt];q->bd[rt]=rk;q->bd[rf]=0;}
  }
  q->castle=p->castle&castmask[from]&castmask[to];
  q->side=s^1;
  h^=zc[q->castle]^zep[q->ep<0?64:q->ep]^zside;
  q->hash=h;
  return !attacked(q,q->ksq[s],s^1);
}

static int eval(const Pos*p){
  int sc[2]={0,0},npm[2]={0,0},minors=0,pawns=0,bish[2]={0,0};
  int pf[2][8]={{0}};int pcs[2][8]={{0}};
  for(int i=0;i<64;i++){int x=p->bd[i];if(!x)continue;int c=x>>3,t=x&7;
    if(t==1){pawns++;}
  }
  int phase=0;
  for(int i=0;i<64;i++){int x=p->bd[i];if(!x)continue;int c=x>>3,t=x&7;
    if(t>=2&&t<=5){phase+=(t==5?4:t==4?2:1);npm[c]+=val[t];if(t<4)minors++;if(t==3)bish[c]++;}
    if(t==1){pcs[c][i&7]++;}
  }
  if(phase>24)phase=24;
  if(!pawns&&npm[0]+npm[1]<=330)return 0;
  int wk=-1,bk=-1;
  for(int i=0;i<64;i++){int x=p->bd[i];if(!x)continue;int c=x>>3,t=x&7;
    int idx=c?i:(7-(i>>3))*8+(i&7);
    int v=val[t];
    if(t==6){v=(PST[6][idx]*phase+KEG[idx]*(24-phase))/24;}
    else v+=PST[t][idx];
    if(t==1){
      int r=i>>3,f=i&7,pass=1;
      for(int d=-1;d<=1&&pass;d++){int ff=f+d;if(ff<0||ff>7)continue;
        for(int rr=c?r-1:r+1;rr>=0&&rr<8;rr+=c?-1:1){if(p->bd[rr*8+ff]==(((c^1)<<3)|1)){pass=0;break;}}}
      int adv=c?7-r:r;
      if(pass)v+=(adv*adv*3+adv*5)*(24+(24-phase))/48+ (adv>=4?10:0);
      if(pcs[c][f]>1)v-=12;
      if((f==0||!pcs[c][f-1])&&(f==7||!pcs[c][f+1]))v-=10;
    }
    if(t==4){int f=i&7;int open=1;for(int rr=0;rr<8;rr++){int y=p->bd[rr*8+f];if((y&7)==1&&(y>>3)==c){open=0;break;}}if(open)v+=12;}
    sc[c]+=v;
  }
  sc[0]+=(bish[0]>1)*30;sc[1]+=(bish[1]>1)*30;
  int score=sc[0]-sc[1];
  // mop-up
  for(int c=0;c<2;c++){
    int adv=npm[c]-npm[c^1];
    if(adv>=300&&!(pawns>0&&npm[c^1]>0&&0)){
      int ek=p->ksq[c^1],mk=p->ksq[c];
      int er=ek>>3,ef=ek&7;
      int cd=(er>3?er-3:4-er)+(ef>3?ef-3:4-ef);
      int dist=abs((ek>>3)-(mk>>3))+abs((ek&7)-(mk&7));
      int b=(cd*12+(14-dist)*6)*(24-phase)/24;
      if(!pawns||adv>=500)score+=c?-b:b;
    }
  }
  score+=0;
  score=p->side?-score:score;
  return score+10;
}

typedef struct{U64 key;int score,move;short depth;char flag;}TT;
#define TTN (1<<21)
static TT*tt;
#define NPMS 3000
#define INF 32500
#define MATE 32000
static double tstart,tlimit;static int stop,hardstop;static long nodes,nodelimit=1L<<60;
static U64 path[256];
static int killer[256][2];static int hist[2][64][64];
static int rootrep=0;

static inline int mvscore(const Pos*p,int m,int ttm,int ply){
  if(m==ttm)return 1<<30;
  int from=m&63,to=(m>>6)&63,pr=m>>12;
  int cap=p->bd[to];int t=p->bd[from]&7;
  int s=0;
  if(cap||(t==1&&to==p->ep))s=100000+val[cap?cap&7:1]*16-val[t]/10*1;
  else if(m==killer[ply][0])s=90000;
  else if(m==killer[ply][1])s=89000;
  else s=hist[p->side][from][to];
  if(pr)s+=val[pr]*8+(pr==5?200000:0);
  return s;
}
static void sortmoves(const Pos*p,int*mv,int n,int ttm,int ply,int*sc){
  for(int i=0;i<n;i++)sc[i]=mvscore(p,mv[i],ttm,ply);
}
static inline void pick(int*mv,int*sc,int n,int i){
  int b=i;for(int j=i+1;j<n;j++)if(sc[j]>sc[b])b=j;
  if(b!=i){int t=mv[i];mv[i]=mv[b];mv[b]=t;t=sc[i];sc[i]=sc[b];sc[b]=t;}
}
static void chk(void){
  if((nodes&2047)==0&&!hardstop){ if(nodes>nodelimit||now()-tstart>tlimit)stop=1; }
}
static int qsearch(const Pos*p,int alpha,int beta,int ply){
  nodes++;chk();if(stop)return 0;
  int st=eval(p);
  if(ply>=120)return st;
  if(st>=beta)return st;
  if(st>alpha)alpha=st;
  int mv[256],sc[256];int n=gen(p,mv,1);
  sortmoves(p,mv,n,0,ply,sc);
  for(int i=0;i<n;i++){
    pick(mv,sc,n,i);
    Pos q;if(!make(p,&q,mv[i]))continue;
    int v=-qsearch(&q,-beta,-alpha,ply+1);
    if(stop)return 0;
    if(v>=beta)return v;
    if(v>alpha)alpha=v;
  }
  return alpha;
}
static int search(const Pos*p,int depth,int alpha,int beta,int ply,int nullok){
  nodes++;chk();if(stop)return 0;
  path[ply]=p->hash;
  if(ply>0){
    if(p->half>=100)return 0;
    for(int i=ply-2;i>=0&&i>=ply-p->half;i-=2)if(path[i]==p->hash)return 0;
  }
  int chk_=incheck(p);
  if(chk_)depth++;
  if(depth<=0)return qsearch(p,alpha,beta,ply);
  if(ply>=120)return eval(p);
  int a0=alpha;
  TT*e=&tt[p->hash&(TTN-1)];int ttm=0;
  if(e->key==p->hash){
    ttm=e->move;
    if(e->depth>=depth&&ply>0){
      int s=e->score;if(s>MATE-200)s-=ply;else if(s<-MATE+200)s+=ply;
      if(e->flag==0)return s;
      if(e->flag==1&&s>=beta)return s;
      if(e->flag==2&&s<=alpha)return s;
    }
  }
  int pv=beta-alpha>1;
  int st=0;
  if(!chk_){
    st=eval(p);
    if(!pv&&depth<=3&&st-120*depth>=beta&&beta<MATE-200&&beta>-MATE+200)return st-120*depth;
    if(!pv&&nullok&&depth>=3&&st>=beta){
      int np=0;for(int i=0;i<64;i++){int x=p->bd[i];if((x>>3)==p->side&&(x&7)>1&&(x&7)<6)np++;}
      if(np){
        Pos q=*p;q.side^=1;q.hash^=zside^zep[p->ep<0?64:p->ep]^zep[64];q.ep=-1;q.half=0;
        int R=2+depth/4;
        int v=-search(&q,depth-1-R,-beta,-beta+1,ply+1,0);
        if(stop)return 0;
        if(v>=beta)return v>MATE-200?beta:v;
      }
    }
  }
  int mv[256],sc[256];int n=gen(p,mv,0);
  sortmoves(p,mv,n,ttm,ply,sc);
  int best=-INF,bm=0,legal=0;
  for(int i=0;i<n;i++){
    pick(mv,sc,n,i);
    Pos q;if(!make(p,&q,mv[i]))continue;
    legal++;
    int quiet=!p->bd[(mv[i]>>6)&63]&&!(mv[i]>>12)&&!((p->bd[mv[i]&63]&7)==1&&((mv[i]>>6)&63)==p->ep);
    int v;
    int ext=0;
    if(legal==1)v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    else{
      int red=0;
      if(depth>=3&&legal>=4&&quiet&&!chk_){red=1+(legal>8)+(depth>6);}
      if(!pv&&quiet&&!chk_&&depth<=2&&legal>8+depth*4&&st+150*depth<alpha&&best>-MATE+200){continue;}
      v=-search(&q,depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(!stop&&v>alpha&&(red||v<beta))v=-search(&q,depth-1,-beta,-alpha,ply+1,1);
    }
    (void)ext;
    if(stop)return 0;
    if(v>best){best=v;bm=mv[i];
      if(v>alpha){alpha=v;
        if(v>=beta){
          if(quiet){if(killer[ply][0]!=mv[i]){killer[ply][1]=killer[ply][0];killer[ply][0]=mv[i];}
            int b=depth*depth;int*h=&hist[p->side][mv[i]&63][(mv[i]>>6)&63];*h+=b;if(*h>80000)*h=80000;}
          break;}
      }
    }
  }
  if(!legal)return chk_?-MATE+ply:0;
  e->key=p->hash;e->move=bm;e->depth=depth;
  int s=best;if(s>MATE-200)s+=ply;else if(s<-MATE+200)s-=ply;
  e->score=s;e->flag=best>=beta?1:(best<=a0?2:0);
  return best;
}

static void fen(Pos*p,const char*s){
  memset(p,0,sizeof*p);p->ep=-1;
  int r=7,f=0;
  for(;*s&&*s!=' ';s++){
    char c=*s;
    if(c=='/'){r--;f=0;}
    else if(c>='1'&&c<='8')f+=c-'0';
    else{
      const char*pc="pnbrqk";int t=0,col=0;
      char lc=c>='a'?c:c+32;col=c<'a';
      for(int i=0;i<6;i++)if(pc[i]==lc)t=i+1;
      int code=(col?0:8)|t;p->bd[r*8+f]=code;
      if(t==6)p->ksq[col?0:1]=r*8+f;
      f++;}
  }
  while(*s==' ')s++;
  p->side=(*s=='b');s++;while(*s==' ')s++;
  for(;*s&&*s!=' ';s++){if(*s=='K')p->castle|=1;if(*s=='Q')p->castle|=2;if(*s=='k')p->castle|=4;if(*s=='q')p->castle|=8;}
  while(*s==' ')s++;
  if(*s&&*s!='-'){p->ep=(s[1]-'1')*8+(s[0]-'a');s+=2;}else if(*s)s++;
  while(*s==' ')s++;
  p->half=atoi(s);
  // drop ep if no pawn can capture
  if(p->ep>=0){
    int s2=p->side,ok=0;int cr=p->ep>>3,cf=p->ep&7;int pr=s2?cr+1:cr-1;
    for(int d=-1;d<=1;d+=2){int ff=cf+d;if(ff>=0&&ff<8&&pr>=0&&pr<8&&p->bd[pr*8+ff]==((s2<<3)|1))ok=1;}
    if(!ok)p->ep=-1;
  }
  p->hash=calchash(p);
}
static void mstr(int m,char*o){
  int f=m&63,t=(m>>6)&63,pr=m>>12;
  o[0]='a'+(f&7);o[1]='1'+(f>>3);o[2]='a'+(t&7);o[3]='1'+(t>>3);
  if(pr){o[4]="??nbrq?"[pr];o[5]=0;}else o[4]=0;
}
static long perft(const Pos*p,int d){
  if(!d)return 1;int mv[256];int n=gen(p,mv,0);long c=0;
  for(int i=0;i<n;i++){Pos q;if(make(p,&q,mv[i]))c+=perft(&q,d-1);}return c;}

int main(int argc,char**argv){
  if(argc<3)return 1;
  init();
  Pos root;fen(&root,argv[2]);
  if(!strcmp(argv[1],"perft")){printf("%ld\n",perft(&root,atoi(argv[3])));return 0;}
  double ms=argc>3?atof(argv[3]):1000;
  tt=calloc(TTN,sizeof(TT));
  tstart=now();
  nodelimit=(long)(ms*NPMS);tlimit=ms*0.8-30;if(tlimit<10)tlimit=ms*0.5;
  int mv[256],rm[256],rs[256],n=0;
  int all[256];int na=gen(&root,all,0);
  for(int i=0;i<na;i++){Pos q;if(make(&root,&q,all[i]))rm[n++]=all[i];}
  if(!n)return 0;
  for(int i=0;i<n;i++)rs[i]=0;
  // initial order: by move ordering
  {int sc[256];sortmoves(&root,rm,n,0,0,sc);for(int i=0;i<n;i++)pick(rm,sc,n,i);}
  for(int i=0;i<n;i++)rs[i]=-INF+n-i;
  if(n>1)for(int d=1;d<64;d++){
    int ns[256],nm[256];
    hardstop=(d==1);
    for(int i=0;i<n;i++){
      Pos q;make(&root,&q,rm[i]);
      path[0]=root.hash;
      int v=-search(&q,d-1,-INF,INF,1,1);
      if(stop)break;
      ns[i]=v;
    }
    if(stop)break;
    // sort by score, stable
    for(int i=0;i<n;i++)nm[i]=i;
    for(int i=1;i<n;i++){int k=nm[i],j=i-1;while(j>=0&&ns[nm[j]]<ns[k]){nm[j+1]=nm[j];j--;}nm[j+1]=k;}
    int tm[256];for(int i=0;i<n;i++){tm[i]=rm[nm[i]];rs[i]=ns[nm[i]];}
    for(int i=0;i<n;i++)rm[i]=tm[i];
    if(rs[0]>MATE-200||(rs[0]<-MATE+200&&d>=4))break;
    if(nodes>nodelimit/3||now()-tstart>tlimit*0.5)break;
  }
  (void)mv;
  if(getenv("DBG"))fprintf(stderr,"nodes %ld time %.0f\n",nodes,now()-tstart);
  int an=!strcmp(argv[1],"analyze");
  char b[8];
  if(!an){mstr(rm[0],b);printf("%s\n",b);return 0;}
  for(int i=0;i<n;i++){mstr(rm[i],b);int s=rs[i];
    if(s>MATE-200)s=30001+(s-(MATE-200));
    else if(s<-MATE+200)s=-30001-(-MATE+200-s);
    printf("%s %d\n",b,s);}
  return 0;
}
