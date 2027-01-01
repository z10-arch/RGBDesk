#include "wire.h"
#include "network-control.h"
#include "encoder-tuner.h"
#include "tile-diff.h"
#include "tr_capture.h"
#include "tr_input.h"
#include <arpa/inet.h>
#include <linux/tcp.h>
#include <linux/sockios.h>
#include <sys/ioctl.h>
#include <pulse/simple.h>
#include <turbojpeg.h>
#include <png.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/wait.h>
enum {MAX_W=3840,MAX_H=2160,B=128};
static _Atomic int W=1920,H=1080;
static uint64_t requested_viewport;
static int viewport_supported;
bool rgb_capture_resize(tr_capture_t *cap,uint32_t w,uint32_t h,int fps);
static unsigned char latest[MAX_H][MAX_W*4], pixels[MAX_H][MAX_W*4], old[MAX_H][MAX_W*4];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER,tx=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t wait_mtx=PTHREAD_MUTEX_INITIALIZER,enc_mtx=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wait_cond=PTHREAD_COND_INITIALIZER,enc_cond=PTHREAD_COND_INITIALIZER;
static volatile int enc_pending,enc_stop,enc_busy;
static unsigned char enc_buf[MAX_H][MAX_W*4];
static uint64_t enc_stamp;
static int enc_marker;
static EncoderTuner encoder_tuner;
static int fd,dirty;
static long captured_at;
void tr_input_mouse_smooth_scroll(tr_input_t *in,double dx,double dy);
void tr_input_mouse_smooth_scroll_end(tr_input_t *in,unsigned axes);
static int exact=1; /* Automatic desktop/video refinement. */
static int video_quality=82;
static unsigned long video_bytes;
static int frame_markers;
static int allow_avc;
static int allow_hevc, prefer_hevc, allow_rle;
static unsigned packets_sent;
static int was_avc;
static int force_keyframe;
static int bitrate=8000000;
static int frame_interval=16;
enum {PROFILE_AUTO,PROFILE_EXTREME,PROFILE_BALANCED,PROFILE_EFFICIENT};
int avc_profile_effective=PROFILE_BALANCED;
static int profile_requested=PROFILE_AUTO,profile_effective=PROFILE_BALANCED;
static int profile_supported;
static long interaction_at,motion_at;
static int profile_cap=12000000,profile_fps=45;
static int profile_start=6000000;
static int previous_profile=-1,previous_requested=-1;
static long profile_status_at;
static int last_report_bitrate;

static unsigned rtt_floor;
static unsigned network_rtt;
static unsigned previous_retrans;
static long network_sample_at;
static int network_queue;
static NetworkControl network_control;
static long last_network_log;
static long millis(void);

