#include "parse/editor.h"
#ifdef PARSE_HAVE_SYNTAX
#include "parse/syntax.h"
#endif
#include "utf8proc.h"
#include <stdlib.h>
#include <string.h>

static bool is(ParseEditor *e, const char *name) { return !strcmp(e->active_command, name); }
static ParseStatus zoom(ParseEditor *e, const char *arg) {
    (void)arg;
    int size = is(e, "zoom-reset") ? 16 : e->font_size + (is(e, "zoom-in") ? 1 : -1);
    e->font_size = size < 8 ? 8 : size > 48 ? 48 : size;
    char msg[48];
    snprintf(msg, sizeof msg, "Font size %d", e->font_size);
    parse_editor_message(e, msg);
    return PARSE_OK;
}
static ParseStatus keys(ParseEditor *e, const char *arg) {
    (void)arg;
    e->desktop = is(e, "toggle-keymap") ? !e->desktop : is(e, "desktop-keymap");
    parse_editor_message(e, e->desktop ? "Desktop shortcuts active. F1 for help"
                                       : "Classic shortcuts active. F1 for help");
    return PARSE_OK;
}
static ParseStatus number(const char *arg, size_t max, size_t *index) {
    if (!arg || !*arg || strspn(arg, "0123456789") != strlen(arg))
        return PARSE_INVALID;
    unsigned long long n = strtoull(arg, NULL, 10);
    if (!n || n > max)
        return PARSE_INVALID;
    *index = (size_t)n - 1;
    return PARSE_OK;
}
static ParseStatus jump(ParseEditor *e, const char *arg) {
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    if (is(e, "select-all") || is(e, "mark-whole-buffer")) {
        v->mark = 0;
        v->selecting = true;
        v->cursor = parse_buffer_size(b);
    } else if (is(e, "select-line")) {
        size_t line = parse_buffer_line_at(b, v->cursor);
        v->mark = parse_buffer_line_start(b, line);
        v->selecting = true;
        v->cursor = parse_buffer_line_start(b, line + 1);
    } else if (is(e, "goto-line")) {
        size_t n;
        const char *colon = arg ? strchr(arg, ':') : NULL;
        char line[32];
        if (colon) {
            if ((size_t)(colon - arg) >= sizeof line)
                return PARSE_INVALID;
            memcpy(line, arg, (size_t)(colon - arg));
            line[colon - arg] = 0;
        }
        if (number(colon ? line : arg, parse_buffer_line_count(b), &n))
            return PARSE_INVALID;
        size_t pos = parse_buffer_line_start(b, n), end = parse_buffer_line_end(b, n);
        if (colon) {
            size_t column;
            if (number(colon + 1, end - pos + 1, &column))
                return PARSE_INVALID;
            while (column--) {
                if (pos >= end)
                    return PARSE_INVALID;
                pos = parse_buffer_next(b, pos);
            }
        }
        v->cursor = pos;
        v->selecting = false;
    } else if (is(e, "beginning-of-buffer"))
        v->cursor = 0;
    else
        v->cursor = parse_buffer_size(b);
    return PARSE_OK;
}
static bool word_at(ParseBuffer *b, size_t p) {
    if (p >= parse_buffer_size(b))
        return false;
    utf8proc_uint8_t bytes[4];
    size_t n = parse_buffer_size(b) - p;
    if (n > 4)
        n = 4;
    for (size_t i = 0; i < n; i++)
        bytes[i] = (unsigned char)parse_buffer_byte(b, p + i);
    utf8proc_int32_t cp;
    if (utf8proc_iterate(bytes, (utf8proc_ssize_t)n, &cp) < 0)
        return false;
    utf8proc_category_t c = utf8proc_category(cp);
    return (c >= UTF8PROC_CATEGORY_LU && c <= UTF8PROC_CATEGORY_NO) || c == UTF8PROC_CATEGORY_PC;
}
static size_t word_edge(ParseBuffer *b, size_t p, bool back, bool skip) {
    size_t end = parse_buffer_size(b);
    while (back ? p > 0 : p < end) {
        size_t next = back ? parse_buffer_prev(b, p) : parse_buffer_next(b, p);
        bool letter = word_at(b, back ? next : p);
        if (!letter && !skip)
            break;
        if (letter)
            skip = false;
        p = next;
    }
    return p;
}
static ParseStatus word(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    if (is(e, "select-word")) {
        v->mark = word_edge(v->buffer, v->cursor, true, false);
        v->cursor = word_edge(v->buffer, v->cursor, false, false);
        v->selecting = v->cursor != v->mark;
        return PARSE_OK;
    }
    bool del = is(e, "delete-word") || is(e, "backward-delete-word");
    if (del && v->selecting && v->mark != v->cursor)
        return parse_editor_insert(e, "", 0);
    size_t to = word_edge(v->buffer, v->cursor, !strncmp(e->active_command, "backward", 8), true);
    if (!del) {
        v->cursor = to;
        return PARSE_OK;
    }
    if (to == v->cursor)
        return PARSE_OK;
    size_t a = to < v->cursor ? to : v->cursor, z = to > v->cursor ? to : v->cursor;
    ParseStatus r = parse_editor_replace(e, a, z - a, "", 0);
    if (!r)
        v->selecting = false;
    return r;
}
static bool horizontal(char c) { return c == ' ' || c == '\t'; }

