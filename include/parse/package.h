#ifndef PARSE_PACKAGE_H
#define PARSE_PACKAGE_H
#include "parse/foundation.h"
typedef struct {
    unsigned major, minor, patch;
} ParseVersion;
typedef struct {
    const char *name;
    ParseVersion minimum, maximum;
    bool has_maximum;
} ParseRequirement;
typedef struct {
    const char *name;
    ParseVersion version;
    const ParseRequirement *dependencies;
    size_t dependency_count;
} ParsePackage;
ParseStatus parse_package_index_parse(const char *data, size_t len, ParseVector *catalogue);
ParseStatus parse_package_index_load(const char *path, ParseVector *catalogue);
void parse_package_index_destroy(ParseVector *catalogue);
ParseStatus parse_package_plan(const char *path, const char *name, ParseString *output);
ParseStatus parse_version_parse(const char *text, ParseVersion *version);
int parse_version_compare(ParseVersion a, ParseVersion b);
/* Writes dependency-first const ParsePackage * entries into initialized output.
   Catalogue and requirement pointers must remain valid through resolution. */
ParseStatus parse_package_resolve(const ParsePackage *catalogue, size_t count,
                                  const ParseRequirement *roots, size_t root_count,
                                  ParseVector *out);
#endif
