#include "parse/foundation.h"
#include <stdalign.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static _Atomic size_t fail_after = SIZE_MAX;
const char *parse_status_string(ParseStatus s) {
    static const char *const names[] = {"ok",         "invalid argument", "out of memory",
                                        "I/O error",  "not found",        "conflict",
                                        "unsupported"};
    return (unsigned)s < sizeof names / sizeof *names ? names[s] : "unknown error";
}
bool parse_add_size(size_t a, size_t b, size_t *out) {
    if (!out || b > SIZE_MAX - a)
        return false;
    *out = a + b;
    return true;
}
bool parse_mul_size(size_t a, size_t b, size_t *out) {
    if (!out || (a && b > SIZE_MAX / a))
        return false;
    *out = a * b;
    return true;
}
void parse_alloc_fail_after(size_t count) { atomic_store(&fail_after, count); }
static bool can_alloc(void) {
    size_t n = atomic_load(&fail_after);
    while (n != SIZE_MAX) {
        if (!n)
            return false;
        if (atomic_compare_exchange_weak(&fail_after, &n, n - 1))
            break;
    }
    return true;
}
void *parse_alloc(size_t n) { return can_alloc() ? malloc(n ? n : 1) : NULL; }
void *parse_realloc(void *p, size_t n) { return can_alloc() ? realloc(p, n ? n : 1) : NULL; }
void parse_free(void *p) { free(p); }
void parse_log(const char *level, const char *message) {
    fprintf(stderr, "parse [%s] %s\n", level ? level : "info", message ? message : "");
}
static ParseStatus reserve(void **ptr, size_t *cap, size_t needed, size_t unit) {
    if (needed <= *cap)
        return PARSE_OK;
    size_t c = *cap ? *cap : 16, bytes;
    while (c < needed) {
        if (c > SIZE_MAX / 2) {
            c = needed;
            break;
        }
        c *= 2;
    }
    if (!parse_mul_size(c, unit, &bytes))
        return PARSE_NOMEM;
    void *p = parse_realloc(*ptr, bytes);
    if (!p)
        return PARSE_NOMEM;
    *ptr = p;
    *cap = c;
    return PARSE_OK;
}
void parse_string_destroy(ParseString *s) {
    if (s) {
        parse_free(s->data);
        *s = (ParseString){0};
    }
}
ParseStatus parse_string_append(ParseString *s, const char *data, size_t len) {
    if (!s || (!data && len) || s->len > s->cap || (!s->data && s->cap))
        return PARSE_INVALID;
    size_t n, total;
    if (!parse_add_size(s->len, len, &n) || !parse_add_size(n, 1, &total))
        return PARSE_NOMEM;
    size_t offset = 0;
    bool same = false;
    if (data && s->data) {
        uintptr_t d = (uintptr_t)data, b = (uintptr_t)s->data;
        if (d >= b && d - b < s->cap) {
            same = true;
            offset = (size_t)(d - b);
            if (len > s->cap - offset)
                return PARSE_INVALID;
        }
    }
    void *p = s->data;
    ParseStatus r = reserve(&p, &s->cap, total, 1);
    if (r)
        return r;
    if (!p)
        return PARSE_NOMEM;
    s->data = p;
    if (same)
        data = s->data + offset;
    if (len)
        memmove(s->data + s->len, data, len);
    s->data[n] = 0;
    s->len = n;
    return PARSE_OK;
}
ParseStatus parse_string_set(ParseString *s, const char *data, size_t len) {
    if (!s)
        return PARSE_INVALID;
    ParseString t = {0};
    ParseStatus r = parse_string_append(&t, data, len);
    if (r)
        return r;
    parse_string_destroy(s);
    *s = t;
    return PARSE_OK;
}
void parse_vector_init(ParseVector *v, size_t n) { *v = (ParseVector){.item_size = n}; }
void parse_vector_destroy(ParseVector *v) {
    parse_free(v->data);
    *v = (ParseVector){0};
}
ParseStatus parse_vector_push(ParseVector *v, const void *item) {
    if (!v || !item || !v->item_size || v->len == SIZE_MAX)
        return PARSE_INVALID;
    size_t offset = 0;
    bool same = false;
    if (v->data) {
        uintptr_t a = (uintptr_t)item, b = (uintptr_t)v->data;
        size_t used = v->len * v->item_size;
        if (a >= b && a - b < used) {
            offset = (size_t)(a - b);
            if (v->item_size > used - offset)
                return PARSE_INVALID;
            same = true;
        }
    }
    ParseStatus r = reserve(&v->data, &v->cap, v->len + 1, v->item_size);
    if (r)
        return r;
    if (same)
        item = (char *)v->data + offset;
    memmove((char *)v->data + v->len * v->item_size, item, v->item_size);
    v->len++;
    return PARSE_OK;
}
void *parse_vector_at(ParseVector *v, size_t i) {
    return v && i < v->len ? (char *)v->data + i * v->item_size : NULL;
}
static size_t hash(const char *s) {
    size_t h = (size_t)2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * (size_t)16777619u;
    return h;
}
static size_t slot(ParseMapEntry *e, size_t cap, const char *key) {
    size_t i = hash(key) & (cap - 1);
    while (e[i].key && strcmp(e[i].key, key))
        i = (i + 1) & (cap - 1);
    return i;
}
ParseStatus parse_map_set(ParseMap *m, const char *key, void *value) {
    if (!m || !key)
        return PARSE_INVALID;
    if (m->cap) {
        size_t i = slot(m->entries, m->cap, key);
        if (m->entries[i].key) {
            m->entries[i].value = value;
            return PARSE_OK;
        }
    }
    size_t n = strlen(key), total;
    if (!parse_add_size(n, 1, &total))
        return PARSE_NOMEM;
    char *copy = parse_alloc(total);
    if (!copy)
        return PARSE_NOMEM;
    memcpy(copy, key, total);
    if (!m->cap || m->len >= m->cap / 2) {
        size_t c = m->cap ? m->cap * 2 : 16, bytes;
        if (c < m->cap || !parse_mul_size(c, sizeof(ParseMapEntry), &bytes)) {
            parse_free(copy);
            return PARSE_NOMEM;
        }
        ParseMapEntry *e = parse_alloc(bytes);
        if (!e) {
            parse_free(copy);
            return PARSE_NOMEM;
        }
        memset(e, 0, bytes);
        for (size_t i = 0; i < m->cap; i++)
            if (m->entries[i].key)
                e[slot(e, c, m->entries[i].key)] = m->entries[i];
        parse_free(m->entries);
        m->entries = e;
        m->cap = c;
    }
    m->entries[slot(m->entries, m->cap, key)] = (ParseMapEntry){copy, value};
    m->len++;
    return PARSE_OK;
}
void *parse_map_get(const ParseMap *m, const char *key) {
    if (!m || !m->cap || !key)
        return NULL;
    return m->entries[slot(m->entries, m->cap, key)].value;
}
void parse_map_destroy(ParseMap *m) {
    for (size_t i = 0; i < m->cap; i++)
        parse_free(m->entries[i].key);
    parse_free(m->entries);
    *m = (ParseMap){0};
}
struct ParseArenaBlock {
    struct ParseArenaBlock *next;
    size_t used, cap;
    max_align_t align;
    unsigned char data[];
};
void *parse_arena_alloc(ParseArena *a, size_t size) {
    if (!a)
        return NULL;
    size_t padded;
    if (!parse_add_size(size ? size : 1, alignof(max_align_t) - 1, &padded))
        return NULL;
    padded -= padded % alignof(max_align_t);
    ParseArenaBlock *b = a->head;
    if (!b || padded > b->cap - b->used) {
        size_t cap = padded > 4096 ? padded : 4096, total;
        if (!parse_add_size(sizeof *b, cap, &total))
            return NULL;
        b = parse_alloc(total);
        if (!b)
            return NULL;
        b->next = a->head;
        b->used = 0;
        b->cap = cap;
        a->head = b;
    }
    void *p = b->data + b->used;
    b->used += padded;
    return p;
}
void parse_arena_reset(ParseArena *a) {
    while (a->head) {
        ParseArenaBlock *n = a->head->next;
        parse_free(a->head);
        a->head = n;
    }
}
