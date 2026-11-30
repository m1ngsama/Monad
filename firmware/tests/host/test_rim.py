"""Check the control-center rim battery mapping."""
from host_support import ROOT, BUILD_ROOT, TEST_TEMP, ZIG
import os
import subprocess

out = TEST_TEMP / 'rim-test'
out.mkdir(parents=True, exist_ok=True)
(out / 'check.c').write_text(r'''
#include "rim_math.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 assert(rim_battery_permille(-1)==0&&rim_battery_permille(3299)==0);
 assert(rim_battery_permille(4150)==1000&&rim_battery_permille(4500)==1000);
 assert(rim_battery_permille(3725)==500);
 int last=0;for(int mv=3300;mv<=4150;mv++){int p=rim_battery_permille(mv);assert(p>=last);last=p;}
 puts("PASS: battery rim bounds, midpoint and monotonic fill");
}
''')
env = dict(os.environ, TEMP=str(TEST_TEMP), TMP=str(TEST_TEMP), ZIG_GLOBAL_CACHE_DIR=str(BUILD_ROOT / 'zig-cache'))
exe = out / 'check.exe'
subprocess.run([str(ZIG), 'cc', '-O2', '-UNDEBUG', '-I' + str(ROOT / 'ui'), str(out / 'check.c'), '-o', str(exe)],
               env=env, check=True)
subprocess.run([str(exe)], check=True)
