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
    parse_vector_destroy(&spans);
    parse_string_destroy(&t);
    parse_syntax_destroy(s);
    parse_buffer_destroy(b);
    puts("Tree-sitter incremental test passed");
    return 0;
}
