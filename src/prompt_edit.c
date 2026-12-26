#include "prompt_edit.h"
#include "parse/buffer.h"
#include "utf8proc.h"
#include <string.h>

static size_t next_cluster(const char *s, size_t n, size_t i) {
    size_t start = i;
    utf8proc_int32_t prev = 0, state = 0;
    while (i < n) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t k = utf8proc_iterate((const utf8proc_uint8_t *)s + i,
                                              (utf8proc_ssize_t)(n - i > 4 ? 4 : n - i), &cp);
        if (k <= 0 || (i > start && utf8proc_grapheme_break_stateful(prev, cp, &state)))
            break;
        prev = cp;
        i += (size_t)k;
    }
    return i;
}
static bool delimiter(char c) { return c == ' ' || c == '\t' || c == '/' || c == '\\' || c == '-'; }

void prompt_move(PromptSelection *sel, const ParseString *input, int direction, bool word,
                 bool extend) {
    size_t len = input->len, p = len - sel->point, a = len - sel->anchor;
    const char *s = input->data;
    if (direction == -2)
        p = 0;
    else if (direction == 2)
        p = len;
    else if (!extend && p != a && !word) {
        if ((direction < 0 && a < p) || (direction > 0 && a > p))
            p = a;
    } else if (direction < 0) {
        if (!word)
            p = parse_utf8_last_cluster(s, p);
        else {
            size_t i = 0, start = 0;
            bool prev_delim = true;
            while (i < p) {
                bool split = delimiter(s[i]);
                if (!split && prev_delim)
                    start = i;
                prev_delim = split;
                i = next_cluster(s, len, i);
            }
            p = start;
        }
    } else if (!word)
        p = next_cluster(s, len, p);
    else {
        while (p < len && delimiter(s[p]))
            p = next_cluster(s, len, p);
        while (p < len && !delimiter(s[p]))
            p = next_cluster(s, len, p);
    }
    sel->point = len - p;
    if (!extend)
        sel->anchor = sel->point;
}

ParseStatus prompt_edit(PromptSelection *sel, ParseString *input, const char *s, size_t n) {
    if (sel->point > input->len || sel->anchor > input->len || !parse_utf8_valid(s, n))
        return PARSE_INVALID;
    if (!sel->point && !sel->anchor)
        return parse_string_append(input, s, n);
    size_t a = input->len - (sel->point > sel->anchor ? sel->point : sel->anchor);
    size_t tail = sel->point < sel->anchor ? sel->point : sel->anchor;
    ParseString out = {0};
    ParseStatus r = parse_string_append(&out, input->data, a);
    if (!r)
        r = parse_string_append(&out, s, n);
    if (!r && tail)
        r = parse_string_append(&out, input->data + input->len - tail, tail);
    if (r) {
        parse_string_destroy(&out);
        return r;
    }
    /* Inserting a base before a combining mark can join two clusters. */
    size_t at = 0;
    while (at < a + n)
        at = next_cluster(out.data, out.len, at);
    parse_string_destroy(input);
    *input = out;
    sel->point = sel->anchor = out.len - at;
    return PARSE_OK;
}
