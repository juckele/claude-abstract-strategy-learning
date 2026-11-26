#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
typedef struct { int8_t c[81]; int side; } Pos;
typedef struct { int8_t from, to; int ord; } Move; /* to==from: build ; from==-1: pass */
#define WIN 400000
#define INF 10000000
static uint64_t Z[81][11], ZS;
static double t0, limit; static int stop; static long nodes;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static int isblue(int v){return v>=1&&v<=5;}
static int isred(int v){return v>=6;}
static int mine(int v,int s){return s==0?isblue(v):isred(v);}
static int troop(int v){return (v>=1&&v<=4)||(v>=6&&v<=9);}
static int num(int v){return v<=4?v:v-5;}
static int parse(const char*s,Pos*p){
  int r=8,c=0; memset(p,0,sizeof*p);
  for(;*s&&*s!=' ';s++){
    if(*s=='/'){r--;c=0;continue;}
    int v=0; char ch=*s;
    if(ch>='A'&&ch<='D')v=ch-'A'+1; else if(ch=='W')v=5;
    else if(ch>='a'&&ch<='d')v=ch-'a'+6; else if(ch=='w')v=10;
    if(r<0||c>8)return 0;
    p->c[r*9+c]=v;c++;
  }
  while(*s==' ')s++;
  p->side=(*s=='R');return 1;
}
static const int dr[8]={1,1,1,0,0,-1,-1,-1},dc[8]={-1,0,1,-1,1,-1,0,1};
static int gen(const Pos*p,Move*m){
  int n=0,s=p->side,any=0;
  for(int i=0;i<81;i++){int v=p->c[i];if(!troop(v)||!mine(v,s))continue;any=1;
    int k=num(v),r=i/9,c=i%9;
    int rs=s==0?r+1:9-r;
    m[n].from=i;m[n].to=i;m[n].ord=-10+(k==1?0:0);n++;
    for(int d=0;d<8;d++){
      int rr=r,cc=c,ok=1;
      for(int j=1;j<=k;j++){rr+=dr[d];cc+=dc[d];
        if(rr<0||rr>8||cc<0||cc>8){ok=0;break;}
        int w=p->c[rr*9+cc];
        if(j<k){if(w){ok=0;break;}}
        else if(w&&mine(w,s))ok=0;
        else if(w&&(w==5||w==10))ok=0;
      }
      if(!ok)continue;
      int t=rr*9+cc,w=p->c[t];
      int nrs=s==0?rr+1:9-rr;
      m[n].from=i;m[n].to=t;
      m[n].ord=(nrs-rs)*3+(w?200+num(w)*10+(nrs):0)+(k==1?(nrs*2):0);
      n++;
    }
  }
  if(!any){m[0].from=-1;m[0].to=-1;m[0].ord=0;n=1;}
  return n;
}
static void apply(Pos*p,Move m){
  if(m.from>=0){
    int v=p->c[m.from];
    if(m.to==m.from){p->c[m.from]=(p->side==0)?5:10;}
    else{
      int k=num(v)-1; p->c[m.from]=0;
      if(k==0)p->c[m.to]=p->side==0?5:10;
      else p->c[m.to]=p->side==0?k:k+5;
    }
  }
  p->side^=1;
}
static uint64_t key(const Pos*p){uint64_t h=p->side?ZS:0;for(int i=0;i<81;i++)if(p->c[i])h^=Z[i][p->c[i]];return h;}
/* eval from blue perspective, tenths; returns 1 if terminal */
static int eval(const Pos*p,int*term){
  int e=0,tr=0;
  for(int i=0;i<81;i++){int v=p->c[i];if(!v)continue;int r=i/9;
    int bs=r+1,rs=9-r;
    if(v==5)e+=10*bs; else if(v==10)e-=10*rs;
    else if(v<=4){tr=1;e+=7*bs+ (num(v)>1? 2:0);}
    else {tr=1;e-=7*rs+ (num(v)>1? 2:0);}
  }
  if(!tr){*term=1;int d=e/10;return e+(d>0?WIN:-WIN);}
  *term=0;return e;
}
typedef struct{uint64_t k;int32_t v;int8_t d,f,from,to;}TE;
#define TB (1<<21)
static TE*tt;
static int search(Pos*p,int d,int a,int b,int ply){
  if(stop)return 0;
  if((++nodes&1023)==0&&now()-t0>limit){stop=1;return 0;}
  int term;int e=eval(p,&term);
  if(term)return p->side==0?e:-e;
  if(d<=0)return p->side==0?e:-e;
  uint64_t k=key(p);TE*t=&tt[k&(TB-1)];int hf=-2,ht=-2;
  if(t->k==k){hf=t->from;ht=t->to;
    if(t->d>=d){int v=t->v;
      if(t->f==0)return v; if(t->f==1&&v>=b)return v; if(t->f==2&&v<=a)return v;}}
  Move m[200];int n=gen(p,m);
  for(int i=0;i<n;i++)if(m[i].from==hf&&m[i].to==ht)m[i].ord+=10000;
  int a0=a,best=-INF,bf=-1,bt=-1;
  for(int i=0;i<n;i++){
    int bi=i;for(int j=i+1;j<n;j++)if(m[j].ord>m[bi].ord)bi=j;
    Move x=m[bi];m[bi]=m[i];m[i]=x;
    Pos q=*p;apply(&q,x);
    int v=-search(&q,d-1,-b,-a,ply+1);
    if(stop)return 0;
    if(v>best){best=v;bf=x.from;bt=x.to;}
    if(v>a)a=v; if(a>=b)break;
  }
  t->k=k;t->v=best;t->d=d;t->from=bf;t->to=bt;t->f=best<=a0?2:(best>=b?1:0);
  return best;
}
static void mstr(Move m,char*s){
  if(m.from<0){strcpy(s,"pass");return;}
  s[0]='a'+m.from%9;s[1]='1'+m.from/9;
  if(m.to==m.from){s[2]='#';s[3]=0;}
  else{s[2]='-';s[3]='a'+m.to%9;s[4]='1'+m.to/9;s[5]=0;}
}
int main(int argc,char**argv){
  if(argc<4)return 1;
  Pos p;if(!parse(argv[2],&p))return 1;
  double ms=atof(argv[3]);int an=!strcmp(argv[1],"analyze");
  t0=now();limit=ms*0.8-30;if(limit<20)limit=20;
  uint64_t s=88172645463325252ULL;
  #define R() (s^=s<<13,s^=s>>7,s^=s<<17,s)
  for(int i=0;i<81;i++)for(int j=0;j<11;j++)Z[i][j]=R();ZS=R();
  tt=calloc(TB,sizeof(TE));
  Move m[200];int n=gen(&p,m);
  int sc[200],ssc[200];
  for(int i=0;i<n;i++)ssc[i]=-INF;
  /* initial ordering by 1-ply eval */
  for(int i=0;i<n;i++){Pos q=p;apply(&q,m[i]);int te;int e=eval(&q,&te);sc[i]=p.side==0?e:-e;sc[i]+=m[i].ord/50;ssc[i]=sc[i];}
  for(int d=1;d<=60;d++){
    int cur[200];int done=1;
    /* sort by previous scores */
    for(int i=0;i<n;i++)for(int j=i+1;j<n;j++)if(ssc[j]>ssc[i]){Move x=m[i];m[i]=m[j];m[j]=x;int y=ssc[i];ssc[i]=ssc[j];ssc[j]=y;}
    for(int i=0;i<n;i++){
      Pos q=p;apply(&q,m[i]);
      cur[i]=-search(&q,d-1,-INF,INF,1);
      if(stop){done=0;break;}
    }
    if(!done)break;
    for(int i=0;i<n;i++)ssc[i]=cur[i];
    /* stable sort desc */
    for(int i=1;i<n;i++){Move x=m[i];int y=ssc[i],j=i-1;while(j>=0&&ssc[j]<y){m[j+1]=m[j];ssc[j+1]=ssc[j];j--;}m[j+1]=x;ssc[j+1]=y;}
    if(ssc[0]>WIN/2||ssc[0]<-WIN/2){ if(d>=4 && 0)break; }
    if(now()-t0>limit*0.45)break;
    if(d>=50)break;
  }
  char b[8];
  if(an){for(int i=0;i<n;i++){mstr(m[i],b);int v=ssc[i];
      printf("%s %d\n",b,v>=0?(v+5)/10:-((-v+5)/10));}}
  else{mstr(m[0],b);printf("%s\n",b);}
  return 0;
}
