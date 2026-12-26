#include "parse/native.h"
#include "parse/extension.h"
#include <SDL3/SDL.h>
#include <string.h>
typedef struct TCCState TCCState;
typedef struct {
    ParseString name, doc;
    ParseExtensionCommand entry;
} NativeCommand;
typedef struct {
    ParseNative *owner;
    SDL_SharedObject *library;
    TCCState *state;
    ParseVector commands;
    ParseExtensionApi api;
    TCCState *(*create)(void);
    void (*destroy)(TCCState *);
    int (*set_output)(TCCState *, int);
    int (*compile)(TCCState *, const char *);
    int (*relocate)(TCCState *, void *);
    void *(*symbol)(TCCState *, const char *);
    void (*set_root)(TCCState *, const char *);
    int (*include_path)(TCCState *, const char *);
    void (*set_error)(TCCState *, void *, void (*)(void *, const char *));
} Module;
static ParseStatus invoke(ParseEditor *e, const char *arg) {
    ParseNative *n = e->native_runtime;
    if (!n)
        return PARSE_INVALID;
    for (size_t i = 0; i < n->modules.len; i++) {
        Module *m = *(Module **)parse_vector_at(&n->modules, i);
        for (size_t j = 0; j < m->commands.len; j++) {
            NativeCommand *c = parse_vector_at(&m->commands, j);
            if (!strcmp(c->name.data, e->active_command))
                return c->entry(&m->api, arg ? arg : "") == 0 ? PARSE_OK : PARSE_INVALID;
        }
    }
    return PARSE_NOTFOUND;
}
static int register_command(void *ctx, const char *name, const char *doc,
                            ParseExtensionCommand fn) {
    if (!name || !*name || !doc || !fn)
        return PARSE_INVALID;
    Module *m = ctx;
    NativeCommand c = {.entry = fn};
    ParseStatus r = parse_string_append(&c.name, name, strlen(name));
    if (!r)
        r = parse_string_append(&c.doc, doc, strlen(doc));
    if (!r)
        r = parse_vector_push(&m->commands, &c);
    if (!r) {
        ParseCommand p = {c.name.data, c.doc.data, invoke};
        r = parse_editor_register(m->owner->editor, &p);
        if (r)
            m->commands.len--;
    }
    if (r) {
        parse_string_destroy(&c.name);
        parse_string_destroy(&c.doc);
    }
    return (int)r;
}
static int insert(void *ctx, const char *s, size_t n) {
    Module *m = ctx;
    return (int)parse_editor_insert(m->owner->editor, s, n);
}
static int option(void *ctx, const char *k, const char *v) {
    Module *m = ctx;
    return (int)parse_editor_option(m->owner->editor, k, v);
}
static void message(void *ctx, const char *text) {
    Module *m = ctx;
    parse_editor_message(m->owner->editor, text);
}
static ParseView *view(void *ctx) {
    Module *m = ctx;
    return parse_editor_view(m->owner->editor);
}
static size_t buffer_size(void *ctx) { return parse_buffer_size(view(ctx)->buffer); }
static size_t point_byte(void *ctx) { return view(ctx)->cursor; }
static bool endpoints(ParseBuffer *b, size_t a, size_t z) {
    return a <= parse_buffer_size(b) && z <= parse_buffer_size(b) &&
           parse_buffer_snap(b, a, false) == a && parse_buffer_snap(b, z, false) == z;
}
static int read_bytes(void *ctx, size_t a, size_t z, char *out, size_t cap) {
    ParseBuffer *b = view(ctx)->buffer;
    if (!out || a > z || z - a > cap || !endpoints(b, a, z))
        return PARSE_INVALID;
    for (size_t i = a; i < z; i++)
        out[i - a] = parse_buffer_byte(b, i);
    return 0;
}
static int select_bytes(void *ctx, size_t mark, size_t point) {
    ParseView *v = view(ctx);
    if (!endpoints(v->buffer, mark, point))
        return PARSE_INVALID;
    v->mark = mark;
    v->cursor = point;
    v->selecting = mark != point;
    return 0;
}
static int replace_bytes(void *ctx, size_t a, size_t z, const char *s, size_t len) {
    Module *m = ctx;
    if (!s || a > z || !endpoints(view(ctx)->buffer, a, z))
        return PARSE_INVALID;
    if (len > PARSE_HISTORY_LIMIT || z - a > PARSE_HISTORY_LIMIT - len)
        return PARSE_UNSUPPORTED;
    return (int)parse_editor_replace(m->owner->editor, a, z - a, s, len);
}
static void diagnostic(void *ctx, const char *message) {
    ParseString *err = ctx;
    (void)parse_string_append(err, message, strlen(message));
    (void)parse_string_append(err, "\n", 1);
}
static void free_module(Module *m) {
    if (!m)
        return;
    for (size_t i = 0; i < m->commands.len; i++) {
        NativeCommand *c = parse_vector_at(&m->commands, i);
        parse_string_destroy(&c->name);
        parse_string_destroy(&c->doc);
    }
    parse_vector_destroy(&m->commands);
    if (m->state && m->destroy)
        m->destroy(m->state);
    if (m->library)
        SDL_UnloadObject(m->library);
    parse_free(m);
}
void parse_native_init(ParseNative *n, ParseEditor *e) {
    *n = (ParseNative){.editor = e};
    parse_vector_init(&n->modules, sizeof(Module *));
    e->native_runtime = n;
}
/* libtcc 0.9.27 memory-output ABI. The explicit library path is trusted. */
#define LOAD(field, name)                                                                          \
    do {                                                                                           \
        SDL_FunctionPointer f = SDL_LoadFunction(m->library, name);                                \
        if (!f) {                                                                                  \
            r = PARSE_UNSUPPORTED;                                                                 \
            goto done;                                                                             \
        }                                                                                          \
        _Static_assert(sizeof(f) == sizeof(m->field), "function pointer ABI");                     \
        memcpy(&m->field, &f, sizeof f);                                                           \
    } while (0)
