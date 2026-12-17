#ifndef ANALYZER_H
#define ANALYZER_H
#include "save.h"
/* The slot analyzer: a port of slot_analyzer.py. */
typedef struct {
    const char *name;
    int total, used;
} slot_info_t;
#define AN_MAX 24
typedef struct {
    slot_info_t global[AN_MAX];
    int nglobal;
    struct {
        int index;
        char name[40];
        slot_info_t cat[AN_MAX];
        int ncat;
    } players[4];
    int nplayers;
} analysis_t;
void ac_analyze(ac_save_t *s, analysis_t *out);
#endif
