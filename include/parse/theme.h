#ifndef PARSE_THEME_H
#define PARSE_THEME_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PARSE_COLOR_COUNT = 8 };
typedef struct {
    const char *name;
    uint32_t rgb[PARSE_COLOR_COUNT];
    bool light;
} ParseTheme;
extern const ParseTheme parse_themes[];
extern const size_t parse_theme_count;
/* Returns parse_theme_count for an unknown palette. */
size_t parse_theme_find(const char *name);
#endif
