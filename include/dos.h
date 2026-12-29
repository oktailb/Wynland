#ifndef WYN_DOS_H
#define WYN_DOS_H

#include <time.h>

struct dosdate_t {
    unsigned char day;       /* 1-31 */
    unsigned char month;     /* 1-12 */
    unsigned int  year;      /* e.g. 1992..2026 */
    unsigned char dayofweek; /* 0-6, 0=Sunday */
};

struct dostime_t {
    unsigned char hour;    /* 0-23 */
    unsigned char minute;  /* 0-59 */
    unsigned char second;  /* 0-59 */
    unsigned char hsecond; /* 0-99 */
};

static inline void _dos_getdate(struct dosdate_t *d) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (!d || !t) return;
    d->day = (unsigned char)t->tm_mday;
    d->month = (unsigned char)(t->tm_mon + 1);
    d->year = (unsigned int)(t->tm_year + 1900);
    d->dayofweek = (unsigned char)t->tm_wday;
}

static inline void _dos_gettime(struct dostime_t *dt) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    if (!dt || !t) return;
    dt->hour = (unsigned char)t->tm_hour;
    dt->minute = (unsigned char)t->tm_min;
    dt->second = (unsigned char)t->tm_sec;
    dt->hsecond = 0;
}

#endif /* WYN_DOS_H */
