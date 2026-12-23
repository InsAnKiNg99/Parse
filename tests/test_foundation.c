#include "parse/foundation.h"
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c);                                \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    size_t out;
    CHECK(parse_add_size(4, 7, &out) && out == 11);
    CHECK(!parse_add_size(SIZE_MAX, 1, &out));
    CHECK(!parse_mul_size(SIZE_MAX, 2, &out));
    ParseString invalid = {.cap = 32};
    CHECK(parse_string_append(&invalid, "a", 1) == PARSE_INVALID);
    ParseString s = {0};
    CHECK(parse_string_append(&s, "hello", 5) == PARSE_OK);
    CHECK(parse_string_append(&s, s.data, s.len) == PARSE_OK);
    CHECK(!strcmp(s.data, "hellohello"));
    parse_alloc_fail_after(0);
    CHECK(parse_string_set(&s, "replacement", 11) == PARSE_NOMEM);
    CHECK(!strcmp(s.data, "hellohello"));
    parse_alloc_fail_after(SIZE_MAX);
    parse_string_destroy(&s);
    ParseVector v;
    parse_vector_init(&v, sizeof(int));
    for (int i = 0; i < 500; i++)
        CHECK(parse_vector_push(&v, &i) == PARSE_OK);
    for (int i = 0; i < 500; i++)
        CHECK(*(int *)parse_vector_at(&v, (size_t)i) == i);
    parse_vector_destroy(&v);
    ParseMap m = {0};
    int vals[100];
    char key[32];
    for (int i = 0; i < 100; i++) {
        vals[i] = i;
        snprintf(key, sizeof key, "key%d", i);
        CHECK(parse_map_set(&m, key, &vals[i]) == PARSE_OK);
    }
    for (int i = 0; i < 100; i++) {
        snprintf(key, sizeof key, "key%d", i);
        CHECK(*(int *)parse_map_get(&m, key) == i);
    }
    CHECK(!parse_map_get(&m, "missing"));
    parse_map_destroy(&m);
    ParseArena a = {0};
    for (int i = 0; i < 1000; i++) {
        void *p = parse_arena_alloc(&a, 31);
        CHECK(p && ((uintptr_t)p % alignof(max_align_t)) == 0);
        memset(p, 0x42, 31);
    }
    parse_arena_reset(&a);
    puts("foundation tests passed");
    return 0;
}
