#include "parse/editor.h"
#include "parse/platform.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "Line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
#define CMD(name) CHECK(parse_editor_command(&e, name, NULL) == PARSE_OK)
static bool equal(ParseEditor *e, const char *s) {
    ParseBuffer *b = parse_editor_view(e)->buffer;
    ParseString tmp = {0};
    bool ok = parse_buffer_size(b) == strlen(s) && !parse_buffer_copy(b, 0, strlen(s), &tmp) &&
              (!tmp.len || !memcmp(s, tmp.data, tmp.len));
    parse_string_destroy(&tmp);
    return ok;
}

#define RUN(name, arg) CHECK(parse_editor_command(&e, name, arg) == PARSE_OK)
int main(void) {
    ParseEditor e;
    CHECK(!parse_editor_init(&e));
    ParseView *v = parse_editor_view(&e);
    RUN("count-matches", "x");
    CHECK(!strcmp(e.message.data, "Found 0 matches"));
    const char *src = "CAFÉ.12\r\ncafé.7";
    CHECK(!parse_editor_insert(&e, src, strlen(src)));
    RUN("beginning-of-buffer", NULL);
    CHECK(parse_editor_command(&e, "search", "Café") == PARSE_NOTFOUND);
    RUN("search-ignore-case", "Café.");
    CHECK(v->mark == 0 && v->cursor == 6 && !e.search.regex);
    RUN("find-next", NULL);
    CHECK(v->mark == 10 && v->cursor == 16);
    RUN("find-previous", NULL);
    CHECK(v->mark == 0);
    RUN("find-previous", NULL);
    CHECK(v->mark == 10);
    RUN("replace-ignore-case", "CAFÉ.|$1");
    CHECK(equal(&e, "CAFÉ.12\r\n$17"));
    CMD("undo");
    RUN("replace-ignore-case-all", ".|");
    CHECK(equal(&e, "CAFÉ12\r\ncafé7"));
    CMD("undo");
    RUN("search-regex", "(?<word>café)\\.(\\d+)");
    CHECK(e.search.regex && e.search.ignore_case);
    RUN("count-matches", NULL);
    CHECK(!strcmp(e.message.data, "Found 2 matches"));
    RUN("replace-regex-all", "(?<word>café)\\.(\\d+)|$2:${word}:$$");
    CHECK(equal(&e, "12:CAFÉ:$\r\n7:café:$"));
    CMD("undo");
    CHECK(equal(&e, src));
    CMD("redo");
    CHECK(equal(&e, "12:CAFÉ:$\r\n7:café:$"));
    CMD("undo");
    RUN("replace-regex-all", "^|>");
    CHECK(equal(&e, ">CAFÉ.12\r\n>café.7"));
    CMD("undo");
    RUN("replace-regex-all", "$|!");
    CHECK(equal(&e, "CAFÉ.12!\r\ncafé.7!"));
    CMD("undo");
    RUN("replace-regex-all", "(?<=\\.)\\d+|[$0]\\n");
    CHECK(equal(&e, "CAFÉ.[12]\n\r\ncafé.[7]\n"));
    CMD("undo");
    RUN("beginning-of-buffer", NULL);
    RUN("search", "(?=café)");
    CHECK(v->cursor == 0);
    CMD("find-next");
    CHECK(v->cursor == 10);
    CMD("find-next");
    CHECK(v->cursor == 0);
    CMD("find-previous");
    CHECK(v->cursor == 10);
    CHECK(!parse_replace_matches(&e, "(?:12|7)", 8, "", true));
    CHECK(equal(&e, "CAFÉ.\r\ncafé."));
    CMD("undo");
    CHECK(parse_editor_command(&e, "replace-regex-all", "[|oops") == PARSE_INVALID);
    CHECK(strstr(e.message.data, "Pattern"));
    CHECK(parse_editor_command(&e, "replace-regex-all", "(café)|$9") == PARSE_INVALID);
    CHECK(strstr(e.message.data, "Replacement"));
    CHECK(parse_editor_command(&e, "replace-regex-all", "\\C|!") == PARSE_INVALID);
    CHECK(parse_editor_command(&e, "replace-regex-all", "café|\\x{0}") == PARSE_INVALID);
    CHECK(equal(&e, src));
    RUN("replace-regex-all", "(café)(x)?|$2\\1\\t$$");
    CHECK(equal(&e, "CAFÉ\t$.12\r\ncafé\t$.7"));
    CMD("undo");
    CHECK(parse_editor_command(&e, "replace-regex-all", "café|$9999999999999999") == PARSE_INVALID);
    CHECK(parse_editor_command(&e, "replace-regex-all", "café|${missing}") == PARSE_INVALID);
    CHECK(parse_editor_command(&e, "replace-regex-all", "café|${1") == PARSE_INVALID);
    CHECK(parse_editor_command(&e, "replace-regex-all", "café|\\") == PARSE_INVALID);
    CHECK(equal(&e, src));
    char long_text[513];
    memset(long_text, 'a', 512);
    long_text[512] = 0;
    CHECK(!parse_replace_matches(&e, "café", 5, long_text, true));
    CHECK(parse_buffer_size(v->buffer) == strlen(src) - 10 + 1024);
    CMD("undo");
    CHECK(equal(&e, src));
    parse_alloc_fail_after(1);
    CHECK(parse_editor_command(&e, "replace-all", "café|text") == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(equal(&e, src));
    CMD("toggle-case-fold");
    RUN("search-literal", "café");
    CHECK(v->mark == 10 && !e.search.regex && !e.search.ignore_case);
    CHECK(!strcmp(e.search.previous[0].data, "(café)(x)?"));
    RUN("search-regex", "(?=.)");
    RUN("count-matches", NULL);
    CHECK(!strcmp(e.message.data, "Found 13 matches"));
    CHECK(!parse_editor_replace(&e, 0, strlen(src), "a", 1));
    CHECK(!parse_replace_matches(&e, "^|a", 3, "!", true));
    CHECK(equal(&e, "!!"));
    CHECK(!parse_editor_replace(&e, 0, 2, "aa aa", 5));
    CMD("beginning-of-buffer");
    RUN("search-regex", "a\\Ka");
    CHECK(v->mark == 1);
    RUN("replace-regex", "a\\Ka|b");
    CHECK(equal(&e, "ab aa"));
    CMD("undo");
    CMD("beginning-of-buffer");
    RUN("search-regex", "^|a");
    CMD("find-next");
    CHECK(v->mark == 0 && v->cursor == 1);
    CHECK(!parse_replace_matches(&e, "^|a", 3, "b", false));
    CHECK(equal(&e, "ba aa"));
    CHECK(!parse_editor_replace(&e, 0, 5, "e\xcc\x81", 3));
    RUN("replace-regex-all", "\\p{M}|");
    CHECK(equal(&e, "e"));
    CMD("undo");
    CHECK(equal(&e, "e\xcc\x81"));
    /* Reject a large expansion without invalidating earlier undo history. */
    char *large = parse_alloc(65537);
    CHECK(large);
    memset(large, 'x', 65536);
    large[65536] = 0;
    CHECK(!parse_editor_replace(&e, 0, 3, large, 65536));
    ParseString repl = {0};
    for (int i = 0; i < 256; i++)
        CHECK(!parse_string_append(&repl, "$0", 2));
    CHECK(parse_replace_matches(&e, "x+", 2, repl.data, true) == PARSE_UNSUPPORTED);
    CHECK(equal(&e, large));
    parse_string_destroy(&repl);
    parse_free(large);
    CMD("undo");
    CHECK(equal(&e, "e\xcc\x81"));
    parse_editor_destroy(&e);
    puts("Search and replacement tests passed");
    return 0;
}
