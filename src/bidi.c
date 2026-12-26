#include "bidi.h"
#include "utf8proc.h"
#include <fribidi.h>
#include <stdlib.h>
#include <string.h>

void bidi_clear(BidiLine *line) {
    free(line->key);
    free(line->runs);
    *line = (BidiLine){0};
}
static const char *script_for(FriBidiChar cp, FriBidiCharType type) {
    if (cp >= 0x590 && cp <= 0x5ff)
        return "Hebr";
    if (cp >= 0x700 && cp <= 0x74f)
        return "Syrc";
    if (cp >= 0x780 && cp <= 0x7bf)
        return "Thaa";
    if (type == FRIBIDI_TYPE_AL)
        return "Arab";
    if (cp >= 0x900 && cp <= 0x97f)
        return "Deva";
    if (cp >= 0x980 && cp <= 0x9ff)
        return "Beng";
    if (cp >= 0xa00 && cp <= 0xa7f)
        return "Guru";
    if (cp >= 0xa80 && cp <= 0xaff)
        return "Gujr";
    if (cp >= 0xb00 && cp <= 0xb7f)
        return "Orya";
    if (cp >= 0xc00 && cp <= 0xc7f)
        return "Telu";
    if (cp >= 0xc80 && cp <= 0xcff)
        return "Knda";
    if (cp >= 0xd00 && cp <= 0xd7f)
        return "Mlym";
    if (cp >= 0xd80 && cp <= 0xdff)
        return "Sinh";
    if (cp >= 0xe80 && cp <= 0xeff)
        return "Lao ";
    if (cp >= 0x1000 && cp <= 0x109f)
        return "Mymr";
    if (cp >= 0x1780 && cp <= 0x17ff)
        return "Khmr";
    if (cp >= 0xb80 && cp <= 0xbff)
        return "Taml";
    if (cp >= 0xe00 && cp <= 0xe7f)
        return "Thai";
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z'))
        return "Latn";
    return NULL;
}
static bool control(FriBidiChar cp) {
    return cp == 0x061c || cp == 0x200e || cp == 0x200f || (cp >= 0x202a && cp <= 0x202e) ||
           (cp >= 0x2066 && cp <= 0x2069);
}
typedef struct {
    uint32_t byte, group; /* Both bounded by BIDI_CONTEXT_LIMIT. */
    bool boundary;
} Unit;
bool bidi_resolve(BidiLine *out, const char *text, size_t length) {
    return length <= 32768 && bidi_resolve_window(out, text, length, 0, length);
}
/* Resolve paragraph levels before clipping. Only visible clusters need runs. */
bool bidi_resolve_window(BidiLine *out, const char *text, size_t length, size_t start,
                         size_t visible) {
    return bidi_resolve_context(out, text, length, start, visible, BIDI_AUTO);
}

/* If the view is far into a very long line, preserve the direction of
   the first strong character outside isolates in its bounded prefix. */
