#ifndef PARSE_PATH_COMPLETE_H
#define PARSE_PATH_COMPLETE_H
#include "parse/foundation.h"

/* Only populated on Tab. No directory enumeration during rendering or navigation. */
typedef struct {
    ParseVector names;
    size_t selected, leaf;
    bool picked;
} PathMatches;

void path_clear(PathMatches *m);
const char *path_choice(PathMatches *m, size_t index);
ParseStatus path_resolve(ParseString *out, const char *input, const char *file,
                         const char *directory);
ParseStatus path_complete(PathMatches *m, ParseString *path);
ParseStatus path_pick(PathMatches *m, ParseString *path);
void path_parent(ParseString *path);
#endif
