#include "parse/diagnostics.h"
#include "parse/platform.h"
#include <string.h>

static bool number(const char **s, size_t *value) {
    size_t n = 0;
    const char *p = *s;
    while (*p >= '0' && *p <= '9') {
        unsigned digit = (unsigned)(*p - '0');
        if (n > (SIZE_MAX - digit) / 10)
            return false;
        n = 10 * n + digit;
        p++;
    }
    if (!n)
        return false;
    *value = n;
    *s = p;
    return true;
}

ParseStatus parse_location_read(const char *text, ParseLocation *out) {
    if (!text || !out)
        return PARSE_INVALID;
    while (*text == ' ' || *text == '\t')
        text++;
    for (const char *p = text; *p; p++) {
        if ((unsigned char)*p < 32)
            return PARSE_NOTFOUND;
        if (p == text || (*p != ':' && *p != '('))
            continue;
        bool msvc = *p == '(';
        size_t line, column = 1;
        const char *q = p + 1;
        if (!number(&q, &line))
            continue;
        if (*q == (msvc ? ',' : ':') && q[1] >= '0' && q[1] <= '9') {
            q++;
            if (!number(&q, &column))
                continue;
        }
        if (msvc) {
            if (*q != ')')
                continue;
            q++;
            while (*q == ' ')
                q++;
        }
        if (*q != ':')
            continue;
        ParseStatus r = parse_string_set(&out->path, text, (size_t)(p - text));
        if (!r) {
            out->line = line;
            out->column = column;
        }
        return r;
    }
    return PARSE_NOTFOUND;
}

static ParseStatus open_location(ParseEditor *editor, const ParseLocation *location) {
    bool dir = false;
    ParseStatus r = parse_path_kind(location->path.data, &dir);
    if (r || dir)
        return r ? r : PARSE_UNSUPPORTED;
    r = parse_editor_new(editor, location->path.data);
    if (r)
        return r;
    ParseView *v = parse_editor_view(editor);
    size_t line = location->line - 1;
    if (line >= parse_buffer_line_count(v->buffer))
        line = parse_buffer_line_count(v->buffer) - 1;
    size_t at = parse_buffer_line_start(v->buffer, line);
    size_t end = parse_buffer_line_end(v->buffer, line);
    for (size_t col = 1; col < location->column && at < end; col++)
        at = parse_buffer_next(v->buffer, at);
    v->cursor = v->mark = at;
    v->selecting = false;
    return PARSE_OK;
}

ParseStatus parse_diagnostic_visit(ParseEditor *editor, const ParseBuffer *output, size_t *current,
                                   bool previous) {
    if (!editor || !current || !output)
        return PARSE_NOTFOUND;
    size_t count = parse_buffer_line_count(output);
    size_t i = *current < count ? *current : (previous ? 0 : count - 1);
    ParseString text = {0};
    ParseLocation location = {0};
    ParseStatus result = PARSE_NOTFOUND;
    for (size_t tried = 0; tried < count; tried++) {
        i = previous ? (i ? i - 1 : count - 1) : (i + 1) % count;
        size_t start = parse_buffer_line_start(output, i);
        size_t len = parse_buffer_line_end(output, i) - start;
        if (!len || len > 8192)
            continue;
        result = parse_buffer_copy(output, start, len, &text);
        if (!result)
            result = parse_location_read(text.data, &location);
        if (result == PARSE_NOTFOUND)
            continue;
        if (result)
            break;
        result = open_location(editor, &location);
        if (!result) {
            *current = i;
            parse_editor_message(editor, text.data);
            break;
        }
        if (result == PARSE_NOMEM)
            break;
        result = PARSE_NOTFOUND;
    }
    parse_string_destroy(&location.path);
    parse_string_destroy(&text);
    return result;
}
