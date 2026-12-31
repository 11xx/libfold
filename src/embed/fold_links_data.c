/* A links file as part of a program. `make links` compiles this once for each file, with its bytes in links.inc. */
#include "fold.h"

static const unsigned char data[] = {
#include "links.inc"
};

const unsigned char *fold_links_data(size_t *size) {
    *size = sizeof data;
    return data;
}
