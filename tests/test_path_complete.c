#include "parse/buffer.h"
#include "parse/platform.h"
#include "path_complete.h"
#include <SDL3/SDL.h>
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
#define SET(s) CHECK(!parse_string_set(&p, s, strlen(s)))
int main(void) {
    CHECK(SDL_Init(0));
    const char *root = "parse path tests";
    CHECK(!parse_make_dir_exclusive(root));
    CHECK(SDL_CreateDirectory("parse path tests/code folder"));
    const char *files[] = {"parse path tests/code folder/ب.txt",
                           "parse path tests/code folder/ت.txt", "parse path tests/config.toml",
                           "parse path tests/.hidden", "parse path tests/config test.ini"};
    for (size_t i = 0; i < SDL_arraysize(files); i++)
        CHECK(!parse_write_file(files[i], "x", 1));
    PathMatches m = {0};
    ParseString p = {0};
    CHECK(!path_resolve(&p, "co", files[2], NULL));
    CHECK(!path_complete(&m, &p) && m.names.len == 3);
    CHECK(!strcmp(path_choice(&m, 0), "code folder/"));
    CHECK(!path_pick(&m, &p) && !m.names.len);
    CHECK(!path_complete(&m, &p) && m.names.len == 2 && parse_utf8_valid(p.data, p.len));
    CHECK(p.data[p.len - 1] == '/');
    m.selected = 1;
    CHECK(!path_pick(&m, &p) && strstr(p.data, "ت.txt"));
    path_parent(&p);
    path_parent(&p);
    CHECK(!parse_string_append(&p, "con", 3));
    CHECK(!path_complete(&m, &p) && m.names.len == 2 && !strcmp(p.data + p.len - 6, "config"));
    path_clear(&m);
    CHECK(!path_resolve(&p, ".h", NULL, root));
    CHECK(!path_complete(&m, &p) && strstr(p.data, ".hidden"));
    SET("parse path tests/code");
    CHECK(!path_complete(&m, &p) && !strcmp(p.data, "parse path tests/code folder/"));
    SET("parse path tests/code folder");
    CHECK(!path_complete(&m, &p) && p.data[p.len - 1] == '/');
    SET("parse path tests/no-file");
    CHECK(path_complete(&m, &p) == PARSE_NOTFOUND && !m.names.len);
    SET("parse path tests/missing/abc");
    CHECK(path_complete(&m, &p) == PARSE_IO);
    SET("/");
    path_parent(&p);
    CHECK(!strcmp(p.data, "/"));
    CHECK(!path_resolve(&p, "~/example", NULL, NULL) && strstr(p.data, "example") &&
          p.data[0] != '~');
#ifdef _WIN32
    SET("parse path tests\\CONFiG.T");
    CHECK(!path_complete(&m, &p) && strstr(p.data, "config.toml"));
    SET("C:\\");
    path_parent(&p);
    CHECK(!strcmp(p.data, "C:\\"));
#endif
    for (size_t i = 0; i < 24; i++) {
        SET("parse path tests/co");
        parse_alloc_fail_after(i);
        ParseStatus r = path_complete(&m, &p);
        parse_alloc_fail_after(SIZE_MAX);
        CHECK(!r || (r == PARSE_NOMEM && !m.names.len));
        path_clear(&m);
    }
    parse_string_destroy(&p);
    for (size_t i = 0; i < SDL_arraysize(files); i++)
        CHECK(SDL_RemovePath(files[i]));
    CHECK(SDL_RemovePath("parse path tests/code folder"));
    CHECK(SDL_RemovePath(root));
    SDL_Quit();
    return 0;
}
