#ifndef PARSE_PLATFORM_H
#define PARSE_PLATFORM_H
#include "parse/foundation.h"
ParseStatus parse_absolute_path(const char *path, ParseString *out);
FILE *parse_fopen(const char *path, const char *mode);
ParseStatus parse_read_file(const char *path, ParseString *out);
/* These operations fail when a destination already exists. */
ParseStatus parse_path_kind(const char *path, bool *directory);
ParseStatus parse_make_dir_exclusive(const char *path);
ParseStatus parse_copy_exclusive(const char *source, const char *destination);
ParseStatus parse_move_exclusive(const char *source, const char *destination);
ParseStatus parse_write_file(const char *path, const char *data, size_t len);
/* A NULL baseline creates a new file exclusively. */
ParseStatus parse_check_original(const char *path, uint64_t baseline);
uint64_t parse_content_stamp(const char *data, size_t len);
ParseStatus parse_write_checked(const char *path, const char *data, size_t len,
                                const uint64_t *baseline);
double parse_monotonic_seconds(void);
#endif
