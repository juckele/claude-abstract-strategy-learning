#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#define S 4
#define WIN (31000*S)
#define INF (10000000)
typedef struct { int8_t from,to; } Move;
static int8_t bd[81]; /* 0 empty; 1+s*5+k, k 0 wall,1..4 troop */
static int side; static int ntr[2];
static uint64_t Z[81][11], ZS; static uint64_t hsh;
static double t0, limit; static int stop; static long nodes;
static double now(){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}
static uint64_t rs=88172645463325252ULL;
static uint64_t rnd(){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return rs;}
static const int DR[8]={1,1,1,0,0,-1,-1,-1},DC[8]={-1,0,1,-1,1,-1,0,1};
static inline int ps(int p){return (p-1)/5;} static inline int pk(int p){return (p-1)%5;}
static int hist[2][81][81];
static int rowscore(int s,int i){int r=i/9;return s==0?r+1:9-r;}
static int evalB(){ /* blue perspective, x S */
  int e=0;
  for(int i=0;i<81;i++){int p=bd[i];if(!p)continue;int s=ps(p),k=pk(p);int b=rowscore(s,i);int v;
    if(k==0) v=b*S; else v=b*S*7/10+S*3/2+k*S/2;
    e+= s==0?v:-v;}
  return e;}
static int term(){int d=0;for(int i=0;i<81;i++){int p=bd[i];if(p&&pk(p)==0)d+=ps(p)==0?rowscore(0,i):-rowscore(1,i);}
  return d>0?WIN+d*S:-WIN+d*S;}
static int gen(Move*m,int*sc){
  int n=0;
  for(int i=0;i<81;i++){int p=bd[i];if(!p||ps(p)!=side||pk(p)==0)continue;int k=pk(p);
    int r=i/9,c=i%9;
    for(int d=0;d<8;d++){int ok=1,rr=r,cc=c;
      for(int j=1;j<=k;j++){rr+=DR[d];cc+=DC[d];if(rr<0||rr>8||cc<0||cc>8){ok=0;break;}
        int q=bd[rr*9+cc]; if(j<k){if(q){ok=0;break;}} else if(q&&(ps(q)==side||pk(q)==0))ok=0;}
      if(ok){int to=rr*9+cc;m[n].from=i;m[n].to=to;int q=bd[to];
        sc[n]=hist[side][i][to]+(q?100000+ (pk(q)*10+rowscore(1-side,to))*100:0)+ (rowscore(side,to)-rowscore(side,i))*10;n++;}}
    m[n].from=i;m[n].to=i;sc[n]=hist[side][i][i]-50+rowscore(side,i)*5;n++;
  }
  return n;}
typedef struct{int8_t from,to;int cap;int8_t old;} Undo;
static void make(Move m,Undo*u){
  u->from=m.from;u->to=m.to;
  int p=bd[m.from];int s=side;int k=pk(p);
  hsh^=Z[m.from][p-1+0]; 
  if(m.from==m.to){u->cap=0;u->old=p;bd[m.from]=1+s*5;ntr[s]--;hsh^=Z[m.from][s*5];}
  else{int q=bd[m.to];u->cap=q;u->old=p;
    if(q){hsh^=Z[m.to][q-1];ntr[1-s]--;}
    bd[m.from]=0;int nk=k-1;int np=1+s*5+nk;bd[m.to]=np;hsh^=Z[m.to][np-1];if(nk==0)ntr[s]--;}
  side=1-s;hsh^=ZS;}
static void unmake(Undo*u){
  side=1-side;hsh^=ZS;int s=side;
  if(u->from==u->to){ntr[s]++;hsh^=Z[u->from][s*5];bd[u->from]=u->old;}
  else{int np=bd[u->to];hsh^=Z[u->to][np-1];if(pk(np)==0)ntr[s]++;
    if(u->cap){bd[u->to]=u->cap;hsh^=Z[u->to][u->cap-1];ntr[1-s]++;}else bd[u->to]=0;
    bd[u->from]=u->old;}
  hsh^=Z[u->from][u->old-1];}
