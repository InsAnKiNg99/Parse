#include "parse/syntax.h"
#include <string.h>

/* Small split panes share three recent trees. Keep only one larger document
   so moving between large files cannot multiply their syntax snapshots. */
enum { SMALL_TREES = 3, SMALL_FILE = 128 * 1024 };
typedef struct {
    uint64_t owner, age;
    ParseSyntax *syntax;
} Entry;
struct ParseSyntaxCache {
    Entry entries[SMALL_TREES + 1];
    uint64_t clock;
};

void parse_syntax_forget(ParseEditor *e, const ParseBuffer *buffer) {
    if (!e->syntax_cache)
        return;
    for (size_t i = 0; i <= SMALL_TREES; i++) {
        Entry *entry = &e->syntax_cache->entries[i];
        if (entry->owner == parse_buffer_id(buffer)) {
            parse_syntax_destroy(entry->syntax);
            *entry = (Entry){0};
        }
    }
}
void parse_syntax_cache_destroy(ParseEditor *e) {
    if (!e->syntax_cache)
        return;
    for (size_t i = 0; i <= SMALL_TREES; i++)
        parse_syntax_destroy(e->syntax_cache->entries[i].syntax);
    parse_free(e->syntax_cache);
    e->syntax_cache = NULL;
}

ParseStatus parse_editor_syntax(ParseEditor *e, const ParseBuffer *b, ParseSyntax **out) {
    if (!e || !b || !out)
        return PARSE_INVALID;
    *out = NULL;
    if (!parse_syntax_supported(parse_buffer_mode(b)))
        return PARSE_UNSUPPORTED;
    if (!e->syntax_cache) {
        e->syntax_cache = parse_alloc(sizeof *e->syntax_cache);
        if (!e->syntax_cache)
            return PARSE_NOMEM;
        *e->syntax_cache = (struct ParseSyntaxCache){0};
    }
    struct ParseSyntaxCache *cache = e->syntax_cache;
    uint64_t id = parse_buffer_id(b);
    Entry *slot = &cache->entries[SMALL_TREES];
    if (parse_buffer_size(b) <= SMALL_FILE) {
        slot = &cache->entries[0];
        for (size_t i = 0; i < SMALL_TREES; ++i) {
            Entry *entry = &cache->entries[i];
            if (entry->owner == id) {
                slot = entry;
                break;
            }
            if (entry->age < slot->age)
                slot = entry;
        }
    }
    if (!slot->syntax)
        slot->syntax = parse_syntax_create();
    if (!slot->syntax)
        return PARSE_NOMEM;
    ParseStatus r = parse_syntax_update(slot->syntax, b);
    if (!r) {
        slot->owner = id;
        slot->age = ++cache->clock;
        *out = slot->syntax;
    }
    return r;
}
static ParseStatus navigate(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    const char *name = e->active_command;
    ParseSyntax *syntax;
    ParseStatus r = parse_editor_syntax(e, v->buffer, &syntax);
    if (r)
        return r;
    bool select = !strcmp(name, "select-definition");
    bool problem = strstr(name, "syntax-error") != NULL;
    ParseTarget target = select    ? PARSE_ENCLOSING_DEFINITION
                         : problem ? PARSE_SYNTAX_PROBLEM
                                   : PARSE_DEFINITION;
    ParseSyntaxLocation loc;
    r = parse_syntax_locate(syntax, target, v->cursor, !strncmp(name, "previous-", 9), &loc);
    if (r)
        return r;
    size_t at = parse_buffer_snap(v->buffer, loc.start, false);
    v->mark = at;
    v->cursor = select ? parse_buffer_snap(v->buffer, loc.end, true) : at;
    v->selecting = v->cursor != v->mark;
    char message[160];
    snprintf(message, sizeof message, "%s%s at %zu:%zu", loc.missing ? "Missing " : "", loc.type,
             parse_buffer_line_at(v->buffer, at) + 1, parse_buffer_column(v->buffer, at) + 1);
    parse_editor_message(e, message);
    return PARSE_OK;
}
static ParseStatus inspect(ParseEditor *e, const char *arg) {
    (void)arg;
    ParseView *v = parse_editor_view(e);
    ParseSyntax *syntax;
    ParseStatus r = parse_editor_syntax(e, v->buffer, &syntax);
    if (r)
        return r;
    size_t a = v->cursor, z = a;
    if (v->selecting && !strcmp(e->active_command, "expand-syntax-selection")) {
        if (v->mark < a)
            a = v->mark;
        else
            z = v->mark;
    }
    if (a == parse_buffer_size(v->buffer)) {
        if (!a)
            return PARSE_NOTFOUND;
        a = z = parse_buffer_prev(v->buffer, a);
    }
    ParseString type = {0};
    size_t first, last;
    r = parse_syntax_enclosing(syntax, a, z, &first, &last, &type);
    if (!r) {
        parse_editor_message(e, type.data);
        if (strcmp(e->active_command, "syntax-node-at")) {
            v->mark = parse_buffer_snap(v->buffer, first, false);
            v->cursor = parse_buffer_snap(v->buffer, last, true);
            v->selecting = v->mark != v->cursor;
        }
    }
    parse_string_destroy(&type);
    return r;
}
ParseStatus parse_syntax_register(ParseEditor *e) {
    static const ParseCommand commands[] = {
        {"syntax-node-at", "Show syntax node at point", inspect},
        {"select-syntax-node", "Select current syntax node", inspect},
        {"expand-syntax-selection", "Grow selection to the enclosing syntax node", inspect},
        {"next-definition", "Move to the next definition or structural entry", navigate},
        {"previous-definition", "Move to the previous definition or structural entry", navigate},
        {"select-definition", "Select the innermost definition or structural entry", navigate},
        {"next-syntax-error", "Visit the next parser error or missing token", navigate},
        {"previous-syntax-error", "Visit the previous parser error or missing token", navigate}};
    for (size_t i = 0; i < sizeof commands / sizeof *commands; i++) {
        ParseStatus r = parse_editor_register(e, &commands[i]);
        if (r)
            return r;
    }
    return PARSE_OK;
}
