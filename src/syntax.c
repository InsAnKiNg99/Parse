#include "parse/syntax.h"
#include <string.h>
#include <tree_sitter/api.h>
extern const TSLanguage *tree_sitter_c(void);
extern const TSLanguage *tree_sitter_python(void);
extern const TSLanguage *tree_sitter_javascript(void);
extern const TSLanguage *tree_sitter_go(void);
extern const TSLanguage *tree_sitter_rust(void);
extern const TSLanguage *tree_sitter_toml(void);
extern const TSLanguage *tree_sitter_css(void);
extern const TSLanguage *tree_sitter_html(void);
extern const TSLanguage *tree_sitter_lua(void);
extern const TSLanguage *tree_sitter_json(void);

typedef struct {
    const char *mode;
    const TSLanguage *(*language)(void);
    const char *query, *navigation;
} Grammar;

/* Highlight tokens and navigable structures deliberately use separate queries.
   Neither rendering nor per-line highlighting visits the entire outline. */
#define TARGETS(nodes) "[" nodes "] @definition (ERROR) @problem (MISSING) @problem"
static const Grammar grammars[] = {
    {"c", tree_sitter_c,
     "(comment) @comment [(string_literal) (char_literal) (system_lib_string)] @string "
     "(number_literal) @number [(primitive_type) (type_identifier) (storage_class_specifier) "
     "(type_qualifier) (sized_type_specifier) (true) (false) (null) (preproc_directive) "
     "\"return\" \"if\" \"else\" \"for\" \"while\" \"do\" \"switch\" \"case\" \"break\" "
     "\"continue\" \"struct\" \"typedef\" \"enum\" \"union\" \"default\" \"goto\" \"sizeof\" "
     "\"#include\" \"#define\" \"#if\" \"#endif\" \"#ifdef\" \"#ifndef\"] @keyword "
     "(function_declarator declarator: (identifier) @function) "
     "(call_expression function: (identifier) @function) (preproc_def name: (identifier) "
     "@constant) "
     "(preproc_function_def name: (identifier) @function) (escape_sequence) @escape",
     TARGETS(
         "(function_definition) (type_definition) (preproc_def) (preproc_function_def) "
         "(struct_specifier body: (_)) (union_specifier body: (_)) (enum_specifier body: (_))")},
    {"python", tree_sitter_python,
     "(comment) @comment (string) @string [(integer) (float)] @number "
     "[(true) (false) (none) \"def\" \"class\" \"return\" \"import\" \"from\" \"as\" "
     "\"if\" \"elif\" \"else\" \"for\" \"in\" \"while\" \"try\" \"except\" \"with\" "
     "\"yield\" \"async\" \"await\" \"raise\" \"pass\" \"break\" \"continue\" \"and\" \"or\" "
     "\"not\" \"is\" \"lambda\" \"match\" \"case\" \"finally\" \"assert\" \"del\" \"global\" "
     "\"nonlocal\"] @keyword "
     "(function_definition name: (identifier) @function) (class_definition name: (identifier) "
     "@type) "
     "(call function: (identifier) @function) (call function: (attribute attribute: (identifier) "
     "@function)) "
     "(decorator) @keyword (escape_sequence) @escape (interpolation) @interpolation",
     TARGETS("(function_definition) (class_definition)")},
    {"javascript", tree_sitter_javascript,
     "(comment) @comment [(string) (template_string) (regex)] @string (number) @number "
     "[(true) (false) (null) (undefined) (this) (super) \"var\" \"let\" \"const\" \"function\" "
     "\"return\" \"if\" "
     "\"else\" \"for\" \"while\" \"switch\" \"case\" \"new\" \"class\" \"import\" \"export\" "
     "\"async\" \"await\" "
     "\"throw\" \"try\" \"catch\" \"break\" \"continue\" \"typeof\" \"instanceof\" \"extends\" "
     "\"static\" "
     "\"finally\" \"default\" \"yield\" \"delete\" \"from\" \"of\" \"in\" \"do\" \"void\"] "
     "@keyword "
     "(function_declaration name: (identifier) @function) (class_declaration name: (identifier) "
     "@type) "
     "(method_definition name: (property_identifier) @function) (call_expression function: "
     "(identifier) @function) "
     "(call_expression function: (member_expression property: (property_identifier) @function)) "
     "(variable_declarator name: (identifier) @function value: (arrow_function)) "
     "(template_substitution) @interpolation (escape_sequence) @escape "
     "(jsx_opening_element name: (identifier) @type) (jsx_closing_element name: (identifier) "
     "@type) "
     "(jsx_self_closing_element name: (identifier) @type)",
     TARGETS("(function_declaration) (generator_function_declaration) (class_declaration) "
             "(method_definition) "
             "(variable_declarator value: [(arrow_function) (function_expression)])")},
    {"go", tree_sitter_go,
     "(comment) @comment [(interpreted_string_literal) (raw_string_literal) (rune_literal)] "
     "@string "
     "[(int_literal) (float_literal) (imaginary_literal)] @number [(type_identifier) (true) "
     "(false) (nil) "
     "\"package\" \"import\" \"func\" \"var\" \"type\" \"struct\" \"return\" \"if\" \"else\" "
     "\"for\" \"range\" "
     "\"go\" \"defer\" \"const\" \"map\" \"interface\" \"chan\" \"break\" \"case\" \"continue\" "
     "\"default\" "
     "\"fallthrough\" \"goto\" \"select\" \"switch\"] @keyword "
     "(function_declaration name: (identifier) @function) (method_declaration name: "
     "(field_identifier) @function) "
     "(call_expression function: (identifier) @function) "
     "(call_expression function: (selector_expression field: (field_identifier) @function)) "
     "(escape_sequence) @escape",
     TARGETS("(function_declaration) (method_declaration) (type_declaration) (const_declaration)")},
    {"rust", tree_sitter_rust,
     "[(line_comment) (block_comment)] @comment [(char_literal) (string_literal) "
     "(raw_string_literal)] @string "
     "[(integer_literal) (float_literal)] @number [(boolean_literal) \"fn\" \"let\" "
     "(mutable_specifier) "
     "\"pub\" \"struct\" \"impl\" \"if\" \"else\" \"match\" \"return\" \"for\" \"use\" \"enum\" "
     "\"trait\" "
     "\"as\" \"async\" \"await\" \"break\" \"const\" \"continue\" \"dyn\" \"in\" \"loop\" \"mod\" "
     "\"move\" "
     "\"ref\" \"static\" \"type\" \"unsafe\" \"where\" \"while\" (self) (super) (type_identifier) "
     "(lifetime)] @keyword "
     "(function_item name: (identifier) @function) (call_expression function: (identifier) "
     "@function) "
     "(macro_invocation macro: (identifier) @function) (attribute_item) @keyword (escape_sequence) "
     "@escape",
     TARGETS("(function_item) (struct_item) (enum_item) (trait_item) (impl_item) (mod_item) "
             "(const_item) (type_item) (macro_definition)")},
    {"toml", tree_sitter_toml,
     "(comment) @comment (string) @string [(integer) (float) (local_date) (local_time) "
     "(local_date_time) "
     "(offset_date_time)] @number [(boolean) (bare_key) (quoted_key)] @keyword (escape_sequence) "
     "@escape",
     TARGETS("(table) (table_array_element) (pair)")},
    {"html", tree_sitter_html,
     "(comment) @comment [(tag_name) (attribute_name) (doctype)] @keyword "
     "[(attribute_value) (quoted_attribute_value)] @string [(entity) (erroneous_end_tag_name)] "
     "@escape",
     TARGETS("(element) (script_element) (style_element)")},
    {"css", tree_sitter_css,
     "(comment) @comment [(property_name) (class_name) (id_name) (tag_name) (function_name) "
     "(at_keyword) "
     "(attribute_name) (keyframes_name) (important)] @keyword "
     "[(string_value) (color_value)] @string [(integer_value) (float_value) (unit)] @number",
     TARGETS("(rule_set) (keyframes_statement) (media_statement)")},
    {"lua", tree_sitter_lua,
     "(comment) @comment (string) @string (number) @number "
     "[(true) (false) (nil) \"function\" \"local\" \"return\" \"if\" \"then\" \"elseif\" \"else\" "
     "\"end\" "
     "\"for\" \"while\" \"do\" \"repeat\" \"until\" \"in\" \"and\" \"or\" \"not\" \"goto\" "
     "(break_statement)] @keyword "
     "(function_declaration name: (identifier) @function) (function_call name: (identifier) "
     "@function) "
     "(dot_index_expression field: (identifier) @property) (method_index_expression method: "
     "(identifier) @function) "
     "(escape_sequence) @escape",
     TARGETS("(function_declaration) (variable_declaration)")},
    {"json", tree_sitter_json,
     "(comment) @comment (string) @string (number) @number [(true) (false) (null)] @keyword "
     "(pair key: (string) @property) (escape_sequence) @escape",
     TARGETS("(pair)")}};
