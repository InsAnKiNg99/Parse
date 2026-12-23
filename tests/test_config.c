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
    CHECK(parse_editor_option(&e, "color-background", "#000000") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-accent", "#aBCDEF") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-string", "#ffffff") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-string", "#eexxxx") == PARSE_INVALID);
    CHECK(!parse_editor_option(&e, "keymap", "desktop"));
    CHECK(!parse_editor_option(&e, "search-regex", "on"));
    CHECK(!parse_editor_option(&e, "case-fold-search", "on"));
    CHECK(parse_config_save(&e, path) == PARSE_OK);
    e.search.regex = e.search.ignore_case = false;
    e.light = false;
    e.desktop = false;
    e.numbers = PARSE_NUMBERS_OFF;
    memset(e.colors, 0, sizeof e.colors);
    CHECK(parse_config_load(&e, path) == PARSE_OK && e.light && e.desktop &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    CHECK(e.colors[0] == 1 && e.colors[4] == 0xabcdf0 && e.colors[7] == 0x1000000);
    CHECK(e.search.regex && e.search.ignore_case);
    const char *bad_search = "[editor]\nsearch_regex=false\ncase_fold_search='bad'\n";
    CHECK(!parse_write_file(path, bad_search, strlen(bad_search)));
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.search.regex && e.search.ignore_case);
    const char *bad_color = "[colors]\nbackground='default'\nstring='#ff'\n";
    CHECK(parse_write_file(path, bad_color, strlen(bad_color)) == PARSE_OK);
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.colors[0] == 1);
    CHECK(parse_editor_option(&e, "color-background", "default") == PARSE_OK && !e.colors[0]);
    const char *bad = "[editor]\nline_numbers=\"off\"\n[appearance]\nfont_size=500\n";
    CHECK(parse_write_file(path, bad, strlen(bad)) == PARSE_OK);
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.numbers == PARSE_NUMBERS_RELATIVE);
    const char *nul = "[editor]\nline_numbers='off'\n[appearance]\ntheme=\"dark\\u0000light\"\n";
    CHECK(!parse_write_file(path, nul, strlen(nul)));
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.light &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    const char raw[] = "[appearance]\ntheme='dark'\n\0unread";
    CHECK(!parse_write_file(path, raw, sizeof raw - 1));
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.light);
    remove(path);
    CHECK(parse_config_save(&e, NULL) == PARSE_INVALID);
    CHECK(parse_config_portable(&e, "portable-fixture/") == PARSE_OK);
    CHECK(!strcmp(e.portable_settings.data, "portable-fixture/parse.toml"));
    CHECK(parse_config_save(&e, NULL) == PARSE_OK);
    e.light = false;
    e.desktop = false;
    CHECK(parse_config_portable(&e, "portable-fixture") == PARSE_OK && e.light);
    CHECK(parse_write_file(e.portable_settings.data, bad, strlen(bad)) == PARSE_OK);
    CHECK(parse_config_portable(&e, "portable-fixture") == PARSE_INVALID && e.light);
    remove(e.portable_settings.data);
    parse_editor_destroy(&e);
    puts("TOML settings tests passed");
    return 0;
}
