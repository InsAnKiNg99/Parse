#include "parse/syntax.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseBuffer *b = parse_buffer_create();
    ParseSyntax *s = parse_syntax_create();
    ParseString t = {0};
    size_t a, z;
    CHECK(b && s);
    CHECK(!parse_buffer_set_mode(b, "c"));
    const char *code = "int main(void) { return 42; }\n";
    CHECK(parse_buffer_replace(b, 0, 0, code, strlen(code)) == PARSE_OK);
    CHECK(parse_syntax_update(s, b) == PARSE_OK);
    const char *p = strstr(code, "42");
    CHECK(parse_syntax_node(s, (size_t)(p - code), &a, &z, &t) == PARSE_OK &&
          !strcmp(t.data, "number_literal") && z - a == 2);
    CHECK(parse_buffer_replace(b, a, 2, "1234", 4) == PARSE_OK);
    CHECK(parse_syntax_update(s, b) == PARSE_OK);
    CHECK(parse_syntax_node(s, a, &a, &z, &t) == PARSE_OK && z - a == 4);
    ParseVector spans;
    parse_vector_init(&spans, sizeof(ParseSyntaxSpan));
    const char *modes[] = {"python", "javascript", "json"};
    const char *examples[] = {"def demo():\n    return 12 # اردو\n", "const y = 12; // עברית",
                              "{\"value\":12}"};
    for (size_t i = 0; i < 3; i++) {
        CHECK(!parse_buffer_replace(b, 0, parse_buffer_size(b), examples[i], strlen(examples[i])));
        CHECK(!parse_buffer_set_mode(b, modes[i]));
        CHECK(!parse_syntax_update(s, b));
        size_t pos = (size_t)(strstr(examples[i], "12") - examples[i]);
        CHECK(!parse_syntax_node(s, pos, &a, &z, &t));
        CHECK(a == pos && z == pos + 2 && !strcmp(t.data, i == 0 ? "integer" : "number"));
        CHECK(!parse_syntax_enclosing(s, a, z, &a, &z, &t) && z - a > 2);
        CHECK(!parse_syntax_spans(s, 0, parse_buffer_size(b), &spans) && spans.len >= 2);
        CHECK(!parse_buffer_replace(b, pos, 2, "900", 3) && !parse_syntax_update(s, b));
        CHECK(!parse_syntax_node(s, pos, &a, &z, &t) && z - a == 3);
    }
    CHECK(!parse_buffer_set_mode(b, "python") && !parse_syntax_update(s, b));
    CHECK(!parse_syntax_node(s, 9, &a, &z, &t) && !strcmp(t.data, "integer"));
    CHECK(!parse_buffer_set_mode(b, "text") && parse_syntax_update(s, b) == PARSE_UNSUPPORTED);
    const char *web[] = {"<div id='12'>ñ</div>", "p { z-index: 12; } /*ñ*/", "local v = 12 --ñ"};
    const char *web_modes[] = {"html", "css", "lua"};
    for (int i = 0; i < 3; i++) {
        CHECK(!parse_buffer_set_mode(b, web_modes[i]));
        CHECK(!parse_buffer_replace(b, 0, parse_buffer_size(b), web[i], strlen(web[i])));
        CHECK(!parse_syntax_update(s, b));
        size_t pos = (size_t)(strstr(web[i], "ñ") - web[i]);
        CHECK(!parse_buffer_replace(b, pos, 2, "ó", 2) && !parse_syntax_update(s, b));
        CHECK(!parse_syntax_spans(s, 0, parse_buffer_size(b), &spans) && spans.len >= 2);
        pos = (size_t)(strstr(web[i], "12") - web[i]);
        CHECK(!parse_syntax_node(s, pos, &a, &z, &t) && a == pos && z == pos + 2);
        CHECK(!parse_syntax_enclosing(s, a, z, &a, &z, &t) && z - a > 2);
    }
    const char *nested = "void f(){ puts(\")\"); /* } */ if(x[0]) { g(); } }";
    CHECK(!parse_buffer_set_mode(b, "c"));
    CHECK(!parse_buffer_replace(b, 0, parse_buffer_size(b), nested, strlen(nested)));
    CHECK(!parse_syntax_update(s, b));
    size_t opening = (size_t)(strchr(nested, '{') - nested), closing = strlen(nested) - 1,
           other = 0;
    CHECK(!parse_syntax_bracket(s, opening, &other) && other == closing);
    CHECK(!parse_syntax_bracket(s, closing, &other) && other == opening);
    CHECK(parse_syntax_bracket(s, (size_t)(strchr(nested, '}') - nested), &other) ==
          PARSE_NOTFOUND);
    CHECK(parse_syntax_bracket(s, (size_t)(strstr(nested, "\")\"") - nested) + 1, &other) ==
          PARSE_NOTFOUND);
    CHECK(!parse_buffer_replace(b, closing, 1, "", 0) && !parse_syntax_update(s, b));
    CHECK(parse_syntax_bracket(s, opening, &other) == PARSE_NOTFOUND);
    ParseSyntaxLocation result = {0};
    CHECK(!parse_syntax_locate(s, PARSE_SYNTAX_PROBLEM, 0, false, &result));
    CHECK(result.missing || !strcmp(result.type, "ERROR"));
    CHECK(!parse_buffer_replace(b, closing, 0, "}", 1) && !parse_syntax_update(s, b));
    CHECK(parse_syntax_locate(s, PARSE_SYNTAX_PROBLEM, 0, false, &result) == PARSE_NOTFOUND);
    /* Each grammar must highlight a distinct token and support both directions
       after a clipped highlight query on the same cursor. */
    const struct {
        const char *mode, *first, *second, *token;
        unsigned style;
    } fixtures[] = {{"c", "int alpha(void) { return 1; }\n", "void beta(void) {}", "alpha", 4},
                    {"python", "def alpha():\n    pass\n", "class Beta:\n    pass", "alpha", 4},
                    {"javascript", "function alpha() {}\n", "class Beta {}", "alpha", 4},
                    {"go", "func alpha() {}\n", "type Beta int", "alpha", 4},
                    {"rust", "fn alpha() {}\n", "struct Beta;", "alpha", 4},
                    {"lua", "function alpha() end\n", "function beta() end", "alpha", 4},
                    {"toml", "alpha=2020-01-01\n", "beta=2", "2020-01-01", 6},
                    {"css", ".a{color: red !important;}\n", ".b{}", "!important", 4},
                    {"html", "<i>&amp;</i>\n", "<p>ok</p>", "&amp;", 6},
                    {"json", "{\"alpha\":1,", "\"beta\":2}", "\"alpha\"", 4}};
    for (size_t i = 0; i < sizeof fixtures / sizeof *fixtures; i++) {
        const char *mode = fixtures[i].mode;
        char document[256];
        snprintf(document, sizeof document, "%s%s", fixtures[i].first, fixtures[i].second);
        size_t tok = (size_t)(strstr(document, fixtures[i].token) - document);
        CHECK(!parse_buffer_set_mode(b, mode));
        CHECK(!parse_buffer_replace(b, 0, parse_buffer_size(b), document, strlen(document)));
        CHECK(!parse_syntax_update(s, b));
        CHECK(!parse_syntax_spans(s, tok, tok + 1, &spans));
        if (!spans.len ||
            ((ParseSyntaxSpan *)spans.data)[spans.len - 1].style != fixtures[i].style) {
            fprintf(stderr, "Highlight failure in %s for %s\n", mode, fixtures[i].token);
            return 1;
        }
        size_t first = !strcmp(mode, "json") ? 1 : 0;
        CHECK(!parse_syntax_locate(s, PARSE_DEFINITION, first, false, &result));
        if (result.start != strlen(fixtures[i].first)) {
            fprintf(stderr, "Bad second entry %s at %zu\n", mode, result.start);
            return 1;
        }
        CHECK(!parse_syntax_locate(s, PARSE_DEFINITION, result.start, true, &result) &&
              result.start == first);
        CHECK(!parse_syntax_locate(s, PARSE_ENCLOSING_DEFINITION, tok, false, &result) &&
              result.start == first);
        CHECK(!parse_syntax_locate(s, PARSE_DEFINITION, strlen(document), false, &result) &&
              result.start == first);
    }
    ParseEditor editor;
    CHECK(!parse_editor_init(&editor));
    ParseView *view = parse_editor_view(&editor);
    ParseBuffer *left = view->buffer;
    CHECK(!parse_buffer_set_mode(left, "python"));
    const char *python = "class Shape:\n    def area(self):\n        return 0\n";
    CHECK(!parse_editor_insert(&editor, python, strlen(python)));
    ParseSyntax *left_tree, *right_tree, *again;
    CHECK(!parse_editor_syntax(&editor, left, &left_tree));
    CHECK(!parse_editor_command(&editor, "next-definition", NULL) && view->cursor == 0);
    CHECK(!parse_editor_command(&editor, "next-definition", NULL) && view->cursor == 17);
    CHECK(!parse_editor_command(&editor, "select-definition", NULL) && view->mark == 17 &&
          view->selecting);
    CHECK(!parse_editor_new(&editor, NULL));
    CHECK(!parse_buffer_set_mode(view->buffer, "json"));
    CHECK(!parse_editor_insert(&editor, "{\"id\":}", 7));
    CHECK(!parse_editor_syntax(&editor, view->buffer, &right_tree) && right_tree != left_tree);
    CHECK(!parse_editor_command(&editor, "next-syntax-error", NULL));
    CHECK(!parse_editor_syntax(&editor, left, &again) && again == left_tree);
    CHECK(!parse_editor_replace(&editor, 6, 0, "3", 1));
    CHECK(parse_editor_command(&editor, "previous-syntax-error", NULL) == PARSE_NOTFOUND);
    CHECK(!parse_editor_option(&editor, "indent-width", "2"));
    const struct {
        const char *mode, *original, *expected;
        size_t at;
    } indentation[] = {{"c", "if (ok) {}", "if (ok) {\n  \n}", 9},
                       {"python", "def run():", "def run():\n  ", 10},
                       {"python", "# note:", "# note:\n", 7},
                       {"python", "s = \"{\"", "s = \"{\n\"", 6},
                       {"javascript", "  const a = [];", "  const a = [\n    \n  ];", 13},
                       {"lua", "if ok then", "if ok then\n  ", 10},
                       {"html", "<p></p>", "<p>\n  </p>", 3},
                       {"css", "a {}", "a {\n  \n}", 3},
                       {"toml", "a = []", "a = [\n  \n]", 5},
                       {"json", "{}", "{\n  \n}", 1},
                       {"go", "func f() {}", "func f() {\n  \n}", 10},
                       {"rust", "fn f() {}", "fn f() {\n  \n}", 8}};
    for (size_t i = 0; i < sizeof indentation / sizeof *indentation; i++) {
        const char *orig = indentation[i].original;
        CHECK(!parse_buffer_set_mode(view->buffer, indentation[i].mode));
        CHECK(
            !parse_editor_replace(&editor, 0, parse_buffer_size(view->buffer), orig, strlen(orig)));
        view->cursor = indentation[i].at;
        view->selecting = false;
        CHECK(!parse_editor_command(&editor, "newline", NULL));
        CHECK(!parse_buffer_copy(view->buffer, 0, parse_buffer_size(view->buffer), &t));
        if (strcmp(t.data, indentation[i].expected)) {
            fprintf(stderr, "Bad indent for %s: [%s]\n", indentation[i].mode, t.data);
            return 1;
        }
        CHECK(!parse_editor_command(&editor, "undo", NULL));
        CHECK(!parse_buffer_copy(view->buffer, 0, parse_buffer_size(view->buffer), &t) &&
              !strcmp(t.data, orig));
    }
    parse_editor_destroy(&editor);
    parse_vector_destroy(&spans);
    parse_string_destroy(&t);
    parse_syntax_destroy(s);
    parse_buffer_destroy(b);
    puts("Tree-sitter incremental test passed");
    return 0;
}
