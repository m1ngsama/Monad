"""Check ANCS event parsing, attribute requests and reassembly of split Data Source replies."""
from host_support import ROOT, BUILD_ROOT, TEST_TEMP, ZIG
import os
import subprocess

out = TEST_TEMP / 'ancs-test'
out.mkdir(parents=True, exist_ok=True)
(out / 'check.c').write_text(r'''
#include "ancs.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 ancs_event_t e;
 const uint8_t added[]={0,ANCS_FLAG_IMPORTANT,ANCS_INCOMING_CALL,1,0x78,0x56,0x34,0x12};
 assert(ancs_event(added,8,&e)&&e.event==ANCS_ADDED&&e.category==ANCS_INCOMING_CALL&&e.uid==0x12345678);
 assert(!ancs_event(added,7,&e));
 const uint8_t bad[]={3,0,0,0,0,0,0,0};assert(!ancs_event(bad,8,&e));

 uint8_t req[8];
 assert(ancs_request(req,0x12345678,false)==6&&req[0]==0&&req[1]==0x78&&req[4]==0x12&&req[5]==0);
 assert(ancs_request(req,1,true)==8&&req[6]==1&&req[7]==63);
 uint8_t app[64];assert(ancs_request_app(app,"com.tencent.xin")==18&&app[0]==1&&app[16]==0&&app[17]==0);

 /* "com.apple.MobileSMS" then the title "张三", split across two notifications. */
 uint8_t reply[64];size_t n=0;
 const uint8_t head[]={0,1,0,0,0, 0,19,0};memcpy(reply,head,8);n=8;
 memcpy(reply+n,"com.apple.MobileSMS",19);n+=19;
 const uint8_t title[]={1,6,0,0xE5,0xBC,0xA0,0xE4,0xB8,0x89};memcpy(reply+n,title,9);n+=9;
 ancs_attributes_t a;
 assert(ancs_attributes(reply,20,2,&a)==0);
 assert(ancs_attributes(reply,n,2,&a)==(int)n&&a.uid==1&&!strcmp(a.app,"com.apple.MobileSMS")&&!strcmp(a.title,"\xE5\xBC\xA0\xE4\xB8\x89"));
 assert(ancs_attributes(reply,n-1,2,&a)==0);
 reply[0]=1;assert(ancs_attributes(reply,n,2,&a)==-1);

 uint8_t named[40];size_t m=0;named[m++]=1;memcpy(named+m,"com.tencent.xin",16);m+=16;
 named[m++]=0;named[m++]=6;named[m++]=0;memcpy(named+m,"\xE5\xBE\xAE\xE4\xBF\xA1",6);m+=6;   /* 微信 */
 char id[32],name[32];
 assert(ancs_app_name(named,m-1,id,sizeof id,name,sizeof name)==0);
 assert(ancs_app_name(named,m,id,sizeof id,name,sizeof name)==(int)m&&!strcmp(id,"com.tencent.xin")&&!strcmp(name,"\xE5\xBE\xAE\xE4\xBF\xA1"));
 named[0]=0;assert(ancs_app_name(named,m,id,sizeof id,name,sizeof name)==-1);
 char cut[5];ancs_copy(cut,sizeof cut,(const uint8_t*)"\xE5\xBC\xA0\xE4\xB8\x89",6);
 assert(!strcmp(cut,"\xE5\xBC\xA0"));                                    /* never half a character */
 puts("PASS: ANCS events, attribute requests, split replies and UTF-8-safe truncation");
}
''', encoding='utf-8')
env = dict(os.environ, TEMP=str(TEST_TEMP), TMP=str(TEST_TEMP), ZIG_GLOBAL_CACHE_DIR=str(BUILD_ROOT / 'zig-cache'))
exe = out / 'check.exe'
subprocess.run([str(ZIG), 'cc', '-O2', '-UNDEBUG', '-I', str(ROOT / 'ui'), str(out / 'check.c'), '-o', str(exe)], env=env, check=True)
subprocess.run([str(exe)], check=True)
