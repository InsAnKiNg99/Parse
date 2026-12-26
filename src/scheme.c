#include "parse/scheme.h"
#include "s7.h"
#ifdef PARSE_HAVE_SYNTAX
#include "parse/syntax.h"
#endif
#include <stdlib.h>
#include <string.h>
typedef struct {
    ParseString name, doc;
    s7_pointer proc;
    s7_int root;
} ScriptCommand;
typedef struct {
    s7_scheme *sc;
    ParseVector commands;
    s7_pointer invoke;
    s7_int invoke_root;
#ifdef PARSE_HAVE_SYNTAX
    ParseSyntax *syntax;
#endif
} Scheme;
static _Thread_local ParseEditor *active;
static s7_pointer status(s7_scheme *sc, ParseStatus r) {
    if (!r)
        return s7_t(sc);
    return s7_error(sc, s7_make_symbol(sc, "parse-error"),
                    s7_list(sc, 1, s7_make_string(sc, parse_status_string(r))));
}
static const char *name(s7_pointer p) {
    if (s7_is_string(p)) {
        const char *s = s7_string(p);
        return strlen(s) == (size_t)s7_string_length(p) ? s : NULL;
    }
    if (s7_is_symbol(p))
        return s7_symbol_name(p);
    return NULL;
}
static s7_pointer get_text(s7_scheme *sc, s7_pointer args) {
    (void)args;
    ParseString s = {0};
    ParseBuffer *b = parse_editor_view(active)->buffer;
    ParseStatus r = parse_buffer_copy(b, 0, parse_buffer_size(b), &s);
    if (r)
        return status(sc, r);
    s7_pointer p = s7_make_string_with_length(sc, s.data, (s7_int)s.len);
    parse_string_destroy(&s);
    return p;
}
static s7_pointer buffer_path(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return s7_make_string(sc, parse_buffer_path(parse_editor_view(active)->buffer));
}
static s7_pointer point_byte(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return s7_make_integer(sc, (s7_int)parse_editor_view(active)->cursor);
}
static s7_pointer selected_text(s7_scheme *sc, s7_pointer args) {
    (void)args;
    ParseView *v = parse_editor_view(active);
    if (!v->selecting || v->mark == v->cursor)
        return s7_f(sc);
    size_t a = v->cursor < v->mark ? v->cursor : v->mark;
    size_t z = v->cursor > v->mark ? v->cursor : v->mark;
    ParseString text = {0};
    ParseStatus r = parse_buffer_copy(v->buffer, a, z - a, &text);
    if (r)
        return status(sc, r);
    s7_pointer value = s7_make_string_with_length(sc, text.data, (s7_int)text.len);
    parse_string_destroy(&text);
    return value;
}
static bool valid_point(s7_pointer arg, ParseBuffer *b, size_t *out) {
    if (!s7_is_integer(arg))
        return false;
    s7_int n = s7_integer(arg);
    if (n < 0 || (uint64_t)n > parse_buffer_size(b))
        return false;
    *out = (size_t)n;
    return parse_buffer_snap(b, *out, false) == *out;
}
static s7_pointer select_bytes(s7_scheme *sc, s7_pointer args) {
    ParseView *v = parse_editor_view(active);
    size_t a, z;
    if (!valid_point(s7_car(args), v->buffer, &a) || !valid_point(s7_cadr(args), v->buffer, &z))
        return status(sc, PARSE_INVALID);
    v->mark = a;
    v->cursor = z;
    v->selecting = a != z;
    return s7_t(sc);
}
static s7_pointer bounds(s7_scheme *sc, size_t a, size_t z) {
    return s7_list(sc, 2, s7_make_integer(sc, (s7_int)a), s7_make_integer(sc, (s7_int)z));
}
static s7_pointer selection_range(s7_scheme *sc, s7_pointer args) {
    (void)args;
    ParseView *v = parse_editor_view(active);
    if (!v->selecting || v->mark == v->cursor)
        return s7_f(sc);
    return v->mark < v->cursor ? bounds(sc, v->mark, v->cursor) : bounds(sc, v->cursor, v->mark);
}
static s7_pointer line_bounds(s7_scheme *sc, s7_pointer args) {
    (void)args;
    ParseView *v = parse_editor_view(active);
    size_t line = parse_buffer_line_at(v->buffer, v->cursor);
    return bounds(sc, parse_buffer_line_start(v->buffer, line),
                  parse_buffer_line_end(v->buffer, line));
}
static s7_pointer buffer_slice(s7_scheme *sc, s7_pointer args) {
    ParseBuffer *b = parse_editor_view(active)->buffer;
    size_t a, z;
    if (!valid_point(s7_car(args), b, &a) || !valid_point(s7_cadr(args), b, &z) || z < a)
        return status(sc, PARSE_INVALID);
    ParseString slice = {0};
    ParseStatus r = parse_buffer_copy(b, a, z - a, &slice);
    if (r)
        return status(sc, r);
    s7_pointer result = s7_make_string_with_length(sc, slice.data, (s7_int)slice.len);
    parse_string_destroy(&slice);
    return result;
}
static s7_pointer syntax_range(s7_scheme *sc, bool parent) {
#ifdef PARSE_HAVE_SYNTAX
    ParseView *v = parse_editor_view(active);
    size_t lo = v->cursor, hi = lo;
    if (parent && v->selecting) {
        if (v->mark < lo)
            lo = v->mark;
        else
            hi = v->mark;
    }
    if (!parse_syntax_supported(parse_buffer_mode(v->buffer)) || lo == parse_buffer_size(v->buffer))
        return s7_f(sc);
    Scheme *scheme = active->scheme;
    if (!scheme->syntax)
        scheme->syntax = parse_syntax_create();
    ParseSyntax *syntax = scheme->syntax;
    if (!syntax)
        return status(sc, PARSE_NOMEM);
    ParseString type = {0};
    size_t a = 0, z = 0;
    ParseStatus r = parse_syntax_update(syntax, v->buffer);
    if (!r && parent && lo == hi)
        r = parse_syntax_node(syntax, lo, &lo, &hi, &type);
    if (!r)
        r = parse_syntax_enclosing(syntax, lo, hi, &a, &z, &type);
    if (r) {
        parse_string_destroy(&type);
        return r == PARSE_NOTFOUND ? s7_f(sc) : status(sc, r);
    }
    s7_pointer result = s7_list(sc, 3, s7_make_string(sc, type.data),
                                s7_make_integer(sc, (s7_int)a), s7_make_integer(sc, (s7_int)z));
    parse_string_destroy(&type);
    return result;
#else
    (void)parent;
    return s7_f(sc);
#endif
}
static s7_pointer syntax_node(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return syntax_range(sc, false);
}
static s7_pointer syntax_parent(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return syntax_range(sc, true);
}
static s7_pointer insert(s7_scheme *sc, s7_pointer args) {
    s7_pointer p = s7_car(args);
    if (!s7_is_string(p))
        return status(sc, PARSE_INVALID);
    return status(sc, parse_editor_insert(active, s7_string(p), (size_t)s7_string_length(p)));
}
static s7_pointer option(s7_scheme *sc, s7_pointer args) {
    const char *k = name(s7_car(args));
    s7_pointer v = s7_cadr(args);
    const char *s = name(v);
    char str[32];
    if (s7_is_integer(v)) {
        snprintf(str, sizeof str, "%lld", (long long)s7_integer(v));
        s = str;
    }
    return status(sc, k && s ? parse_editor_option(active, k, s) : PARSE_INVALID);
}
static s7_pointer get_option(s7_scheme *sc, s7_pointer args) {
    const char *k = name(s7_car(args));
    if (!k)
        return status(sc, PARSE_INVALID);
    if (!strcmp(k, "font-size"))
        return s7_make_integer(sc, active->font_size);
    ParseString value = {0};
    ParseStatus r = parse_editor_get_option(active, k, &value);
    if (r)
        return status(sc, r);
    s7_pointer result = s7_make_string(sc, value.data);
    parse_string_destroy(&value);
    return result;
}
static s7_pointer add_hook(s7_scheme *sc, s7_pointer args) {
    return status(sc, parse_editor_hook(active, name(s7_car(args)), name(s7_cadr(args)), true));
}
static s7_pointer remove_hook(s7_scheme *sc, s7_pointer args) {
    return status(sc, parse_editor_hook(active, name(s7_car(args)), name(s7_cadr(args)), false));
}
static s7_pointer line_number(s7_scheme *sc, s7_pointer args) {
    (void)args;
    ParseView *v = parse_editor_view(active);
    return s7_make_integer(sc, (s7_int)parse_buffer_line_at(v->buffer, v->cursor) + 1);
}
static s7_pointer buffer_size(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return s7_make_integer(sc, (s7_int)parse_buffer_size(parse_editor_view(active)->buffer));
}
static s7_pointer modified(s7_scheme *sc, s7_pointer args) {
    (void)args;
    return parse_buffer_dirty(parse_editor_view(active)->buffer) ? s7_t(sc) : s7_f(sc);
}
static s7_pointer replace_bytes(s7_scheme *sc, s7_pointer args) {
    ParseBuffer *b = parse_editor_view(active)->buffer;
    size_t a, z;
    s7_pointer text = s7_caddr(args);
    if (!s7_is_string(text) || !valid_point(s7_car(args), b, &a) ||
        !valid_point(s7_cadr(args), b, &z) || z < a)
        return status(sc, PARSE_INVALID);
    size_t n = (size_t)s7_string_length(text);
    if (n > PARSE_HISTORY_LIMIT || z - a > PARSE_HISTORY_LIMIT - n)
        return status(sc, PARSE_UNSUPPORTED);
    return status(sc, parse_editor_replace(active, a, z - a, s7_string(text), n));
}
static s7_pointer after_save(s7_scheme *sc, s7_pointer args) {
    s7_pointer target = s7_car(args);
    const char *command = name(target);
    if (!command && target != s7_f(sc))
        return status(sc, PARSE_INVALID);
    return status(sc, parse_editor_after_save(active, command));
}
static s7_pointer bind(s7_scheme *sc, s7_pointer args) {
    const char *k = name(s7_car(args)), *c = name(s7_cadr(args));
    return status(sc, k && c ? parse_editor_bind(active, k, c) : PARSE_INVALID);
}
static s7_pointer bind_mode(s7_scheme *sc, s7_pointer args) {
    const char *mode = name(s7_car(args)), *sequence = name(s7_cadr(args));
    const char *command = name(s7_caddr(args));
    return status(sc,
                  mode ? parse_editor_bind_mode(active, mode, sequence, command) : PARSE_INVALID);
}
static s7_pointer execute(s7_scheme *sc, s7_pointer args) {
    const char *k = name(s7_car(args)),
               *a = s7_is_null(sc, s7_cdr(args)) ? NULL : name(s7_cadr(args));
    if (!k || (!s7_is_null(sc, s7_cdr(args)) && !a))
        return status(sc, PARSE_INVALID);
    return status(sc, parse_editor_command(active, k, a));
}
static ParseStatus script_call(ParseEditor *e, const char *arg) {
    Scheme *s = e->scheme;
    if (!s)
        return PARSE_INVALID;
    for (size_t i = 0; i < s->commands.len; i++) {
        ScriptCommand *c = parse_vector_at(&s->commands, i);
        if (strcmp(c->name.data, e->active_command))
            continue;
        ParseEditor *previous = active;
        active = e;
        s7_scheme *sc = s->sc;
        s7_pointer old = s7_current_error_port(sc), port = s7_open_output_string(sc);
        s7_int root = s7_gc_protect(sc, old);
        s7_set_current_error_port(sc, port);
        s7_pointer result =
            s7_call(sc, s->invoke, s7_list(sc, 2, c->proc, s7_make_string(sc, arg ? arg : "")));
        const char *error = s7_get_output_string(sc, port);
        bool failed = result != s7_t(sc) || (error && *error);
        if (failed)
            parse_editor_message(e, s7_is_string(result) ? s7_string(result)
                                    : error && *error    ? error
                                                         : "Scheme command failed");
        s7_set_current_error_port(sc, old);
        s7_close_output_port(sc, port);
        s7_gc_unprotect_at(sc, root);
        active = previous;
        return failed ? PARSE_INVALID : PARSE_OK;
    }
    return PARSE_NOTFOUND;
}
static s7_pointer register_command(s7_scheme *sc, s7_pointer args) {
    const char *n = name(s7_car(args)), *d = name(s7_cadr(args));
    s7_pointer proc = s7_caddr(args);
    if (!n || !d || !s7_is_procedure(proc))
        return status(sc, PARSE_INVALID);
    Scheme *s = active->scheme;
    ScriptCommand c = {.proc = proc};
    ParseStatus r = parse_string_append(&c.name, n, strlen(n));
    if (!r)
        r = parse_string_append(&c.doc, d, strlen(d));
    if (!r)
        r = parse_vector_push(&s->commands, &c);
    if (!r) {
        ParseCommand entry = {c.name.data, c.doc.data, script_call};
        r = parse_editor_register(active, &entry);
        if (r)
            s->commands.len--;
        else {
            ScriptCommand *stored = parse_vector_at(&s->commands, s->commands.len - 1);
            stored->root = s7_gc_protect(sc, proc);
        }
    }
    if (r) {
        parse_string_destroy(&c.name);
        parse_string_destroy(&c.doc);
    }
    return status(sc, r);
}
ParseStatus parse_scheme_init(ParseEditor *e) {
    if (e->scheme)
        return PARSE_OK;
    Scheme *s = parse_alloc(sizeof *s);
    if (!s)
        return PARSE_NOMEM;
    *s = (Scheme){0};
    s->sc = s7_init();
    if (!s->sc) {
        parse_free(s);
        return PARSE_NOMEM;
    }
    parse_vector_init(&s->commands, sizeof(ScriptCommand));
    e->scheme = s;
    s7_scheme *sc = s->sc;
    /* An error raised in a hook called from execute-command must unwind
       here, before it can bypass C command and hook state restoration. */
    s->invoke = s7_eval_c_string(sc, "(lambda (proc arg) (catch #t "
                                     "  (lambda () (proc arg) #t) "
                                     "  (lambda args (format #f \"~S\" args))))");
    s->invoke_root = s7_gc_protect(sc, s->invoke);
    s7_define_function(sc, "buffer-text", get_text, 0, 0, false, "Return current buffer contents");
    s7_define_function(sc, "insert-text!", insert, 1, 0, false, "Insert a UTF-8 string");
    s7_define_function(sc, "buffer-path", buffer_path, 0, 0, false, "Read the current file path");
    s7_define_function(sc, "point-byte", point_byte, 0, 0, false,
                       "Get the UTF-8 byte offset of point");
    s7_define_function(sc, "selection-text", selected_text, 0, 0, false, "Selected text or #f");
    s7_define_function(sc, "select-bytes!", select_bytes, 2, 0, false,
                       "Set mark and point at grapheme boundaries");
    s7_define_function(sc, "buffer-slice", buffer_slice, 2, 0, false, "Read a UTF-8 range");
    s7_define_function(sc, "line-bounds", line_bounds, 0, 0, false, "Active line without newline");
    s7_define_function(sc, "selection-range", selection_range, 0, 0, false,
                       "Ordered selection bounds");
    s7_define_function(sc, "syntax-parent", syntax_parent, 0, 0, false,
                       "Enclosing node for point or selection");
    s7_define_function(sc, "syntax-node", syntax_node, 0, 0, false,
                       "Get (type start end) at point or #f");
    s7_define_function(sc, "get-option", get_option, 1, 0, false, "Read a built-in option");
    s7_define_function(sc, "add-hook!", add_hook, 2, 0, false, "Register an ordered file hook");
    s7_define_function(sc, "remove-hook!", remove_hook, 2, 0, false,
                       "Remove a registered file hook");
    s7_define_function(sc, "line-number", line_number, 0, 0, false, "One-based current line");
    s7_define_function(sc, "buffer-size", buffer_size, 0, 0, false,
                       "Document length in UTF-8 bytes");
    s7_define_function(sc, "buffer-modified?", modified, 0, 0, false,
                       "Whether the active buffer has unsaved edits");
    s7_define_function(sc, "replace-bytes!", replace_bytes, 3, 0, false,
                       "Replace a grapheme-aligned byte range");
    s7_define_function(sc, "after-save!", after_save, 1, 0, false,
                       "Set the command invoked with the saved path, or #f to clear");
    s7_define_function(sc, "set-option!", option, 2, 0, false, "Set a built-in option");
    s7_define_function(sc, "define-key!", bind, 2, 0, false, "Bind a key sequence to a command");
    s7_define_function(sc, "define-mode-key!", bind_mode, 3, 0, false,
                       "Bind a mode-specific key sequence");
    s7_define_function(sc, "execute-command", execute, 1, 1, false, "Execute a registered command");
    s7_define_function(sc, "register-command!", register_command, 3, 0, false,
                       "Register a name, doc string and one-argument Scheme procedure");
    return PARSE_OK;
}
ParseStatus parse_scheme_eval(ParseEditor *e, const char *expr, ParseString *out) {
    if (!expr || !out)
        return PARSE_INVALID;
    ParseStatus r = parse_scheme_init(e);
    if (r)
        return r;
    Scheme *s = e->scheme;
    s7_scheme *sc = s->sc;
    ParseString input = {0};
    r = parse_string_append(&input, "(begin ", 7);
    if (!r)
        r = parse_string_append(&input, expr, strlen(expr));
    if (!r)
        r = parse_string_append(&input, "\n)", 2);
    if (r) {
        parse_string_destroy(&input);
        return r;
    }
    ParseEditor *previous = active;
    active = e;
    s7_pointer old = s7_current_error_port(sc), port = s7_open_output_string(sc);
    s7_int root = s7_gc_protect(sc, old);
    s7_set_current_error_port(sc, port);
    s7_pointer val = s7_eval_c_string(sc, input.data);
    const char *error = s7_get_output_string(sc, port);
    if (error && *error) {
        r = parse_string_set(out, error, strlen(error));
        if (!r)
            r = PARSE_INVALID;
    } else {
        char *str = s7_object_to_c_string(sc, val);
        r = str ? parse_string_set(out, str, strlen(str)) : PARSE_NOMEM;
        free(str);
    }
    s7_set_current_error_port(sc, old);
    s7_close_output_port(sc, port);
    s7_gc_unprotect_at(sc, root);
    active = previous;
    parse_string_destroy(&input);
    return r;
}
void parse_scheme_destroy(ParseEditor *e) {
    Scheme *s = e->scheme;
    if (!s)
        return;
    for (size_t i = 0; i < s->commands.len; i++) {
        ScriptCommand *c = parse_vector_at(&s->commands, i);
        s7_gc_unprotect_at(s->sc, c->root);
        parse_string_destroy(&c->name);
        parse_string_destroy(&c->doc);
    }
    parse_vector_destroy(&s->commands);
#ifdef PARSE_HAVE_SYNTAX
    parse_syntax_destroy(s->syntax);
#endif
    s7_gc_unprotect_at(s->sc, s->invoke_root);
    s7_free(s->sc);
    parse_free(s);
    e->scheme = NULL;
}
