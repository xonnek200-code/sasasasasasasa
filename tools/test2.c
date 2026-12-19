#include "../source/engine.h"
#include "../source/pgn.h"
#include "../source/openings.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
uint32_t eng_now_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint32_t)(t.tv_sec*1000u + t.tv_nsec/1000000u); }
static char *slurp(const char*p,size_t*n){FILE*f=fopen(p,"rb");fseek(f,0,SEEK_END);*n=ftell(f);rewind(f);char*b=malloc(*n+1);fread(b,1,*n,f);b[*n]=0;fclose(f);return b;}
int main(void){
    eng_init(); size_t n,on; char*b=slurp("data/sample.bin",&n); uint8_t*ob=(uint8_t*)slurp("data/openings.bin",&on);
    openings_load(ob,(uint32_t)on);
    size_t off[16]; int g=pgn_index(b,n,off,16); printf("games: %d\n",g);
    static Pos scratch,P; static Move mv[MAX_GAME]; PgnTags t;
    for(int i=0;i<g;i++){
        size_t end=i+1<g?off[i+1]:n; int m=pgn_parse(b,off[i],end,&t,mv,MAX_GAME,&scratch);
        pos_startpos(&P); const char*op=NULL; for(int k=0;k<m;k++){ make_move(&P,mv[k]); const char*o=openings_lookup(P.key); if(o)op=o; }
        printf("%-28s vs %-26s plies=%3d status=%d  opening: %s\n",t.white,t.black,m,game_status(&P),op?op:"-");
    }
    /* san output check */
    pos_startpos(&P); Move ml[256]; int c=gen_legal(&P,ml); char s[16]; printf("startpos legal=%d:",c); for(int i=0;i<c;i++){move_to_san(&P,ml[i],s,1);printf(" %s",s);} puts("");
    return 0; }
