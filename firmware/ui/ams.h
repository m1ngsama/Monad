#ifndef CABADGE_AMS_H
#define CABADGE_AMS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Apple Media Service: Entity Update notifications and Remote Command values. */
enum { AMS_PLAYER=0, AMS_QUEUE=1, AMS_TRACK=2 };
enum { AMS_PLAYER_NAME=0, AMS_PLAYER_PLAYBACK=1, AMS_PLAYER_VOLUME=2 };
enum { AMS_TRACK_ARTIST=0, AMS_TRACK_ALBUM=1, AMS_TRACK_TITLE=2, AMS_TRACK_DURATION=3 };
enum { AMS_PLAY=0, AMS_PAUSE=1, AMS_TOGGLE=2, AMS_NEXT=3, AMS_PREVIOUS=4, AMS_VOLUME_UP=5, AMS_VOLUME_DOWN=6 };
typedef struct {
    char player[32],artist[64],title[64];
    int state; /* 0 paused, 1 playing, 2 rewinding, 3 fast-forwarding, -1 unknown */
    float rate,elapsed,duration,volume;
    uint32_t revision;
} ams_now_t;

/* Track and player attributes the badge asks iOS to push; the write format is entity, then attribute IDs. */
static inline size_t ams_subscription(uint8_t out[4],int entity){
    out[0]=(uint8_t)entity;
    if(entity==AMS_PLAYER){out[1]=AMS_PLAYER_NAME;out[2]=AMS_PLAYER_PLAYBACK;out[3]=AMS_PLAYER_VOLUME;return 4;}
    out[1]=AMS_TRACK_ARTIST;out[2]=AMS_TRACK_TITLE;out[3]=AMS_TRACK_DURATION;return 4;
}
static inline void ams_text(char *out,size_t size,const uint8_t *p,size_t n){
    if(n>=size)n=size-1;
    /* Drop a trailing character whose bytes were cut off, whether the cut came from us or from iOS. */
    size_t start=n;while(start&&(p[start-1]&0xC0)==0x80)start--;
    if(start){unsigned lead=p[start-1],need=lead>=0xF0?4:lead>=0xE0?3:lead>=0xC0?2:1;if(n-(start-1)<need)n=start-1;}
    memcpy(out,p,n);out[n]=0;
}
/* Entity Update: entity, attribute, flags, then UTF-8 value (possibly truncated by iOS to the MTU). */
static inline bool ams_update(ams_now_t *now,const uint8_t *p,size_t n){
    if(n<3)return false;
    const uint8_t *v=p+3;size_t len=n-3;char text[64];
    ams_text(text,sizeof(text),v,len);
    if(p[0]==AMS_PLAYER&&p[1]==AMS_PLAYER_NAME)ams_text(now->player,sizeof(now->player),v,len);
    else if(p[0]==AMS_PLAYER&&p[1]==AMS_PLAYER_PLAYBACK){
        /* "state,rate,elapsed" */
        char *end;now->state=(int)strtol(text,&end,10);
        if(*end!=','){now->state=-1;return false;}
        now->rate=strtof(end+1,&end);if(*end==',')now->elapsed=strtof(end+1,NULL);
    }
    else if(p[0]==AMS_PLAYER&&p[1]==AMS_PLAYER_VOLUME)now->volume=strtof(text,NULL);
    else if(p[0]==AMS_TRACK&&p[1]==AMS_TRACK_ARTIST)ams_text(now->artist,sizeof(now->artist),v,len);
    else if(p[0]==AMS_TRACK&&p[1]==AMS_TRACK_TITLE)ams_text(now->title,sizeof(now->title),v,len);
    else if(p[0]==AMS_TRACK&&p[1]==AMS_TRACK_DURATION)now->duration=strtof(text,NULL);
    else return false;
    now->revision++;return true;
}
/* Elapsed playback seconds, extrapolated from the last update at the reported rate. */
static inline float ams_position(const ams_now_t *now,float seconds_since_update){
    float t=now->elapsed+(now->state==1?now->rate*seconds_since_update:0);
    if(t<0)t=0;
    if(now->duration>0&&t>now->duration)t=now->duration;
    return t;
}
#endif