static void adapt_network(long now){
 if(now-network_sample_at<250)return;
 struct tcp_info info={0};
 socklen_t len=sizeof info;
 if(getsockopt(fd,IPPROTO_TCP,TCP_INFO,&info,&len))return;
 ioctl(fd,SIOCOUTQNSD,&network_queue);
 if(info.tcpi_rtt && (!rtt_floor||info.tcpi_rtt<rtt_floor))rtt_floor=info.tcpi_rtt;
 network_rtt=info.tcpi_rtt;
 int retrans=network_sample_at && info.tcpi_total_retrans>previous_retrans;
 bitrate=network_target(&network_control,bitrate,profile_cap,now,network_queue,
                        info.tcpi_rtt,rtt_floor,retrans);
 frame_interval=network_interval(bitrate,profile_fps,now,network_control.last_congestion);
 previous_retrans=info.tcpi_total_retrans;network_sample_at=now;
 if(now-last_network_log>=2000){
  fprintf(stderr,"NET target=%d kbps interval=%d ms rtt=%u us queued=%d\n",bitrate/1000,frame_interval,network_rtt,network_queue);
  last_network_log=now;
 }
}
static tjhandle jpeg;
static void capture(const tr_frame_t *f,void *unused){
 (void)unused;
 if(!f->shm_data || f->width!=(uint32_t)W || f->height!=(uint32_t)H || f->stride<(uint32_t)W*4)return;
 pthread_mutex_lock(&lock);
 for(int y=0;y<H;y++) memcpy(latest[y],f->shm_data+(f->y_invert?H-1-y:y)*f->stride,W*4);
 captured_at=millis();dirty=1;
 pthread_mutex_unlock(&lock);
 pthread_mutex_lock(&wait_mtx);
 pthread_cond_signal(&wait_cond);
 pthread_mutex_unlock(&wait_mtx);
}
static void push(const void *ptr,size_t n){
 const char *p=ptr;
 while(n){ssize_t k=send(fd,p,n,MSG_NOSIGNAL);if(k<=0)_exit(0);n-=k;p+=k;}
}
static void packet(Packet p,void *data){
 pthread_mutex_lock(&tx);push(&p,sizeof p);push(data,p.bytes);pthread_mutex_unlock(&tx);
 if(p.type==1||p.type==2||p.type==6||p.type==9||p.type==10)packets_sent++;
}
#include "avc-server.h"
static void *avc_worker(void *unused){
 (void)unused;
 for(;;){
  pthread_mutex_lock(&enc_mtx);
  while(!enc_pending&&!enc_stop)pthread_cond_wait(&enc_cond,&enc_mtx);
  if(enc_stop){pthread_mutex_unlock(&enc_mtx);return NULL;}
  enc_pending=0;
  enc_busy=1;
  uint64_t stamp=enc_stamp;
  int marker=enc_marker;
  pthread_mutex_unlock(&enc_mtx);
  pthread_mutex_lock(&lock);
  int h=H;
  memcpy(enc_buf,latest,(size_t)h*MAX_W*4);
  pthread_mutex_unlock(&lock);
  avc_src_base=enc_buf[0];
  if(!encode_avc()){
   stop_avc();
   __atomic_store_n(&allow_avc,0,__ATOMIC_RELAXED);
  }else if(marker){
   unsigned char end=1;
   if(!stamp)stamp=millis();
   packet((Packet){5,1,(uint32_t)stamp,(uint32_t)(stamp>>32),0,0},&end);
  }
  avc_src_base=NULL;
  pthread_mutex_lock(&enc_mtx);
  enc_busy=0;
  pthread_mutex_unlock(&enc_mtx);
 }
}
static void wake_encode(uint64_t stamp,int marker){
 pthread_mutex_lock(&enc_mtx);
 enc_stamp=stamp;
 enc_marker=marker;
 enc_pending=1;
 pthread_cond_signal(&enc_cond);
 pthread_mutex_unlock(&enc_mtx);
}
static int encoder_busy(void){
 pthread_mutex_lock(&enc_mtx);
 int busy=enc_pending||enc_busy;
 pthread_mutex_unlock(&enc_mtx);
 return busy;
}
enum {AUDIO_Q=32};
static unsigned char audio_pcm[AUDIO_Q][3840];
static uint64_t audio_when[AUDIO_Q];
static int audio_head,audio_count;
static pthread_mutex_t audio_mtx=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t audio_ready=PTHREAD_COND_INITIALIZER;
static void queue_audio(const void *pcm,uint64_t stamp){
 pthread_mutex_lock(&audio_mtx);
 if(audio_count==AUDIO_Q){
  audio_head=(audio_head+1)%AUDIO_Q;
  audio_count--;
 }
 int slot=(audio_head+audio_count)%AUDIO_Q;
 memcpy(audio_pcm[slot],pcm,3840);
 audio_when[slot]=stamp;
 audio_count++;
 pthread_cond_signal(&audio_ready);
 pthread_mutex_unlock(&audio_mtx);
}
static void *audio_sender(void *unused){
 (void)unused;
 for(;;){
  unsigned char pcm[3840];
  uint64_t stamp;
  pthread_mutex_lock(&audio_mtx);
  while(!audio_count)pthread_cond_wait(&audio_ready,&audio_mtx);
  memcpy(pcm,audio_pcm[audio_head],sizeof pcm);
  stamp=audio_when[audio_head];
  audio_head=(audio_head+1)%AUDIO_Q;
  audio_count--;
  pthread_mutex_unlock(&audio_mtx);
  packet((Packet){3,sizeof pcm,(uint32_t)stamp,(uint32_t)(stamp>>32),0,0},pcm);
 }
 return NULL;
}
static void *sound(void *arg){
 (void)arg;
 pa_sample_spec spec={PA_SAMPLE_S16LE,48000,2};
 pa_buffer_attr attr={.maxlength=3840*16,.tlength=(uint32_t)-1,.prebuf=(uint32_t)-1,.minreq=(uint32_t)-1,.fragsize=3840};
 pa_simple *s=pa_simple_new(NULL,"RGBDesk",PA_STREAM_RECORD,"@DEFAULT_MONITOR@","desktop",&spec,NULL,&attr,NULL);
 short buf[1920];
 if(s)while(!pa_simple_read(s,buf,sizeof buf,NULL)){
  uint64_t stamp=millis();
  pa_usec_t delay=pa_simple_get_latency(s,NULL);
  if(delay!=(pa_usec_t)-1&&delay/1000<stamp)stamp-=delay/1000;
  queue_audio(buf,stamp);
 }
 return NULL;
}
static void *input(void *arg){
 tr_input_t *in=arg;
 Input e;
 unsigned smooth_axes=0;
 while(recv(fd,&e,sizeof e,MSG_WAITALL)==sizeof e){
  e.key[31]=0;
  if(e.type==1||e.type==2||e.type==3||e.type==4||e.type==12)
   __atomic_store_n(&interaction_at,millis(),__ATOMIC_RELAXED);
  switch(e.type){
   case 1:tr_input_mouse_move(in,e.a/(double)W,e.b/(double)H);break;
   case 2:tr_input_mouse_button(in,e.a,e.b);break;
   case 3:tr_input_mouse_wheel(in,e.a,e.b);break;
   case 4:
    tr_input_key(in,e.key,e.a,e.b);
    if(e.a&&(!strcmp(e.key,"KeyL")||!strcmp(e.key,"KeyJ")||!strcmp(e.key,"ArrowLeft")||!strcmp(e.key,"ArrowRight")))
     __atomic_store_n(&force_keyframe,1,__ATOMIC_RELAXED);
    break;
   case 5:tr_input_mouse_smooth_scroll_end(in,smooth_axes);smooth_axes=0;tr_input_release_all(in);break;
   case 6:__atomic_store_n(&exact,e.a!=0,__ATOMIC_RELAXED);break;
   case 8:__atomic_store_n(&allow_avc,0,__ATOMIC_RELAXED);break;
   case 9:__atomic_store_n(&prefer_hevc,e.a!=0&&allow_hevc,__ATOMIC_RELAXED);break;
   case 10:__atomic_store_n(&prefer_hevc,0,__ATOMIC_RELAXED);break;
   case 11:if(e.a>=PROFILE_AUTO&&e.a<=PROFILE_EFFICIENT)__atomic_store_n(&profile_requested,e.a,__ATOMIC_RELAXED);break;
   case 12:smooth_axes|=(e.a?1:0)|(e.b?2:0);tr_input_mouse_smooth_scroll(in,e.a,e.b);break;
   case 13:tr_input_mouse_smooth_scroll_end(in,smooth_axes);smooth_axes=0;break;
   case 14:
    if(viewport_supported&&e.a>=800&&e.a<=MAX_W&&e.b>=600&&e.b<=MAX_H)
     __atomic_store_n(&requested_viewport,((uint64_t)(e.a&~1)<<32)|(uint32_t)(e.b&~1),__ATOMIC_RELAXED);
    break;
  }
 }
 tr_input_release_all(in);_exit(0);
}
// Runs of identical RGB pixels, including across row boundaries. For flat
// desktops this avoids the PNG compressor entirely; complex regions use PNG.
static int encode_runs(int x,int y,int w,int h){
 size_t total=(size_t)w*h,limit=total*3/8;
 if(limit<5)return 0;
 unsigned char *out=malloc(limit);if(!out)return 0;
 size_t n=0,index=0;
 while(index<total){
  const unsigned char *p=pixels[y+index/w]+4*(x+index%w);
  unsigned run=1;
  while(index+run<total&&run<65535){
   size_t i=index+run;
   const unsigned char *q=pixels[y+i/w]+4*(x+i%w);
   if(p[0]!=q[0]||p[1]!=q[1]||p[2]!=q[2])break;
   run++;
  }
  if(n+5>limit){free(out);return 0;}
  out[n++]=run&255;out[n++]=run>>8;
  out[n++]=p[0];out[n++]=p[1];out[n++]=p[2];index+=run;
 }
 packet((Packet){10,(uint32_t)n,x,y,w,h},out);
 free(out);return 1;
}
static void encode(int x,int y,int w,int h,int lossless){
 unsigned char *src=pixels[y]+4*x;
 if(lossless){
  if(allow_rle&&encode_runs(x,y,w,h))return;
  unsigned char *bgr=malloc((size_t)w*h*3);
  if(!bgr)return;
  for(int j=0;j<h;j++)for(int i=0;i<w;i++)
   memcpy(bgr+((size_t)j*w+i)*3,src+j*MAX_W*4+i*4,3);
  png_image img={.version=PNG_IMAGE_VERSION,.width=w,.height=h,.format=PNG_FORMAT_BGR,.flags=PNG_IMAGE_FLAG_FAST};
  png_alloc_size_t n=PNG_IMAGE_PNG_SIZE_MAX(img);
  unsigned char *out=malloc(n);
  if(out && png_image_write_to_memory(&img,out,&n,0,bgr,w*3,NULL))
   packet((Packet){2,n,x,y,w,h},out);
  free(out);
  free(bgr);
 }else{
  unsigned char *out=NULL;unsigned long n=0;
  if(!tjCompress2(jpeg,src,w,MAX_W*4,h,TJPF_BGRX,&out,&n,TJSAMP_420,video_quality,TJFLAG_FASTDCT))
   {packet((Packet){1,n,x,y,w,h},out);video_bytes+=n;}
  tjFree(out);
 }
}
static long millis(void){
 struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec*1000+t.tv_nsec/1000000;
}
static void update_profile(tr_capture_t *cap,long now){
 int requested=__atomic_load_n(&profile_requested,__ATOMIC_RELAXED);
 int effective=requested;
 if(requested==PROFILE_AUTO){
  long input_time=__atomic_load_n(&interaction_at,__ATOMIC_RELAXED);
  effective=motion_at&&now-motion_at<2000?PROFILE_EXTREME:
    input_time&&now-input_time<5000?PROFILE_BALANCED:PROFILE_EFFICIENT;
 }
 if(effective!=previous_profile){
  profile_effective=effective;
  avc_profile_effective=effective;
  switch(effective){
   case PROFILE_EXTREME:profile_cap=24000000;profile_fps=60;profile_start=12000000;break;
   case PROFILE_EFFICIENT:profile_cap=5000000;profile_fps=30;profile_start=3000000;break;
   default:profile_cap=12000000;profile_fps=45;profile_start=6000000;break;
  }
  if((!network_control.last_congestion || now-network_control.last_congestion>2500) && bitrate<profile_start)bitrate=profile_start;
  if(bitrate>profile_cap)bitrate=profile_cap;
  tr_capture_set_fps(cap,profile_fps);
  frame_interval=network_interval(bitrate,profile_fps,now,network_control.last_congestion);
  fprintf(stderr,"PROFILE selected=%d effective=%d cap=%d fps=%d\n",requested,effective,profile_cap,profile_fps);
 }
 if(profile_supported&&(effective!=previous_profile||requested!=previous_requested||
    (now-profile_status_at>1000 && bitrate/100000!=last_report_bitrate/100000))){
  unsigned char status=1;
  packet((Packet){11,1,requested,effective,profile_fps,bitrate/1000},&status);
  profile_status_at=now;last_report_bitrate=bitrate;
 }
 previous_profile=effective;previous_requested=requested;
}
static void stream(void){
 Input hello;
 if(recv(fd,&hello,sizeof hello,MSG_WAITALL)!=sizeof hello || hello.type!=7)_exit(1);
 hello.key[31]=0;
 frame_markers=strstr(hello.key,",frames")!=NULL;
 allow_avc=strstr(hello.key,",avc")!=NULL;
 allow_hevc=strstr(hello.key,",hevc")!=NULL;
 allow_rle=strstr(hello.key,",rle")!=NULL;
 profile_supported=strstr(hello.key,",modes")!=NULL;
 viewport_supported=profile_supported&&getenv("RGB_GNOME_VIRTUAL")!=NULL;
 if(!profile_supported)profile_requested=PROFILE_BALANCED;
 int w=hello.a,h=hello.b,dpi=atoi(hello.key);
 if(!getenv("RGB_GNOME_NATIVE")&&w>=800&&w<=MAX_W&&h>=600&&h<=MAX_H){
  if(dpi<96||dpi>192)dpi=96;
  char command[200];
  snprintf(command,sizeof command,"swaymsg -s \"$XDG_RUNTIME_DIR\"/sway-ipc*.sock output HEADLESS-1 mode %dx%d scale %.2f >/dev/null",w,h,dpi/96.0);
  if(system(command)==0){W=w;H=h;}
 }
 if(getenv("RGB_GNOME_VIRTUAL")&&w>=800&&w<=MAX_W&&h>=600&&h<=MAX_H){
  W=w&~1;H=h&~1;
  char width[16],height[16];
  snprintf(width,sizeof width,"%d",W);snprintf(height,sizeof height,"%d",H);
  setenv("RGB_CAPTURE_WIDTH",width,1);setenv("RGB_CAPTURE_HEIGHT",height,1);
 }
 unsigned char accepted=viewport_supported?2:1;
 packet((Packet){4,1,0,0,W,H},&accepted);
 tr_input_t *in=tr_input_create();
 tr_capture_t *cap=tr_capture_create(NULL,60,capture,NULL);
 if(!cap||!in)_exit(1);
 if(!getenv("RGB_DMABUF"))tr_capture_disable_dmabuf(cap);
 tr_capture_set_show_cursor(cap,false);
 if(tr_capture_start(cap))_exit(2);
 if(tr_capture_get_portal_session(cap))tr_input_set_portal_session(in,tr_capture_get_portal_session(cap));
 pthread_t t;pthread_create(&t,NULL,input,in);pthread_create(&t,NULL,sound,NULL);pthread_create(&t,NULL,audio_sender,NULL);
 pthread_condattr_t wait_attr;
 pthread_condattr_init(&wait_attr);
 pthread_condattr_setclock(&wait_attr,CLOCK_MONOTONIC);
 pthread_cond_init(&wait_cond,&wait_attr);
 pthread_condattr_destroy(&wait_attr);
 jpeg=tjInitCompress();
 tuner_init(&encoder_tuner,video_quality);
 enc_stop=0;
 pthread_t enc_thread;
 pthread_create(&enc_thread,NULL,avc_worker,NULL);
 long due[(MAX_H+B-1)/B][(MAX_W+B-1)/B]={0};
 long changed[(MAX_H+B-1)/B][(MAX_W+B-1)/B]={0};
 long rate_start=millis(),last_frame=0,frame_stamp=0;
 int first=1, previous_mode=-1;
 for(;;){
  long tick=millis();
  if(tick-last_frame<frame_interval){
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC,&ts);
   long rem=frame_interval-(tick-last_frame);
   ts.tv_nsec+=(long long)rem*1000000L;
   while(ts.tv_nsec>=1000000000L){ts.tv_sec++;ts.tv_nsec-=1000000000L;}
   pthread_mutex_lock(&wait_mtx);
   pthread_cond_timedwait(&wait_cond,&wait_mtx,&ts);
   pthread_mutex_unlock(&wait_mtx);
   continue;
  }
  tick=millis();
  update_profile(cap,tick);
  adapt_network(tick);
  uint64_t resize=__atomic_exchange_n(&requested_viewport,0,__ATOMIC_RELAXED);
  if(resize){
   int new_w=resize>>32,new_h=(uint32_t)resize;
   if(new_w!=W||new_h!=H){
    int old_w=W,old_h=H;
    if(rgb_capture_resize(cap,new_w,new_h,profile_fps)){
     pthread_mutex_lock(&lock);
     W=new_w;H=new_h;dirty=0;
     pthread_mutex_unlock(&lock);
     stop_avc();was_avc=0;first=1;encoder_tuner.video_until=0;motion_at=0;
     memset(due,0,sizeof due);memset(changed,0,sizeof changed);
     unsigned char accepted=2;
     packet((Packet){4,1,0,0,W,H},&accepted);
     tr_capture_request_settle(cap);
     fprintf(stderr,"VIEWPORT %dx%d\n",W,H);
    }else{
     rgb_capture_resize(cap,old_w,old_h,profile_fps);
     unsigned char accepted=2;
     packet((Packet){4,1,0,0,W,H},&accepted);
    }
   }
  }
  if(tick-last_frame<frame_interval)continue;
  if(avc && ioctl(fd,SIOCOUTQNSD,&network_queue)==0 && network_queue>786432)continue;
  last_frame=millis();
  pthread_mutex_lock(&lock);int fresh=dirty;dirty=0;
  if(fresh){memcpy(pixels,latest,(size_t)H*MAX_W*4);frame_stamp=captured_at;}
  pthread_mutex_unlock(&lock);
  if(!fresh&&first)continue;
  if(was_avc&&!__atomic_load_n(&allow_avc,__ATOMIC_RELAXED)){
   first=1;fresh=1;was_avc=0;stop_avc();
  }
  int current_mode=__atomic_load_n(&exact,__ATOMIC_RELAXED);
  if(current_mode!=previous_mode){first=1;fresh=1;previous_mode=current_mode;}
  long now=millis();
  if(now-rate_start>=1000){
   unsigned long bps=video_bytes*1000/(now-rate_start);
   if(bps>(unsigned)bitrate/8 && video_quality>48)video_quality-=5;
   else if(bps<(unsigned)bitrate/12 && video_quality<82)video_quality+=2;
   video_bytes=0;rate_start=now;
  }
  unsigned before=packets_sent;
  int changed_tiles=0, total_tiles=((W+B-1)/B)*((H+B-1)/B);
  if(fresh&&!first)for(int y=0;y<H;y+=B)for(int x=0;x<W;x+=B){
   int h=y+B>H?H-y:B,w=W-x<B?W-x:B;
   if(tile_rows_differ(pixels[y]+4*x,old[y]+4*x,MAX_W*4,w,h))changed_tiles++;
  }
  tuner_mark_motion(&encoder_tuner,now,changed_tiles,total_tiles,was_avc);
  if(changed_tiles*3>=total_tiles){
   motion_at=now;
   update_profile(cap,now);
  }
  int video_mode=tuner_use_video(&encoder_tuner,now,changed_tiles,total_tiles);
  if(video_mode){motion_at=now;update_profile(cap,now);}
  if(!fresh && was_avc && video_mode)continue;
  if(fresh&&!first && video_mode && __atomic_load_n(&allow_avc,__ATOMIC_RELAXED)){
   if(!was_avc)__atomic_store_n(&force_keyframe,1,__ATOMIC_RELAXED);
   wake_encode(frame_stamp?frame_stamp:now,frame_markers);
   was_avc=1;
   for(int y=0;y<H;y+=B)for(int x=0;x<W;x+=B){
    changed[y/B][x/B]=now;due[y/B][x/B]=now+800;
   }
  } else if(was_avc && encoder_busy()){
   /* Keep the last presented frame until the encoder finishes this one. */
  } else if(was_avc && (!video_mode || !__atomic_load_n(&allow_avc,__ATOMIC_RELAXED))){
   // A GPU-only client has no CPU copy of the last AVC frame. Restore every pixel.
   stop_avc();was_avc=0;
   for(int y=0;y<H;y+=B)encode(0,y,W,H-y<B?H-y:B,1);
   memset(due,0,sizeof due);
  } else if(changed_tiles*3>=total_tiles*2){
   stop_avc();encode(0,0,W,H,0);
   for(int y=0;y<H;y+=B)for(int x=0;x<W;x+=B){
    changed[y/B][x/B]=now;due[y/B][x/B]=now+400;
   }
  } else {stop_avc();for(int y=0;y<H;y+=B){
   int h=y+B>H?H-y:B,run=-1,mode=0;
   for(int x=0;x<=((W+B-1)/B)*B;x+=B){
    int next=0;
    if(x<W){
     long *d=&due[y/B][x/B];
     if(fresh){
      int tw=W-x<B?W-x:B;
      if(first||tile_rows_differ(pixels[y]+4*x,old[y]+4*x,MAX_W*4,tw,h)){
       long *last=&changed[y/B][x/B];
       int moving=*last && now-*last<280;
       long prev=*last;
       *last=now;
       if(!first && (moving || !current_mode)){next=1;*d=now+280;}
       else if(tuner_tile_lossless(now,prev,moving,current_mode)){next=2;*d=0;}
       else {next=1;*d=now+280;}
      }
     }
     if(!next && *d && now>=*d){next=2;*d=0;}
    }
    if(next!=mode){
     if(mode)encode(run,y,(x<W?x:W)-run,h,mode==2);
     mode=next;run=x;
    }
   }
  }
  }
  if(frame_markers&&packets_sent!=before&&!was_avc){
   unsigned char end=1;
   uint64_t stamp=frame_stamp?frame_stamp:now;
   packet((Packet){5,1,(uint32_t)stamp,(uint32_t)(stamp>>32),0,0},&end);
  }
  if(fresh){memcpy(old,pixels,(size_t)H*MAX_W*4);first=0;}
 }
}
int main(void){
 const char *token=getenv("RGB_KEY");
 int port=getenv("RGB_GNOME_NATIVE")?7452:7451;
 const char *port_env=getenv("RGB_PORT");
 if(port_env){int candidate=atoi(port_env);if(candidate<1024||candidate>65535)return 1;port=candidate;}
 struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port)};
 if(!token||strlen(token)!=32||inet_pton(AF_INET,getenv("TR_VPN_IP"),&addr.sin_addr)!=1)return 1;
 int listener=socket(AF_INET,SOCK_STREAM,0),yes=1;
 setsockopt(listener,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof yes);
 if(bind(listener,(void*)&addr,sizeof addr)||listen(listener,16)){perror("listen");return 1;}
 pid_t viewer=0;
 for(;;){
  if(viewer>0&&waitpid(viewer,NULL,WNOHANG)==viewer)viewer=0;
  fd=accept(listener,NULL,NULL);if(fd<0)continue;
  struct timeval timeout={5,0};
  setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
  setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
  setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&yes,sizeof yes);
  int queue=524288;setsockopt(fd,SOL_SOCKET,SO_SNDBUF,&queue,sizeof queue);
  char key[32];
  ssize_t got=recv(fd,key,32,MSG_WAITALL);
  if(got==32&&!memcmp(key,token,32)){
   timeout.tv_sec=0;setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
   timeout.tv_sec=5;setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
   if(viewer>0){kill(viewer,SIGTERM);waitpid(viewer,NULL,0);viewer=0;}
   viewer=fork();
   if(viewer==0){close(listener);stream();_exit(0);}
   if(viewer<0)viewer=0;
  }else{
   shutdown(fd,SHUT_RDWR);
  }
  close(fd);
 }
}
