#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
typedef unsigned long long U64;
#define INF 32500
#define MATE 32000
#define MAXPLY 96
static int bd[128], side, castle, ep, half, ksq[2];
static U64 hash;
static U64 zp[16][128], zs, zc[16], ze[128];
static U64 rs=88172645463325252ULL;
static U64 rnd(void){rs^=rs<<13;rs^=rs>>7;rs^=rs<<17;return rs;}
static const int knO[8]={33,31,18,14,-33,-31,-18,-14};
static const int kiO[8]={1,-1,16,-16,17,15,-17,-15};
static const int biO[4]={17,15,-17,-15};
static const int roO[4]={1,-1,16,-16};
static int cmask[128];
typedef struct{int cap,castle,ep,half;U64 hash;}Undo;
static Undo ustack[1024]; static int usp;
static U64 path[1024];
static long long nodes; static int stop; static double tstart,tlimit;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000.0+t.tv_nsec/1e6;}

static int attacked(int sq,int c){
  int i,t,p;
  if(c==0){ if(!((sq-15)&0x88)&&bd[sq-15]==1)return 1; if(!((sq-17)&0x88)&&bd[sq-17]==1)return 1;}
  else { if(!((sq+15)&0x88)&&bd[sq+15]==9)return 1; if(!((sq+17)&0x88)&&bd[sq+17]==9)return 1;}
  int cb=c<<3;
  for(i=0;i<8;i++){t=sq+knO[i];if(!(t&0x88)&&bd[t]==(cb|2))return 1;
    t=sq+kiO[i];if(!(t&0x88)&&bd[t]==(cb|6))return 1;}
  for(i=0;i<4;i++){
    t=sq+biO[i];while(!(t&0x88)){p=bd[t];if(p){if(p==(cb|3)||p==(cb|5))return 1;break;}t+=biO[i];}
    t=sq+roO[i];while(!(t&0x88)){p=bd[t];if(p){if(p==(cb|4)||p==(cb|5))return 1;break;}t+=roO[i];}
  }
  return 0;
}
#define MV(f,t,p) ((f)|((t)<<8)|((p)<<16))
static int gen(int*L,int caponly){
  int n=0,sq,i,t,p,c=side,cb=c<<3;
  for(sq=0;sq<128;sq++){
    if(sq&0x88){sq+=7;continue;}
    p=bd[sq]; if(!p||(p>>3)!=c)continue;
    int ty=p&7;
    if(ty==1){
      int d=c?-16:16, r=sq>>4, pr=c?1:6, st=c?6:1;
      t=sq+d;
      if(!bd[t]){
        if(r==pr){for(i=5;i>=2;i--)if(i==5||!caponly)L[n++]=MV(sq,t,i);}
        else if(!caponly){L[n++]=MV(sq,t,0); if(r==st&&!bd[t+d])L[n++]=MV(sq,t+d,0);}
      }
      for(i=-1;i<=1;i+=2){
        t=sq+d+i; if(t&0x88)continue;
        if((bd[t]&&(bd[t]>>3)!=c)||t==ep){
          if(t==ep&&bd[t])continue;
          if(r==pr){for(int q=5;q>=2;q--)L[n++]=MV(sq,t,q);} else L[n++]=MV(sq,t,0);
        }
      }
    } else if(ty==2||ty==6){
      const int*O=ty==2?knO:kiO;
      for(i=0;i<8;i++){t=sq+O[i];if(t&0x88)continue;
        if(!bd[t]){if(!caponly)L[n++]=MV(sq,t,0);}
        else if((bd[t]>>3)!=c)L[n++]=MV(sq,t,0);}
      if(ty==6&&!caponly&&!attacked(sq,c^1)){
        if(c==0&&sq==4){
          if((castle&1)&&!bd[5]&&!bd[6]&&bd[7]==4&&!attacked(5,1)&&!attacked(6,1))L[n++]=MV(4,6,0);
          if((castle&2)&&!bd[3]&&!bd[2]&&!bd[1]&&bd[0]==4&&!attacked(3,1)&&!attacked(2,1))L[n++]=MV(4,2,0);
        } else if(c==1&&sq==116){
          if((castle&4)&&!bd[117]&&!bd[118]&&bd[119]==12&&!attacked(117,0)&&!attacked(118,0))L[n++]=MV(116,118,0);
          if((castle&8)&&!bd[115]&&!bd[114]&&!bd[113]&&bd[112]==12&&!attacked(115,0)&&!attacked(114,0))L[n++]=MV(116,114,0);
        }
      }
    } else {
      int s=(ty==4)?4:0,e=(ty==3)?4:8;
      for(int k=s;k<e;k++){
        int o=k<4?(ty==3||ty==5?biO[k]:roO[k]):(k==4?0:0);
        if(ty==5)o=k<4?biO[k]:roO[k-4];
        else if(ty==4)o=roO[k-4]; else o=biO[k];
        if(ty==4&&k>=8)break;
        t=sq+o;
        while(!(t&0x88)){
          if(!bd[t]){if(!caponly)L[n++]=MV(sq,t,0);}
          else{if((bd[t]>>3)!=c)L[n++]=MV(sq,t,0);break;}
          t+=o;
        }
      }
    }
  }
  (void)cb;
  return n;
}
static inline void hp(int p,int sq){hash^=zp[p][sq];}
static int make(int m){
  int f=m&255,t=(m>>8)&255,pr=m>>16,p=bd[f],c=side;
  Undo*u=&ustack[usp++];
  u->cap=bd[t];u->castle=castle;u->ep=ep;u->half=half;u->hash=hash;
  int ty=p&7;
  if(ep>=0)hash^=ze[ep];
  hash^=zc[castle];
  half++;
  if(u->cap){hp(u->cap,t);half=0;}
  hp(p,f);bd[f]=0;
  if(ty==1){half=0;
    if(t==ep&&!u->cap){int cs=c?t+16:t-16;hp(bd[cs],cs);bd[cs]=0;}
  }
  int np=pr?(pr|(c<<3)):p;
  bd[t]=np;hp(np,t);
  int nep=-1;
  if(ty==1&&(t-f==32||f-t==32))nep=(f+t)/2;
  if(ty==6){ksq[c]=t;
    if(t-f==2){hp(bd[f+3],f+3);bd[f+1]=bd[f+3];bd[f+3]=0;hp(bd[f+1],f+1);}
    else if(f-t==2){hp(bd[f-4],f-4);bd[f-1]=bd[f-4];bd[f-4]=0;hp(bd[f-1],f-1);}
  }
  castle&=cmask[f]&cmask[t];
  ep=nep;
  if(ep>=0)hash^=ze[ep];
  hash^=zc[castle];
  side^=1;hash^=zs;
  if(attacked(ksq[c],c^1)){
    // unmake
    extern void unmake(int);
    unmake(m);return 0;
  }
  return 1;
}
void unmake(int m){
  int f=m&255,t=(m>>8)&255,pr=m>>16;
  Undo*u=&ustack[--usp];
  side^=1;int c=side;
  int p=bd[t];
  if(pr)p=1|(c<<3);
  bd[f]=p;bd[t]=u->cap;
  int ty=p&7;
  if(ty==1&&t==u->ep&&!u->cap&&u->ep>=0){int cs=c?t+16:t-16;bd[cs]=1|((c^1)<<3);}
  if(ty==6){ksq[c]=f;
    if(t-f==2){bd[f+3]=bd[f+1];bd[f+1]=0;}
    else if(f-t==2){bd[f-4]=bd[f-1];bd[f-1]=0;}
  }
  castle=u->castle;ep=u->ep;half=u->half;hash=u->hash;
}
static int makenull(void){Undo*u=&ustack[usp++];u->ep=ep;u->hash=hash;u->half=half;
  if(ep>=0)hash^=ze[ep];ep=-1;side^=1;hash^=zs;half++;return 1;}
