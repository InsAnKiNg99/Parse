#include "store.h"
#include <curl/curl.h>
#include <sodium.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    if (argc < 2 || argc > 3 || !strcmp(argv[1], "--help")) {
        puts("Usage: parse-pkg install NAME | update | remove NAME | list | rollback | show "
             "NAME\nSet PARSE_PACKAGE_DIR, PARSE_REPOSITORY and PARSE_REPO_KEY. No scripts are "
             "executed.");
        return argc == 2 ? 0 : 2;
    }
    if (sodium_init() < 0 || curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
        return 1;
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    ParseString out = {0};
    ParseStatus r =
        pkg_transaction(getenv("PARSE_PACKAGE_DIR"), getenv("PARSE_REPOSITORY"),
                        getenv("PARSE_REPO_KEY"), argv[1], argc > 2 ? argv[2] : NULL, &out);
    if (r)
        fprintf(
            stderr,
            "Package %s failed (%s). Check store, signature, index sequence and dependencies.\n",
            argv[1], parse_status_string(r));
    else if (out.len && (fwrite(out.data, 1, out.len, stdout) != out.len || fflush(stdout)))
        r = PARSE_IO;
    parse_string_destroy(&out);
    curl_global_cleanup();
    return r ? 1 : 0;
}