BidiBase bidi_first_strong(const char *text, size_t len) {
    size_t depth = 0;
    for (size_t i = 0; i < len;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n = utf8proc_iterate((const utf8proc_uint8_t *)text + i,
                                              (utf8proc_ssize_t)(len - i > 4 ? 4 : len - i), &cp);
        if (n <= 0)
            break;
        i += (size_t)n;
        if (cp >= 0x2066 && cp <= 0x2068)
            ++depth;
        else if (cp == 0x2069 && depth)
            --depth;
        else if (!depth) {
            FriBidiCharType type = fribidi_get_bidi_type((FriBidiChar)cp);
            if (type == FRIBIDI_TYPE_LTR)
                return BIDI_LEFT;
            if (type == FRIBIDI_TYPE_RTL || type == FRIBIDI_TYPE_AL)
                return BIDI_RIGHT;
        }
    }
    return BIDI_AUTO;
}
bool bidi_resolve_context(BidiLine *out, const char *text, size_t length, size_t start,
                          size_t visible, BidiBase direction) {
    if (!text || !visible || length > BIDI_CONTEXT_LIMIT || start > length ||
        visible > length - start)
        return false;
    FriBidiChar *chars = malloc(length * sizeof *chars);
    FriBidiCharType *types = malloc(length * sizeof *types);
    FriBidiBracketType *brackets = malloc(length * sizeof *brackets);
    FriBidiLevel *levels = malloc(length * sizeof *levels);
    FriBidiStrIndex *map = malloc(length * sizeof *map);
    Unit *units = calloc(length, sizeof *units);
    BidiRun *logical = NULL;
    BidiLine line = {0};
    bool ok = false;
    if (!chars || !types || !brackets || !levels || !map || !units)
        goto done;
    FriBidiStrIndex n = 0;
    utf8proc_int32_t previous = 0, state = 0;
    for (size_t i = 0; i < length;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t k = utf8proc_iterate((const utf8proc_uint8_t *)text + i,
                                              (utf8proc_ssize_t)(length - i), &cp);
        if (k <= 0)
            goto done;
        chars[n] = (FriBidiChar)cp;
        map[n] = n;
        units[n].byte = (uint32_t)i;
        units[n].boundary = !n || utf8proc_grapheme_break_stateful(previous, cp, &state);
        previous = cp;
        n++;
        i += (size_t)k;
    }
    FriBidiParType base = direction == BIDI_RIGHT  ? FRIBIDI_PAR_RTL
                          : direction == BIDI_LEFT ? FRIBIDI_PAR_LTR
                                                   : FRIBIDI_PAR_ON;
    fribidi_get_bidi_types(chars, n, types);
    fribidi_get_bracket_types(chars, n, types, brackets);
    if (!fribidi_get_par_embedding_levels_ex(types, brackets, n, &base, levels) ||
        !fribidi_reorder_line(0, types, n, 0, base, levels, NULL, map))
        goto done;
    line.rtl = FRIBIDI_IS_RTL(base) != 0;
    logical = calloc(visible, sizeof *logical);
    if (!logical)
        goto done;
    size_t groups = 0;
    FriBidiLevel last_level = 0;
    /* Do not reverse the bytes of RTL text. HarfBuzz shapes each logical slice. */
    for (FriBidiStrIndex i = 0; i < n;) {
        FriBidiStrIndex end = i + 1;
        while (end < n && !units[end].boundary)
            end++;
        size_t next = end < n ? units[end].byte : length;
        if (next <= start || units[i].byte >= start + visible) {
            i = end;
            continue;
        }
        if (units[i].byte < start || next > start + visible)
            goto done;
        FriBidiChar cp = chars[i];
        int cls = utf8proc_get_property((utf8proc_int32_t)cp)->boundclass;
        bool emoji = (cls == UTF8PROC_BOUNDCLASS_REGIONAL_INDICATOR ||
                      (cls == UTF8PROC_BOUNDCLASS_EXTENDED_PICTOGRAPHIC &&
                       (cp >= 0x10000 || (end > i + 1 && chars[i + 1] == 0xfe0f))) ||
                      (end > i + 1 && chars[end - 1] == 0x20e3)) &&
                     !(end > i + 1 && chars[i + 1] == 0xfe0e);
        const char *script = script_for(cp, types[i]);
        BidiRun *run = groups ? &logical[groups - 1] : NULL;
        bool space_break = i && (levels[i] & 1) && ((cp == ' ') != (chars[i - 1] == ' '));
        if (!run || cp == '\t' || run->tab || space_break || levels[i] != last_level || emoji ||
            run->emoji || control(cp) || run->hidden ||
            (script && run->script && strcmp(script, run->script))) {
            if (groups >= visible)
                goto done;
            run = &logical[groups++];
            run->start = units[i].byte - start;
            run->rtl = (levels[i] & 1) != 0;
            run->emoji = emoji ? cp : 0;
            run->hidden = control(cp);
            run->tab = cp == '\t';
            last_level = levels[i];
        }
        if (script)
            run->script = script;
        run->end = next - start;
        for (; i < end; i++)
            units[i].group = (uint32_t)(groups - 1);
    }
    if (!groups)
        goto done;
    line.runs = calloc(groups, sizeof *line.runs);
    line.key = malloc(visible);
    if (!line.runs || !line.key)
        goto done;
    memcpy(line.key, text + start, visible);
    line.len = visible;
    for (FriBidiStrIndex i = 0; i < n; i++) {
        if (map[i] < 0 || map[i] >= n)
            goto done;
        size_t byte = units[map[i]].byte;
        if (byte < start || byte >= start + visible)
            continue;
        if (units[map[i]].group >= groups)
            goto done;
        BidiRun *run = &logical[units[map[i]].group];
        if (run->end) {
            if (line.count >= groups)
                goto done;
            line.runs[line.count++] = *run;
            run->end = 0;
        }
    }
    if (line.count != groups)
        goto done;
    *out = line;
    ok = true;
done:
    if (!ok)
        bidi_clear(&line);
    free(logical);
    free(chars);
    free(types);
    free(brackets);
    free(levels);
    free(map);
    free(units);
    return ok;
}
