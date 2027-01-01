#pragma once
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>

static AVCodecContext *avc;
static AVFrame *avc_frame;
static AVPacket *avc_packet;
static struct SwsContext *avc_convert;
static int64_t avc_pts;
static int avc_hevc;
static int avc_rate;
static const unsigned char *avc_src_base;
extern int avc_profile_effective;
static pthread_mutex_t avc_lock=PTHREAD_MUTEX_INITIALIZER;

static void stop_avc_unlocked(void){
 avcodec_free_context(&avc);
 av_frame_free(&avc_frame);
 av_packet_free(&avc_packet);
 sws_freeContext(avc_convert);
 avc_convert=NULL;
}
static void stop_avc(void){
 pthread_mutex_lock(&avc_lock);
 stop_avc_unlocked();
 pthread_mutex_unlock(&avc_lock);
}
static int start_avc(int w,int h){
 if(w%2||h%2)return 0;
 avc_hevc=__atomic_load_n(&prefer_hevc,__ATOMIC_RELAXED);
 const AVCodec *codec=avcodec_find_encoder_by_name(avc_hevc?"libx265":"libx264");
 if(!codec)return 0;
 avc=avcodec_alloc_context3(codec);
 avc_frame=av_frame_alloc();
 avc_packet=av_packet_alloc();
 if(!avc||!avc_frame||!avc_packet)goto fail;
 avc->width=w;avc->height=h;
 avc->pix_fmt=AV_PIX_FMT_YUV420P;
 avc->time_base=(AVRational){1,60};
 avc->framerate=(AVRational){60,1};
 avc->gop_size=60;avc->max_b_frames=0;
 avc->thread_count=0;
 avc->bit_rate=bitrate;
 avc->rc_max_rate=bitrate*12/10;
 avc->rc_buffer_size=bitrate/4;
 avc->colorspace=AVCOL_SPC_BT709;
 avc->color_primaries=AVCOL_PRI_BT709;
 avc->color_trc=AVCOL_TRC_IEC61966_2_1;
 avc->color_range=AVCOL_RANGE_MPEG;
 {
  av_opt_set(avc->priv_data,"preset","ultrafast",0);
  (void)avc_profile_effective;
 }
 av_opt_set(avc->priv_data,"tune","zerolatency",0);
 av_opt_set(avc->priv_data,"forced-idr","1",0);
 if(avc_hevc)av_opt_set(avc->priv_data,"x265-params","repeat-headers=1:annexb=1:scenecut=0:bframes=0:rc-lookahead=0:frame-threads=2:pools=4:log-level=error",0);
 else av_opt_set(avc->priv_data,"x264-params","repeat-headers=1:annexb=1:scenecut=0",0);
 if(avcodec_open2(avc,codec,NULL)<0)goto fail;
 avc_frame->format=avc->pix_fmt;avc_frame->width=w;avc_frame->height=h;
 avc_frame->colorspace=avc->colorspace;avc_frame->color_range=avc->color_range;
 if(av_frame_get_buffer(avc_frame,32)<0)goto fail;
 avc_convert=sws_getContext(w,h,AV_PIX_FMT_BGRA,w,h,AV_PIX_FMT_YUV420P,SWS_FAST_BILINEAR,NULL,NULL,NULL);
 if(!avc_convert)goto fail;
 const int *matrix=sws_getCoefficients(SWS_CS_ITU709);
 sws_setColorspaceDetails(avc_convert,matrix,1,matrix,0,0,1<<16,1<<16);
 avc_pts=0;avc_rate=bitrate;
 return 1;
fail:
 stop_avc_unlocked();return 0;
}
static int encode_avc(void){
 pthread_mutex_lock(&avc_lock);
 if(avc&&(avc_hevc!=__atomic_load_n(&prefer_hevc,__ATOMIC_RELAXED)||
     (bitrate<avc_rate*7/10||bitrate>avc_rate*15/10)))stop_avc_unlocked();
 if(!avc&&!start_avc(W,H)){
  if(!__atomic_exchange_n(&prefer_hevc,0,__ATOMIC_RELAXED)||!start_avc(W,H)){
   pthread_mutex_unlock(&avc_lock);return 0;
  }
 }
 if(av_frame_make_writable(avc_frame)<0){pthread_mutex_unlock(&avc_lock);return 0;}
 const unsigned char *row=avc_src_base?avc_src_base:(const unsigned char *)pixels[0];
 const uint8_t *src[]={row,NULL,NULL,NULL};
 int stride[]={MAX_W*4,0,0,0};
 sws_scale(avc_convert,src,stride,0,H,avc_frame->data,avc_frame->linesize);
 avc_frame->pts=avc_pts++;
 avc_frame->pict_type=__atomic_exchange_n(&force_keyframe,0,__ATOMIC_RELAXED)?AV_PICTURE_TYPE_I:AV_PICTURE_TYPE_NONE;
 if(avcodec_send_frame(avc,avc_frame)<0){pthread_mutex_unlock(&avc_lock);return 0;}
 while(avcodec_receive_packet(avc,avc_packet)==0){
  packet((Packet){avc_hevc?9:6,(uint32_t)avc_packet->size,0,0,W,H},avc_packet->data);
  av_packet_unref(avc_packet);
 }
 pthread_mutex_unlock(&avc_lock);
 return 1;
}
