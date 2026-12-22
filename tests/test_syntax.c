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
    const char *code = "int main(void) { return 42; }\n";
    CHECK(parse_buffer_replace(b, 0, 0, code, strlen(code)) == PARSE_OK);
    CHECK(parse_syntax_update(s, b) == PARSE_OK);
    const char *p = strstr(code, "42");
    CHECK(parse_syntax_node(s, (size_t)(p - code), &a, &z, &t) == PARSE_OK &&
          !strcmp(t.data, "number_literal") && z - a == 2);
    CHECK(parse_buffer_replace(b, a, 2, "1234", 4) == PARSE_OK);
    CHECK(parse_syntax_update(s, b) == PARSE_OK);
    CHECK(parse_syntax_node(s, a, &a, &z, &t) == PARSE_OK && z - a == 4);
    parse_string_destroy(&t);
    parse_syntax_destroy(s);
    parse_buffer_destroy(b);
    puts("Tree-sitter incremental test passed");
    return 0;
}
