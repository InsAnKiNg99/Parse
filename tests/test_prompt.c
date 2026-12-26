#include "prompt_edit.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseString s = {0};
    PromptSelection sel = {0};
    const char *initial = "a👩‍💻e\xcc\x81z";
    CHECK(!prompt_edit(&sel, &s, initial, strlen(initial)));
    prompt_move(&sel, &s, -1, false, false);
    prompt_move(&sel, &s, -1, false, true);
    CHECK(sel.point == 4 && sel.anchor == 1);
    CHECK(!prompt_edit(&sel, &s, "é", 2) && !strcmp(s.data, "a👩‍💻éz"));
    prompt_move(&sel, &s, -1, false, false);
    prompt_move(&sel, &s, -1, false, true);
    CHECK(!prompt_edit(&sel, &s, "", 0) && !strcmp(s.data, "aéz"));
    prompt_move(&sel, &s, -2, false, false);
    prompt_move(&sel, &s, 1, false, true);
    parse_alloc_fail_after(0);
    CHECK(prompt_edit(&sel, &s, "x", 1) == PARSE_NOMEM && !strcmp(s.data, "aéz"));
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(!prompt_edit(&sel, &s, "x", 1) && !strcmp(s.data, "xéz"));
    prompt_move(&sel, &s, 2, false, false);
    prompt_move(&sel, &s, -2, false, true);
    CHECK(!prompt_edit(&sel, &s, "/src/gui.c", 10));
    prompt_move(&sel, &s, -1, true, false);
    CHECK(sel.point == 5);
    prompt_move(&sel, &s, 1, true, true);
    CHECK(!prompt_edit(&sel, &s, "app.c", 5) && !strcmp(s.data, "/src/app.c"));
    CHECK(!parse_string_set(&s, "\xcc\x81x", 3));
    prompt_move(&sel, &s, -2, false, false);
    CHECK(!prompt_edit(&sel, &s, "a", 1) && sel.point == 1 && sel.anchor == 1);
    parse_string_destroy(&s);
    return 0;
}
