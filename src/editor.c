#include "parse/editor.h"
#ifdef PARSE_HAVE_SYNTAX
#include "parse/syntax.h"
#endif
#include "parse/platform.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
static ParseBuffer *buf(ParseEditor *e) { return e->views[e->active].buffer; }
ParseView *parse_editor_view(ParseEditor *e) { return &e->views[e->active]; }
void parse_editor_message(ParseEditor *e, const char *s) {
    (void)parse_string_set(&e->message, s, strlen(s));
}
static ParseStatus option_numbers(ParseEditor *e, const char *s) {
    if (!strcmp(s, "absolute"))
        e->numbers = PARSE_NUMBERS_ABSOLUTE;
    else if (!strcmp(s, "relative"))
        e->numbers = PARSE_NUMBERS_RELATIVE;
    else if (!strcmp(s, "off"))
        e->numbers = PARSE_NUMBERS_OFF;
    else
        return PARSE_INVALID;
    return PARSE_OK;
}
const char *const parse_color_names[PARSE_COLOR_COUNT] = {
    "background", "panel", "foreground", "muted", "accent", "selection", "number", "string"};
ParseStatus parse_editor_option(ParseEditor *e, const char *name, const char *s) {
    if (!name || !s)
        return PARSE_INVALID;
    if (!strcmp(name, "search-regex") || !strcmp(name, "case-fold-search")) {
        if (strcmp(s, "on") && strcmp(s, "off"))
            return PARSE_INVALID;
        bool enabled = !strcmp(s, "on");
        if (!strcmp(name, "search-regex"))
            e->search.regex = enabled;
        else
            e->search.ignore_case = enabled;
        return PARSE_OK;
    }
    if (!strcmp(name, "keymap")) {
        if (strcmp(s, "desktop") && strcmp(s, "classic") && strcmp(s, "emacs"))
            return PARSE_INVALID;
        e->desktop = !strcmp(s, "desktop");
        return PARSE_OK;
    }
    if (!strcmp(name, "mode"))
        return parse_buffer_set_mode(buf(e), s);
    if (!strncmp(name, "color-", 6)) {
        for (int i = 0; i < PARSE_COLOR_COUNT; i++) {
            if (strcmp(name + 6, parse_color_names[i]))
                continue;
            if (!strcmp(s, "default"))
                e->colors[i] = 0;
            else if (strlen(s) == 7 && *s == '#' && strspn(s + 1, "0123456789ABCDEFabcdef") == 6)
                e->colors[i] = (uint32_t)strtoul(s + 1, NULL, 16) + 1u;
            else
                return PARSE_INVALID;
            return PARSE_OK;
        }
        return PARSE_NOTFOUND;
    }
    if (!strcmp(name, "line-numbers"))
        return option_numbers(e, s);
    if (!strcmp(name, "theme")) {
        size_t theme = parse_theme_find(s);
        if (theme == parse_theme_count)
            return PARSE_INVALID;
        e->theme = theme;
        return PARSE_OK;
    }
    if (!strcmp(name, "auto-indent")) {
        if (strcmp(s, "on") && strcmp(s, "off"))
            return PARSE_INVALID;
        e->auto_indent = !strcmp(s, "on");
        return PARSE_OK;
    }
    if (!strcmp(name, "indent-width")) {
        if (s[0] < '1' || s[0] > '8' || s[1])
            return PARSE_INVALID;
        e->indent_width = s[0] - '0';
        return PARSE_OK;
    }
    if (!strcmp(name, "font-size")) {
        char *end;
        long n = strtol(s, &end, 10);
        if (*end || n < 8 || n > 48)
            return PARSE_INVALID;
        e->font_size = (int)n;
        return PARSE_OK;
    }
    return PARSE_NOTFOUND;
}
ParseStatus parse_editor_get_option(const ParseEditor *e, const char *name, ParseString *out) {
    if (!name || !out)
        return PARSE_INVALID;
    char value[32];
    const char *s = NULL;
    if (!strcmp(name, "search-regex"))
        s = e->search.regex ? "on" : "off";
    else if (!strcmp(name, "case-fold-search"))
        s = e->search.ignore_case ? "on" : "off";
    else if (!strcmp(name, "keymap"))
        s = e->desktop ? "desktop" : "emacs";
    else if (!strcmp(name, "mode"))
        s = parse_buffer_mode(e->views[e->active].buffer);
    else if (!strcmp(name, "auto-indent"))
        s = e->auto_indent ? "on" : "off";
    else if (!strcmp(name, "indent-width")) {
        snprintf(value, sizeof value, "%d", e->indent_width);
        s = value;
    } else if (!strcmp(name, "font-size")) {
        snprintf(value, sizeof value, "%d", e->font_size);
        s = value;
    } else if (!strcmp(name, "line-numbers"))
        s = e->numbers == PARSE_NUMBERS_OFF        ? "off"
            : e->numbers == PARSE_NUMBERS_RELATIVE ? "relative"
                                                   : "absolute";
    else if (!strcmp(name, "theme"))
        s = parse_themes[e->theme].name;
    else if (!strncmp(name, "color-", 6)) {
        for (int i = 0; i < PARSE_COLOR_COUNT; i++) {
            if (strcmp(name + 6, parse_color_names[i]))
                continue;
            if (e->colors[i]) {
                snprintf(value, sizeof value, "#%06x", (unsigned)(e->colors[i] - 1));
                s = value;
            } else
                s = "default";
            break;
        }
    }
    return s ? parse_string_set(out, s, strlen(s)) : PARSE_NOTFOUND;
}
static size_t shift(size_t pos, size_t at, size_t len, size_t n) {
    if (pos < at)
        return pos;
    if (pos <= at + len)
        return at + n;
    return pos - len + n;
}
static void update_views(ParseEditor *e, ParseBuffer *b, size_t at, size_t len, size_t n) {
    for (int i = 0; i < e->view_count; i++)
        if (e->views[i].buffer == b) {
            /* An edit can join clusters on opposite sides of the gap. */
            ParseView *view = &e->views[i];
            size_t point = shift(view->cursor, at, len, n);
            size_t mark = shift(view->mark, at, len, n);
            view->cursor = parse_buffer_snap(b, point, true);
            view->mark = mark == point ? view->cursor : parse_buffer_snap(b, mark, true);
            if (e->views[i].top_line >= parse_buffer_line_count(b))
                e->views[i].top_line = parse_buffer_line_count(b) - 1;
        }
}
ParseStatus parse_editor_replace(ParseEditor *e, size_t at, size_t len, const char *s, size_t n) {
    ParseBuffer *b = buf(e);
    ParseStatus r = parse_buffer_replace(b, at, len, s, n);
    if (!r)
        update_views(e, b, at, len, n);
    return r;
}
static void selection(ParseView *v, size_t *at, size_t *len) {
    *at = v->cursor;
    *len = 0;
    if (v->selecting && v->cursor != v->mark) {
        *at = v->cursor < v->mark ? v->cursor : v->mark;
        *len = v->cursor > v->mark ? v->cursor - v->mark : v->mark - v->cursor;
    }
}
/* Clipboard text may have travelled between platforms. Keep file and script
   input byte-preserving, and adapt clipboard line breaks in a single undo step. */
