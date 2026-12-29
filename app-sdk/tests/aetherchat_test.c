/* Host test of the chat and HTTP logic with stand-in board calls. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "../../apps/aetherchat/aetherchat.c"
uint32_t lap_random(void){return 42;} uint32_t lap_millis(void){return 0;}
void lap_time(lap_time_t*t){memset(t,0,sizeof*t);}
int lap_save(const char*a,const void*b,size_t c){(void)a;(void)b;(void)c;return 0;}
static cli_t k;
static const char *run(const char *rq){ strcpy(k.rq,rq); k.len=0; handle(&k); return k.len?k.out:""; }
int main(void){
    h.next=1; new_pin();
    const char *post="POST /s HTTP/1.1\r\nX-Pin: 000042\r\nContent-Length: 5\r\n\r\n7\nhej";
    assert(strstr(run(post),"200 OK")); run(post); assert(h.n==1);
    assert(strstr(run("GET /m?a=0 HTTP/1.1\r\nx-pin: 000042\r\n\r\n"),"\thej\n"));
    assert(strstr(run("GET /m?a=0 HTTP/1.1\r\nX-Pin: 111111\r\n\r\n"),"403"));
    assert(!*run("POST /s HTTP/1.1\r\nContent-Length: 9\r\n\r\n1\n"));
    assert(strstr(run("POST /s HTTP/1.1\r\nContent-Length: 5000\r\n\r\n"),"413"));
    for(int i=0;i<40;i++) assert(add(0,0,"x"));
    assert(h.n==NMSG);
    add(0,0,"reply"); run("GET /m?a=999 HTTP/1.1\r\nX-Pin: 000042\r\n\r\n"); assert(h.m[h.n-1].seen);
    puts("all tests passed"); return 0;
}
