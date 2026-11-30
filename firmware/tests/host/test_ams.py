"""Check Apple Media Service entity updates, subscriptions and position extrapolation."""
from host_support import ROOT, BUILD_ROOT, TEST_TEMP, ZIG
import os
import subprocess

out = TEST_TEMP / 'ams-test'
out.mkdir(parents=True, exist_ok=True)
(out / 'check.c').write_text(r'''
#include "ams.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
static bool send(ams_now_t *n,int entity,int attribute,const char *value){
    uint8_t p[80]={(uint8_t)entity,(uint8_t)attribute,0};size_t len=strlen(value);memcpy(p+3,value,len);
    return ams_update(n,p,len+3);
}
int main(void){
 uint8_t sub[4];
 assert(ams_subscription(sub,AMS_PLAYER)==4&&sub[0]==0&&sub[1]==0&&sub[2]==1&&sub[3]==2);
 assert(ams_subscription(sub,AMS_TRACK)==4&&sub[0]==2&&sub[1]==0&&sub[2]==2&&sub[3]==3);
 ams_now_t n={.state=-1};
 assert(send(&n,AMS_PLAYER,AMS_PLAYER_NAME,"Music")&&!strcmp(n.player,"Music"));
 assert(send(&n,AMS_TRACK,AMS_TRACK_TITLE,"\xE6\x99\xB4\xE5\xA4\xA9")&&!strcmp(n.title,"\xE6\x99\xB4\xE5\xA4\xA9"));   /* 晴天 */
 assert(send(&n,AMS_TRACK,AMS_TRACK_ARTIST,"Jay Chou")&&!strcmp(n.artist,"Jay Chou"));
 assert(send(&n,AMS_TRACK,AMS_TRACK_DURATION,"269.53")&&fabsf(n.duration-269.53f)<0.01f);
 assert(send(&n,AMS_PLAYER,AMS_PLAYER_PLAYBACK,"1,1.0,12.5")&&n.state==1&&fabsf(n.rate-1)<1e-6f&&fabsf(n.elapsed-12.5f)<1e-6f);
 assert(fabsf(ams_position(&n,10)-22.5f)<1e-4f&&fabsf(ams_position(&n,1000)-269.53f)<0.01f);
 assert(send(&n,AMS_PLAYER,AMS_PLAYER_PLAYBACK,"0,0.0,30")&&n.state==0&&fabsf(ams_position(&n,10)-30)<1e-4f);
 assert(!send(&n,AMS_PLAYER,AMS_PLAYER_PLAYBACK,"garbage")&&n.state==-1);
 assert(send(&n,AMS_PLAYER,AMS_PLAYER_VOLUME,"0.5")&&fabsf(n.volume-.5f)<1e-6f);
 assert(!send(&n,AMS_QUEUE,0,"3"));
 uint32_t r=n.revision;uint8_t shortp[2]={2,2};assert(!ams_update(&n,shortp,2)&&n.revision==r);
 /* iOS truncates long values at the MTU; a cut in the middle of a character is dropped. */
 uint8_t cut[]={2,2,1,0xE6,0x99,0xB4,0xE5,0xA4};assert(ams_update(&n,cut,sizeof cut)&&!strcmp(n.title,"\xE6\x99\xB4"));
 puts("PASS: AMS subscriptions, entity updates, playback state and position extrapolation");
}
''', encoding='utf-8')
env = dict(os.environ, TEMP=str(TEST_TEMP), TMP=str(TEST_TEMP), ZIG_GLOBAL_CACHE_DIR=str(BUILD_ROOT / 'zig-cache'))
exe = out / 'check.exe'
subprocess.run([str(ZIG), 'cc', '-O2', '-UNDEBUG', '-I', str(ROOT / 'ui'), str(out / 'check.c'), '-lm', '-o', str(exe)], env=env, check=True)
subprocess.run([str(exe)], check=True)
