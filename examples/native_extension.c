#include <parse/extension.h>
static int greeting(const ParseExtensionApi *api, const char *arg) {
    (void)arg;
    const char text[] = "Hello from trusted native C!\n";
    return api->insert_text(api->context, text, sizeof(text) - 1);
}
int parse_extension_init(const ParseExtensionApi *api) {
    if (api->abi_version != PARSE_EXTENSION_ABI || api->struct_size < sizeof(*api))
        return 1;
    return api->register_command(api->context, "native-greeting", "Insert a greeting from C",
                                 greeting);
}
