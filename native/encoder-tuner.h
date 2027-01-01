#pragma once
/* DCV-style display encoder tuning: stay on video longer, defer JPEG churn. */
typedef struct {
	long video_until;
	int quality;
} EncoderTuner;

static void tuner_init(EncoderTuner *t,int quality){
	t->video_until=0;
	t->quality=quality;
}

static void tuner_mark_motion(EncoderTuner *t,long now,int changed_tiles,int total_tiles,int in_avc){
	if(total_tiles<1)return;
	if(in_avc){
		if(now+1800>t->video_until)t->video_until=now+1800;
	}else if(changed_tiles*2>=total_tiles){
		if(now+1200>t->video_until)t->video_until=now+1200;
	}
}

static int tuner_use_video(const EncoderTuner *t,long now,int changed_tiles,int total_tiles){
	if(now<t->video_until)return 1;
	return total_tiles>0 && changed_tiles*2>=total_tiles;
}

static int tuner_tile_lossless(long now,long tile_changed_at,int moving,int exact_mode){
	if(exact_mode && !moving)return 1;
	if(moving)return 0;
	return !tile_changed_at || now-tile_changed_at>=180;
}