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
    size_t lights = 0;
    ParseString actual = {0};
    CHECK(!parse_editor_option(&e, "color-accent", "#515152"));
    for (size_t i = 0; i < parse_theme_count; ++i) {
        const char *name = parse_themes[i].name;
        lights += parse_themes[i].light;
        CHECK(parse_theme_find(name) == i);
        CHECK(!parse_editor_command(&e, "theme", name) && e.theme == i);
        CHECK(!parse_config_save(&e, path));
        e.theme = parse_theme_count;
        CHECK(!parse_config_load(&e, path) && e.theme == i && e.colors[4] == 0x515153);
        CHECK(!parse_editor_get_option(&e, "theme", &actual) && !strcmp(actual.data, name));
        CHECK(parse_editor_option(&e, "theme", "unknown") == PARSE_INVALID && e.theme == i);
        for (size_t j = 0; j < i; ++j)
            CHECK(memcmp(parse_themes[i].rgb, parse_themes[j].rgb, sizeof parse_themes[i].rgb));
    }
    parse_string_destroy(&actual);
    CHECK(lights >= 8 && parse_theme_count - lights >= 8);
    CHECK(!parse_editor_command(&e, "theme", "gruvbox-dark") &&
          e.theme == parse_theme_find("gruvbox"));
    CHECK(!parse_editor_command(&e, "theme", NULL) && e.theme == 1);
    CHECK(!parse_editor_command(&e, "theme", NULL) && e.theme == 0);
    CHECK(parse_editor_option(&e, "theme", "light") == PARSE_OK);
    CHECK(parse_editor_option(&e, "line-numbers", "relative") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-background", "#000000") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-accent", "#aBCDEF") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-string", "#ffffff") == PARSE_OK);
    CHECK(parse_editor_option(&e, "color-string", "#eexxxx") == PARSE_INVALID);
    CHECK(!parse_editor_option(&e, "keymap", "desktop"));
    CHECK(!parse_editor_option(&e, "search-regex", "on"));
    CHECK(!parse_editor_option(&e, "case-fold-search", "on"));
    CHECK(!parse_editor_option(&e, "auto-indent", "off"));
    CHECK(!parse_editor_option(&e, "indent-width", "2"));
    CHECK(parse_editor_option(&e, "indent-width", "0") == PARSE_INVALID);
    CHECK(parse_editor_option(&e, "indent-width", "9") == PARSE_INVALID);
    CHECK(parse_config_save(&e, path) == PARSE_OK);
    e.indent_width = 8;
    e.auto_indent = true;
    e.search.regex = e.search.ignore_case = false;
    e.theme = 0;
    e.desktop = false;
    e.numbers = PARSE_NUMBERS_OFF;
    memset(e.colors, 0, sizeof e.colors);
    CHECK(parse_config_load(&e, path) == PARSE_OK && e.theme == 1 && e.desktop &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    CHECK(e.colors[0] == 1 && e.colors[4] == 0xabcdf0 && e.colors[7] == 0x1000000);
    CHECK(e.search.regex && e.search.ignore_case);
    CHECK(!e.auto_indent && e.indent_width == 2);
    const char *invalid_width = "[editor]\nindent_width=0\nauto_indent=true\n";
    CHECK(!parse_write_file(path, invalid_width, strlen(invalid_width)));
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && !e.auto_indent && e.indent_width == 2);
    CHECK(!parse_editor_option(&e, "keymap", "classic") && !e.desktop);
    CHECK(!parse_editor_option(&e, "keymap", "emacs") && !e.desktop);
    e.desktop = true;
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
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.theme == 1 &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    const char raw[] = "[appearance]\ntheme='dark'\n\0unread";
    CHECK(!parse_write_file(path, raw, sizeof raw - 1));
    CHECK(parse_config_load(&e, path) == PARSE_INVALID && e.theme == 1);
    remove(path);
    CHECK(parse_config_save(&e, NULL) == PARSE_INVALID);
    CHECK(parse_config_portable(&e, "portable-fixture/") == PARSE_OK);
    CHECK(!strcmp(e.portable_settings.data, "portable-fixture/parse.toml"));
    CHECK(parse_config_save(&e, NULL) == PARSE_OK);
    e.theme = 0;
    e.desktop = false;
    CHECK(parse_config_portable(&e, "portable-fixture") == PARSE_OK && e.theme == 1);
    CHECK(parse_write_file(e.portable_settings.data, bad, strlen(bad)) == PARSE_OK);
    CHECK(parse_config_portable(&e, "portable-fixture") == PARSE_INVALID && e.theme == 1);
    remove(e.portable_settings.data);
    parse_editor_destroy(&e);
    puts("TOML settings tests passed");
    return 0;
}
