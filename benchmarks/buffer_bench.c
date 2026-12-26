#include "parse/buffer.h"
#include "parse/platform.h"
#include <stdlib.h>
#include <string.h>
int main(void) {
    size_t n = 1024 * 1024;
    char *text = parse_alloc(n);
    if (!text)
        return 1;
    memset(text, 'a', n);
    for (size_t i = 79; i < n; i += 80)
        text[i] = '\n';
    ParseBuffer *b = parse_buffer_create();
    if (!b) {
        parse_free(text);
        return 1;
    }
    double t = parse_monotonic_seconds();
    if (parse_buffer_replace(b, 0, 0, text, n))
        return 1;
    double load = parse_monotonic_seconds() - t;
    t = parse_monotonic_seconds();
    srand(42);
    for (unsigned i = 0; i < 1000; i++) {
        size_t at = (size_t)rand() % parse_buffer_size(b);
        if (parse_buffer_replace(b, at, 0, "x", 1))
            return 1;
    }
    double edits = parse_monotonic_seconds() - t;
    printf("1 MiB load %.3f ms; 1000 distant inserts %.3f ms (%.3f ms/edit mean)\n", load * 1000,
           edits * 1000, edits);
    parse_buffer_destroy(b);
    /* Repeated left-arrow movement on a long line with a combining mark. */
    const char unit[] = "e\xcc\x81";
    for (size_t i = 0; i < 16384; ++i)
        memcpy(text + i * 3, unit, 3);
    b = parse_buffer_create();
    if (!b || parse_buffer_replace(b, 0, 0, text, 16384 * 3))
        return 1;
    size_t point = parse_buffer_size(b);
    t = parse_monotonic_seconds();
    for (size_t i = 0; i < 512; ++i) {
        point = parse_buffer_prev(b, point);
        if (parse_buffer_column(b, point) != 16383 - i)
            return 1;
    }
    printf("512 Unicode left moves and column lookups %.3f ms\n",
           (parse_monotonic_seconds() - t) * 1000);
    parse_buffer_destroy(b);
    parse_free(text);
    return 0;
}