/* A line break and its indentation form one history entry. */
static ParseStatus break_line(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    bool above = is(e, "open-line-above"), below = is(e, "open-line-below");
    size_t pos = (!above && !below && v->selecting && v->mark < v->cursor) ? v->mark : v->cursor;
    size_t row = parse_buffer_line_at(b, pos);
    size_t a = parse_buffer_line_start(b, row), z = parse_buffer_line_end(b, row);
    size_t limit = above || below ? z : pos;
    const char *nl = parse_buffer_crlf(b) ? "\r\n" : "\n";
    size_t n = strlen(nl), indent = a;
    if (e->auto_indent && !is(e, "newline-plain"))
        while (indent < limit && horizontal(parse_buffer_byte(b, indent)))
            indent++;
    bool extra = false, pair = false;
#ifdef PARSE_HAVE_SYNTAX
    if (e->auto_indent && !above && !is(e, "newline-plain") && limit > indent &&
        parse_syntax_supported(parse_buffer_mode(b))) {
        size_t end = limit;
        while (end > indent && horizontal(parse_buffer_byte(b, end - 1)))
            --end;
        char last = parse_buffer_byte(b, end - 1);
        ParseSyntax *syntax;
        if ((strchr("({[:>", last) || !strcmp(parse_buffer_mode(b), "lua")) &&
            !parse_editor_syntax(e, b, &syntax) && parse_syntax_indent(syntax, end)) {
            extra = true;
            size_t match;
            pair = !below && (!v->selecting || v->cursor == v->mark) && end == pos && pos < z &&
                   strchr("({[", last) && !parse_syntax_bracket(syntax, end - 1, &match) &&
                   match == pos;
        }
    }
#endif
    ParseString spaces = {0}, text = {0};
    ParseStatus r = parse_buffer_copy(b, a, indent - a, &spaces);
    if (!r && !above)
        r = parse_string_append(&text, nl, n);
    if (!r)
        r = parse_string_append(&text, spaces.data, spaces.len);
    if (!r && extra) {
        bool tabs = spaces.len && spaces.data[spaces.len - 1] == '\t';
        r = parse_string_append(&text, tabs ? "\t" : "        ",
                                tabs ? 1 : (size_t)e->indent_width);
    }
    size_t inner = text.len;
    if (!r && (above || pair))
        r = parse_string_append(&text, nl, n);
    if (!r && pair)
        r = parse_string_append(&text, spaces.data, spaces.len);
    if (!r && (above || below)) {
        size_t at = above ? a : z;
        r = parse_editor_replace(e, at, 0, text.data, text.len);
        if (!r) {
            v->cursor = at + (above ? spaces.len : text.len);
            v->selecting = false;
        }
    } else if (!r) {
        r = parse_editor_insert(e, text.data, text.len);
        if (!r && pair)
            v->cursor = v->mark = pos + inner;
    }
    parse_string_destroy(&spaces);
    parse_string_destroy(&text);
    return r;
}