#undef TARGETS
static const Grammar *grammar_for(const char *mode) {
    for (size_t i = 0; i < sizeof grammars / sizeof grammars[0]; i++)
        if (!strcmp(mode, grammars[i].mode))
            return &grammars[i];
    return NULL;
}
bool parse_syntax_supported(const char *mode) { return mode && grammar_for(mode); }
struct ParseSyntax {
    const Grammar *grammar;
    TSParser *parser;
    TSQuery *query, *navigation;
    TSQueryCursor *cursor;
    TSTree *tree;
    ParseString text;
    uint64_t owner;
    uint64_t revision;
};
static TSPoint point(const char *s, size_t n) {
    TSPoint p = {0};
    for (size_t i = 0; i < n; i++)
        if (s[i] == '\n') {
            p.row++;
            p.column = 0;
        } else
            p.column++;
    return p;
}
ParseSyntax *parse_syntax_create(void) {
    ParseSyntax *s = parse_alloc(sizeof *s);
    if (!s)
        return NULL;
    *s = (ParseSyntax){0};
    s->parser = ts_parser_new();
    s->cursor = ts_query_cursor_new();
    if (!s->parser || !s->cursor) {
        parse_syntax_destroy(s);
        return NULL;
    }
    return s;
}
void parse_syntax_destroy(ParseSyntax *s) {
    if (s) {
        if (s->tree)
            ts_tree_delete(s->tree);
        if (s->query)
            ts_query_delete(s->query);
        if (s->navigation)
            ts_query_delete(s->navigation);
        if (s->cursor)
            ts_query_cursor_delete(s->cursor);
        if (s->parser)
            ts_parser_delete(s->parser);
        parse_string_destroy(&s->text);
        parse_free(s);
    }
}
ParseStatus parse_syntax_update(ParseSyntax *s, const ParseBuffer *b) {
    if (!s || !b)
        return PARSE_INVALID;
    const Grammar *grammar = grammar_for(parse_buffer_mode(b));
    if (!grammar)
        return PARSE_UNSUPPORTED;
    /* A mode switch need not change the document revision. Never reuse another language's tree. */
    if (s->grammar != grammar) {
        uint32_t offset;
        TSQueryError error;
        const TSLanguage *language = grammar->language();
        TSQuery *query = ts_query_new(language, grammar->query, (uint32_t)strlen(grammar->query),
                                      &offset, &error);
        TSQuery *navigation =
            query ? ts_query_new(language, grammar->navigation,
                                 (uint32_t)strlen(grammar->navigation), &offset, &error)
                  : NULL;
        if (!navigation) {
            fprintf(stderr, "Invalid %s query at byte %u near %.40s\n", grammar->mode, offset,
                    (query ? grammar->navigation : grammar->query) + offset);
            if (query)
                ts_query_delete(query);
            return PARSE_INVALID;
        }
        if (!ts_parser_set_language(s->parser, language)) {
            ts_query_delete(navigation);
            ts_query_delete(query);
            return PARSE_UNSUPPORTED;
        }
        if (s->query)
            ts_query_delete(s->query);
        if (s->tree)
            ts_tree_delete(s->tree);
        s->tree = NULL;
        if (s->navigation)
            ts_query_delete(s->navigation);
        s->navigation = navigation;
        s->query = query;
        s->grammar = grammar;
    }
    if (s->tree && s->owner == parse_buffer_id(b) && s->revision == parse_buffer_revision(b))
        return PARSE_OK;
    if (parse_buffer_size(b) > 8 * 1024 * 1024)
        return PARSE_UNSUPPORTED;
    ParseString next = {0};
    ParseStatus r = parse_buffer_copy(b, 0, parse_buffer_size(b), &next);
    if (r)
        return r;
    TSTree *previous = NULL;
    if (s->tree && s->owner == parse_buffer_id(b)) {
        previous = ts_tree_copy(s->tree);
        if (!previous) {
            parse_string_destroy(&next);
            return PARSE_NOMEM;
        }
        size_t prefix = 0, old_end = s->text.len, new_end = next.len;
        while (prefix < old_end && prefix < new_end && s->text.data[prefix] == next.data[prefix])
            prefix++;
        while (old_end > prefix && new_end > prefix &&
               s->text.data[old_end - 1] == next.data[new_end - 1]) {
            old_end--;
            new_end--;
        }
        /* Two different Unicode scalars can share leading or trailing bytes.
           Give Tree-sitter a complete UTF-8 interval on both sides of the edit. */
        while (prefix && prefix < next.len && ((unsigned char)next.data[prefix] & 0xc0) == 0x80)
            prefix--;
        while (new_end < next.len && ((unsigned char)next.data[new_end] & 0xc0) == 0x80) {
            old_end++;
            new_end++;
        }
        TSInputEdit edit = {(uint32_t)prefix,
                            (uint32_t)old_end,
                            (uint32_t)new_end,
                            point(s->text.data, prefix),
                            point(s->text.data, old_end),
                            point(next.data, new_end)};
        ts_tree_edit(previous, &edit);
    }
    TSTree *tree = ts_parser_parse_string(s->parser, previous, next.data, (uint32_t)next.len);
    if (previous)
        ts_tree_delete(previous);
    if (!tree) {
        parse_string_destroy(&next);
        return PARSE_INVALID;
    }
    if (s->tree)
        ts_tree_delete(s->tree);
    parse_string_destroy(&s->text);
    s->text = next;
    s->tree = tree;
    s->owner = parse_buffer_id(b);
    s->revision = parse_buffer_revision(b);
    return PARSE_OK;
}
ParseStatus parse_syntax_node(ParseSyntax *s, size_t at, size_t *start, size_t *end,
                              ParseString *type) {
    return parse_syntax_enclosing(s, at, at, start, end, type);
}
ParseStatus parse_syntax_enclosing(ParseSyntax *s, size_t at, size_t limit, size_t *start,
                                   size_t *end, ParseString *type) {
    if (!s || !s->tree || !type || !start || !end || at > limit || limit > s->text.len ||
        at >= s->text.len)
        return PARSE_INVALID;
    TSNode root = ts_tree_root_node(s->tree);
    TSNode node = ts_node_named_descendant_for_byte_range(root, (uint32_t)at,
                                                          (uint32_t)(at == limit ? at + 1 : limit));
    while (!ts_node_is_null(node) && limit > at && ts_node_start_byte(node) == at &&
           ts_node_end_byte(node) == limit)
        node = ts_node_parent(node);
    if (ts_node_is_null(node))
        return PARSE_NOTFOUND;
    *start = ts_node_start_byte(node);
    *end = ts_node_end_byte(node);
    const char *n = ts_node_type(node);
    return parse_string_set(type, n, strlen(n));
}