ParseStatus parse_editor_paste(ParseEditor *e, const char *text) {
    if (!text || !*text)
        return PARSE_INVALID;
    bool crlf = parse_buffer_crlf(buf(e));
    const char *start = text;
    ParseString converted = {0};
    ParseStatus r = PARSE_OK;
    for (const char *p = text; *p && !r; ++p) {
        if (*p != '\n' && *p != '\r')
            continue;
        bool pair = *p == '\r' && p[1] == '\n';
        if ((pair && crlf) || (*p == '\n' && !crlf)) {
            if (pair)
                ++p;
            continue;
        }
        r = parse_string_append(&converted, start, (size_t)(p - start));
        if (!r)
            r = parse_string_append(&converted, crlf ? "\r\n" : "\n", crlf ? 2 : 1);
        if (pair)
            ++p;
        start = p + 1;
    }
    if (start == text)
        return parse_editor_insert(e, text, strlen(text));
    if (!r)
        r = parse_string_append(&converted, start, strlen(start));
    if (!r)
        r = parse_editor_insert(e, converted.data, converted.len);
    parse_string_destroy(&converted);
    return r;
}
ParseStatus parse_editor_insert(ParseEditor *e, const char *s, size_t n) {
    ParseView *v = parse_editor_view(e);
    size_t at, len;
    selection(v, &at, &len);
    ParseStatus r = parse_editor_replace(e, at, len, s, n);
    if (!r) {
        v->cursor = parse_buffer_snap(v->buffer, at + n, true);
        v->selecting = false;
    }
    return r;
}
ParseStatus parse_editor_type(ParseEditor *e, const char *text, size_t n, bool join) {
    ParseView *v = parse_editor_view(e);
    if (v->selecting)
        return parse_editor_insert(e, text, n);
    size_t at = v->cursor;
    ParseStatus r = parse_buffer_type(v->buffer, at, text, n, join);
    if (!r)
        update_views(e, v->buffer, at, 0, n);
    return r;
}
ParseStatus parse_editor_delete(ParseEditor *e, bool backward) {
    ParseView *v = parse_editor_view(e);
    size_t at, len;
    selection(v, &at, &len);
    if (!len) {
        if (backward) {
            at = parse_buffer_prev(v->buffer, v->cursor);
            len = v->cursor - at;
        } else
            len = parse_buffer_next(v->buffer, at) - at;
    }
    ParseStatus r = parse_editor_replace(e, at, len, "", 0);
    if (!r) {
        v->cursor = parse_buffer_snap(v->buffer, at, true);
        v->selecting = false;
    }
    return r;
}
void parse_editor_move(ParseEditor *e, int dir) {
    ParseView *v = parse_editor_view(e);
    v->cursor =
        dir < 0 ? parse_buffer_prev(v->buffer, v->cursor) : parse_buffer_next(v->buffer, v->cursor);
}
void parse_editor_line_move(ParseEditor *e, int delta) {
    ParseView *v = parse_editor_view(e);
    size_t line = parse_buffer_line_at(v->buffer, v->cursor);
    uint64_t rev = parse_buffer_revision(v->buffer);
    if (!v->goal_set || v->goal_point != v->cursor || v->goal_revision != rev)
        v->goal_column = parse_buffer_column(v->buffer, v->cursor);
    size_t col = v->goal_column;
    if (delta < 0) {
        if (!line)
            return;
        line--;
    } else {
        if (line + 1 >= parse_buffer_line_count(v->buffer))
            return;
        line++;
    }
    size_t pos = parse_buffer_line_start(v->buffer, line),
           end = parse_buffer_line_end(v->buffer, line);
    while (col-- && pos < end)
        pos = parse_buffer_next(v->buffer, pos);
    v->cursor = pos > end ? end : pos;
    v->goal_point = v->cursor;
    v->goal_revision = rev;
    v->goal_set = true;
}
typedef enum { AFTER_OPEN, BEFORE_SAVE, AFTER_SAVE } HookEvent;
typedef struct {
    HookEvent event;
    const char *command;
} Hook;
ParseStatus parse_editor_hook(ParseEditor *e, const char *event, const char *command, bool add) {
    if (!event || !command)
        return PARSE_INVALID;
    if (e->running_after_save)
        return PARSE_CONFLICT;
    HookEvent kind;
    if (!strcmp(event, "after-open"))
        kind = AFTER_OPEN;
    else if (!strcmp(event, "before-save"))
        kind = BEFORE_SAVE;
    else if (!strcmp(event, "after-save"))
        kind = AFTER_SAVE;
    else
        return PARSE_INVALID;
    for (size_t i = 0; i < e->hooks.len; i++) {
        Hook *h = parse_vector_at(&e->hooks, i);
        if (h->event != kind || strcmp(h->command, command))
            continue;
        if (!add) {
            memmove(h, h + 1, (e->hooks.len - i - 1) * sizeof *h);
            e->hooks.len--;
        }
        return PARSE_OK;
    }
    if (!add)
        return PARSE_NOTFOUND;
    for (size_t i = 0; i < e->commands.len; i++) {
        const ParseCommand *cmd = parse_vector_at(&e->commands, i);
        if (!strcmp(cmd->name, command)) {
            Hook hook = {kind, cmd->name};
            return parse_vector_push(&e->hooks, &hook);
        }
    }
    return PARSE_NOTFOUND;
}
static ParseStatus run_hooks(ParseEditor *e, HookEvent kind, const char *path) {
    if (e->running_after_save)
        return PARSE_CONFLICT;
    ParseBuffer *origin = buf(e);
    e->running_after_save = true;
    ParseStatus r = PARSE_OK;
    if (kind == AFTER_SAVE && e->after_save.len)
        r = parse_editor_command(e, e->after_save.data, path);
    for (size_t i = 0; !r && i < e->hooks.len; i++) {
        Hook *h = parse_vector_at(&e->hooks, i);
        if (h->event == kind && buf(e) == origin)
            r = parse_editor_command(e, h->command, path);
    }
    if (buf(e) != origin)
        r = PARSE_CONFLICT;
    e->running_after_save = false;
    return r;
}
static void visit(ParseEditor *e, ParseBuffer *next) {
    ParseView *view = parse_editor_view(e);
    if (view->buffer == next)
        return;
    parse_buffer_remember_point(view->buffer, view->cursor);
    *view = (ParseView){.buffer = next,
                        .cursor = parse_buffer_snap(next, parse_buffer_point(next), true)};
}
static ParseStatus open_buffer(ParseEditor *e, const char *path, bool create) {
    if (e->running_after_save)
        return PARSE_CONFLICT;
    if (path && *path) {
        for (size_t i = 0; i < e->buffers.len; i++) {
            ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&e->buffers, i);
            if (!strcmp(parse_buffer_path(b), path))
                return create ? PARSE_CONFLICT : parse_editor_switch(e, i);
        }
        /* A relative path and the same absolute path must share unsaved edits. */
        ParseString full = {0};
        ParseStatus status = parse_absolute_path(path, &full);
        if (status == PARSE_NOMEM)
            return status;
        for (size_t i = 0; !status && i < e->buffers.len; ++i) {
            const char *other = parse_buffer_path(*(ParseBuffer **)parse_vector_at(&e->buffers, i));
            if (!*other)
                continue;
            ParseString existing = {0};
            ParseStatus r = parse_absolute_path(other, &existing);
            bool same = !r && !strcmp(full.data, existing.data);
            parse_string_destroy(&existing);
            if (same || r == PARSE_NOMEM) {
                parse_string_destroy(&full);
                if (r)
                    return r;
                return create ? PARSE_CONFLICT : parse_editor_switch(e, i);
            }
        }
        parse_string_destroy(&full);
    }
    ParseBuffer *b = parse_buffer_create();
    if (!b)
        return PARSE_NOMEM;
    /* Allocate the slot before touching disk. Saving an unnamed buffer uses
       exclusive creation and cannot replace an existing file. */
    ParseStatus r = parse_vector_push(&e->buffers, &b);
    if (!r && path && *path) {
        r = create ? parse_buffer_save(b, path) : parse_buffer_open(b, path);
        if (r)
            --e->buffers.len;
    }
    if (r) {
        parse_buffer_destroy(b);
        return r;
    }
    visit(e, b);
    if (path && *path && run_hooks(e, AFTER_OPEN, parse_buffer_path(b)))
        parse_editor_message(e, "File opened. An after-open hook failed.");
    return PARSE_OK;
}
ParseStatus parse_editor_new(ParseEditor *e, const char *path) {
    return open_buffer(e, path, false);
}
static ParseStatus cmd_create(ParseEditor *e, const char *path) {
    return path && *path ? open_buffer(e, path, true) : PARSE_INVALID;
}
static ParseStatus cmd_reopen(ParseEditor *e, const char *arg) {
    (void)arg;
    if (!e->last_closed.len)
        return PARSE_NOTFOUND;
    size_t old = e->buffers.len;
    ParseStatus r = parse_editor_new(e, e->last_closed.data);
    if (r)
        return r;
    if (old < e->buffers.len) {
        ParseView *v = parse_editor_view(e);
        v->cursor = v->mark = parse_buffer_snap(v->buffer, e->closed_point, false);
    }
    parse_string_destroy(&e->last_closed);
    return PARSE_OK;
}
ParseStatus parse_editor_switch(ParseEditor *e, size_t i) {
    ParseBuffer **b = parse_vector_at(&e->buffers, i);
    if (!b)
        return PARSE_INVALID;
    visit(e, *b);
    return PARSE_OK;
}
ParseStatus parse_editor_split(ParseEditor *e, bool vertical) {
    if (e->view_count >= PARSE_MAX_VIEWS)
        return PARSE_UNSUPPORTED;
    int node = -1;
    for (int i = 0; i < e->node_count; i++)
        if (e->nodes[i].view == e->active) {
            node = i;
            break;
        }
    if (node < 0)
        return PARSE_INVALID;
    int new_view = e->view_count++, a = e->node_count++, b = e->node_count++;
    e->views[new_view] = e->views[e->active];
    e->nodes[a] = (ParseLayout){-1, -1, e->active, false};
    e->nodes[b] = (ParseLayout){-1, -1, new_view, false};
    e->nodes[node] = (ParseLayout){a, b, -1, vertical};
    return PARSE_OK;
}
/* Collapse to the currently selected view. */
ParseStatus parse_editor_close_view(ParseEditor *e) {
    ParseView v = e->views[e->active];
    e->views[0] = v;
    e->view_count = 1;
    e->node_count = 1;
    e->active = 0;
    e->nodes[0] = (ParseLayout){-1, -1, 0, false};
    return PARSE_OK;
}
static ParseStatus history_step(ParseEditor *e, bool redo) {
    ParseChange change;
    ParseView *v = parse_editor_view(e);
    ParseStatus r = parse_buffer_history_step(v->buffer, redo, &change);
    if (!r) {
        update_views(e, v->buffer, change.at, change.removed, change.inserted);
        v->cursor = v->mark = parse_buffer_snap(v->buffer, change.at + change.inserted, true);
        v->selecting = false;
    }
    return r;
}
static ParseStatus cmd_undo(ParseEditor *e, const char *a) {
    (void)a;
    return history_step(e, false);
}
static ParseStatus cmd_redo(ParseEditor *e, const char *a) {
    (void)a;
    return history_step(e, true);
}
static ParseStatus cmd_open(ParseEditor *e, const char *a) {
    return a && *a ? parse_editor_new(e, a) : PARSE_INVALID;
}
static ParseStatus cmd_new(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_new(e, NULL);
}
ParseStatus parse_editor_after_save(ParseEditor *e, const char *command) {
    if (e->running_after_save)
        return PARSE_CONFLICT;
    if (!command) {
        parse_string_destroy(&e->after_save);
        return PARSE_OK;
    }
    if (!strcmp(command, "save-buffer"))
        return PARSE_CONFLICT;
    for (size_t i = 0; i < e->commands.len; i++) {
        ParseCommand *c = parse_vector_at(&e->commands, i);
        if (!strcmp(c->name, command))
            return parse_string_set(&e->after_save, command, strlen(command));
    }
    return PARSE_NOTFOUND;
}
static ParseStatus cmd_save(ParseEditor *e, const char *a) {
    if (e->running_after_save)
        return PARSE_CONFLICT;
    ParseBuffer *b = buf(e);
    const char *path = a && *a ? a : parse_buffer_path(b);
    if (!*path || parse_buffer_generated(b))
        return PARSE_INVALID;
    ParseStatus r = run_hooks(e, BEFORE_SAVE, path);
    if (r) {
        parse_editor_message(e, "A before-save hook failed. File was not written.");
        return r;
    }
    r = parse_buffer_save(b, a);
    if (r)
        return r;
    /* The write is committed. A hook failure must not be reported as a failed save. */
    r = run_hooks(e, AFTER_SAVE, parse_buffer_path(b));
    parse_editor_message(e, r ? "Saved. After-save command failed."
                            : parse_buffer_dirty(b)
                                ? "Saved. After-save command changed the buffer."
                                : "Saved");
    return PARSE_OK;
}
static ParseStatus cmd_save_all(ParseEditor *e, const char *arg) {
    (void)arg;
    if (e->running_after_save)
        return PARSE_CONFLICT;
    size_t original = 0, count = e->buffers.len, saved = 0, skipped = 0;
    for (size_t i = 0; i < count; i++)
        if (*(ParseBuffer **)parse_vector_at(&e->buffers, i) == buf(e))
            original = i;
    for (size_t i = 0; i < count; i++) {
        ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&e->buffers, i);
        if (!parse_buffer_dirty(b))
            continue;
        if (!*parse_buffer_path(b)) {
            skipped++;
            continue;
        }
        ParseStatus r = parse_editor_switch(e, i);
        if (!r)
            r = cmd_save(e, NULL);
        if (r)
            return r;
        saved++;
    }
    parse_editor_switch(e, original);
    char msg[96];
    snprintf(msg, sizeof msg, "Saved %zu files. %zu unnamed buffers still need Save As.", saved,
             skipped);
    parse_editor_message(e, msg);
    return PARSE_OK;
}
static void replace_views(ParseEditor *e, ParseBuffer *original, ParseBuffer *next) {
    for (int i = 0; i < e->view_count; ++i)
        if (e->views[i].buffer == original)
            e->views[i] = (ParseView){
                .buffer = next, .cursor = parse_buffer_snap(next, parse_buffer_point(next), true)};
}
ParseStatus parse_editor_output(ParseEditor *e, ParseBuffer **slot, const char *name,
                                const char *text, size_t len) {
    if (!e || !slot || !name || (!text && len))
        return PARSE_INVALID;
    ParseBuffer *target = *slot;
    if (target) {
        size_t i = 0;
        while (i < e->buffers.len && *(ParseBuffer **)parse_vector_at(&e->buffers, i) != target)
            ++i;
        if (i == e->buffers.len || !parse_buffer_generated(target))
            return PARSE_INVALID;
    } else {
        target = parse_buffer_create();
        if (!target)
            return PARSE_NOMEM;
    }
    ParseStatus r = parse_buffer_generate(target, name, text ? text : "", len);
    if (!r && !*slot)
        r = parse_vector_push(&e->buffers, &target);
    if (r) {
        if (!*slot)
            parse_buffer_destroy(target);
        return r;
    }
    *slot = target;
    replace_views(e, target, target);
    visit(e, target);
    return PARSE_OK;
}
static ParseStatus cmd_reload(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseBuffer *b = buf(e);
    if (e->running_after_save || parse_buffer_dirty(b))
        return PARSE_CONFLICT;
    if (!*parse_buffer_path(b))
        return PARSE_INVALID;
#ifdef PARSE_HAVE_SYNTAX
    parse_syntax_forget(e, b);
#endif
    ParseStatus r = parse_buffer_open(b, parse_buffer_path(b));
    if (!r)
        replace_views(e, b, b);
    return r;
}
static ParseStatus cmd_kill(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseBuffer *b = buf(e);
    if (e->running_after_save || parse_buffer_dirty(b))
        return PARSE_CONFLICT;
    if (parse_buffer_generated(b))
        return PARSE_UNSUPPORTED;
    ParseBuffer **items = e->buffers.data;
    size_t count = e->buffers.len, at = 0;
    while (at < count && items[at] != b)
        ++at;
    if (at == count)
        return PARSE_INVALID;
    ParseBuffer *next = count == 1 ? parse_buffer_create() : items[(at + 1) % count];
    if (!next)
        return PARSE_NOMEM;
    const char *path = parse_buffer_path(b);
    if (*path) {
        ParseStatus r = parse_string_set(&e->last_closed, path, strlen(path));
        if (r) {
            if (count == 1)
                parse_buffer_destroy(next);
            return r;
        }
        e->closed_point = parse_editor_view(e)->cursor;
    }
    if (count == 1)
        items[0] = next;
    else {
        memmove(items + at, items + at + 1, (count - at - 1) * sizeof *items);
        e->buffers.len--;
    }
    replace_views(e, b, next);
#ifdef PARSE_HAVE_SYNTAX
    parse_syntax_forget(e, b);
#endif
    parse_buffer_destroy(b);
    return PARSE_OK;
}
static ParseStatus cmd_next(ParseEditor *e, const char *a) {
    if (a && *a)
        return parse_editor_command(e, "select-buffer", a);
    for (size_t i = 0; i < e->buffers.len; i++)
        if (*(ParseBuffer **)parse_vector_at(&e->buffers, i) == buf(e))
            return parse_editor_switch(e, (i + 1) % e->buffers.len);
    return PARSE_NOTFOUND;
}
static ParseStatus cmd_right(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_split(e, true);
}
static ParseStatus cmd_below(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_split(e, false);
}
/* Copy the layout without the active leaf, promoting its sibling. */
static int copy_layout(ParseEditor *e, const ParseLayout *old, int node, int drop) {
    ParseLayout n = old[node];
    if (n.view < 0) {
        if (old[n.first].view == drop)
            return copy_layout(e, old, n.second, drop);
        if (old[n.second].view == drop)
            return copy_layout(e, old, n.first, drop);
    }
    int at = e->node_count++;
    if (n.view < 0) {
        n.first = copy_layout(e, old, n.first, drop);
        n.second = copy_layout(e, old, n.second, drop);
    } else if (n.view > drop)
        n.view--;
    e->nodes[at] = n;
    return at;
}
static ParseStatus cmd_close_window(ParseEditor *e, const char *arg) {
    (void)arg;
    if (e->view_count <= 1)
        return PARSE_CONFLICT;
    int drop = e->active;
    ParseLayout old[PARSE_MAX_NODES];
    memcpy(old, e->nodes, sizeof old);
    e->node_count = 0;
    copy_layout(e, old, 0, drop);
    e->view_count--;
    memmove(e->views + drop, e->views + drop + 1,
            (size_t)(e->view_count - drop) * sizeof *e->views);
    if (e->active == e->view_count)
        e->active--;
    return PARSE_OK;
}
static ParseStatus cmd_other(ParseEditor *e, const char *a) {
    (void)a;
    e->active = (e->active + 1) % e->view_count;
    return PARSE_OK;
}
static ParseStatus cmd_one(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_close_view(e);
}
static ParseStatus cmd_quit(ParseEditor *e, const char *a) {
    (void)a;
    for (size_t i = 0; i < e->buffers.len; i++)
        if (parse_buffer_dirty(*(ParseBuffer **)parse_vector_at(&e->buffers, i)))
            return PARSE_CONFLICT;
    e->quit_requested = true;
    return PARSE_OK;
}
static ParseStatus cmd_numbers(ParseEditor *e, const char *a) {
    if (a && *a)
        return option_numbers(e, a);
    e->numbers = (ParseLineNumbers)((e->numbers + 1) % 3);
    return PARSE_OK;
}
static ParseStatus cmd_mode(ParseEditor *e, const char *arg) {
    ParseStatus r = arg && *arg ? parse_editor_option(e, "mode", arg) : PARSE_OK;
    if (!r)
        parse_editor_message(e, parse_buffer_mode(buf(e)));
    return r;
}
static ParseStatus cmd_theme(ParseEditor *e, const char *a) {
    if (a && *a)
        return parse_editor_option(e, "theme", a);
    e->theme = parse_themes[e->theme].light ? 0 : 1;
    return PARSE_OK;
}
static ParseStatus cmd_insert(ParseEditor *e, const char *a) {
    return a ? parse_editor_insert(e, a, strlen(a)) : PARSE_INVALID;
}
static ParseStatus cmd_left(ParseEditor *e, const char *a) {
    (void)a;
    parse_editor_move(e, -1);
    return PARSE_OK;
}
static ParseStatus cmd_forward(ParseEditor *e, const char *a) {
    (void)a;
    parse_editor_move(e, 1);
    return PARSE_OK;
}
static ParseStatus cmd_up(ParseEditor *e, const char *a) {
    (void)a;
    parse_editor_line_move(e, -1);
    return PARSE_OK;
}
static ParseStatus cmd_down(ParseEditor *e, const char *a) {
    (void)a;
    parse_editor_line_move(e, 1);
    return PARSE_OK;
}
static ParseStatus cmd_home(ParseEditor *e, const char *a) {
    (void)a;
    ParseView *v = parse_editor_view(e);
    v->cursor = parse_buffer_line_start(v->buffer, parse_buffer_line_at(v->buffer, v->cursor));
    return PARSE_OK;
}
static ParseStatus cmd_end(ParseEditor *e, const char *a) {
    (void)a;
    ParseView *v = parse_editor_view(e);
    v->cursor = parse_buffer_line_end(v->buffer, parse_buffer_line_at(v->buffer, v->cursor));
    return PARSE_OK;
}
static ParseStatus cmd_backspace(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_delete(e, true);
}
static ParseStatus cmd_delete(ParseEditor *e, const char *a) {
    (void)a;
    return parse_editor_delete(e, false);
}
static ParseStatus cmd_mark(ParseEditor *e, const char *a) {
    (void)a;
    ParseView *v = parse_editor_view(e);
    v->mark = v->cursor;
    v->selecting = true;
    return PARSE_OK;
}
static ParseStatus cmd_cancel(ParseEditor *e, const char *a) {
    (void)a;
    parse_editor_view(e)->selecting = false;
    parse_string_destroy(&e->pending_keys);
    return PARSE_OK;
}
static const ParseCommand builtins[] = {
    {"create-file", "Create and open a new file without overwriting", cmd_create},
    {"reopen-closed-file", "Reopen the last closed file at its saved position", cmd_reopen},
    {"find-file", "Open a UTF-8 file (the desktop also browses directories)", cmd_open},
    {"new-buffer", "Create an empty buffer", cmd_new},
    {"save-all", "Save changed named files, skipping unnamed buffers", cmd_save_all},
    {"save-buffer", "Save buffer (optional path)", cmd_save},
    {"revert-buffer", "Reload a clean buffer from disk", cmd_reload},
    {"kill-buffer", "Close a saved document in all its panes", cmd_kill},
    {"switch-buffer", "Cycle buffers or switch by number, filename or path", cmd_next},
    {"split-window-right", "Split selected pane left/right", cmd_right},
    {"split-window-below", "Split selected pane top/bottom", cmd_below},
    {"delete-window", "Close just the focused pane", cmd_close_window},
    {"other-window", "Focus next pane", cmd_other},
    {"delete-other-windows", "Keep selected pane", cmd_one},
    {"undo", "Undo last edit", cmd_undo},
    {"redo", "Redo last edit", cmd_redo},
    {"line-numbers", "Cycle or set off/absolute/relative", cmd_numbers},
    {"mode", "Show or set the current buffer mode, or use auto to follow its path", cmd_mode},
    {"theme", "Toggle dark/light or apply a named palette", cmd_theme},
    {"quit", "Exit when buffers are saved", cmd_quit},
    {"insert-text", "Insert an argument string", cmd_insert},
    {"backward-char", "Previous grapheme", cmd_left},
    {"forward-char", "Next grapheme", cmd_forward},
    {"previous-line", "Move up", cmd_up},
    {"next-line", "Move down", cmd_down},
    {"beginning-of-line", "Move to line start", cmd_home},
    {"end-of-line", "Move to line end", cmd_end},
    {"backward-delete-char", "Delete previous grapheme", cmd_backspace},
    {"delete-char", "Delete next grapheme", cmd_delete},
    {"set-mark", "Begin selection", cmd_mark},
    {"cancel", "Clear transient state", cmd_cancel}};
