#include <math.h>
#include <time.h>
#include "windows.h"
#include "wyn_resources.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* 60-entry unit circle table (radius 8000) matching Win3.1 clock's DATA resource. */
static POINT g_clock_circle[60];
static const WynRawResource g_clock_data_res = {
    0, "data", 0, "clock", (uint8_t *)g_clock_circle, sizeof(g_clock_circle)
};

__attribute__((constructor))
static void init_clock_circle_res(void) {
    for (int i = 0; i < 60; ++i) {
        double angle = (double)i * (2.0 * M_PI / 60.0);
        g_clock_circle[i].x = (int)llround(8000.0 * sin(angle));
        g_clock_circle[i].y = (int)llround(-8000.0 * cos(angle));
    }
    wyn_register_extra_raw(&g_clock_data_res);
}

/* Mirrors Win3.1 clock.h tagTIME and tagDATE layouts (int fields match host ABI). */
typedef struct tagCLK_TIME {
    int hour;
    int hour12;
    int hour24;
    int minute;
    int second;
    int ampm;
} CLK_TIME;

typedef struct tagCLK_DATE {
    int day;
    int month;
    int year;
} CLK_DATE;

void ConvTime(CLK_TIME *t) {
    if (!t) return;
    t->hour24 = t->hour;
    t->ampm = (t->hour >= 12) ? 1 : 0;
    t->hour12 = t->hour % 12;
    if (t->hour12 == 0) t->hour12 = 12;
    t->hour = t->hour % 12;
}

void GetTime(CLK_TIME *t) {
    if (!t) return;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm) return;
    t->hour = tm->tm_hour;
    t->minute = tm->tm_min;
    t->second = tm->tm_sec;
    ConvTime(t);
}

void GetDate(CLK_DATE *d) {
    if (!d) return;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    if (!tm) return;
    d->day = tm->tm_mday;
    d->month = tm->tm_mon + 1;
    d->year = tm->tm_year + 1900;
}
