#ifndef LINKS_MODEL_H
#define LINKS_MODEL_H

#include "fold_links.h"

#include <stdio.h>
#include <stdlib.h>

enum {
    LINK_KINDS = 2,
    MAX_PATH = 1024,
};

typedef struct buffer {
    unsigned char *data;
    size_t size;
} buffer;

/* The scores to exceed for review and for a match, in FOLD_MATCH_UNIT parts. */
typedef struct link_cutoffs {
    char name[8];
    int32_t review;
    int32_t match;
} link_cutoffs;

_Noreturn void fail(const char *what, const char *detail);
void *get(size_t count, size_t size);
buffer read_file(const char *root, const char *name);
/* The profile or set stands between the two parts of the name. */
buffer read_profile_file(const char *root, const char *before, const char *profile, const char *after);

/* Write the links file of the weights in a folder: vocab.READER, fit.PROFILE, PROFILE.background and PROFILE.costs.
 * Stops the program unless the library reads back every cost. The caller frees the data. */
buffer build_links(const char *folder, const char *reader, const char *profile, const link_cutoffs cutoffs[LINK_KINDS],
                   const char *path);

#endif