static ParseStatus join_lines(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    size_t line = parse_buffer_line_at(b, v->cursor);
    if (line + 1 >= parse_buffer_line_count(b))
        return PARSE_NOTFOUND;
    size_t a = parse_buffer_line_end(b, line), z = parse_buffer_line_start(b, line + 1);
    size_t lo = parse_buffer_line_start(b, line), hi = parse_buffer_line_end(b, line + 1);
    while (a > lo && horizontal(parse_buffer_byte(b, a - 1)))
        a--;
    while (z < hi && horizontal(parse_buffer_byte(b, z)))
        z++;
    size_t space = (a > lo && z < hi) ? 1 : 0;
    ParseStatus r = parse_editor_replace(e, a, z - a, " ", space);
    if (!r) {
        v->cursor = parse_buffer_snap(b, a + space, true);
        v->selecting = false;
    }
    return r;
}

static ParseStatus transpose(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    size_t row = parse_buffer_line_at(b, v->cursor), start = parse_buffer_line_start(b, row);
    size_t end = parse_buffer_line_end(b, row), mid = v->cursor;
    if (mid == end && mid > start)
        mid = parse_buffer_prev(b, mid);
    if (mid <= start || mid >= end)
        return PARSE_INVALID;
    size_t a = parse_buffer_prev(b, mid), z = parse_buffer_next(b, mid);
    ParseString first = {0}, pair = {0};
    ParseStatus r = parse_buffer_copy(b, mid, z - mid, &pair);
    if (!r)
        r = parse_buffer_copy(b, a, mid - a, &first);
    if (!r)
        r = parse_string_append(&pair, first.data, first.len);
    if (!r)
        r = parse_editor_replace(e, a, z - a, pair.data, pair.len);
    if (!r) {
        v->cursor = parse_buffer_snap(b, z, true);
        v->selecting = false;
    }
    parse_string_destroy(&first);
    parse_string_destroy(&pair);
    return r;
}

static ParseStatus count_words(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    size_t a = 0, z = parse_buffer_size(b);
    if (v->selecting && v->cursor != v->mark) {
        a = v->mark < v->cursor ? v->mark : v->cursor;
        z = v->mark < v->cursor ? v->cursor : v->mark;
    }
    size_t words = 0, chars = 0;
    bool prev = false;
    for (size_t i = a; i < z; i = parse_buffer_next(b, i)) {
        bool word = word_at(b, i);
        if (word && !prev)
            words++;
        prev = word;
        chars++;
    }
    char msg[128];
    snprintf(msg, sizeof msg, "%zu words, %zu graphemes, %zu bytes", words, chars, z - a);
    parse_editor_message(e, msg);
    return PARSE_OK;
}

