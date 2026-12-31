/* Turn the weights that learn_links leaves in a folder into a links file. Usage:
 * make_links FOLDER READER PROFILE PEOPLE_REVIEW PEOPLE_MATCH PLACES_REVIEW PLACES_MATCH OUTPUT
 * The cutoffs count in 32nds of a natural-log unit. */
#include "links_model.h"

static int32_t number(const char *text) {
    char *end;
    long value = strtol(text, &end, 10);
    if (*text == '\0' || *end != '\0' || value < -100000 || value > 100000) {
        fail("not a cutoff", text);
    }
    return (int32_t)value;
}

int main(int argc, char **argv) {
    if (argc != 9) {
        fprintf(stderr,
                "usage: %s FOLDER READER PROFILE PEOPLE_REVIEW PEOPLE_MATCH PLACES_REVIEW PLACES_MATCH OUTPUT\n",
                argv[0]);
        return 2;
    }
    const link_cutoffs cutoffs[LINK_KINDS] = {
        {"people", number(argv[4]), number(argv[5])},
        {"places", number(argv[6]), number(argv[7])},
    };
    free(build_links(argv[1], argv[2], argv[3], cutoffs, argv[8]).data);
    return 0;
}
