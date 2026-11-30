#pragma once

/* Control-center rim: battery on the left arc, brightness on the right, both centred on the
   horizontal axis. 60 degrees each is the widest span that clears every button. */
enum { RIM_SPAN=60, RIM_RADIUS=172, RIM_WIDTH=6 };

/* Battery fill grows upward from the bottom of the left arc, like a liquid level. */
static inline int rim_battery_permille(int mv){
    if(mv<3300)return 0;
    if(mv>=4150)return 1000;
    return (mv-3300)*1000/850;
}
