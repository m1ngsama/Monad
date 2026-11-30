#ifndef CABADGE_ANCS_H
#define CABADGE_ANCS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Apple Notification Center Service: Notification Source events and Data Source attribute replies. */
enum { ANCS_ADDED, ANCS_MODIFIED, ANCS_REMOVED };
enum { ANCS_FLAG_SILENT=1, ANCS_FLAG_IMPORTANT=2, ANCS_FLAG_PREEXISTING=4 };
enum { ANCS_OTHER, ANCS_INCOMING_CALL, ANCS_MISSED_CALL, ANCS_VOICEMAIL, ANCS_SOCIAL, ANCS_SCHEDULE,
       ANCS_EMAIL, ANCS_NEWS, ANCS_HEALTH, ANCS_BUSINESS, ANCS_LOCATION, ANCS_ENTERTAINMENT };
enum { ANCS_ATTR_APP=0, ANCS_ATTR_TITLE=1 };
typedef struct { uint8_t event,flags,category,count; uint32_t uid; } ancs_event_t;
typedef struct { uint32_t uid; char app[64],title[64]; } ancs_attributes_t;

static inline bool ancs_event(const uint8_t *p,size_t n,ancs_event_t *e){
    if(n<8||p[0]>ANCS_REMOVED)return false;
    *e=(ancs_event_t){p[0],p[1],p[2],p[3],(uint32_t)p[4]|p[5]<<8|p[6]<<16|(uint32_t)p[7]<<24};
    return true;
}
/* Get Notification Attributes for the app identifier, and the title only for calls (the caller). */
static inline size_t ancs_request(uint8_t out[8],uint32_t uid,bool title){
    out[0]=0;for(int i=0;i<4;i++)out[1+i]=(uint8_t)(uid>>(8*i));
    out[5]=ANCS_ATTR_APP;
    if(!title)return 6;
    out[6]=ANCS_ATTR_TITLE;out[7]=sizeof(((ancs_attributes_t*)0)->title)-1;
    return 8;
}
static inline size_t ancs_request_app(uint8_t *out,const char *app){
    size_t n=strlen(app);out[0]=1;memcpy(out+1,app,n+1);out[n+2]=0;
    return n+3; /* command, identifier, NUL, attribute 0 (display name) */
}
/* Cuts at a code point boundary so a truncated UTF-8 title never ends in half a character. */
static inline void ancs_copy(char *out,size_t size,const uint8_t *p,size_t n){
    if(n>=size)n=size-1;
    /* Drop a trailing character whose bytes were cut off, whether the cut came from us or from iOS. */
    size_t start=n;while(start&&(p[start-1]&0xC0)==0x80)start--;
    if(start){unsigned lead=p[start-1],need=lead>=0xF0?4:lead>=0xE0?3:lead>=0xC0?2:1;if(n-(start-1)<need)n=start-1;}
    memcpy(out,p,n);out[n]=0;
}
/* Get App Attributes reply: command 1, NUL-terminated identifier, then the display name. */
static inline int ancs_app_name(const uint8_t *p,size_t n,char *app,size_t app_size,char *name,size_t name_size){
    if(!n)return 0;
    if(p[0]!=1)return -1;
    const uint8_t *end=memchr(p+1,0,n-1);if(!end)return 0;
    size_t at=(size_t)(end-p)+1;
    if(at+3>n)return 0;
    size_t len=p[at+1]|p[at+2]<<8;
    if(p[at]!=0)return -1;
    if(at+3+len>n)return 0;
    ancs_copy(app,app_size,p+1,(size_t)(end-p)-1);ancs_copy(name,name_size,p+at+3,len);
    return (int)(at+3+len);
}
/* Data Source replies may span several notifications; returns the bytes consumed once complete, 0 if more is needed, -1 if malformed. */
static inline int ancs_attributes(const uint8_t *p,size_t n,int wanted,ancs_attributes_t *out){
    if(n<5)return 0;
    if(p[0]!=0)return -1;
    *out=(ancs_attributes_t){.uid=(uint32_t)p[1]|p[2]<<8|p[3]<<16|(uint32_t)p[4]<<24};
    size_t at=5;
    for(int i=0;i<wanted;i++){
        if(at+3>n)return 0;
        uint8_t id=p[at];size_t len=p[at+1]|p[at+2]<<8;at+=3;
        if(at+len>n)return 0;
        if(id==ANCS_ATTR_APP)ancs_copy(out->app,sizeof(out->app),p+at,len);
        else if(id==ANCS_ATTR_TITLE)ancs_copy(out->title,sizeof(out->title),p+at,len);
        else return -1;
        at+=len;
    }
    return (int)at;
}
#endif
