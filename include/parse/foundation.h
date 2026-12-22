#ifndef PARSE_FOUNDATION_H
#define PARSE_FOUNDATION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef enum {
    PARSE_OK,
    PARSE_INVALID,
    PARSE_NOMEM,
    PARSE_IO,
    PARSE_NOTFOUND,
    PARSE_CONFLICT,
    PARSE_UNSUPPORTED
} ParseStatus;
const char *parse_status_string(ParseStatus s);
bool parse_add_size(size_t a, size_t b, size_t *out);
bool parse_mul_size(size_t a, size_t b, size_t *out);
void *parse_alloc(size_t n);
void *parse_realloc(void *p, size_t n);
void parse_free(void *p);
/* Test-only failure injection. SIZE_MAX disables it. */
void parse_alloc_fail_after(size_t count);
void parse_log(const char *level, const char *message);

typedef struct {
    char *data;
    size_t len, cap;
} ParseString;
void parse_string_destroy(ParseString *s);
ParseStatus parse_string_append(ParseString *s, const char *data, size_t len);
ParseStatus parse_string_set(ParseString *s, const char *data, size_t len);

typedef struct {
    void *data;
    size_t len, cap, item_size;
} ParseVector;
void parse_vector_init(ParseVector *v, size_t item_size);
void parse_vector_destroy(ParseVector *v);
ParseStatus parse_vector_push(ParseVector *v, const void *item);
void *parse_vector_at(ParseVector *v, size_t i);

typedef struct {
    char *key;
    void *value;
} ParseMapEntry;
typedef struct {
    ParseMapEntry *entries;
    size_t len, cap;
} ParseMap;
ParseStatus parse_map_set(ParseMap *m, const char *key, void *value);
void *parse_map_get(const ParseMap *m, const char *key);
void parse_map_destroy(ParseMap *m);

typedef struct ParseArenaBlock ParseArenaBlock;
typedef struct {
    ParseArenaBlock *head;
} ParseArena;
void *parse_arena_alloc(ParseArena *a, size_t size);
void parse_arena_reset(ParseArena *a);
#endif
