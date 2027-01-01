#pragma once
/* TCP delivery rate measures traffic offered, not available link capacity. */
typedef struct {
 unsigned pressure_samples, retrans_samples;
 long last_congestion;
} NetworkControl;

static int network_interval(int bitrate,int fps,long now,long last_congestion){
 int interval=1000/fps;
 /* Only lower the frame rate when a recent congestion event justifies it. */
 if(last_congestion && now-last_congestion<3000){
  int limited=bitrate<2000000?33:bitrate<6000000?22:0;
  if(limited && limited>interval)interval=limited;
 }
 return interval;
}

static int network_target(NetworkControl *state,int bitrate,int cap,long now,
                          int queue,unsigned rtt,unsigned floor,int retrans){
 int pressure=queue>262144 || (floor && rtt>floor+30000);
 state->pressure_samples=pressure?state->pressure_samples+1:0;
 state->retrans_samples=retrans?state->retrans_samples+1:0;
 if((state->pressure_samples>=3 || state->retrans_samples>=4) &&
    (!state->last_congestion || now-state->last_congestion>=1000)){
  bitrate=bitrate*80/100;
  state->last_congestion=now;
 }else if(!pressure && !retrans &&
          (!state->last_congestion || now-state->last_congestion>2000)){
  bitrate+=750000;
 }
 if(bitrate<1500000)bitrate=1500000;
 if(bitrate>cap)bitrate=cap;
 return bitrate;
}
