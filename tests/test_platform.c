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
    remove(path);
    CHECK(parse_read_file(path, &s) == PARSE_NOTFOUND);
    CHECK(parse_write_file(path, "hello\r\n", 7) == PARSE_OK);
    CHECK(parse_read_file(path, &s) == PARSE_OK && s.len == 7 && !memcmp(s.data, "hello\r\n", 7));
    CHECK(parse_write_file(path, "new", 3) == PARSE_OK);
    CHECK(parse_read_file(path, &s) == PARSE_OK && !strcmp(s.data, "new"));
    CHECK(parse_monotonic_seconds() > 0);
    parse_string_destroy(&s);
    remove(path);
    puts("platform tests passed");
    return 0;
}
