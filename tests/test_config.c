#include "parse/config.h"
#include "parse/platform.h"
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
    const char *path = "parse-settings-test.toml";
    CHECK(parse_editor_init(&e) == PARSE_OK);
    CHECK(parse_editor_option(&e, "theme", "light") == PARSE_OK);
    CHECK(parse_editor_option(&e, "line-numbers", "relative") == PARSE_OK);
    CHECK(parse_config_save(&e, path) == PARSE_OK);
    e.light = false;
    e.numbers = PARSE_NUMBERS_OFF;
    CHECK(parse_config_load(&e, path) == PARSE_OK && e.light &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    const char *bad = "[editor]\nline_numbers=\"off\"\n[appearance]\nfont_size=500\n";
    CHECK(parse_write_file(path, bad, strlen(bad)) == PARSE_OK);
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.numbers == PARSE_NUMBERS_RELATIVE);
    remove(path);
    parse_editor_destroy(&e);
    puts("TOML settings tests passed");
    return 0;
}
