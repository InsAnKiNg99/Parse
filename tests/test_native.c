#include "parse/native.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s: %s\n", __LINE__, #x, error.data ? error.data : "");      \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(int argc, char **argv) {
    if (argc != 4)
        return 2;
    ParseEditor e;
    ParseNative n;
    ParseString error = {0}, text = {0};
    CHECK(parse_editor_init(&e) == PARSE_OK);
    parse_native_init(&n, &e);
    const char *code =
        "#include <parse/extension.h>\nstatic int hello(const ParseExtensionApi *a,const char "
        "*arg){ (void)arg;return a->insert_text(a->context,\"native!\",7); }\nint "
        "parse_extension_init(const ParseExtensionApi *a){ if(a->abi_version!=1)return 1;return "
        "a->register_command(a->context,\"native-hello\",\"test\",hello); }";
    CHECK(parse_native_compile(&n, argv[1], argv[2], argv[3], code, &error) == PARSE_OK);
    CHECK(parse_editor_command(&e, "native-hello", NULL) == PARSE_OK);
    CHECK(parse_buffer_copy(parse_editor_view(&e)->buffer, 0, 7, &text) == PARSE_OK &&
          !strcmp(text.data, "native!"));
    parse_string_destroy(&text);
    parse_string_destroy(&error);
    parse_native_destroy(&n);
    parse_editor_destroy(&e);
    puts("Trusted libtcc extension test passed");
    return 0;
}
