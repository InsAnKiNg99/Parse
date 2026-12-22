#ifndef PARSE_PLATFORM_H
#define PARSE_PLATFORM_H
#include "parse/foundation.h"
FILE *parse_fopen(const char *path, const char *mode);
ParseStatus parse_read_file(const char *path, ParseString *out);
ParseStatus parse_write_file(const char *path, const char *data, size_t len);
double parse_monotonic_seconds(void);
#endif