/* A selection ending at column zero excludes the following line. */
typedef struct {
    size_t first, last, lo, hi;
    bool active, backwards;
} LineBlock;
static LineBlock line_block(const ParseView *v) {
    bool active = v->selecting && v->mark != v->cursor;
    bool backwards = active && v->cursor < v->mark;
    size_t lo = active && !backwards ? v->mark : v->cursor;
    size_t hi = backwards ? v->mark : v->cursor;
    return (LineBlock){parse_buffer_line_at(v->buffer, lo),
                       parse_buffer_line_at(v->buffer, active ? hi - 1 : hi),
                       lo,
                       hi,
                       active,
                       backwards};
}
static void set_region(ParseView *v, size_t lo, size_t hi, bool backwards) {
    v->selecting = lo != hi;
    v->cursor = backwards ? lo : hi;
    v->mark = backwards ? hi : lo;
}
static void relocate_block(ParseView *v, LineBlock block, size_t old, size_t dest, size_t last) {
    size_t lo = dest + (block.lo - old), hi = dest + (block.hi - old);
    /* A selected line break may change length, or disappear at EOF. */
    size_t end = parse_buffer_line_end(v->buffer, last);
    if (hi > end)
        hi = parse_buffer_line_start(v->buffer, last + 1);
    set_region(v, parse_buffer_snap(v->buffer, lo, false), parse_buffer_snap(v->buffer, hi, true),
               block.backwards);
}
static ParseStatus line_edit(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    LineBlock block = line_block(v);
    size_t a = parse_buffer_line_start(b, block.first), z = parse_buffer_line_end(b, block.last),
           next = parse_buffer_line_start(b, block.last + 1);
    const char *nl = parse_buffer_crlf(b) ? "\r\n" : "\n";
    size_t indent = (size_t)e->indent_width;
    if (is(e, "insert-tab"))
        return parse_editor_insert(e, "\t", 1);
    if (is(e, "delete-line")) {
        if (next == z && block.first)
            a = parse_buffer_line_end(b, block.first - 1);
        ParseStatus r = parse_editor_replace(e, a, next - a, "", 0);
        if (!r) {
            v->selecting = false;
            v->cursor = a;
        }
        return r;
    }
    if (is(e, "duplicate-line")) {
        ParseString text = {0}, source = {0};
        ParseStatus r = parse_buffer_copy(b, a, z - a, &source);
        if (!r)
            r = parse_string_append(&text, nl, strlen(nl));
        if (!r)
            r = parse_string_append(&text, source.data, source.len);
        if (!r)
            r = parse_editor_replace(e, z, 0, text.data, text.len);
        if (!r)
            relocate_block(v, block, a, z + strlen(nl),
                           block.last + 1 + (block.last - block.first));
        parse_string_destroy(&text);
        parse_string_destroy(&source);
        return r;
    }
    bool out = is(e, "outdent");
    if (!out && !block.active) {
        /* A literal tab resets the next stop. Count whole graphemes after it. */
        size_t start = v->cursor;
        while (start > a && parse_buffer_byte(b, start - 1) != '\t')
            --start;
        size_t col = parse_buffer_column(b, v->cursor) - parse_buffer_column(b, start);
        return parse_editor_insert(e, "        ", indent - col % indent);
    }
    ParseString result = {0};
    ParseStatus r = PARSE_OK;
    for (size_t i = a; !r && i < next;) {
        if (!out)
            r = parse_string_append(&result, "        ", indent);
        else if (parse_buffer_byte(b, i) == '\t')
            i++;
        else
            for (size_t j = 0; j < indent && i < next && parse_buffer_byte(b, i) == ' '; j++)
                i++;
        while (!r && i < next) {
            char c = parse_buffer_byte(b, i++);
            r = parse_string_append(&result, &c, 1);
            if (c == '\n')
                break;
        }
    }
    size_t old = v->cursor;
    if (!r && (!out || result.len != next - a)) {
        r = parse_editor_replace(e, a, next - a, result.data, result.len);
        if (!r && block.active) {
            set_region(v, a, a + result.len, block.backwards);
        } else if (!r) {
            size_t removed = next - a - result.len;
            v->cursor = old > a + removed ? old - removed : a;
            v->selecting = false;
        }
    }
    parse_string_destroy(&result);
    return r;
}
static ParseStatus normalize_region(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    if (!v->selecting || v->cursor == v->mark)
        return PARSE_INVALID;
    bool reverse = v->cursor < v->mark;
    size_t a = reverse ? v->cursor : v->mark, z = reverse ? v->mark : v->cursor;
    if (z - a > PARSE_HISTORY_LIMIT / 2)
        return PARSE_UNSUPPORTED;
    ParseString src = {0};
    ParseStatus r = parse_buffer_copy(v->buffer, a, z - a, &src);
    if (r)
        return r;
    utf8proc_uint8_t *out = NULL;
    utf8proc_option_t form = is(e, "normalize-nfc") ? UTF8PROC_COMPOSE : UTF8PROC_DECOMPOSE;
    utf8proc_ssize_t n = utf8proc_map((const utf8proc_uint8_t *)src.data, (utf8proc_ssize_t)src.len,
                                      &out, (utf8proc_option_t)(UTF8PROC_STABLE | form));
    if (n < 0)
        r = n == UTF8PROC_ERROR_NOMEM ? PARSE_NOMEM : PARSE_INVALID;
    else if ((size_t)n > PARSE_HISTORY_LIMIT - src.len)
        r = PARSE_UNSUPPORTED;
    else if ((size_t)n != src.len || memcmp(src.data, out, src.len)) {
        r = parse_editor_replace(e, a, src.len, (const char *)out, (size_t)n);
        if (!r) {
            v->cursor = reverse ? a : a + (size_t)n;
            v->mark = reverse ? a + (size_t)n : a;
            v->selecting = true;
        }
    }
    free(out);
    parse_string_destroy(&src);
    return r;
}
static ParseStatus change_case(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    if (!v->selecting || v->cursor == v->mark)
        return PARSE_INVALID;
    size_t a = v->cursor < v->mark ? v->cursor : v->mark,
           z = v->cursor > v->mark ? v->cursor : v->mark;
    ParseString src = {0}, dst = {0};
    ParseStatus r = parse_buffer_copy(v->buffer, a, z - a, &src);
    for (size_t i = 0; !r && i < src.len;) {
        utf8proc_int32_t cp;
        utf8proc_uint8_t bytes[4];
        utf8proc_ssize_t n = utf8proc_iterate((const utf8proc_uint8_t *)src.data + i,
                                              (utf8proc_ssize_t)(src.len - i), &cp);
        if (n <= 0) {
            r = PARSE_INVALID;
            break;
        }
        i += (size_t)n;
        cp = is(e, "upcase-region") ? utf8proc_toupper(cp) : utf8proc_tolower(cp);
        n = utf8proc_encode_char(cp, bytes);
        r = parse_string_append(&dst, (const char *)bytes, (size_t)n);
    }
    if (!r)
        r = parse_editor_replace(e, a, z - a, dst.data, dst.len);
    if (!r) {
        v->mark = a;
        v->cursor = a + dst.len;
    }
    parse_string_destroy(&src);
    parse_string_destroy(&dst);
    return r;
}
static ParseStatus buffers(ParseEditor *e, const char *arg) {
    if (is(e, "select-buffer")) {
        size_t n;
        if (!number(arg, e->buffers.len, &n))
            return parse_editor_switch(e, n);
        if (!arg || !*arg)
            return PARSE_INVALID;
        size_t match = SIZE_MAX;
        bool ambiguous = false;
        for (size_t i = 0; i < e->buffers.len; i++) {
            ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&e->buffers, i);
            const char *name = parse_buffer_name(b);
            if (!strcmp(parse_buffer_path(b), arg))
                return parse_editor_switch(e, i);
            const char *leaf = name;
            for (const char *p = name; *p; p++)
                if (*p == '/' || *p == '\\')
                    leaf = p + 1;
            if (!strcmp(name, arg) || !strcmp(leaf, arg)) {
                if (match != SIZE_MAX)
                    ambiguous = true;
                match = i;
            }
        }
        return ambiguous           ? PARSE_CONFLICT
               : match == SIZE_MAX ? PARSE_NOTFOUND
                                   : parse_editor_switch(e, match);
    }
    for (size_t i = 0; i < e->buffers.len; i++)
        if (*(ParseBuffer **)parse_vector_at(&e->buffers, i) == parse_editor_view(e)->buffer)
            return parse_editor_switch(e, (i + e->buffers.len - 1) % e->buffers.len);
    return PARSE_NOTFOUND;
}
static ParseStatus move_line(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    LineBlock block = line_block(v);
    bool up = is(e, "move-line-up");
    if ((up && !block.first) || (!up && block.last + 1 == parse_buffer_line_count(b)))
        return PARSE_OK;
    size_t boundary = up ? block.first : block.last + 1;
    size_t a = parse_buffer_line_start(b, up ? block.first - 1 : block.first),
           m = parse_buffer_line_end(b, boundary - 1), n = parse_buffer_line_start(b, boundary),
           z = parse_buffer_line_end(b, up ? block.last : block.last + 1);
    ParseString src = {0}, result = {0};
    ParseStatus r = parse_buffer_copy(b, a, z - a, &src);
    if (!r)
        r = parse_string_append(&result, src.data + n - a, z - n);
    if (!r)
        r = parse_string_append(&result, src.data + m - a, n - m);
    if (!r)
        r = parse_string_append(&result, src.data, m - a);
    if (!r)
        r = parse_editor_replace(e, a, z - a, result.data, result.len);
    if (!r)
        relocate_block(v, block, up ? n : a, up ? a : a + (z - m),
                       up ? block.last - 1 : block.last + 1);
    parse_string_destroy(&src);
    parse_string_destroy(&result);
    return r;
}
static ParseStatus comment_lines(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    const char *mode = parse_buffer_mode(b);
    const char *prefix = (!strcmp(mode, "c") || !strcmp(mode, "rust") || !strcmp(mode, "go") ||
                          !strcmp(mode, "javascript") || !strcmp(mode, "json"))
                             ? "//"
                         : !strcmp(mode, "lua")    ? "--"
                         : !strcmp(mode, "scheme") ? ";"
                                                   : "#";
    size_t k = strlen(prefix);
    LineBlock block = line_block(v);
    bool selected = block.active;
    size_t first = block.first, last = block.last;
    size_t a = parse_buffer_line_start(b, first), end = parse_buffer_line_end(b, last);
    ParseString src = {0}, result = {0};
    ParseStatus r = parse_buffer_copy(b, a, end - a, &src);
    bool remove = true;
    size_t cursor = v->cursor;
    bool html = !strcmp(mode, "html");
    if (!r && (html || !strcmp(mode, "css"))) {
        const char *open = html ? "<!-- " : "/* ", *close = html ? " -->" : " */";
        size_t left = strlen(open), right = strlen(close);
        remove = src.len >= left + right && !memcmp(src.data, open, left) &&
                 !memcmp(src.data + src.len - right, close, right);
        if (remove) {
            r = parse_string_append(&result, src.data + left, src.len - left - right);
            cursor = cursor < a + left ? a : cursor - left;
            if (cursor > a + result.len)
                cursor = a + result.len;
        } else if (strstr(src.data, html ? "--" : "*/")) {
            r = PARSE_CONFLICT;
        } else {
            r = parse_string_append(&result, open, left);
            if (!r)
                r = parse_string_append(&result, src.data, src.len);
            if (!r)
                r = parse_string_append(&result, close, right);
            cursor += left;
        }
        goto apply;
    }
    for (int pass = 0; pass < 2 && !r; pass++) {
        for (size_t line = first; line <= last && !r; line++) {
            size_t start = parse_buffer_line_start(b, line) - a;
            size_t stop = (line == last ? end : parse_buffer_line_start(b, line + 1)) - a;
            size_t pos = start;
            while (pos < stop && (src.data[pos] == ' ' || src.data[pos] == '\t'))
                pos++;
            if (!pass) {
                if (stop - pos < k || memcmp(src.data + pos, prefix, k))
                    remove = false;
                continue;
            }
            size_t cut = remove ? k : 0;
            if (remove && pos + cut < stop && src.data[pos + cut] == ' ')
                cut++;
            r = parse_string_append(&result, src.data + start, pos - start);
            if (!r && !remove)
                r = parse_string_append(&result, prefix, k);
            if (!r && !remove)
                r = parse_string_append(&result, " ", 1);
            if (!r)
                r = parse_string_append(&result, src.data + pos + cut, stop - pos - cut);
            if (!selected && cursor >= a + pos) {
                if (remove)
                    cursor = cursor < a + pos + cut ? a + pos : cursor - cut;
                else
                    cursor += k + 1;
            }
        }
    }
apply:
    if (!r)
        r = parse_editor_replace(e, a, end - a, result.data, result.len);
    if (!r) {
        if (selected)
            set_region(v, a, a + result.len, block.backwards);
        else {
            v->cursor = parse_buffer_snap(b, cursor, true);
            v->selecting = false;
        }
    }
    parse_string_destroy(&src);
    parse_string_destroy(&result);
    return r;
}
typedef struct {
    const char *data;
    size_t len, order;
    bool drop;
} Line;
static int compare_text(const Line *a, const Line *b) {
    int cmp = memcmp(a->data, b->data, a->len < b->len ? a->len : b->len);
    return cmp ? cmp : (a->len > b->len) - (a->len < b->len);
}
static int original_order(const void *a, const void *b) {
    const Line *x = a, *y = b;
    return (x->order > y->order) - (x->order < y->order);
}
static int sorted_order(const void *a, const void *b) {
    int cmp = compare_text(a, b);
    return cmp ? cmp : original_order(a, b);
}
/* Move the text, leaving each separator in its original row. */
static ParseStatus transform_lines(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    if (parse_buffer_generated(b))
        return PARSE_UNSUPPORTED;
    bool region = v->selecting && v->cursor != v->mark;
    size_t first = 0, limit = parse_buffer_size(b);
    if (!limit)
        return PARSE_OK;
    if (region) {
        first = v->mark < v->cursor ? v->mark : v->cursor;
        limit = v->mark > v->cursor ? v->mark : v->cursor;
    }
    first = parse_buffer_line_at(b, first);
    size_t last = parse_buffer_line_at(b, limit - 1), count = last - first + 1;
    size_t at = parse_buffer_line_start(b, first), end = parse_buffer_line_end(b, last);
    if (end < at || end - at > PARSE_HISTORY_LIMIT / 2 || count > 262144)
        return PARSE_UNSUPPORTED;
    ParseString input = {0}, output = {0};
    Line *lines = parse_alloc(count * sizeof *lines);
    if (!lines)
        return PARSE_NOMEM;
    ParseStatus r = parse_buffer_copy(b, at, end - at, &input);
    if (r)
        goto done;
    for (size_t i = 0; i < count; i++) {
        size_t start = parse_buffer_line_start(b, first + i),
               n = parse_buffer_line_end(b, first + i) - start;
        const char *s = input.data + (start - at);
        if (is(e, "delete-trailing-whitespace"))
            while (n && (s[n - 1] == ' ' || s[n - 1] == '\t'))
                n--;
        lines[i] = (Line){s, n, i, false};
    }
    if (is(e, "sort-lines") || is(e, "delete-duplicate-lines")) {
        qsort(lines, count, sizeof *lines, sorted_order);
        if (is(e, "delete-duplicate-lines")) {
            for (size_t i = 1; i < count; i++)
                lines[i].drop = compare_text(&lines[i - 1], &lines[i]) == 0;
            qsort(lines, count, sizeof *lines, original_order);
        }
    }
    bool reverse = is(e, "reverse-lines");
    size_t written = 0;
    for (size_t i = 0; i < count && !r; i++) {
        Line *line = &lines[reverse ? count - 1 - i : i];
        if (line->drop)
            continue;
        if (written) {
            size_t sep = parse_buffer_line_end(b, first + written - 1);
            r = parse_string_append(&output, input.data + (sep - at),
                                    parse_buffer_line_start(b, first + written) - sep);
        }
        if (!r)
            r = parse_string_append(&output, line->data, line->len);
        written++;
    }
    if (!r && (input.len != output.len || memcmp(input.data, output.data, output.len))) {
        size_t point = v->cursor;
        r = parse_editor_replace(e, at, input.len, output.data, output.len);
        if (!r) {
            if (region) {
                v->mark = at;
                v->cursor = at + output.len;
                v->selecting = v->cursor != v->mark;
            } else {
                v->cursor = parse_buffer_snap(b, point, false);
                v->selecting = false;
            }
        }
    }
done:
    parse_string_destroy(&input);
    parse_string_destroy(&output);
    parse_free(lines);
    return r;
}
static const ParseCommand commands[] = {
    {"sort-lines", "Sort selected lines or the document by UTF-8 bytes", transform_lines},
    {"reverse-lines", "Reverse selected lines or the document", transform_lines},
    {"delete-duplicate-lines", "Keep the first occurrence of each line", transform_lines},
    {"delete-trailing-whitespace",
     "Trim trailing spaces and tabs on selected lines or the document", transform_lines},
    {"move-line-up", "Move current or selected lines up", move_line},
    {"move-line-down", "Move current or selected lines down", move_line},
    {"toggle-comment", "Toggle line comments on current or selected lines", comment_lines},
    {"toggle-keymap", "Switch between Classic and desktop shortcuts", keys},
    {"zoom-in", "Increase font size", zoom},
    {"zoom-out", "Decrease font size", zoom},
    {"zoom-reset", "Reset font size to 16", zoom},
    {"desktop-keymap", "Use desktop shortcuts", keys},
    {"classic-keymap", "Restore Classic shortcuts", keys},
    {"emacs-keymap", "Restore Classic shortcuts", keys},
    {"select-all", "Select the entire document", jump},
    {"mark-whole-buffer", "Select the entire document", jump},
    {"select-line", "Select the current line", jump},
    {"goto-line", "Jump to a line by number or line:column", jump},
    {"beginning-of-buffer", "Move to the start of the document", jump},
    {"end-of-buffer", "Move to the end of the document", jump},
    {"forward-word", "Move to the end of the next word", word},
    {"backward-word", "Move to the start of the previous word", word},
    {"select-word", "Select the word under the cursor", word},
    {"delete-word", "Delete the next word", word},
    {"backward-delete-word", "Delete the previous word", word},
    {"newline", "Insert a line break with the current indentation", break_line},
    {"newline-plain", "Insert a line break without indentation", break_line},
    {"open-line-above", "Start a new line above this one", break_line},
    {"open-line-below", "Start a new line below this one", break_line},
    {"insert-tab", "Insert a literal tab", line_edit},
    {"join-lines", "Join this line with the next", join_lines},
    {"transpose-chars", "Swap adjacent graphemes", transpose},
    {"count-words", "Count words, graphemes and bytes in selection or document", count_words},
    {"duplicate-line", "Duplicate current or selected lines", line_edit},
    {"delete-line", "Delete current or selected lines", line_edit},
    {"indent", "Indent selected lines or insert spaces", line_edit},
    {"outdent", "Remove one indent level", line_edit},
    {"normalize-nfc", "Compose selected Unicode text into NFC", normalize_region},
    {"normalize-nfd", "Decompose selected Unicode text into NFD", normalize_region},
    {"upcase-region", "Uppercase selected text", change_case},
    {"downcase-region", "Lowercase selected text", change_case},
    {"previous-buffer", "Switch to previous buffer", buffers},
    {"select-buffer", "Visit buffer by number, filename or path", buffers}};
ParseStatus parse_editing_register(ParseEditor *e) {
    for (size_t i = 0; i < sizeof commands / sizeof *commands; i++) {
        ParseStatus r = parse_editor_register(e, &commands[i]);
        if (r)
            return r;
    }
    return PARSE_OK;
}