bool parse_syntax_indent(ParseSyntax *s, size_t end) {
    if (!s || !s->tree || !end || end > s->text.len)
        return false;
    TSNode node = ts_node_descendant_for_byte_range(ts_tree_root_node(s->tree), (uint32_t)end - 1,
                                                    (uint32_t)end);
    if (ts_node_is_null(node) || ts_node_is_named(node) || ts_node_end_byte(node) != end)
        return false;
    const char *token = ts_node_type(node);
    if (!strcmp(token, "{") || !strcmp(token, "[") || !strcmp(token, "("))
        return true;
    const char *mode = s->grammar->mode;
    if (!strcmp(mode, "python"))
        return !strcmp(token, ":");
    if (!strcmp(mode, "lua"))
        return !strcmp(token, "then") || !strcmp(token, "do") || !strcmp(token, "else") ||
               !strcmp(token, "repeat");
    if (!strcmp(mode, "html") && !strcmp(token, ">")) {
        TSNode parent = ts_node_parent(node);
        return !ts_node_is_null(parent) && !strcmp(ts_node_type(parent), "start_tag");
    }
    return false;
}
ParseStatus parse_syntax_bracket(ParseSyntax *s, size_t at, size_t *mate) {
    if (!s || !s->tree || !mate || at >= s->text.len)
        return PARSE_INVALID;
    const char pairs[] = "()[]{}";
    const char *found = strchr(pairs, s->text.data[at]);
    if (!found)
        return PARSE_NOTFOUND;
    size_t index = (size_t)(found - pairs);
    bool left = index % 2 != 0;
    TSNode node = ts_node_descendant_for_byte_range(ts_tree_root_node(s->tree), (uint32_t)at,
                                                    (uint32_t)at + 1);
    if (ts_node_is_null(node) || ts_node_is_named(node) || ts_node_start_byte(node) != at ||
        ts_node_end_byte(node) != at + 1 || ts_node_type(node)[0] != *found)
        return PARSE_NOTFOUND;
    for (;;) {
        node = left ? ts_node_prev_sibling(node) : ts_node_next_sibling(node);
        if (ts_node_is_null(node))
            return PARSE_NOTFOUND;
        if (ts_node_is_named(node) || ts_node_is_missing(node))
            continue;
        size_t pos = ts_node_start_byte(node);
        if (ts_node_end_byte(node) != pos + 1 || pos >= s->text.len)
            continue;
        char c = s->text.data[pos];
        if (c == pairs[index ^ 1u]) {
            *mate = pos;
            return PARSE_OK;
        }
        if (strchr(pairs, c))
            return PARSE_NOTFOUND;
    }
}
ParseStatus parse_syntax_spans(ParseSyntax *s, size_t start, size_t end, ParseVector *out) {
    if (!s || !s->tree || !out || out->item_size != sizeof(ParseSyntaxSpan) || start > end ||
        end > s->text.len)
        return PARSE_INVALID;
    out->len = 0;
    TSQueryCursor *c = s->cursor;
    ts_query_cursor_set_byte_range(c, (uint32_t)start, (uint32_t)end);
    ts_query_cursor_exec(c, s->query, ts_tree_root_node(s->tree));
    TSQueryMatch m;
    uint32_t cap;
    ParseStatus r = PARSE_OK;
    while (!r && ts_query_cursor_next_capture(c, &m, &cap)) {
        TSQueryCapture a = m.captures[cap];
        uint32_t len;
        const char *name = ts_query_capture_name_for_id(s->query, a.index, &len);
        unsigned style = len == 7 && !memcmp(name, "comment", 7)  ? 3
                         : len == 6 && !memcmp(name, "string", 6) ? 7
                         : len == 6 && (!memcmp(name, "number", 6) || !memcmp(name, "escape", 6))
                             ? 6
                         : len == 13 && !memcmp(name, "interpolation", 13) ? 2
                                                                           : 4;
        ParseSyntaxSpan span = {ts_node_start_byte(a.node), ts_node_end_byte(a.node), style};
        if (span.start < start)
            span.start = start;
        if (span.end > end)
            span.end = end;
        if (span.start < span.end)
            r = parse_vector_push(out, &span);
    }
    return r;
}

