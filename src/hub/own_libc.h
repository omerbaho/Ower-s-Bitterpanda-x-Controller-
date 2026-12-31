/* Included before the files of this folder (see the Makefile): what they use of the
 * C library beyond the functions this program is known to start with on every
 * firmware it was tried on. One thread runs them here, so there is nothing to lock. */
#ifndef OWN_LIBC_H
#define OWN_LIBC_H

#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static inline int own_isspace(int c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
static inline int own_toupper(int c) { return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c; }
static inline int own_atoi(const char *s)
{
    int v = 0, minus;

    while (own_isspace(*s))
        s++;
    minus = *s == '-';
    if (*s == '-' || *s == '+')
        s++;
    while (*s >= '0' && *s <= '9' && v < 100000000)
        v = v * 10 + (*s++ - '0');
    return minus ? -v : v;
}
static inline size_t own_strcspn(const char *s, const char *stop)
{
    size_t n = 0;

    while (s[n] && !strchr(stop, s[n]))
        n++;
    return n;
}

#undef isspace
#undef toupper
#define isspace own_isspace
#define toupper own_toupper
#define atoi    own_atoi
#define strcspn own_strcspn
#define strtoul strtoull
#define pthread_mutex_lock(m)   ((void)(m))
#define pthread_mutex_unlock(m) ((void)(m))

#endif
