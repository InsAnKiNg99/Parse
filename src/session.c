#include "parse/editor.h"
#include "parse/platform.h"
#include <string.h>

/* A versioned, length-prefixed format. Sessions never contain executable code,
   undo data or file contents. Panes are serialized as a preorder tree. */
#define MAGIC "Parse session 1\n"
enum { FILES_MAX = 256, SESSION_LIMIT = 1024 * 1024 };
typedef struct {
    ParseBuffer *files[FILES_MAX];
    size_t count;
    ParseView views[PARSE_MAX_VIEWS];
    ParseLayout nodes[PARSE_MAX_NODES];
    int active, views_used, nodes_used;
} Session;
static ParseStatus number(ParseString *s, size_t n) {
    char text[32];
    int k = snprintf(text, sizeof text, "%zu\n", n);
    return k <= 0 || (size_t)k >= sizeof text ? PARSE_INVALID
                                              : parse_string_append(s, text, (size_t)k);
}
static ParseStatus field(ParseString *s, const char *p) {
    size_t n = strlen(p);
    if (!n || n > 32768 || !parse_utf8_valid(p, n))
        return PARSE_INVALID;
    ParseStatus r = number(s, n);
    if (!r)
        r = parse_string_append(s, p, n);
    if (!r)
        r = parse_string_append(s, "\n", 1);
    return r;
}
static ParseStatus save_tree(ParseEditor *e, Session *set, ParseString *out, int node) {
    ParseLayout l = e->nodes[node];
    if (l.view < 0) {
        ParseStatus r = number(out, l.vertical ? 1 : 0);
        if (!r)
            r = save_tree(e, set, out, l.first);
        return r ? r : save_tree(e, set, out, l.second);
    }
    ParseView v = e->views[l.view];
    size_t index = 0;
    while (index < set->count && set->files[index] != v.buffer)
        index++;
    if (index == set->count) {
        index = 0;
        v = (ParseView){0};
    }
    size_t values[] = {2,           index,      v.cursor,    v.mark,
                       v.selecting, v.top_line, v.left_byte, l.view == e->active};
    for (size_t i = 0; i < sizeof values / sizeof values[0]; i++) {
        ParseStatus r = number(out, values[i]);
        if (r)
            return r;
    }
    return PARSE_OK;
}
static bool header(const ParseString *s) {
    return s->len >= sizeof MAGIC - 1 && s->len <= SESSION_LIMIT &&
           !memcmp(s->data, MAGIC, sizeof MAGIC - 1);
}
static ParseStatus save(ParseEditor *e, const char *path) {
    Session set = {0};
    for (size_t i = 0; i < e->buffers.len; i++) {
        ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&e->buffers, i);
        if (parse_buffer_generated(b) || !*parse_buffer_path(b))
            continue;
        if (set.count == FILES_MAX)
            return PARSE_UNSUPPORTED;
        set.files[set.count++] = b;
    }
    if (!set.count)
        return PARSE_NOTFOUND;
    ParseString out = {0}, existing = {0};
    ParseStatus r = parse_string_append(&out, MAGIC, sizeof MAGIC - 1);
    if (!r)
        r = number(&out, set.count);
    for (size_t i = 0; !r && i < set.count; i++) {
        ParseBuffer *b = set.files[i];
        ParseString absolute = {0};
        r = parse_absolute_path(parse_buffer_path(b), &absolute);
        if (!r)
            r = field(&out, absolute.data);
        if (!r)
            r = field(&out, parse_buffer_mode(b));
        if (!r)
            r = number(&out, parse_buffer_point(b));
        parse_string_destroy(&absolute);
        if (out.len > SESSION_LIMIT)
            r = PARSE_UNSUPPORTED;
    }
    if (!r)
        r = save_tree(e, &set, &out, 0);
    if (out.len > SESSION_LIMIT)
        r = PARSE_UNSUPPORTED;
    if (!r) {
        r = parse_read_file(path, &existing);
        if (r == PARSE_NOTFOUND)
            r = parse_write_checked(path, out.data, out.len, NULL);
        else if (!r && !header(&existing))
            r = PARSE_CONFLICT;
        else if (!r) {
            uint64_t stamp = parse_content_stamp(existing.data, existing.len);
            r = parse_write_checked(path, out.data, out.len, &stamp);
        }
    }
    parse_string_destroy(&existing);
    parse_string_destroy(&out);
    return r;
}
typedef struct {
    char *p, *end;
} Reader;
static bool read_number(Reader *in, size_t *value) {
    char *p = in->p;
    size_t n = 0;
    while (p < in->end && *p >= '0' && *p <= '9') {
        size_t d = (size_t)(*p++ - '0');
        if (n > (SIZE_MAX - d) / 10)
            return false;
        n = n * 10 + d;
    }
    if (p == in->p || p == in->end || *p != '\n')
        return false;
    in->p = p + 1;
    *value = n;
    return true;
}
static char *read_field(Reader *in) {
    size_t n;
    if (!read_number(in, &n) || !n || n > 32768 || n >= (size_t)(in->end - in->p) ||
        in->p[n] != '\n' || !parse_utf8_valid(in->p, n))
        return NULL;
    char *p = in->p;
    p[n] = 0;
    in->p += n + 1;
    return p;
}
static int read_tree(Session *set, Reader *in) {
    size_t kind;
    if (set->nodes_used >= PARSE_MAX_NODES || !read_number(in, &kind) || kind > 2)
        return -1;
    int i = set->nodes_used++;
    if (kind != 2) {
        int a = read_tree(set, in);
        if (a < 0)
            return -1;
        int b = read_tree(set, in);
        if (b < 0)
            return -1;
        set->nodes[i] = (ParseLayout){a, b, -1, kind == 1};
        return i;
    }
    size_t fields[7];
    for (int j = 0; j < 7; j++)
        if (!read_number(in, &fields[j]))
            return -1;
    if (fields[0] >= set->count || fields[3] > 1 || fields[6] > 1 ||
        set->views_used >= PARSE_MAX_VIEWS)
        return -1;
    ParseBuffer *b = set->files[fields[0]];
    int view = set->views_used++;
    if (fields[6]) {
        if (set->active >= 0)
            return -1;
        set->active = view;
    }
    set->nodes[i] = (ParseLayout){-1, -1, view, false};
    set->views[view] = (ParseView){b,
                                   parse_buffer_snap(b, fields[1], false),
                                   parse_buffer_snap(b, fields[2], false),
                                   fields[4] < parse_buffer_line_count(b) ? fields[4] : 0,
                                   fields[5] <= parse_buffer_size(b) ? fields[5] : 0,
                                   fields[3] != 0};
    return i;
}
/* Stage new buffers and pane metadata before changing any live editor state.
   Preserve existing buffers, including generated panes held by the GUI. */
