#ifndef PARSE_EXTENSION_H
#define PARSE_EXTENSION_H
#include <stddef.h>
#define PARSE_EXTENSION_ABI 1u
typedef struct ParseExtensionApi ParseExtensionApi;
/* Zero return means success. This ABI is for fully trusted native code. */
typedef int (*ParseExtensionCommand)(const ParseExtensionApi *api, const char *argument);
struct ParseExtensionApi {
    unsigned abi_version;
    size_t struct_size;
    void *context;
    int (*register_command)(void *context, const char *name, const char *documentation,
                            ParseExtensionCommand fn);
    int (*insert_text)(void *context, const char *utf8, size_t length);
    int (*set_option)(void *context, const char *name, const char *value);
    void (*message)(void *context, const char *text);
    /* Optional ABI 1 tail. Check struct_size before use. Offsets are UTF-8
       bytes at grapheme boundaries. read_bytes writes exactly end-start
       bytes to the caller's storage, without a terminating NUL. */
    size_t (*buffer_size)(void *context);
    size_t (*point_byte)(void *context);
    int (*read_bytes)(void *context, size_t start, size_t end, char *out, size_t capacity);
    int (*select_bytes)(void *context, size_t mark, size_t point);
    int (*replace_bytes)(void *context, size_t start, size_t end, const char *utf8, size_t length);
};
typedef int (*ParseExtensionInit)(const ParseExtensionApi *api);
#endif
