#ifndef PARSE_BIDI_H
#define PARSE_BIDI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
    size_t start, end;
    const char *script;
    uint32_t emoji;
    float x, width;
    bool rtl, hidden, tab;
} BidiRun;
typedef struct {
    char *key;
    size_t len, count;
    bool rtl;
    float width;
    BidiRun *runs;
} BidiLine;
typedef enum { BIDI_AUTO, BIDI_LEFT, BIDI_RIGHT } BidiBase;
BidiBase bidi_first_strong(const char *text, size_t len);
bool bidi_resolve_context(BidiLine *out, const char *text, size_t length, size_t start,
                          size_t visible, BidiBase direction);
enum { BIDI_CONTEXT_LIMIT = 128 * 1024 };
bool bidi_resolve_window(BidiLine *out, const char *text, size_t length, size_t start,
                         size_t visible);
/* Visual runs reference the original logical UTF-8 bytes. */
bool bidi_resolve(BidiLine *out, const char *text, size_t length);
void bidi_clear(BidiLine *line);
#endif