ParseStatus parse_syntax_locate(ParseSyntax *s, ParseTarget target, size_t point, bool previous,
                                ParseSyntaxLocation *out) {
    if (!s || !s->tree || !out || point > s->text.len)
        return PARSE_INVALID;
    TSNode root = ts_tree_root_node(s->tree);
    bool problems = target == PARSE_SYNTAX_PROBLEM;
    if (problems && !ts_node_has_error(root))
        return PARSE_NOTFOUND;
    /* A highlight request can leave this cursor restricted to a single row. */
    ts_query_cursor_set_byte_range(s->cursor, 0, UINT32_MAX);
    ts_query_cursor_exec(s->cursor, s->navigation, root);
    TSQueryMatch match;
    uint32_t index;
    ParseSyntaxLocation first = {0}, last = {0}, best = {0};
    while (ts_query_cursor_next_capture(s->cursor, &match, &index)) {
        TSQueryCapture capture = match.captures[index];
        TSNode node = capture.node;
        bool missing = ts_node_is_missing(node);
        if ((missing || ts_node_is_error(node)) != problems)
            continue;
        ParseSyntaxLocation here = {ts_node_start_byte(node), ts_node_end_byte(node),
                                    ts_node_type(node), missing};
        if (target == PARSE_ENCLOSING_DEFINITION) {
            if (here.start > point)
                break;
            if ((point < here.end || (point == here.end && point == s->text.len)) &&
                (!best.type || here.end - here.start < best.end - best.start))
                best = here;
            continue;
        }
        if (!first.type)
            first = here;
        last = here;
        if (previous && here.start < point)
            best = here;
        else if (!previous && here.start > point) {
            best = here;
            break;
        }
    }
    if (!best.type && target != PARSE_ENCLOSING_DEFINITION)
        best = previous ? last : first;
    if (!best.type)
        return PARSE_NOTFOUND;
    *out = best;
    return PARSE_OK;
}