static void unmakenull(void){Undo*u=&ustack[--usp];ep=u->ep;hash=u->hash;half=u->half;side^=1;}

/* eval */
static const int pst[7][64]={{0},
{0,0,0,0,0,0,0,0, 50,50,50,50,50,50,50,50, 10,10,20,30,30,20,10,10, 5,5,10,25,25,10,5,5, 0,0,0,20,20,0,0,0, 5,-5,-10,0,0,-10,-5,5, 5,10,10,-20,-20,10,10,5, 0,0,0,0,0,0,0,0},
{-50,-40,-30,-30,-30,-30,-40,-50, -40,-20,0,0,0,0,-20,-40, -30,0,10,15,15,10,0,-30, -30,5,15,20,20,15,5,-30, -30,0,15,20,20,15,0,-30, -30,5,10,15,15,10,5,-30, -40,-20,0,5,5,0,-20,-40, -50,-40,-30,-30,-30,-30,-40,-50},
{-20,-10,-10,-10,-10,-10,-10,-20, -10,0,0,0,0,0,0,-10, -10,0,5,10,10,5,0,-10, -10,5,5,10,10,5,5,-10, -10,0,10,10,10,10,0,-10, -10,10,10,10,10,10,10,-10, -10,5,0,0,0,0,5,-10, -20,-10,-10,-10,-10,-10,-10,-20},
{0,0,0,0,0,0,0,0, 5,10,10,10,10,10,10,5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, -5,0,0,0,0,0,0,-5, 0,0,0,5,5,0,0,0},
{-20,-10,-10,-5,-5,-10,-10,-20, -10,0,0,0,0,0,0,-10, -10,0,5,5,5,5,0,-10, -5,0,5,5,5,5,0,-5, 0,0,5,5,5,5,0,-5, -10,5,5,5,5,5,0,-10, -10,0,5,0,0,0,0,-10, -20,-10,-10,-5,-5,-10,-10,-20},
{-30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -30,-40,-40,-50,-50,-40,-40,-30, -20,-30,-30,-40,-40,-30,-30,-20, -10,-20,-20,-20,-20,-20,-20,-10, 20,20,0,0,0,0,20,20, 20,30,10,0,0,10,30,20}};
static const int kEG[64]={-50,-40,-30,-20,-20,-30,-40,-50, -30,-20,-10,0,0,-10,-20,-30, -30,-10,20,30,30,20,-10,-30, -30,-10,30,40,40,30,-10,-30, -30,-10,30,40,40,30,-10,-30, -30,-10,20,30,30,20,-10,-30, -30,-30,0,0,0,0,-30,-30, -50,-30,-30,-30,-30,-30,-30,-50};
static const int mat[7]={0,100,320,330,500,900,0};
static const int passb[8]={0,5,10,20,35,60,100,0};
static int evaluate(void){
  int mg=0,eg=0,ph=0,cnt[2][7]={{0}},r,f;
  int pawnf[2][10];memset(pawnf,0,sizeof pawnf);
  // pawn files: store min/max rank
  int pmin[2][10],pmax[2][10];
  for(int c=0;c<2;c++)for(f=0;f<10;f++){pmin[c][f]=9;pmax[c][f]=-1;}
  for(r=0;r<8;r++)for(f=0;f<8;f++){int p=bd[r*16+f];if(p==1||p==9){int c=p>>3;if(r<pmin[c][f+1])pmin[c][f+1]=r;if(r>pmax[c][f+1])pmax[c][f+1]=r;}}
  for(r=0;r<8;r++)for(f=0;f<8;f++){
    int p=bd[r*16+f];if(!p)continue;
    int c=p>>3,ty=p&7,v;cnt[c][ty]++;
    int idx=c==0?(7-r)*8+f:r*8+f;
    v=mat[ty]+pst[ty][idx];
    int ve=v;
    if(ty==6)ve=kEG[idx];
    if(ty==1){
      int rr=c?7-r:r,pass=1;
      for(int ff=f;ff<=f+2;ff++){
        if(c==0){if(pmax[1][ff]>r)pass=0;} else {if(pmin[0][ff]<r&&pmin[0][ff]<9)pass=0;}
      }
      if(pass){v+=passb[rr]/2;ve+=passb[rr];}
      if(c==0?pmin[0][f+1]<r:pmax[1][f+1]>r){v-=10;ve-=15;} // doubled-ish
    }
    if(ty==4){ if(pmax[c][f+1]<0&&pmin[c][f+1]==9){ v+=10; ve+=10; if(pmax[c^1][f+1]<0){v+=8;ve+=5;} } }
    if(ty==2||ty==3)ph+=1; else if(ty==4)ph+=2; else if(ty==5)ph+=4;
    if(c==0){mg+=v;eg+=ve;}else{mg-=v;eg-=ve;}
  }
  for(int c=0;c<2;c++) if(cnt[c][3]>=2){int s=c?-1:1;mg+=30*s;eg+=40*s;}
  if(!cnt[0][1]&&!cnt[1][1]&&!cnt[0][4]&&!cnt[1][4]&&!cnt[0][5]&&!cnt[1][5]&&cnt[0][2]+cnt[0][3]+cnt[1][2]+cnt[1][3]<=1)return 0;
  if(ph>24)ph=24;
  int s=(mg*ph+eg*(24-ph))/24;
  return (side?-s:s)+10;
}

