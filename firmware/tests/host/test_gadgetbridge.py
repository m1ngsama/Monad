"""Check the Gadgetbridge (Bangle.js) line protocol parser: escapes, base64, framing and the time line."""
from host_support import ROOT, BUILD_ROOT, TEST_TEMP, ZIG
import os
import subprocess

out = TEST_TEMP / 'gadgetbridge-test'
out.mkdir(parents=True, exist_ok=True)
(out / 'check.c').write_text(r'''
#include "gadgetbridge.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
static bool parse(const char *s,gb_message_t *m){return gb_parse(s,strlen(s),m);}
int main(void){
 gb_message_t m;
 assert(parse("\x10GB({\"t\":\"notify\",\"id\":1234,\"src\":\"WeChat\",\"title\":\"\\u5f20\\u4e09\",\"body\":\"secret\",\"sender\":\"Bob\"})",&m));
 assert(m.type==GB_NOTIFY&&m.id==1234&&!strcmp(m.src,"WeChat")&&!strcmp(m.title,"\xE5\xBC\xA0\xE4\xB8\x89")&&!strcmp(m.sender,"Bob"));
 /* base64 in place of a string, and a Latin-1 escape re-encoded to UTF-8 */
 assert(parse("GB({\"t\":\"notify\",\"id\":7,\"src\":atob(\"VGVsZWdyYW0=\"),\"title\":\"Caf\\xe9\"})",&m));
 assert(!strcmp(m.src,"Telegram")&&!strcmp(m.title,"Caf\xC3\xA9"));
 /* octal escapes and nested values that must be skipped */
 assert(parse("GB({\"t\":\"notify\",\"id\":8,\"actions\":[{\"a\":\"x\"},2],\"src\":\"A\\101\"})",&m)&&!strcmp(m.src,"AA"));
 assert(parse("GB({\"t\":\"notify-\",\"id\":1234})",&m)&&m.type==GB_DISMISS&&m.id==1234);
 assert(parse("GB({\"t\":\"call\",\"cmd\":\"incoming\",\"name\":\"Mum\",\"number\":\"+86 123\"})",&m)&&m.type==GB_CALL&&!strcmp(m.cmd,"incoming")&&!strcmp(m.name,"Mum"));
 assert(parse("GB({\"t\":\"musicinfo\",\"artist\":\"Jay\",\"track\":\"Sunny\",\"dur\":269,\"c\":-1,\"n\":-1})",&m)&&m.type==GB_MUSIC_INFO&&!strcmp(m.track,"Sunny")&&m.dur==269);
 assert(parse("GB({\"t\":\"musicstate\",\"state\":\"play\",\"position\":12.5,\"shuffle\":1,\"repeat\":0})",&m)&&m.type==GB_MUSIC_STATE&&!strcmp(m.state,"play")&&fabsf(m.position-12.5f)<1e-6f);
 assert(parse("\x10setTime(1796029886);E.setTimeZone(8.0);(s=>{s&&(s.timezone=8)&&require('Storage').write('setting.json',s);})(require('Storage').readJSON('setting.json',1))",&m));
 assert(m.type==GB_TIME&&m.unix_s==1796029886&&m.has_zone&&m.zone_minutes==480);
 assert(parse("setTime(1);E.setTimeZone(5.5);",&m)&&m.zone_minutes==330);
 assert(parse("setTime(1);E.setTimeZone(-3.5);",&m)&&m.zone_minutes==-210);
 assert(!parse("GB({\"t\":\"weather\",\"temp\":290})",&m));
 assert(!parse("GB({\"t\":\"notify\",\"title\":\"unterminated})",&m));
 assert(!parse("print('hi')",&m));
 /* lines split across MTU-sized writes, a blank line, and an oversized line that is dropped */
 gb_lines_t l={0};const char *line;size_t len;
 const char *a="\x10GB({\"t\":\"no",*b="tify-\",\"id\":5})\n\n";
 const uint8_t *p=(const uint8_t*)a;size_t n=strlen(a);assert(!gb_feed(&l,&p,&n,&len));
 p=(const uint8_t*)b;n=strlen(b);line=gb_feed(&l,&p,&n,&len);assert(line&&gb_parse(line,len,&m)&&m.type==GB_DISMISS&&m.id==5);
 assert(!gb_feed(&l,&p,&n,&len)&&!n);
 static uint8_t big[1500];memset(big,'a',sizeof big);big[sizeof big-1]='\n';p=big;n=sizeof big;assert(!gb_feed(&l,&p,&n,&len));
 const char *c="GB({\"t\":\"notify-\",\"id\":6})\n";p=(const uint8_t*)c;n=strlen(c);line=gb_feed(&l,&p,&n,&len);assert(line&&gb_parse(line,len,&m)&&m.id==6);
 puts("PASS: Gadgetbridge escapes, base64, nested skips, time line, framing and oversized lines");
}
''', encoding='utf-8')
env = dict(os.environ, TEMP=str(TEST_TEMP), TMP=str(TEST_TEMP), ZIG_GLOBAL_CACHE_DIR=str(BUILD_ROOT / 'zig-cache'))
exe = out / 'check.exe'
subprocess.run([str(ZIG), 'cc', '-O2', '-UNDEBUG', '-I', str(ROOT / 'ui'), str(out / 'check.c'), '-lm', '-o', str(exe)], env=env, check=True)
subprocess.run([str(exe)], check=True)