typedef struct{uint64_t key;int32_t val;int8_t depth,flag,from,to;} TT;
#define TTN (1<<21)
static TT*tt;
static int search(int depth,int alpha,int beta,int ply){
  if((++nodes&2047)==0&&now()-t0>limit)stop=1;
  if(stop)return 0;
  if(ntr[0]+ntr[1]==0){int t=term();return side==0?t:-t;}
  if(ntr[side]==0){ /* pass */
    side=1-side;hsh^=ZS;int v=-search(depth,-beta,-alpha,ply+1);side=1-side;hsh^=ZS;return v;}
  if(depth<=0){int e=evalB();return side==0?e:-e;}
  TT*t=&tt[hsh&(TTN-1)];int ttf=-1,ttt=-1;
  if(t->key==hsh){ttf=t->from;ttt=t->to;
    if(t->depth>=depth){int v=t->val;if(t->flag==0)return v;if(t->flag==1&&v>=beta)return v;if(t->flag==2&&v<=alpha)return v;}}
  Move m[256];int sc[256];int n=gen(m,sc);
  for(int i=0;i<n;i++)if(m[i].from==ttf&&m[i].to==ttt)sc[i]+=10000000;
  int best=-INF,a0=alpha;Move bm=m[0];
  for(int i=0;i<n;i++){
    int bi=i;for(int j=i+1;j<n;j++)if(sc[j]>sc[bi])bi=j;
    Move x=m[bi];m[bi]=m[i];m[i]=x;int y=sc[bi];sc[bi]=sc[i];sc[i]=y;
    Undo u;make(x,&u);int v=-search(depth-1,-beta,-alpha,ply+1);unmake(&u);
    if(stop)return 0;
    if(v>best){best=v;bm=x;if(v>alpha)alpha=v;}
    if(alpha>=beta){hist[side][x.from][x.to]+=depth*depth;break;}
  }
  t->key=hsh;t->val=best;t->depth=depth;t->from=bm.from;t->to=bm.to;
  t->flag=best<=a0?2:(best>=beta?1:0);
  return best;}
static void name(Move m,char*o){int f=m.from,t=m.to;
  if(f==t)sprintf(o,"%c%d#",'a'+f%9,f/9+1);else sprintf(o,"%c%d-%c%d",'a'+f%9,f/9+1,'a'+t%9,t/9+1);}
int main(int argc,char**argv){
  if(argc<4)return 1;
  t0=now();int ms=atoi(argv[3]);limit=ms*0.8-30;if(limit<20)limit=20;
  int an=!strcmp(argv[1],"analyze");
  for(int i=0;i<81;i++)for(int j=0;j<11;j++)Z[i][j]=rnd();ZS=rnd();
  const char*s=argv[2];int row=8,col=0;memset(bd,0,sizeof bd);
  for(;*s&&*s!=' ';s++){char c=*s;if(c=='/'){row--;col=0;continue;}
    int p=0;if(c>='A'&&c<='D')p=1+(c-'A'+1)%5*0+ (c=='A'?1:c=='B'?2:c=='C'?3:4);
    else if(c=='W')p=1;else if(c>='a'&&c<='d')p=6+(c-'a'+1);else if(c=='w')p=6;
    bd[row*9+col]=p;col++;}
  side=strchr(s,'R')?1:0;
  ntr[0]=ntr[1]=0;hsh=0;
  for(int i=0;i<81;i++){int p=bd[i];if(p){if(pk(p))ntr[ps(p)]++;hsh^=Z[i][p-1];}}
  if(side)hsh^=ZS;
  tt=calloc(TTN,sizeof(TT));
  if(ntr[side]==0){puts(an?"pass 0":"pass");return 0;}
  Move m[256];int sc[256];int n=gen(m,sc);
  int val[256],pv[256];for(int i=0;i<n;i++){val[i]=-INF;pv[i]=sc[i];}
  /* order root */
  int ord[256];for(int i=0;i<n;i++)ord[i]=i;
  double lastt=0;
  for(int d=1;d<=60;d++){
    int nv[256];int ok=1;
    for(int k=0;k<n;k++){int i=ord[k];Undo u;make(m[i],&u);
      int v=-search(d-1,-INF,INF,1);unmake(&u);
      if(stop){ok=0;break;}nv[i]=v;}
    if(!ok)break;
    for(int i=0;i<n;i++)val[i]=nv[i];
    for(int a=0;a<n;a++)for(int b=a+1;b<n;b++)if(val[ord[b]]>val[ord[a]]){int x=ord[a];ord[a]=ord[b];ord[b]=x;}
    if(val[ord[0]]>WIN/2||val[ord[0]]<-WIN/2){ if(d>=8)break;}
    if(getenv("DBG"))fprintf(stderr,"d%d %d nodes %ld t %.0f\n",d,val[ord[0]]/S,nodes,now()-t0);
    {double el=now()-t0;if(el+(el-lastt)*5>limit)break;lastt=el;}
  }
  char buf[16];
  if(!an){name(m[ord[0]],buf);puts(buf);return 0;}
  for(int k=0;k<n;k++){int i=ord[k];name(m[i],buf);printf("%s %d\n",buf,val[i]/S);}
  return 0;}