/* TT */
typedef struct{U64 key;int move;short score;signed char depth;unsigned char flag;}TT;
#define TTBITS 22
static TT*tt;
static int killers[MAXPLY+2][2];
static int hist[2][128][128];
static int sc_from_tt(int s,int ply){return s>29000?s-ply:s<-29000?s+ply:s;}
static int sc_to_tt(int s,int ply){return s>29000?s+ply:s<-29000?s-ply:s;}
static const int mv[7]={0,1,2,3,4,5,6};
static void checktime(void){if(now()>tlimit)stop=1;}
static int nodepth1; // disable abort

static int qsearch(int alpha,int beta,int ply){
  if(stop)return 0;
  nodes++; if((nodes&2047)==0&&!nodepth1)checktime();
  int sp=evaluate();
  if(ply>=MAXPLY)return sp;
  if(sp>=beta)return sp;
  if(sp>alpha)alpha=sp;
  int L[256],S[256];int n=gen(L,1);
  for(int i=0;i<n;i++){int m=L[i];int cp=bd[(m>>8)&255]&7;if(!cp&&((m>>16)==0)&&(bd[m&255]&7)==1)cp=1;
    S[i]=cp*16-(bd[m&255]&7)+((m>>16)?100:0);}
  for(int i=0;i<n;i++){
    int b=i;for(int j=i+1;j<n;j++)if(S[j]>S[b])b=j;
    int ts=S[i];S[i]=S[b];S[b]=ts;int tm=L[i];L[i]=L[b];L[b]=tm;
    int m=L[i];
    // delta prune
    if(!(m>>16)&&sp+mat[bd[(m>>8)&255]&7]+200<alpha&&(bd[(m>>8)&255]))continue;
    if(!make(m))continue;
    int s=-qsearch(-beta,-alpha,ply+1);
    unmake(m);
    if(stop)return 0;
    if(s>=beta)return s;
    if(s>alpha)alpha=s;
  }
  return alpha;
}
static int nonpawn(int c){
  for(int sq=0;sq<128;sq++){if(sq&0x88){sq+=7;continue;}int p=bd[sq];if(p&&(p>>3)==c){int t=p&7;if(t>=2&&t<=5)return 1;}}
  return 0;
}
static int search(int depth,int alpha,int beta,int ply,int nullok){
  if(stop)return 0;
  nodes++; if((nodes&2047)==0&&!nodepth1)checktime();
  path[ply]=hash;
  if(half>=100)return 0;
  for(int i=ply-2;i>=0&&i>=ply-half;i-=2)if(path[i]==hash)return 0;
  int inc=attacked(ksq[side],side^1);
  if(inc)depth++;
  if(depth<=0)return qsearch(alpha,beta,ply);
  if(ply>=MAXPLY-1)return evaluate();
  int ttm=0;
  TT*e=&tt[hash&((1<<TTBITS)-1)];
  if(e->key==hash){
    ttm=e->move;
    if(e->depth>=depth){
      int s=sc_from_tt(e->score,ply);
      if(e->flag==0)return s;
      if(e->flag==1&&s>=beta)return s;
      if(e->flag==2&&s<=alpha)return s;
    }
  }
  int pv=beta-alpha>1;
  if(!pv&&!inc&&nullok&&depth>=3&&beta<29000&&nonpawn(side)){
    makenull();
    int s=-search(depth-1-2-depth/6,-beta,-beta+1,ply+1,0);
    unmakenull();
    if(stop)return 0;
    if(s>=beta)return s>29000?beta:s;
  }
  int L[256],S[256];int n=gen(L,0);
  for(int i=0;i<n;i++){
    int m=L[i],t=(m>>8)&255,f=m&255;
    if(m==ttm)S[i]=1000000;
    else if(bd[t]||((bd[f]&7)==1&&t==ep))S[i]=100000+(bd[t]&7)*16-(bd[f]&7)+((m>>16)==5?50:0);
    else if(m>>16)S[i]=90000+(m>>16);
    else if(m==killers[ply][0])S[i]=80000;
    else if(m==killers[ply][1])S[i]=79000;
    else S[i]=hist[side][f][t];
  }
  int best=-INF,bm=0,legal=0,oa=alpha;
  for(int i=0;i<n;i++){
    int b=i;for(int j=i+1;j<n;j++)if(S[j]>S[b])b=j;
    int ts=S[i];S[i]=S[b];S[b]=ts;int tm=L[i];L[i]=L[b];L[b]=tm;
    int m=L[i],f=m&255,t=(m>>8)&255;
    int quiet=!bd[t]&&!(m>>16)&&!((bd[f]&7)==1&&t==ep);
    int sd=side;
    if(!make(m))continue;
    legal++;
    int s;
    if(legal==1)s=-search(depth-1,-beta,-alpha,ply+1,1);
    else{
      int red=0;
      if(depth>=3&&legal>=4&&quiet&&!inc){red=1+(legal>=10)+(depth>=6);}
      s=-search(depth-1-red,-alpha-1,-alpha,ply+1,1);
      if(s>alpha&&red)s=-search(depth-1,-alpha-1,-alpha,ply+1,1);
      if(s>alpha&&s<beta)s=-search(depth-1,-beta,-alpha,ply+1,1);
    }
    unmake(m);
    if(stop)return 0;
    if(s>best){best=s;bm=m;}
    if(s>alpha){alpha=s;
      if(s>=beta){
        if(quiet){if(killers[ply][0]!=m){killers[ply][1]=killers[ply][0];killers[ply][0]=m;}
          hist[sd][f][t]+=depth*depth;if(hist[sd][f][t]>60000)for(int a=0;a<2;a++)for(int x=0;x<128;x++)for(int y=0;y<128;y++)hist[a][x][y]/=2;}
        break;}
    }
  }
  if(!legal)return inc?-MATE+ply:0;
  e->key=hash;e->move=bm;e->depth=depth;e->score=sc_to_tt(best,ply);
  e->flag=best>=beta?1:(best>oa?0:2);
  return best;
}

