#include "parse/package.h"
#include "parse/platform.h"
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    const char *index =
        "[[packages]]\nname = \"a\"\nversion = \"1.0.0\"\ndependencies = [{name=\"b\", "
        "minimum=\"1.0.0\", maximum=\"2.0.0\"}]\n[[packages]]\nname=\"b\"\nversion=\"1.1.0\"\n";
    const char *file = "parse-index-test.toml";
    CHECK(parse_write_file(file, index, strlen(index)) == PARSE_OK);
    ParseString out = {0};
    CHECK(parse_package_plan(file, "a", &out) == PARSE_OK &&
          !strcmp(out.data, "b 1.1.0\na 1.0.0\n"));
    CHECK(parse_package_plan(file, "unknown", &out) == PARSE_CONFLICT);
    parse_string_destroy(&out);
    remove(file);
    puts("Static package index tests passed");
    return 0;
}