static ParseStatus restore(ParseEditor *e, const char *path) {
    ParseString input = {0};
    ParseStatus r = parse_read_file(path, &input);
    if (r)
        return r;
    Session set = {.active = -1};
    ParseVector list;
    parse_vector_init(&list, sizeof(ParseBuffer *));
    if (!header(&input)) {
        r = PARSE_INVALID;
        goto done;
    }
    Reader in = {input.data + sizeof MAGIC - 1, input.data + input.len};
    if (!read_number(&in, &set.count) || !set.count || set.count > FILES_MAX) {
        r = PARSE_INVALID;
        goto done;
    }
    for (size_t i = 0; i < e->buffers.len; i++) {
        r = parse_vector_push(&list, parse_vector_at(&e->buffers, i));
        if (r)
            goto done;
    }
    for (size_t i = 0; i < set.count; i++) {
        char *file = read_field(&in), *mode = read_field(&in);
        size_t point;
        if (!file || !mode || !parse_mode_valid(mode) || !read_number(&in, &point)) {
            r = PARSE_INVALID;
            goto done;
        }
        ParseString canonical = {0};
        r = parse_absolute_path(file, &canonical);
        if (!r && strcmp(file, canonical.data))
            r = PARSE_INVALID;
        parse_string_destroy(&canonical);
        if (r)
            goto done;
        for (size_t j = 0; j < list.len; j++) {
            ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&list, j);
            const char *name = parse_buffer_path(b);
            if (!*name || parse_buffer_generated(b))
                continue;
            ParseString full = {0};
            ParseStatus status = parse_absolute_path(name, &full);
            bool same = !status && !strcmp(file, full.data);
            parse_string_destroy(&full);
            if (status == PARSE_NOMEM) {
                r = status;
                goto done;
            }
            if (same) {
                set.files[i] = b;
                break;
            }
        }
        if (set.files[i])
            continue;
        ParseBuffer *b = parse_buffer_create();
        if (!b) {
            r = PARSE_NOMEM;
            goto done;
        }
        r = parse_buffer_open(b, file);
        if (!r && strcmp(mode, parse_buffer_mode(b)))
            r = parse_buffer_set_mode(b, mode);
        if (!r)
            r = parse_vector_push(&list, &b);
        if (r) {
            parse_buffer_destroy(b);
            goto done;
        }
        parse_buffer_remember_point(b, parse_buffer_snap(b, point, false));
        set.files[i] = b;
    }
    if (read_tree(&set, &in) != 0 || set.active < 0 || in.p != in.end) {
        r = PARSE_INVALID;
        goto done;
    }
    parse_vector_destroy(&e->buffers);
    e->buffers = list;
    list = (ParseVector){0};
    memcpy(e->views, set.views, sizeof e->views);
    memcpy(e->nodes, set.nodes, sizeof e->nodes);
    e->node_count = set.nodes_used;
    e->view_count = set.views_used;
    e->active = set.active;
done:
    for (size_t i = e->buffers.len; i < list.len; i++)
        parse_buffer_destroy(*(ParseBuffer **)parse_vector_at(&list, i));
    parse_vector_destroy(&list);
    parse_string_destroy(&input);
    return r;
}
static ParseStatus command(ParseEditor *e, const char *path) {
    if (!path || !*path)
        return PARSE_INVALID;
    if (e->running_after_save)
        return PARSE_CONFLICT;
    for (size_t i = 0; i < e->buffers.len; i++)
        if (parse_buffer_dirty(*(ParseBuffer **)parse_vector_at(&e->buffers, i)))
            return PARSE_CONFLICT;
    bool saving = !strcmp(e->active_command, "save-session");
    ParseStatus r = saving ? save(e, path) : restore(e, path);
    if (!r)
        parse_editor_message(e, saving ? "Session saved" : "Session restored");
    return r;
}
ParseStatus parse_session_register(ParseEditor *e) {
    const ParseCommand cmds[] = {
        {"save-session", "Save files, cursor positions and split panes", command},
        {"restore-session", "Restore saved files and split panes", command}};
    for (size_t i = 0; i < 2; i++) {
        ParseStatus r = parse_editor_register(e, &cmds[i]);
        if (r)
            return r;
    }
    return PARSE_OK;
}
