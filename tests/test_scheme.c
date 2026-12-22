#include "parse/scheme.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseEditor e;
    ParseString out = {0};
    CHECK(parse_editor_init(&e) == PARSE_OK);
    CHECK(parse_scheme_eval(&e, "(+ 20 22)", &out) == PARSE_OK && !strcmp(out.data, "42"));
    CHECK(parse_scheme_eval(&e, "(set-option! 'line-numbers 'relative) (insert-text! \"hi\")",
                            &out) == PARSE_OK);
    CHECK(e.numbers == PARSE_NUMBERS_RELATIVE &&
          parse_buffer_size(parse_editor_view(&e)->buffer) == 2);
    CHECK(parse_scheme_eval(
              &e,
              "(register-command! 'greet \"Insert greeting\" (lambda (arg) (insert-text! arg)))",
              &out) == PARSE_OK);
    CHECK(parse_editor_command(&e, "greet", "!") == PARSE_OK);
    CHECK(parse_buffer_size(parse_editor_view(&e)->buffer) == 3);
    CHECK(parse_scheme_eval(&e, "(error 'test \"expected error\")", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(+ 1 2)", &out) == PARSE_OK && !strcmp(out.data, "3"));
    parse_string_destroy(&out);
    parse_scheme_destroy(&e);
    parse_editor_destroy(&e);
    puts("Scheme integration tests passed");
    return 0;
}
