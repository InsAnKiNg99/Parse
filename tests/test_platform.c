#include "parse/platform.h"
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #c);                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    const char *path = "parse-test-file.tmp";
    ParseString s = {0};
#ifndef _WIN32
    CHECK(parse_read_file("/dev/null", &s) == PARSE_UNSUPPORTED);
    CHECK(parse_read_file(".", &s) == PARSE_UNSUPPORTED);
#endif
    remove(path);
    CHECK(parse_read_file(path, &s) == PARSE_NOTFOUND);
    CHECK(parse_write_file(path, "hello\r\n", 7) == PARSE_OK);
    CHECK(parse_read_file(path, &s) == PARSE_OK && s.len == 7 && !memcmp(s.data, "hello\r\n", 7));
    CHECK(parse_write_file(path, "new", 3) == PARSE_OK);
    CHECK(parse_read_file(path, &s) == PARSE_OK && !strcmp(s.data, "new"));
    const char *copy = "copy-exclusive.tmp", *moved = "moved-exclusive.tmp";
    remove(copy);
    remove(moved);
    CHECK(parse_copy_exclusive(path, copy) == PARSE_OK);
    CHECK(parse_copy_exclusive(NULL, copy) == PARSE_CONFLICT);
    CHECK(parse_copy_exclusive(path, copy) == PARSE_CONFLICT);
    CHECK(parse_move_exclusive(path, copy) == PARSE_CONFLICT);
    CHECK(parse_move_exclusive(copy, moved) == PARSE_OK);
    CHECK(parse_read_file(moved, &s) == PARSE_OK && !strcmp(s.data, "new"));
    CHECK(parse_copy_exclusive(NULL, copy) == PARSE_OK);
    CHECK(parse_read_file(copy, &s) == PARSE_OK && !s.len);
    remove(copy);
    remove(moved);
    CHECK(parse_monotonic_seconds() > 0);
    parse_string_destroy(&s);
    remove(path);
    puts("platform tests passed");
    return 0;
}