ParseStatus parse_editor_register(ParseEditor *e, const ParseCommand *c) {
    if (!c || !c->name || !c->doc || !c->fn)
        return PARSE_INVALID;
    for (size_t i = 0; i < e->commands.len; i++)
        if (!strcmp(((ParseCommand *)parse_vector_at(&e->commands, i))->name, c->name))
            return PARSE_CONFLICT;
    return parse_vector_push(&e->commands, c);
}
ParseStatus parse_editor_command(ParseEditor *e, const char *name, const char *arg) {
    if (!name)
        return PARSE_INVALID;
    for (size_t i = 0; i < e->commands.len; i++) {
        ParseCommand *c = parse_vector_at(&e->commands, i);
        if (!strcmp(c->name, name)) {
            if (strcmp(name, "next-line") && strcmp(name, "previous-line"))
                parse_editor_view(e)->goal_set = false;
            const char *previous = e->active_command;
            e->active_command = c->name;
            ParseStatus r = c->fn(e, arg);
            e->active_command = previous;
            return r;
        }
    }
    return PARSE_NOTFOUND;
}
ParseStatus parse_editor_bind(ParseEditor *e, const char *seq, const char *cmd) {
    return parse_editor_bind_mode(e, NULL, seq, cmd);
}
ParseStatus parse_editor_bind_mode(ParseEditor *e, const char *mode, const char *seq,
                                   const char *cmd) {
    if ((mode && (!parse_mode_valid(mode) || !strcmp(mode, "auto"))) || !seq || !*seq || !cmd ||
        !*cmd)
        return PARSE_INVALID;
    for (size_t i = 0; i < e->bindings.len; i++) {
        ParseBinding *b = parse_vector_at(&e->bindings, i);
        if (!strcmp(b->sequence.data, seq) &&
            !strcmp(b->mode.data ? b->mode.data : "", mode ? mode : "")) {
            ParseStatus r = parse_string_set(&b->command, cmd, strlen(cmd));
            if (!r)
                b->desktop_command = NULL;
            return r;
        }
    }
    ParseBinding b = {0};
    ParseStatus r = parse_string_append(&b.sequence, seq, strlen(seq));
    if (!r)
        r = parse_string_append(&b.command, cmd, strlen(cmd));
    if (!r && mode)
        r = parse_string_set(&b.mode, mode, strlen(mode));
    if (!r)
        r = parse_vector_push(&e->bindings, &b);
    if (r) {
        parse_string_destroy(&b.sequence);
        parse_string_destroy(&b.command);
        parse_string_destroy(&b.mode);
    }
    return r;
}
const char *parse_binding_command(const ParseEditor *e, const ParseBinding *b) {
    if (e->desktop && b->desktop_command)
        return b->desktop_command;
    if (e->desktop &&
        (!strncmp(b->sequence.data, "C-x ", 4) || !strncmp(b->sequence.data, "C-h ", 4)))
        return NULL;
    return b->command.data;
}
ParseStatus parse_editor_key(ParseEditor *e, const char *key, bool *handled, const char **cmd) {
    *handled = false;
    *cmd = NULL;
    if (e->pending_keys.len) {
        ParseStatus r = parse_string_append(&e->pending_keys, " ", 1);
        if (r)
            return r;
    }
    ParseStatus r = parse_string_append(&e->pending_keys, key, strlen(key));
    if (r)
        return r;
    const char *mode = parse_buffer_mode(buf(e));
    /* Resolve the active keymap first, including local prefixes of global commands. */
    for (int local = 1; local >= 0; local--) {
        bool prefix = false;
        for (size_t i = 0; i < e->bindings.len; i++) {
            ParseBinding *b = parse_vector_at(&e->bindings, i);
            if (local ? (!b->mode.len || strcmp(mode, b->mode.data)) : b->mode.len != 0)
                continue;
            const char *binding = parse_binding_command(e, b);
            if (!binding)
                continue;
            if (!strcmp(b->sequence.data, e->pending_keys.data)) {
                *handled = true;
                *cmd = binding;
                parse_string_destroy(&e->pending_keys);
                return PARSE_OK;
            }
            if (b->sequence.len > e->pending_keys.len &&
                b->sequence.data[e->pending_keys.len] == ' ' &&
                !strncmp(b->sequence.data, e->pending_keys.data, e->pending_keys.len))
                prefix = true;
        }
        if (prefix) {
            *handled = true;
            return PARSE_OK;
        }
    }
    *handled = strchr(e->pending_keys.data, ' ') != NULL;
    parse_string_destroy(&e->pending_keys);
    return PARSE_OK;
}
ParseStatus parse_editor_init(ParseEditor *e) {
    memset(e, 0, sizeof *e);
    parse_vector_init(&e->buffers, sizeof(ParseBuffer *));
    parse_vector_init(&e->hooks, sizeof(Hook));
    parse_vector_init(&e->commands, sizeof(ParseCommand));
    parse_vector_init(&e->bindings, sizeof(ParseBinding));
    e->view_count = e->node_count = 1;
    e->nodes[0] = (ParseLayout){-1, -1, 0, false};
    e->numbers = PARSE_NUMBERS_ABSOLUTE;
    e->font_size = 16;
    e->indent_width = 4;
    e->auto_indent = true;
    ParseStatus r = parse_editor_new(e, NULL);
    for (size_t i = 0; !r && i < sizeof builtins / sizeof *builtins; i++)
        r = parse_editor_register(e, &builtins[i]);
    if (!r)
        r = parse_editing_register(e);
    if (!r)
        r = parse_search_register(e);
    if (!r)
        r = parse_session_register(e);
#ifdef PARSE_HAVE_SYNTAX
    if (!r)
        r = parse_syntax_register(e);
#endif
    static const char *const keys[][3] = {{"C-x C-f", "find-file"},
                                          {"C-x `", "next-error"},
                                          {"M-g n", "next-error"},
                                          {"M-g p", "previous-error"},
                                          {"C-x C-s", "save-buffer"},
                                          {"C-x b", "switch-buffer"},
                                          {"C-x k", "kill-buffer"},
                                          {"C-x 2", "split-window-below"},
                                          {"C-x 3", "split-window-right"},
                                          {"C-x o", "other-window"},
                                          {"C-x 1", "delete-other-windows"},
                                          {"C-x C-c", "quit"},
                                          {"C-/", "undo", "toggle-comment"},
                                          {"M-;", "toggle-comment"},
                                          {"C-]", "goto-matching-bracket"},
                                          {"C-S-]", "select-bracket-pair"},
                                          {"M-Up", "move-line-up"},
                                          {"M-Down", "move-line-down"},
                                          {"C-z", "undo"},
                                          {"C-S-z", "redo"},
                                          {"C-s", "search", "save-buffer"},
                                          {"C-b", "backward-char"},
                                          {"C-f", "forward-char", "search"},
                                          {"C-p", "previous-line", "execute-command"},
                                          {"C-n", "next-line", "new-buffer"},
                                          {"C-a", "beginning-of-line", "select-all"},
                                          {"C-e", "end-of-line"},
                                          {"C-d", "delete-char", "duplicate-line"},
                                          {"C-Space", "set-mark"},
                                          {"C-g", "cancel", "goto-line"},
                                          {"M-x", "execute-command"},
                                          {"C-h f", "describe-function"},
                                          {"C-h v", "describe-variable"},
                                          {"M-:", "eval-expression"},
                                          {"C-x", NULL, "cut-region"},
                                          {"C-h", NULL, "replace"},
                                          {"C-x C-w", "save-as"},
                                          {"C-x s", "save-all"},
                                          {"C-F2", "save-all"},
                                          {"C-x C-b", "list-buffers"},
                                          {"C-x h", "select-all"},
                                          {"C-x d", "open-directory"},
                                          {"C-x 0", "delete-window"},
                                          {"C-h b", "describe-bindings"},
                                          {"C-h k", "describe-key"},
                                          {"M-g g", "goto-line"},
                                          {"M-g M-g", "goto-line"},
                                          {"M-f", "forward-word"},
                                          {"M-b", "backward-word"},
                                          {"M-d", "delete-word"},
                                          {"M-Backspace", "backward-delete-word"},
                                          {"M-<", "beginning-of-buffer"},
                                          {"M->", "end-of-buffer"},
                                          {"M-w", "copy-region"},
                                          {"C-w", "cut-region", "kill-buffer"},
                                          {"C-y", "paste", "redo"},
                                          {"C-k", "kill-line"},
                                          {"C-r", "find-previous"},
                                          {"C-l", "select-line"},
                                          {"M-%", "replace"},
                                          {"C-=", "zoom-in"},
                                          {"C--", "zoom-out"},
                                          {"C-0", "zoom-reset"},
                                          {"C-o", "find-file"},
                                          {"C-S-n", "new-buffer"},
                                          {"C-S-s", "save-as"},
                                          {"C-q", "quit"},
                                          {"C-c", "copy-region"},
                                          {"C-v", "paste"},
                                          {"C-S-x", "cut-region"},
                                          {"C-S-c", "copy-region"},
                                          {"C-S-v", "paste"},
                                          {"C-Insert", "copy-region"},
                                          {"S-Insert", "paste"},
                                          {"S-Delete", "cut-region"},
                                          {"C-S-a", "select-all"},
                                          {"C-S-p", "execute-command"},
                                          {"C-S-t", "reopen-closed-file"},
                                          {"C-S-h", "replace-all"},
                                          {"M-c", "toggle-case-fold"},
                                          {"M-r", "toggle-regex"},
                                          {"C-S-f", "search"},
                                          {"C-S-d", "duplicate-line"},
                                          {"C-S-k", "delete-line"},
                                          {"C-S-u", "upcase-region"},
                                          {"C-S-l", "downcase-region"},
                                          {"C-Tab", "switch-buffer"},
                                          {"C-S-Tab", "previous-buffer"},
                                          {"C-F4", "kill-buffer"},
                                          {"C-,", "customize"},
                                          {"C-Left", "backward-word"},
                                          {"C-Right", "forward-word"},
                                          {"C-Home", "beginning-of-buffer"},
                                          {"C-End", "end-of-buffer"},
                                          {"C-Backspace", "backward-delete-word"},
                                          {"C-Delete", "delete-word"},
                                          {"PageUp", "page-up"},
                                          {"PageDown", "page-down"},
                                          {"F1", "describe-bindings"},
                                          {"F2", "list-buffers"},
                                          {"F3", "find-next"},
                                          {"S-F3", "find-previous"},
                                          {"F6", "other-window"},
#ifdef PARSE_HAVE_SYNTAX
                                          {"F7", "next-definition"},
                                          {"S-F7", "previous-definition"},
                                          {"C-S-m", "select-definition"},
                                          {"F4", "next-syntax-error"},
                                          {"S-F4", "previous-syntax-error"},
#endif
                                          {"F11", "toggle-fullscreen"},
                                          {"F12", "toggle-keymap"},
                                          {"S-Tab", "outdent"},
                                          {"Left", "backward-char"},
                                          {"Right", "forward-char"},
                                          {"Up", "previous-line"},
                                          {"Down", "next-line"},
                                          {"Home", "beginning-of-line"},
                                          {"End", "end-of-line"},
                                          {"Backspace", "backward-delete-char"},
                                          {"Delete", "delete-char"},
                                          {"Return", "newline"},
                                          {"S-Return", "newline-plain"},
                                          {"C-Return", "open-line-below"},
                                          {"C-S-Return", "open-line-above"},
                                          {"C-S-j", "join-lines"},
                                          {"M-t", "transpose-chars"},
                                          {"Tab", "indent"}};
    for (size_t i = 0; !r && i < sizeof keys / sizeof *keys; i++) {
        r = parse_editor_bind(e, keys[i][0], keys[i][1] ? keys[i][1] : keys[i][2]);
        if (!r) {
            ParseBinding *b = parse_vector_at(&e->bindings, e->bindings.len - 1);
            b->desktop_command = keys[i][2];
            if (!keys[i][1])
                parse_string_destroy(&b->command);
        }
    }
    if (r)
        parse_editor_destroy(e);
    return r;
}
void parse_editor_destroy(ParseEditor *e) {
#ifdef PARSE_HAVE_SYNTAX
    parse_syntax_cache_destroy(e);
#endif
    for (size_t i = 0; i < e->buffers.len; i++)
        parse_buffer_destroy(*(ParseBuffer **)parse_vector_at(&e->buffers, i));
    for (size_t i = 0; i < e->bindings.len; i++) {
        ParseBinding *b = parse_vector_at(&e->bindings, i);
        parse_string_destroy(&b->sequence);
        parse_string_destroy(&b->command);
        parse_string_destroy(&b->mode);
    }
    parse_vector_destroy(&e->buffers);
    parse_vector_destroy(&e->hooks);
    parse_vector_destroy(&e->commands);
    parse_vector_destroy(&e->bindings);
    parse_string_destroy(&e->query);
    parse_string_destroy(&e->last_closed);
    for (size_t i = 0; i < PARSE_QUERY_HISTORY - 1; i++)
        parse_string_destroy(&e->search.previous[i]);
    parse_string_destroy(&e->message);
    parse_string_destroy(&e->pending_keys);
    parse_string_destroy(&e->portable_settings);
    parse_string_destroy(&e->after_save);
}
