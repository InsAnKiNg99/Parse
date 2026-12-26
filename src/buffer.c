#include "parse/buffer.h"
#include "parse/platform.h"
#include "utf8proc.h"
#include <string.h>
typedef struct {
    size_t at;
    ParseString old, new;
    uint64_t before, after;
} Edit;
struct ParseMarker {
    ParseBuffer *owner;
    ParseMarker *next;
    size_t at;
    bool advance;
};
/* Cache one long line, growing the checkpoint spacing on very large lines.
   Entries are absolute byte offsets at multiples of stride, excluding column 0. */
enum { MIN_STRIDE = 128, MAX_STOPS = 4096 };
typedef struct {
    size_t start, stride;
    ParseVector stops;
} GraphemeIndex;
struct ParseBuffer {
    GraphemeIndex index;
    ParseMarker *markers;
    size_t point;
    char *data;
    size_t cap, lo, hi;
    size_t *lines;
    size_t line_count, line_cap;
    ParseString path, name, mode;
    bool generated, typing;
    bool crlf, bom;
    Edit *history;
    size_t history_len, history_cap, history_pos, history_bytes;
    uint64_t id, revision, state, saved, next_state, disk_stamp;
};
bool parse_utf8_valid(const char *text, size_t len) {
    if (!text && len)
        return false;
    size_t i = 0;
    while (i < len) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n = utf8proc_iterate((const utf8proc_uint8_t *)text + i,
                                              (utf8proc_ssize_t)(len - i > 4 ? 4 : len - i), &cp);
        if (n <= 0 || cp == 0)
            return false;
        i += (size_t)n;
    }
    return true;
}
static size_t size(const ParseBuffer *b) { return b->cap - (b->hi - b->lo); }
size_t parse_buffer_size(const ParseBuffer *b) { return b ? size(b) : 0; }
uint64_t parse_buffer_id(const ParseBuffer *b) { return b->id; }
uint64_t parse_buffer_revision(const ParseBuffer *b) { return b->revision; }
bool parse_buffer_dirty(const ParseBuffer *b) { return b->state != b->saved; }
ParseStatus parse_buffer_check_disk(const ParseBuffer *b) {
    return b && b->path.len ? parse_check_original(b->path.data, b->disk_stamp) : PARSE_INVALID;
}
bool parse_buffer_crlf(const ParseBuffer *b) { return b->crlf; }
const char *parse_buffer_path(const ParseBuffer *b) { return b->path.data ? b->path.data : ""; }
bool parse_mode_valid(const char *mode) {
    return mode && *mode && strlen(mode) <= 64 &&
           strspn(mode, "abcdefghijklmnopqrstuvwxyz0123456789-") == strlen(mode);
}
ParseStatus parse_buffer_set_mode(ParseBuffer *b, const char *mode) {
    if (!b || !parse_mode_valid(mode))
        return PARSE_INVALID;
    if (!strcmp(mode, "auto")) {
        parse_string_destroy(&b->mode);
        return PARSE_OK;
    }
    return parse_string_set(&b->mode, mode, strlen(mode));
}
const char *parse_buffer_mode(const ParseBuffer *b) {
    if (b->mode.len)
        return b->mode.data;
    if (b->generated)
        return "special";
    const char *ext = strrchr(parse_buffer_path(b), '.');
    if (ext) {
        static const char *const modes[][2] = {{".c", "c"},
                                               {".h", "c"},
                                               {".scm", "scheme"},
                                               {".s7", "scheme"},
                                               {".go", "go"},
                                               {".rs", "rust"},
                                               {".py", "python"},
                                               {".pyw", "python"},
                                               {".pyi", "python"},
                                               {".js", "javascript"},
                                               {".jsx", "javascript"},
                                               {".mjs", "javascript"},
                                               {".cjs", "javascript"},
                                               {".json", "json"},
                                               {".jsonc", "json"},
                                               {".sh", "shell"},
                                               {".toml", "toml"},
                                               {".htm", "html"},
                                               {".html", "html"},
                                               {".css", "css"},
                                               {".lua", "lua"},
                                               {".md", "markdown"}};
        for (size_t i = 0; i < sizeof modes / sizeof *modes; i++)
            if (!strcmp(ext, modes[i][0]))
                return modes[i][1];
    }
    return "text";
}
char parse_buffer_byte(const ParseBuffer *b, size_t at) {
    if (at >= size(b))
        return 0;
    return b->data[at < b->lo ? at : at + (b->hi - b->lo)];
}
static bool boundary(const ParseBuffer *b, size_t pos) {
    return pos <= size(b) &&
           (pos == size(b) || ((unsigned char)parse_buffer_byte(b, pos) & 0xc0u) != 0x80u);
}
ParseMarker *parse_marker_create(ParseBuffer *b, size_t at, bool advance) {
    if (!b || !boundary(b, at))
        return NULL;
    ParseMarker *m = parse_alloc(sizeof *m);
    if (m) {
        *m = (ParseMarker){b, b->markers, at, advance};
        b->markers = m;
    }
    return m;
}
void parse_marker_destroy(ParseMarker *m) {
    if (m && m->owner) {
        ParseMarker **link = &m->owner->markers;
        while (*link && *link != m)
            link = &(*link)->next;
        if (*link)
            *link = m->next;
    }
    parse_free(m);
}
size_t parse_marker_position(const ParseMarker *m) { return m && m->owner ? m->at : SIZE_MAX; }
void parse_buffer_remember_point(ParseBuffer *b, size_t at) {
    if (b && boundary(b, at))
        b->point = at;
}
size_t parse_buffer_point(const ParseBuffer *b) { return b->point; }
ParseStatus parse_buffer_copy(const ParseBuffer *b, size_t at, size_t len, ParseString *out) {
    if (!b || !out || at > size(b) || len > size(b) - at)
        return PARSE_INVALID;
    ParseString t = {0};
    size_t n = at < b->lo ? b->lo - at : 0;
    if (n > len)
        n = len;
    ParseStatus r = parse_string_append(&t, n ? b->data + at : "", n);
    if (!r && len > n)
        r = parse_string_append(&t, b->data + at + n + (b->hi - b->lo), len - n);
    if (r) {
        parse_string_destroy(&t);
        return r;
    }
    parse_string_destroy(out);
    *out = t;
    return PARSE_OK;
}
static void edit_free(Edit *e) {
    parse_string_destroy(&e->old);
    parse_string_destroy(&e->new);
}
static void clear_history(ParseBuffer *b) {
    for (size_t i = 0; i < b->history_len; i++)
        edit_free(&b->history[i]);
    b->history_len = b->history_pos = b->history_bytes = 0;
}
static void destroy_fields(ParseBuffer *b) {
    while (b->markers) {
        ParseMarker *m = b->markers;
        b->markers = m->next;
        m->owner = NULL;
        m->next = NULL;
    }
    clear_history(b);
    parse_free(b->history);
    parse_free(b->data);
    parse_free(b->lines);
    parse_vector_destroy(&b->index.stops);
    parse_string_destroy(&b->path);
    parse_string_destroy(&b->name);
    parse_string_destroy(&b->mode);
}
ParseBuffer *parse_buffer_create(void) {
    ParseBuffer *b = parse_alloc(sizeof *b);
    if (!b)
        return NULL;
    /* Buffers belong to the editor thread. Cache keys must survive allocator reuse. */
    static uint64_t sequence;
    *b = (ParseBuffer){.id = ++sequence};
    b->cap = 256;
    b->hi = b->cap;
    b->data = parse_alloc(b->cap);
    b->lines = parse_alloc(16 * sizeof *b->lines);
    if (!b->data || !b->lines) {
        destroy_fields(b);
        parse_free(b);
        return NULL;
    }
    b->line_cap = 16;
    b->line_count = 1;
    b->lines[0] = 0;
    return b;
}
void parse_buffer_destroy(ParseBuffer *b) {
    if (b) {
        destroy_fields(b);
        parse_free(b);
    }
}
static ParseStatus reserve_gap(ParseBuffer *b, size_t needed) {
    size_t gap = b->hi - b->lo;
    if (gap >= needed)
        return PARSE_OK;
    size_t target;
    if (!parse_add_size(size(b), needed, &target))
        return PARSE_NOMEM;
    size_t cap = b->cap;
    while (cap < target) {
        if (cap > SIZE_MAX / 2) {
            cap = target;
            break;
        }
        cap *= 2;
    }
    char *p = parse_alloc(cap);
    if (!p)
        return PARSE_NOMEM;
    size_t tail = b->cap - b->hi;
    memcpy(p, b->data, b->lo);
    memcpy(p + cap - tail, b->data + b->hi, tail);
    parse_free(b->data);
    b->data = p;
    b->hi = cap - tail;
    b->cap = cap;
    return PARSE_OK;
}
static void move_gap(ParseBuffer *b, size_t at) {
    if (at < b->lo) {
        size_t n = b->lo - at;
        memmove(b->data + b->hi - n, b->data + at, n);
        b->lo -= n;
        b->hi -= n;
    } else if (at > b->lo) {
        size_t n = at - b->lo;
        memmove(b->data + b->lo, b->data + b->hi, n);
        b->lo += n;
        b->hi += n;
    }
}
static size_t upper_line(const ParseBuffer *b, size_t p) {
    size_t lo = 0, hi = b->line_count;
    while (lo < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (b->lines[m] <= p)
            lo = m + 1;
        else
            hi = m;
    }
    return lo;
}
size_t parse_buffer_line_count(const ParseBuffer *b) { return b->line_count; }
size_t parse_buffer_line_at(const ParseBuffer *b, size_t p) {
    return upper_line(b, p > size(b) ? size(b) : p) - 1;
}
size_t parse_buffer_line_start(const ParseBuffer *b, size_t line) {
    return line < b->line_count ? b->lines[line] : size(b);
}
size_t parse_buffer_line_end(const ParseBuffer *b, size_t line) {
    size_t end = line + 1 < b->line_count ? b->lines[line + 1] - 1 : size(b);
    if (end > parse_buffer_line_start(b, line) && parse_buffer_byte(b, end - 1) == '\r')
        end--;
    return end;
}
static ParseStatus prepare_edit(ParseBuffer *b, size_t at, size_t len, const char *text, size_t n,
                                size_t *first, size_t *last, size_t *add) {
    if (at > size(b) || len > size(b) - at || !boundary(b, at) || !boundary(b, at + len) ||
        !parse_utf8_valid(text, n))
        return PARSE_INVALID;
    size_t new_size;
    if (!parse_add_size(size(b) - len, n, &new_size))
        return PARSE_NOMEM;
    (void)new_size;
    *first = upper_line(b, at);
    *last = upper_line(b, at + len);
    *add = 0;
    for (size_t i = 0; i < n; i++)
        if (text[i] == '\n')
            (*add)++;
    size_t total;
    if (!parse_add_size(b->line_count - (*last - *first), *add, &total))
        return PARSE_NOMEM;
    if (total > b->line_cap) {
        size_t cap = b->line_cap;
        while (cap < total) {
            if (cap > SIZE_MAX / 2) {
                cap = total;
                break;
            }
            cap *= 2;
        }
        size_t bytes;
        if (!parse_mul_size(cap, sizeof(size_t), &bytes))
            return PARSE_NOMEM;
        size_t *p = parse_realloc(b->lines, bytes);
        if (!p)
            return PARSE_NOMEM;
        b->lines = p;
        b->line_cap = cap;
    }
    return reserve_gap(b, n > len ? n - len : 0);
}
static size_t track(size_t pos, size_t at, size_t len, size_t n, bool advance) {
    if (pos < at)
        return pos;
    if (pos > at + len)
        return pos - len + n;
    return at + (advance ? n : 0);
}
static void apply_edit(ParseBuffer *b, size_t at, size_t len, const char *text, size_t n,
                       size_t first, size_t last, size_t add) {
    /* The first inserted character can join the preceding grapheme. */
    ParseVector *stops = &b->index.stops;
    while (stops->len && ((size_t *)stops->data)[stops->len - 1] >= at)
        --stops->len;
    size_t tail = b->line_count - last;
    memmove(b->lines + first + add, b->lines + last, tail * sizeof *b->lines);
    for (size_t i = first + add; i < first + add + tail; i++)
        b->lines[i] = b->lines[i] - len + n;
    size_t j = first;
    for (size_t i = 0; i < n; i++)
        if (text[i] == '\n')
            b->lines[j++] = at + i + 1;
    b->line_count = first + add + tail;
    move_gap(b, at);
    b->hi += len;
    if (n)
        memcpy(b->data + b->lo, text, n);
    b->lo += n;
    for (ParseMarker *m = b->markers; m; m = m->next)
        m->at = track(m->at, at, len, n, m->advance);
    b->point = track(b->point, at, len, n, true);
    b->revision++;
}
static ParseStatus raw_edit(ParseBuffer *b, size_t at, size_t len, const char *s, size_t n) {
    size_t first, last, add;
    ParseStatus r = prepare_edit(b, at, len, s, n, &first, &last, &add);
    if (!r)
        apply_edit(b, at, len, s, n, first, last, add);
    return r;
}
ParseStatus parse_buffer_replace(ParseBuffer *b, size_t at, size_t len, const char *text,
                                 size_t n) {
    if (!b || b->generated || (!text && n))
        return PARSE_INVALID;
    if (!n && !len)
        return at <= size(b) ? PARSE_OK : PARSE_INVALID;
    size_t first, last, add;
    ParseStatus r = prepare_edit(b, at, len, text, n, &first, &last, &add);
    if (r)
        return r;
    size_t bytes;
    bool retain = parse_add_size(len, n, &bytes) && bytes <= PARSE_HISTORY_LIMIT;
    Edit e = {.at = at, .before = b->state, .after = b->next_state + 1};
    if (retain) {
        r = parse_buffer_copy(b, at, len, &e.old);
        if (!r)
            r = parse_string_append(&e.new, text, n);
        if (r) {
            edit_free(&e);
            return r;
        }
        if (b->history_pos == b->history_cap) {
            size_t cap = b->history_cap ? b->history_cap * 2 : 32, total;
            if (cap < b->history_cap || !parse_mul_size(cap, sizeof(Edit), &total)) {
                edit_free(&e);
                return PARSE_NOMEM;
            }
            Edit *p = parse_realloc(b->history, total);
            if (!p) {
                edit_free(&e);
                return PARSE_NOMEM;
            }
            b->history = p;
            b->history_cap = cap;
        }
        while (b->history_len > b->history_pos) {
            Edit *z = &b->history[--b->history_len];
            b->history_bytes -= z->old.len + z->new.len;
            edit_free(z);
        }
        while (b->history_len &&
               (b->history_bytes > PARSE_HISTORY_LIMIT - bytes || b->history_len >= 65536)) {
            Edit *z = b->history;
            b->history_bytes -= z->old.len + z->new.len;
            edit_free(z);
            memmove(z, z + 1, (--b->history_len) * sizeof *z);
            b->history_pos--;
        }
        apply_edit(b, at, len, e.new.data, n, first, last, add);
        b->history[b->history_len++] = e;
        b->history_pos = b->history_len;
        b->history_bytes += bytes;
    } else {
        clear_history(b);
        apply_edit(b, at, len, text, n, first, last, add);
    }
    b->typing = false;
    b->state = ++b->next_state;
    return PARSE_OK;
}
ParseStatus parse_buffer_type(ParseBuffer *b, size_t at, const char *text, size_t n, bool join) {
    if (!b || b->generated || !text || !n)
        return PARSE_INVALID;
    bool simple = n <= 4096 && !memchr(text, '\n', n) && !memchr(text, '\r', n);
    if (simple && join && b->typing && b->state != b->saved && b->history_pos &&
        b->history_pos == b->history_len && b->history_bytes <= PARSE_HISTORY_LIMIT - n) {
        Edit *last_edit = &b->history[b->history_pos - 1];
        if (!last_edit->old.len && last_edit->at + last_edit->new.len == at &&
            last_edit->new.len <= 4096 - n) {
            size_t first, last, add;
            ParseStatus r = prepare_edit(b, at, 0, text, n, &first, &last, &add);
            if (!r)
                r = parse_string_append(&last_edit->new, text, n);
            if (r)
                return r;
            apply_edit(b, at, 0, text, n, first, last, add);
            b->history_bytes += n;
            last_edit->after = b->state = ++b->next_state;
            return PARSE_OK;
        }
    }
    ParseStatus r = parse_buffer_replace(b, at, 0, text, n);
    if (!r)
        b->typing = simple;
    return r;
}
ParseStatus parse_buffer_history_step(ParseBuffer *b, bool redo, ParseChange *change) {
    if (redo ? b->history_pos == b->history_len : !b->history_pos)
        return PARSE_NOTFOUND;
    Edit *e = &b->history[redo ? b->history_pos : b->history_pos - 1];
    const ParseString *from = redo ? &e->old : &e->new, *to = redo ? &e->new : &e->old;
    ParseStatus r = raw_edit(b, e->at, from->len, to->data, to->len);
    if (!r) {
        b->typing = false;
        b->history_pos = redo ? b->history_pos + 1 : b->history_pos - 1;
        b->state = redo ? e->after : e->before;
        if (change)
            *change = (ParseChange){e->at, from->len, to->len};
    }
    return r;
}
static ParseStatus history_cursor(ParseBuffer *b, bool redo, size_t *cursor) {
    ParseChange change;
    ParseStatus r = parse_buffer_history_step(b, redo, &change);
    if (!r && cursor)
        *cursor = change.at + change.inserted;
    return r;
}
ParseStatus parse_buffer_undo(ParseBuffer *b, size_t *cursor) {
    return history_cursor(b, false, cursor);
}
ParseStatus parse_buffer_redo(ParseBuffer *b, size_t *cursor) {
    return history_cursor(b, true, cursor);
}
ParseStatus parse_buffer_open(ParseBuffer *b, const char *path) {
    ParseString s = {0};
    ParseStatus r = parse_read_file(path, &s);
    if (r)
        return r;
    ParseBuffer *t = parse_buffer_create();
    if (!t) {
        parse_string_destroy(&s);
        return PARSE_NOMEM;
    }
    t->disk_stamp = parse_content_stamp(s.data, s.len);
    size_t off = 0;
    if (s.len >= 3 && !memcmp(s.data, "\xef\xbb\xbf", 3)) {
        t->bom = true;
        off = 3;
    }
    for (size_t i = off; i < s.len; i++)
        if (s.data[i] == '\n') {
            t->crlf = i > off && s.data[i - 1] == '\r';
            break;
        }
    r = raw_edit(t, 0, 0, s.data + off, s.len - off);
    if (!r)
        r = parse_string_set(&t->path, path, strlen(path));
    parse_string_destroy(&s);
    if (r) {
        parse_buffer_destroy(t);
        return r;
    }
    t->point = 0;
    t->revision = b->revision + 1;
    destroy_fields(b);
    *b = *t;
    parse_free(t);
    return PARSE_OK;
}
ParseStatus parse_buffer_save(ParseBuffer *b, const char *path) {
    if (b->generated)
        return PARSE_UNSUPPORTED;
    if (!path || !*path)
        path = parse_buffer_path(b);
    if (!*path)
        return PARSE_INVALID;
    ParseString name = {0}, s = {0}, out = {0};
    ParseStatus r = parse_string_append(&name, path, strlen(path));
    if (!r)
        r = parse_buffer_copy(b, 0, size(b), &s);
    if (!r && b->bom) {
        r = parse_string_append(&out, "\xef\xbb\xbf", 3);
        if (!r)
            r = parse_string_append(&out, s.data, s.len);
    }
    ParseString *image = b->bom ? &out : &s;
    if (!r) {
        bool current = !strcmp(parse_buffer_path(b), name.data);
        r = parse_write_checked(name.data, image->data, image->len,
                                current ? &b->disk_stamp : NULL);
    }
    if (!r) {
        b->disk_stamp = parse_content_stamp(image->data, image->len);
        parse_string_destroy(&b->path);
        b->path = name;
        name = (ParseString){0};
        b->saved = b->state;
    }
    parse_string_destroy(&name);
    parse_string_destroy(&s);
    parse_string_destroy(&out);
    return r;
}
static size_t decode(const ParseBuffer *b, size_t at, utf8proc_int32_t *cp) {
    unsigned char data[4];
    size_t n = size(b) - at;
    if (n > 4)
        n = 4;
    for (size_t i = 0; i < n; i++)
        data[i] = (unsigned char)parse_buffer_byte(b, at + i);
    utf8proc_ssize_t got = utf8proc_iterate(data, (utf8proc_ssize_t)n, cp);
    return got > 0 ? (size_t)got : 1;
}
size_t parse_buffer_next(const ParseBuffer *b, size_t p) {
    if (p >= size(b))
        return size(b);
    utf8proc_int32_t prev, cp, state = 0;
    size_t i = p + decode(b, p, &prev);
    while (i < size(b)) {
        size_t k = decode(b, i, &cp);
        if (utf8proc_grapheme_break_stateful(prev, cp, &state))
            break;
        prev = cp;
        i += k;
    }
    return i;
}
size_t parse_utf8_last_cluster(const char *text, size_t len) {
    size_t last = 0;
    utf8proc_int32_t prev = 0, state = 0;
    for (size_t i = 0; i < len;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n = utf8proc_iterate((const utf8proc_uint8_t *)text + i,
                                              (utf8proc_ssize_t)(len - i > 4 ? 4 : len - i), &cp);
        if (n <= 0)
            return i;
        if (i && utf8proc_grapheme_break_stateful(prev, cp, &state))
            last = i;
        prev = cp;
        i += (size_t)n;
    }
    return last;
}
/* A short lookup must not evict a long line's checkpoints. Buffers are
   editor-thread objects. Only the private memoized index changes on reads. */