ParseStatus parse_native_compile(ParseNative *n, const char *library, const char *tcc_root,
                                 const char *sdk, const char *code, ParseString *error) {
    if (!n || !n->editor || !library || !*library || !code || !error)
        return PARSE_INVALID;
    Module *m = parse_alloc(sizeof *m);
    if (!m)
        return PARSE_NOMEM;
    memset(m, 0, sizeof *m);
    m->owner = n;
    parse_vector_init(&m->commands, sizeof(NativeCommand));
    m->api = (ParseExtensionApi){PARSE_EXTENSION_ABI,
                                 sizeof(ParseExtensionApi),
                                 m,
                                 register_command,
                                 insert,
                                 option,
                                 message,
                                 buffer_size,
                                 point_byte,
                                 read_bytes,
                                 select_bytes,
                                 replace_bytes};
    ParseStatus r = PARSE_OK;
    size_t old_commands = n->editor->commands.len;
    bool appended = false;
    m->library = SDL_LoadObject(library);
    if (!m->library) {
        diagnostic(error, SDL_GetError());
        r = PARSE_IO;
        goto done;
    }
    LOAD(create, "tcc_new");
    LOAD(destroy, "tcc_delete");
    LOAD(set_output, "tcc_set_output_type");
    LOAD(compile, "tcc_compile_string");
    LOAD(relocate, "tcc_relocate");
    LOAD(symbol, "tcc_get_symbol");
    LOAD(set_root, "tcc_set_lib_path");
    LOAD(include_path, "tcc_add_include_path");
    LOAD(set_error, "tcc_set_error_func");
    m->state = m->create();
    if (!m->state) {
        r = PARSE_NOMEM;
        goto done;
    }
    m->set_error(m->state, error, diagnostic);
    if (tcc_root && *tcc_root)
        m->set_root(m->state, tcc_root);
    if (m->set_output(m->state, 1) < 0 || (sdk && *sdk && m->include_path(m->state, sdk) < 0) ||
        m->compile(m->state, code) < 0 || m->relocate(m->state, (void *)(uintptr_t)1) < 0) {
        r = PARSE_INVALID;
        goto done;
    }
    void *sym = m->symbol(m->state, "parse_extension_init");
    if (!sym) {
        diagnostic(error, "Missing parse_extension_init");
        r = PARSE_INVALID;
        goto done;
    }
    ParseExtensionInit init;
    _Static_assert(sizeof init == sizeof sym, "supported platform pointer ABI");
    memcpy(&init, &sym, sizeof init);
    r = parse_vector_push(&n->modules, &m);
    if (r)
        goto done;
    appended = true;
    if (init(&m->api) != 0) {
        r = PARSE_INVALID;
        goto done;
    }
    /* Do not retain the caller-owned diagnostic string after this operation. */
    m->set_error(m->state, NULL, NULL);
    return PARSE_OK;
done:
    n->editor->commands.len = old_commands;
    if (appended)
        n->modules.len--;
    free_module(m);
    return r;
}
void parse_native_destroy(ParseNative *n) {
    if (!n)
        return;
    for (size_t i = 0; i < n->modules.len; i++)
        free_module(*(Module **)parse_vector_at(&n->modules, i));
    parse_vector_destroy(&n->modules);
    if (n->editor)
        n->editor->native_runtime = NULL;
}
