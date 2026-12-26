/* Internal helpers shared by core and module sources. */
#ifndef FYXJN_INTERNAL_H
#define FYXJN_INTERNAL_H

#include "../../include/fyxjn.h"

#define FYXJN_VFLAG_ARENA 1u /* Value (and its children) live in an arena */

/* Capacity policy for arrays built by the parser or the builder API. */
static inline int fyxjn_array_capacity_for(int count) {
    int cap = 4;
    while (cap < count) cap *= 2;
    return cap;
}

char* fyxjn_strdup(const char* s);
char* fyxjn_strndup(const char* s, size_t len);

#endif
