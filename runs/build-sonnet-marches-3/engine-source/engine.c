#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

typedef uint64_t u64;
#define INF 1000000
#define WINB 120000
static int bd[81]; /* 0 empty,1-4 blue troop n,5-8 red troop(n=s-4),9 Blue wall,10 red wall */
static int side; /* 0 blue 1 red */
static int ntr[2];
static int ev; /* blue perspective, x4 */
static u64 hash, zob[81][11], zside;
static const int DR[8]={1,1,1,0,0,-1,-1,-1}, DC[8]={-1,0,1,-1,1,-1,0,1};

static int val(int c,int s){
  int r=c/9+1;
  if(s==0)return 0;
  if(s<=4)return 4*r+s;
  if(s<=8)return -(4*(10-r)+(s-4));
  if(s==9)return 4*r;
  return -4*(10-r);
}
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static double deadline; static int stop; static long nodes;

typedef struct{int from,to;} Move; /* from==to build; from<0 pass */
typedef struct{int from,to,sf,st,ev;u64 h;int side;int ntr0,ntr1;} Undo;

static void setc(int c,int s){hash^=zob[c][bd[c]];ev-=val(c,bd[c]);bd[c]=s;hash^=zob[c][s];ev+=val(c,s);}
static void make(Move m,Undo*u){
  u->from=m.from;u->to=m.to;u->ev=ev;u->h=hash;u->side=side;u->ntr0=ntr[0];u->ntr1=ntr[1];
  if(m.from>=0){
    int s=bd[m.from];u->sf=s;u->st=bd[m.to];
    int n=side?s-4:s;
    if(m.from==m.to){setc(m.from,side?10:9);ntr[side]--;}
    else{
      if(bd[m.to]){ntr[1-side]--;}
      setc(m.from,0);
      if(n-1==0){setc(m.to,side?10:9);ntr[side]--;}
      else setc(m.to,s-1);
    }
  }
  side^=1;hash^=zside;
}
static void unmake(Undo*u){
  if(u->from>=0){
    int f=u->from,t=u->to;
    if(f==t)bd[f]=u->sf;else{bd[t]=u->st;bd[f]=u->sf;}
  }
  ev=u->ev;hash=u->h;side=u->side;ntr[0]=u->ntr0;ntr[1]=u->ntr1;
}
typedef struct{int from,to,sc;} SM;
static int gen(SM*out,int capsonly){
  int n=0;
  if(ntr[side]==0){out[0].from=-1;out[0].to=-1;out[0].sc=0;return 1;}
  for(int c=0;c<81;c++){
    int s=bd[c];
    if(!s)continue;
    int k;
    if(side==0){if(s>4)continue;k=s;}else{if(s<5||s>8)continue;k=s-4;}
    int r=c/9,col=c%9;
    if(!capsonly){out[n].from=c;out[n].to=c;out[n].sc=(side?(8-r):r)-20;n++;}
    for(int d=0;d<8;d++){
      int rr=r,cc=col,ok=1;
      for(int i=1;i<=k;i++){
        rr+=DR[d];cc+=DC[d];
        if(rr<0||rr>8||cc<0||cc>8){ok=0;break;}
        int t=bd[rr*9+cc];
        if(i<k){if(t){ok=0;break;}}
        else{
          if(t==0){if(capsonly)ok=0;}
          else if(side==0?(t>=5&&t<=8):(t>=1&&t<=4)){}
          else ok=0;
        }
      }
      if(!ok)continue;
      int to=rr*9+cc;
      int sc=side?(r-rr):(rr-r);
      if(bd[to]){int vr=bd[to]; int rw=(vr<=4)?(to/9+1):(9-to/9); sc=1000+rw*10+sc;}
      out[n].from=c;out[n].to=to;out[n].sc=sc;n++;
    }
  }
  return n;
}
typedef struct{u64 key;int score;int16_t from,to;int8_t depth,flag;} TE;
#define TTB 22
static TE *tt;