static size_t scan_column(const ParseBuffer *b, size_t start, size_t pos, size_t *previous) {
    size_t at = start, col = 0;
    GraphemeIndex *idx = &((ParseBuffer *)b)->index;
    ParseVector *stops = &idx->stops;
    bool cache = pos - start >= MIN_STRIDE;
    if (cache) {
        if (!idx->stride || idx->start != start) {
            idx->start = start;
            idx->stride = MIN_STRIDE;
            stops->item_size = sizeof(size_t);
            stops->len = 0;
        }
        size_t lo = 0, hi = stops->len;
        const size_t *offsets = stops->data;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (offsets[mid] < pos)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo) {
            at = offsets[lo - 1];
            col = lo * idx->stride;
        }
    }
    while (at < pos) {
        if (previous)
            *previous = at;
        if (at + 1 < pos && (unsigned char)parse_buffer_byte(b, at) < 128 &&
            (unsigned char)parse_buffer_byte(b, at + 1) < 128)
            ++at;
        else
            at = parse_buffer_next(b, at);
        if (at > pos)
            break;
        ++col;
        if (cache && col == (stops->len + 1) * idx->stride) {
            if (parse_vector_push(stops, &at)) {
                cache = false; /* Navigation still works under memory pressure. */
            } else if (stops->len == MAX_STOPS) {
                size_t *data = stops->data;
                stops->len /= 2;
                for (size_t j = 0; j < stops->len; ++j)
                    data[j] = data[2 * j + 1];
                idx->stride *= 2;
            }
        }
    }
    return col;
}
size_t parse_buffer_column(const ParseBuffer *b, size_t pos) {
    if (pos > size(b))
        pos = size(b);
    return scan_column(b, parse_buffer_line_start(b, parse_buffer_line_at(b, pos)), pos, NULL);
}
size_t parse_buffer_prev(const ParseBuffer *b, size_t p) {
    if (p > size(b))
        p = size(b);
    if (!p)
        return 0;
    if (p >= 2) {
        unsigned char a = (unsigned char)parse_buffer_byte(b, p - 2);
        unsigned char z = (unsigned char)parse_buffer_byte(b, p - 1);
        if (a < 128 && z < 128 && !(a == '\r' && z == '\n'))
            return p - 1;
    }
    size_t line = parse_buffer_line_at(b, p);
    size_t i = parse_buffer_line_start(b, line);
    if (i == p)
        return p >= 2 && parse_buffer_byte(b, p - 2) == '\r' ? p - 2 : p - 1;
    size_t previous = i;
    scan_column(b, i, p, &previous);
    return previous;
}
size_t parse_buffer_snap(const ParseBuffer *b, size_t byte, bool forward) {
    if (!byte || byte >= size(b))
        return byte ? size(b) : 0;
    unsigned char a = (unsigned char)parse_buffer_byte(b, byte - 1);
    unsigned char z = (unsigned char)parse_buffer_byte(b, byte);
    if (a < 128 && z < 128 && !(a == '\r' && z == '\n'))
        return byte;
    size_t start = parse_buffer_prev(b, byte);
    size_t end = parse_buffer_next(b, start);
    return forward || end == byte ? end : start;
}
size_t parse_buffer_find(const ParseBuffer *b, size_t start, const char *s, size_t n) {
    if (!s || !n || n > size(b) || start > size(b) - n)
        return SIZE_MAX;
    for (size_t p = start; p <= size(b) - n; p++) {
        if (!boundary(b, p))
            continue;
        size_t j = 0;
        while (j < n && parse_buffer_byte(b, p + j) == s[j])
            j++;
        if (j == n && boundary(b, p + n))
            return p;
    }
    return SIZE_MAX;
}

bool parse_buffer_generated(const ParseBuffer *b) { return b->generated; }
const char *parse_buffer_name(const ParseBuffer *b) {
    return b->name.data ? b->name.data : parse_buffer_path(b);
}
ParseStatus parse_buffer_generate(ParseBuffer *b, const char *name, const char *text, size_t len) {
    if (!b || !name)
        return PARSE_INVALID;
    ParseBuffer *t = parse_buffer_create();
    if (!t)
        return PARSE_NOMEM;
    ParseStatus r = raw_edit(t, 0, 0, text, len);
    if (!r)
        r = parse_string_set(&t->name, name, strlen(name));
    if (r) {
        parse_buffer_destroy(t);
        return r;
    }
    t->generated = true;
    t->point = 0;
    t->revision = b->revision + 1;
    destroy_fields(b);
    *b = *t;
    parse_free(t);
    return PARSE_OK;
}
