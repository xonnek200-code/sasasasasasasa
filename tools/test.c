#include "../source/engine.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
uint32_t eng_now_ms(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (uint32_t)(t.tv_sec*1000u + t.tv_nsec/1000000u); }
static Pos P;
static int fails;
static void pt(const char*name,const char*fen,int d,uint64_t exp){
    pos_set_fen(&P,fen); uint32_t t=eng_now_ms(); uint64_t n=perft(&P,d); t=eng_now_ms()-t;
    printf("%-10s d%d %10llu %s (%u ms)\n",name,d,(unsigned long long)n,n==exp?"OK":"FAIL",t); if(n!=exp)fails++;
}
int main(void){
    eng_init();
    pt("startpos","rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",5,4865609);
    pt("kiwipete","r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",4,4085603);
    pt("pos3","8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",5,674624);
    pt("pos4","r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",4,422333);
    pt("pos5","rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",4,2103487);
    pt("pos6","r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",4,3894594);
    /* FEN roundtrip */
    char f[128]; pos_set_fen(&P,"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"); pos_to_fen(&P,f); printf("fen: %s\n",f);
    /* search: mate in 2 (Anastasia-like) + a win-a-queen tactic */
    Limits lim={8,3000}; volatile Info inf; char s[16];
    pos_set_fen(&P,"6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1"); Move m=eng_search(&P,&lim,&inf); move_to_san(&P,m,s,1); printf("back-rank mate: %s score %d depth %d nodes %llu (%u ms)\n",s,inf.score,inf.depth,(unsigned long long)inf.nodes,inf.ms);
    pos_set_fen(&P,"r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4"); lim.max_depth=10; lim.time_ms=2000;
    m=eng_search(&P,&lim,&inf); move_to_san(&P,m,s,1); printf("scholar: %s score %d depth %d nps %llu\n",s,inf.score,inf.depth,(unsigned long long)(inf.nodes*1000/(inf.ms?inf.ms:1)));
    pos_startpos(&P); lim.time_ms=3000; lim.max_depth=20; m=eng_search(&P,&lim,&inf); move_to_san(&P,m,s,1);
    printf("startpos: %s depth %d nps %llu\n",s,inf.depth,(unsigned long long)(inf.nodes*1000/(inf.ms?inf.ms:1)));
    /* SAN roundtrip & status */
    pos_set_fen(&P,"rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 1 3"); printf("status mate? %d\n",game_status(&P));
    pos_set_fen(&P,"7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"); printf("status stalemate? %d\n",game_status(&P));
    printf(fails?"FAILURES: %d\n":"all perft OK\n",fails);
    return fails!=0;
}
