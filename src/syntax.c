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
    const char *query;
} Grammar;

static const Grammar grammars[] = {
    {"c", tree_sitter_c,
     "(comment) @comment (string_literal) @string (char_literal) @string (number_literal) "
     "@number (primitive_type) @keyword [\"return\" \"if\" \"else\" \"for\" \"while\" "
     "\"switch\" \"case\" \"break\" \"continue\" \"struct\" \"typedef\" \"enum\"] @keyword"},
    {"python", tree_sitter_python,
     "(comment) @comment (string) @string [(integer) (float)] @number "
     "[(true) (false) (none) \"def\" \"class\" \"return\" \"import\" \"from\" \"as\" "
     "\"if\" \"elif\" \"else\" \"for\" \"in\" \"while\" \"try\" \"except\" \"with\" "
     "\"yield\" \"async\" \"await\" \"raise\" \"pass\" \"break\" \"continue\"] @keyword"},
    {"javascript", tree_sitter_javascript,
     "(comment) @comment [(string) (template_string) (regex)] @string (number) @number "
     "[(true) (false) (null) \"var\" \"let\" \"const\" \"function\" \"return\" \"if\" "
     "\"else\" \"for\" \"while\" \"switch\" \"case\" \"new\" \"class\" \"import\" "
     "\"export\" \"async\" \"await\" \"throw\" \"try\" \"catch\" \"break\" \"continue\"] @keyword"},
    {"go", tree_sitter_go,
     "(comment) @comment [(interpreted_string_literal) (raw_string_literal) (rune_literal)] "
     "@string "
     "[(int_literal) (float_literal)] @number [\"package\" \"import\" \"func\" \"var\" \"type\" "
     "\"struct\" \"return\" \"if\" \"else\" \"for\" \"range\" \"go\" \"defer\" \"const\"] "
     "@keyword"},
    {"rust", tree_sitter_rust,
     "[(line_comment) (block_comment)] @comment [(char_literal) (string_literal) "
     "(raw_string_literal)] @string "
     "[(integer_literal) (float_literal)] @number [(boolean_literal) \"fn\" \"let\" "
     "(mutable_specifier) "
     "\"pub\" "
     "\"struct\" \"impl\" \"if\" \"else\" \"match\" \"return\" \"for\" \"use\" \"enum\" \"trait\"] "
     "@keyword"},
    {"toml", tree_sitter_toml,
     "(comment) @comment [(string) (quoted_key)] @string [(integer) (float)] @number "
     "[(boolean) (bare_key)] @keyword"},
    {"html", tree_sitter_html,
     "(comment) @comment [(tag_name) (attribute_name) (doctype)] @keyword "
     "[(attribute_value) (entity)] @string"},
    {"css", tree_sitter_css,
     "(comment) @comment [(property_name) (class_name) (id_name) (tag_name)] @keyword "
     "[(string_value) (color_value)] @string [(integer_value) (float_value)] @number"},
    {"lua", tree_sitter_lua,
     "(comment) @comment (string) @string (number) @number "
     "[(true) (false) (nil) \"function\" \"local\" \"return\" \"if\" \"then\" \"elseif\" "
     "\"else\" \"end\" \"for\" \"while\" \"do\" \"repeat\" \"until\" \"in\"] @keyword"},
    {"json", tree_sitter_json,
     "(comment) @comment (string) @string (number) @number [(true) (false) (null)] @keyword"}};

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
    TSQuery *query;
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
    if (!s->parser) {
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
        if (!query)
            return PARSE_INVALID;
        if (!ts_parser_set_language(s->parser, language)) {
            ts_query_delete(query);
            return PARSE_UNSUPPORTED;
        }
        if (s->query)
            ts_query_delete(s->query);
        if (s->tree)
            ts_tree_delete(s->tree);
        s->tree = NULL;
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

ParseStatus parse_syntax_spans(ParseSyntax *s, size_t start, size_t end, ParseVector *out) {
    if (!s || !s->tree || !out || out->item_size != sizeof(ParseSyntaxSpan) || start > end ||
        end > s->text.len)
        return PARSE_INVALID;
    out->len = 0;
    TSQueryCursor *c = ts_query_cursor_new();
    if (!c)
        return PARSE_NOMEM;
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
                         : len == 6 && !memcmp(name, "number", 6) ? 6
                                                                  : 4;
        ParseSyntaxSpan span = {ts_node_start_byte(a.node), ts_node_end_byte(a.node), style};
        if (span.start < start)
            span.start = start;
        if (span.end > end)
            span.end = end;
        if (span.start < span.end)
            r = parse_vector_push(out, &span);
    }
    ts_query_cursor_delete(c);
    return r;
}
