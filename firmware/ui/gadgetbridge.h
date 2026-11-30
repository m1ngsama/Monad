#ifndef CABADGE_GADGETBRIDGE_H
#define CABADGE_GADGETBRIDGE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Gadgetbridge's Bangle.js protocol: one "\x10GB({...})" line per message, JavaScript-like rather than JSON.
   Strings use \xNN, \uXXXX and octal escapes, and may be atob("...") when base64 is shorter.
   Text is Latin-1 unless escaped, so every value is re-encoded to UTF-8 here. */
enum { GB_NONE, GB_NOTIFY, GB_DISMISS, GB_CALL, GB_MUSIC_INFO, GB_MUSIC_STATE, GB_TIME };
typedef struct {
    int type;
    long id;
    char src[32],title[64],sender[48],name[48],artist[64],track[64],cmd[16],state[16];
    float dur,position;
    int64_t unix_s; int zone_minutes; bool has_zone;
} gb_message_t;

static inline size_t gb_utf8(char *out,size_t at,size_t size,uint32_t c){
    char b[4];size_t n=c<0x80?(b[0]=(char)c,1):c<0x800?(b[0]=(char)(0xC0|c>>6),b[1]=(char)(0x80|(c&63)),2):
        (b[0]=(char)(0xE0|c>>12),b[1]=(char)(0x80|(c>>6&63)),b[2]=(char)(0x80|(c&63)),3);
    if(at+n>=size)return at;
    memcpy(out+at,b,n);return at+n;
}
static inline int gb_b64(char c){
    return c>='A'&&c<='Z'?c-'A':c>='a'&&c<='z'?c-'a'+26:c>='0'&&c<='9'?c-'0'+52:c=='+'?62:c=='/'?63:-1;
}
static inline int gb_hex(const char *p,int n){
    int v=0;for(int i=0;i<n;i++){char c=p[i];int d=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;if(d<0)return -1;v=v*16+d;}
    return v;
}
/* Parses one string value at *p ("..." or atob("...")); writes UTF-8 to out (may be NULL) and advances *p. */
static inline bool gb_string(const char **p,const char *end,char *out,size_t size){
    const char *s=*p;size_t at=0;char scratch[1];if(!out){out=scratch;size=1;}
    bool b64=end-s>6&&!memcmp(s,"atob(",5);if(b64)s+=5;
    if(s>=end||(*s!='"'&&*s!='\''))return false;
    char quote=*s++;uint32_t acc=0;int bits=0;
    while(s<end&&*s!=quote){
        uint32_t c=(uint8_t)*s++;
        if(c=='\\'&&s<end){
            char e=*s++;
            if(e=='x'&&end-s>=2){int v=gb_hex(s,2);if(v<0)return false;c=(uint32_t)v;s+=2;}
            else if(e=='u'&&end-s>=4){int v=gb_hex(s,4);if(v<0)return false;c=(uint32_t)v;s+=4;}
            else if(e>='0'&&e<='7'){c=(uint32_t)(e-'0');while(s<end&&*s>='0'&&*s<='7'&&c<32)c=c*8+(uint32_t)(*s++-'0');}
            else c=e=='n'?'\n':e=='t'?'\t':e=='r'?'\r':(uint8_t)e;
        }
        if(b64){int v=gb_b64((char)c);if(v<0)continue;acc=acc<<6|(uint32_t)v;bits+=6;if(bits>=8){bits-=8;c=acc>>bits&255;}else continue;}
        if(c<32)c=' ';
        at=gb_utf8(out,at,size,c);
    }
    if(s>=end)return false;
    s++;if(b64){if(s>=end||*s!=')')return false;s++;}
    if(size)out[at<size?at:size-1]=0;
    *p=s;return true;
}
static inline void gb_skip(const char **p,const char *end){
    const char *s=*p;int depth=0;
    while(s<end){
        if(*s=='"'||*s=='\''||(end-s>5&&!memcmp(s,"atob(",5))){if(!gb_string(&s,end,NULL,0))break;if(!depth)break;continue;}
        if(*s=='{'||*s=='[')depth++;
        else if(*s=='}'||*s==']'){if(!depth)break;depth--;if(!depth){s++;break;}}
        else if(!depth&&*s==',')break;
        s++;
    }
    *p=s;
}
static inline void gb_field(gb_message_t *m,const char *key,size_t klen,const char **p,const char *end){
    #define GB_IS(k) (klen==sizeof(k)-1&&!memcmp(key,k,klen))
    char *dst=NULL;size_t size=0;char kind[16];
    if(GB_IS("t")){dst=kind;size=sizeof(kind);}
    else if(GB_IS("src")){dst=m->src;size=sizeof(m->src);}
    else if(GB_IS("title")){dst=m->title;size=sizeof(m->title);}
    else if(GB_IS("sender")){dst=m->sender;size=sizeof(m->sender);}
    else if(GB_IS("name")){dst=m->name;size=sizeof(m->name);}
    else if(GB_IS("artist")){dst=m->artist;size=sizeof(m->artist);}
    else if(GB_IS("track")){dst=m->track;size=sizeof(m->track);}
    else if(GB_IS("cmd")){dst=m->cmd;size=sizeof(m->cmd);}
    else if(GB_IS("state")){dst=m->state;size=sizeof(m->state);}
    if(dst&&gb_string(p,end,dst,size)){
        if(dst==kind)m->type=!strcmp(kind,"notify")?GB_NOTIFY:!strcmp(kind,"notify-")?GB_DISMISS:!strcmp(kind,"call")?GB_CALL:
            !strcmp(kind,"musicinfo")?GB_MUSIC_INFO:!strcmp(kind,"musicstate")?GB_MUSIC_STATE:GB_NONE;
        return;
    }
    if(GB_IS("id")||GB_IS("dur")||GB_IS("position")){
        char *stop;double v=strtod(*p,&stop);
        if(stop!=*p){if(GB_IS("id"))m->id=(long)v;else if(GB_IS("dur"))m->dur=(float)v;else m->position=(float)v;*p=stop;return;}
    }
    gb_skip(p,end);
    #undef GB_IS
}
/* Parses one complete line without the trailing newline. Body text is deliberately never read. */
static inline bool gb_parse(const char *line,size_t n,gb_message_t *m){
    memset(m,0,sizeof(*m));
    const char *s=line,*end=line+n;
    if(s<end&&*s=='\x10')s++;
    if(end-s>8&&!memcmp(s,"setTime(",8)){
        char *stop;m->unix_s=strtoll(s+8,&stop,10);if(stop==s+8)return false;
        const char *z=strstr(stop,"E.setTimeZone(");
        if(z&&z<end){double h=strtod(z+14,NULL);m->zone_minutes=(int)(h*60+(h<0?-.5:.5));m->has_zone=true;}
        m->type=GB_TIME;return true;
    }
    if(end-s<5||memcmp(s,"GB({",4))return false;
    s+=4;
    while(s<end&&*s!='}'){
        while(s<end&&(*s==' '||*s==','))s++;
        if(s>=end||*s=='}')break;
        const char *key=s;size_t klen;char quoted[24];
        if(*s=='"'){if(!gb_string(&s,end,quoted,sizeof(quoted)))return false;key=quoted;klen=strlen(quoted);}
        else {while(s<end&&*s!=':')s++;klen=(size_t)(s-key);}
        if(s>=end||*s!=':')return false;
        s++;gb_field(m,key,klen,&s,end);
    }
    return m->type!=GB_NONE;
}
/* Reassembles MTU-sized writes into lines; returns a complete line or NULL. */
typedef struct { char buffer[1024]; size_t used; bool overflow; } gb_lines_t;
static inline const char *gb_feed(gb_lines_t *l,const uint8_t **p,size_t *n,size_t *length){
    while(*n){
        char c=(char)*(*p)++;(*n)--;
        if(c=='\n'){
            bool bad=l->overflow;size_t used=l->used;l->used=0;l->overflow=false;
            if(bad||!used)continue;
            l->buffer[used]=0;*length=used;return l->buffer;
        }
        if(l->used+1<sizeof(l->buffer))l->buffer[l->used++]=c;else l->overflow=true;
    }
    return NULL;
}
#endif
