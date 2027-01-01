#include <assert.h>
#include "../native/network-control.h"

int main(void){
 NetworkControl s={0};
 int rate=12000000;
 /* One retransmission, a keyframe-sized burst and low offered traffic do not
    indicate capacity loss on an otherwise uncongested link. */
 rate=network_target(&s,rate,24000000,10000,0,7000,2100,1);
 assert(rate==12000000 && !s.last_congestion);
 rate=network_target(&s,rate,24000000,10250,200000,7000,2100,0);
 assert(rate>12000000 && !s.last_congestion);
 for(int i=0;i<2;i++)rate=network_target(&s,rate,24000000,10500+i*250,300000,7000,2100,0);
 int before=rate;
 rate=network_target(&s,rate,24000000,11000,300000,7000,2100,0);
 assert(rate==before*80/100 && s.last_congestion==11000);
 for(int i=0;i<12;i++)rate=network_target(&s,rate,24000000,11250+i*250,0,7000,2100,0);
 assert(rate>before);
 assert(network_interval(1500000,60,15000,0)==16);
 assert(network_interval(1500000,60,12000,11000)==33);
 assert(network_interval(12000000,45,12000,11000)==22);
 NetworkControl t={0};rate=12000000;
 for(int i=0;i<4;i++)rate=network_target(&t,rate,24000000,20000+i*250,0,5000,2000,1);
 assert(rate==9600000 && t.last_congestion);
 NetworkControl u={0};rate=12000000;
 for(int i=0;i<3;i++)rate=network_target(&u,rate,24000000,30000+i*250,0,40000,2000,0);
 assert(rate==9600000 && u.last_congestion);
 return 0;
}