static const char*sqn(int s,char*o){o[0]='a'+(s&7);o[1]='1'+(s>>4);return o;}
static void mstr(int m,char*o){sqn(m&255,o);sqn((m>>8)&255,o+2);int p=m>>16;o[4]=0;if(p){o[4]="?? nbrq"[p]; o[4]="  nbrq"[p];o[5]=0;}}

static int parse(const char*fen){
  memset(bd,0,sizeof bd);
  int r=7,f=0;const char*s=fen;
  for(;*s&&*s!=' ';s++){
    if(*s=='/'){r--;f=0;}
    else if(*s>='1'&&*s<='8')f+=*s-'0';
    else{const char*pc="PNBRQK";const char*q;int c=0;char ch=*s;
      if(ch>='a'){c=1;ch-=32;}
      q=strchr(pc,ch);if(!q)return 0;
      int p=(q-pc)+1+(c<<3);bd[r*16+f]=p;if((p&7)==6)ksq[c]=r*16+f;f++;}
  }
  while(*s==' ')s++;
  side=*s=='b';s++;while(*s==' ')s++;
  castle=0;
  for(;*s&&*s!=' ';s++){if(*s=='K')castle|=1;if(*s=='Q')castle|=2;if(*s=='k')castle|=4;if(*s=='q')castle|=8;}
  while(*s==' ')s++;
  ep=-1;
  if(*s&&*s!='-'){ep=(s[1]-'1')*16+(s[0]-'a');s+=2;}else if(*s)s++;
  half=0;
  while(*s==' ')s++;
  if(*s)half=atoi(s);
  hash=0;
  for(int sq=0;sq<128;sq++){if(sq&0x88){sq+=7;continue;}if(bd[sq])hash^=zp[bd[sq]][sq];}
  if(side)hash^=zs;hash^=zc[castle];if(ep>=0)hash^=ze[ep];
  return 1;
}
typedef struct{int m,s;}RM;
static int cmp(const void*a,const void*b){const RM*x=a,*y=b;return y->s-x->s;}
int main(int argc,char**argv){
  if(argc<4)return 1;
  for(int i=0;i<16;i++)for(int j=0;j<128;j++)zp[i][j]=rnd();
  zs=rnd();for(int i=0;i<16;i++)zc[i]=rnd();for(int i=0;i<128;i++)ze[i]=rnd();
  for(int i=0;i<128;i++)cmask[i]=15;
  cmask[4]=~3&15;cmask[0]=~2&15;cmask[7]=~1&15;cmask[116]=~12&15;cmask[112]=~8&15;cmask[119]=~4&15;
  if(!parse(argv[2]))return 1;
  int ms=atoi(argv[3]);
  int an=!strcmp(argv[1],"analyze");
  tt=calloc(1<<TTBITS,sizeof(TT));
  tstart=now();double budget=ms*0.85-15;if(budget<5)budget=5;
  tlimit=tstart+budget;
  RM rm[256];int nr=0;
  int L[256];int n=gen(L,0);
  for(int i=0;i<n;i++){if(make(L[i])){unmake(L[i]);rm[nr].m=L[i];rm[nr].s=0;nr++;}}
  if(!nr){return 0;}
  // initial ordering: captures first via qsearch-free heuristic
  path[0]=hash;
  RM best[256];memcpy(best,rm,sizeof rm);
  for(int depth=1;depth<=MAXPLY-5;depth++){
    RM cur[256];memcpy(cur,best,sizeof(RM)*nr);
    nodepth1=(depth==1);
    int done=1;
    for(int i=0;i<nr;i++){
      make(cur[i].m);
      int s=-search(depth-1,-INF,INF,1,1);
      unmake(cur[i].m);
      if(stop){done=0;break;}
      cur[i].s=s;
    }
    if(!done)break;
    qsort(cur,nr,sizeof(RM),cmp); // qsort not stable; fine
    memcpy(best,cur,sizeof(RM)*nr);
    if(best[0].s>MATE-90&&depth>=2*(MATE-best[0].s)/1+2&&0)break;
    if(now()-tstart>budget*0.4)break;
    if(best[0].s>29000&&!an&&depth>8)break;
  }
  char b[8];
  if(an){for(int i=0;i<nr;i++){mstr(best[i].m,b);printf("%s %d\n",b,best[i].s);}}
  else{mstr(best[0].m,b);printf("%s\n",b);}
  return 0;
}
