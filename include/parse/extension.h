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
};
typedef int (*ParseExtensionInit)(const ParseExtensionApi *api);
#endif