static int terminal(void){
  if(ntr[0]||ntr[1])return 0;
  return 1;
}
static int termscore(void){ /* blue perspective, x4 */
  int d=ev; /* walls only: ev = 4*diff */
  if(d>0)return WINB+d;
  return -WINB+d;
}
static int qs(int alpha,int beta,int qd){
  if(terminal())return (side?-1:1)*0+(side?-termscore():termscore());
  int stand=side?-ev:ev;
  if(qd<=0)return stand;
  if(stand>=beta)return stand;
  if(stand>alpha)alpha=stand;
  SM mv[128];int n=gen(mv,1);
  if(ntr[side]==0)return stand;
  for(int i=0;i<n;i++){int b=i;for(int j=i+1;j<n;j++)if(mv[j].sc>mv[b].sc)b=j;SM t=mv[i];mv[i]=mv[b];mv[b]=t;
    Move m={mv[i].from,mv[i].to};Undo u;make(m,&u);
    int sc=-qs(-beta,-alpha,qd-1);unmake(&u);
    if(sc>=beta)return sc;if(sc>alpha)alpha=sc;}
  return alpha;
}
static int search(int depth,int alpha,int beta,int ply){
  if(stop)return 0;
  if((++nodes&2047)==0&&now()>deadline){stop=1;return 0;}
  if(terminal()){int t=termscore();return side?-t:t;}
  if(depth<=0)return qs(alpha,beta,4);
  TE*e=&tt[hash&((1u<<TTB)-1)];
  int ttf=-2,ttt=-2;
  if(e->key==hash){
    ttf=e->from;ttt=e->to;
    if(e->depth>=depth){
      if(e->flag==0)return e->score;
      if(e->flag==1&&e->score>=beta)return e->score;
      if(e->flag==2&&e->score<=alpha)return e->score;
    }
  }
  SM mv[128];int n=gen(mv,0);
  for(int i=0;i<n;i++)if(mv[i].from==ttf&&mv[i].to==ttt)mv[i].sc+=100000;
  int a0=alpha,best=-INF,bf=-1,bt=-1;
  for(int i=0;i<n;i++){
    int b=i;for(int j=i+1;j<n;j++)if(mv[j].sc>mv[b].sc)b=j;
    SM t=mv[i];mv[i]=mv[b];mv[b]=t;
    Move m={mv[i].from,mv[i].to};Undo u;make(m,&u);
    int sc=-search(depth-1,-beta,-alpha,ply+1);unmake(&u);
    if(stop)return 0;
    if(sc>best){best=sc;bf=m.from;bt=m.to;}
    if(sc>alpha)alpha=sc;
    if(alpha>=beta)break;
  }
  e->key=hash;e->score=best;e->from=bf;e->to=bt;e->depth=depth;
  e->flag=best<=a0?2:(best>=beta?1:0);
  return best;
}
static void parse(const char*p){
  int r=8,c=0;memset(bd,0,sizeof bd);
  for(;*p&&*p!=' ';p++){
    if(*p=='/'){r--;c=0;continue;}
    int s=0;char ch=*p;
    if(ch>='A'&&ch<='D')s=ch-'A'+1;else if(ch>='a'&&ch<='d')s=ch-'a'+5;else if(ch=='W')s=9;else if(ch=='w')s=10;
    bd[r*9+c]=s;c++;
  }
  while(*p==' ')p++;
  side=(*p=='R');
  ntr[0]=ntr[1]=0;ev=0;hash=0;
  for(int i=0;i<81;i++){int s=bd[i];ev+=val(i,s);hash^=zob[i][s];if(s>=1&&s<=4)ntr[0]++;if(s>=5&&s<=8)ntr[1]++;}
  if(side)hash^=zside;
}
static void mstr(int f,int t,char*o){
  if(f<0){strcpy(o,"pass");return;}
  if(f==t)sprintf(o,"%c%d#",'a'+f%9,f/9+1);
  else sprintf(o,"%c%d-%c%d",'a'+f%9,f/9+1,'a'+t%9,t/9+1);
}
int main(int argc,char**argv){
  if(argc<4)return 1;
  u64 x=88172645463325252ULL;
  #define RN (x^=x<<13,x^=x>>7,x^=x<<17,x)
  for(int i=0;i<81;i++)for(int j=0;j<11;j++)zob[i][j]=RN;
  zside=RN;
  int an=!strcmp(argv[1],"analyze");
  double ms=atof(argv[3]);
  double t0=now();
  deadline=t0+ms*0.8-30; if(deadline<t0+20)deadline=t0+20;
  parse(argv[2]);
  tt=calloc(1u<<TTB,sizeof(TE));
  SM mv[128];int n=gen(mv,0);
  int sc[128],psc[128];int ord[128];
  for(int i=0;i<n;i++){ord[i]=i;psc[i]=-INF;}
  /* initial order by static sort */
  for(int i=0;i<n;i++){Move m={mv[i].from,mv[i].to};Undo u;make(m,&u);psc[i]=-qs(-INF,INF,0)+mv[i].sc/100;unmake(&u);}
  for(int i=0;i<n;i++)sc[i]=psc[i];
  for(int depth=1;depth<=300;depth++){
    /* sort ord by sc desc */
    for(int i=0;i<n;i++)for(int j=i+1;j<n;j++)if(sc[ord[j]]>sc[ord[i]]){int t=ord[i];ord[i]=ord[j];ord[j]=t;}
    int ns[128];int done=1;
    for(int k=0;k<n;k++){
      int i=ord[k];Move m={mv[i].from,mv[i].to};Undo u;make(m,&u);
      ns[i]=-search(depth-1,-INF,INF,1);unmake(&u);
      if(stop){done=0;break;}
    }
    if(!done)break;
    for(int i=0;i<n;i++)sc[i]=ns[i];
    if(now()>t0+ms*0.4)break; /* next depth likely too long */
    int allterm=1;for(int i=0;i<n;i++)if(abs(sc[i])<WINB-2000)allterm=0;
    if(allterm)break;
  }
  for(int i=0;i<n;i++)for(int j=i+1;j<n;j++)if(sc[ord[j]]>sc[ord[i]]){int t=ord[i];ord[i]=ord[j];ord[j]=t;}
  char b[16];
  if(!an){mstr(mv[ord[0]].from,mv[ord[0]].to,b);puts(b);}
  else for(int k=0;k<n;k++){int i=ord[k];mstr(mv[i].from,mv[i].to,b);int s=sc[i];
    int o=s>=0?(s+2)/4:-((-s+2)/4);printf("%s %d\n",b,o);}
  return 0;
}
