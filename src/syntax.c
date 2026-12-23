#include "parse/syntax.h"
#include <string.h>
#include <tree_sitter/api.h>
extern const TSLanguage *tree_sitter_c(void);
struct ParseSyntax {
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
    if (!s->parser || !ts_parser_set_language(s->parser, tree_sitter_c())) {
        parse_syntax_destroy(s);
        return NULL;
    }
    const char *query =
        "(comment) @comment (string_literal) @string (char_literal) @string (number_literal) "
        "@number (primitive_type) @keyword [\"return\" \"if\" \"else\" \"for\" \"while\" "
        "\"switch\" \"case\" \"break\" \"continue\" \"struct\" \"typedef\" \"enum\"] @keyword";
    uint32_t error_offset;
    TSQueryError error;
    s->query = ts_query_new(tree_sitter_c(), query, (uint32_t)strlen(query), &error_offset, &error);
    if (!s->query) {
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
        size_t prefix = 0, old_end = s->text.len, new_end = next.len;
        while (prefix < old_end && prefix < new_end && s->text.data[prefix] == next.data[prefix])
            prefix++;
        while (old_end > prefix && new_end > prefix &&
               s->text.data[old_end - 1] == next.data[new_end - 1]) {
            old_end--;
            new_end--;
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
    if (!s || !s->tree || !type || !start || !end || at >= s->text.len)
        return PARSE_INVALID;
    TSNode root = ts_tree_root_node(s->tree);
    TSNode node = ts_node_named_descendant_for_byte_range(root, (uint32_t)at, (uint32_t)at + 1);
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
