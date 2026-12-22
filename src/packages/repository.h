#ifndef PARSE_REPOSITORY_H
#define PARSE_REPOSITORY_H
#include "parse/package.h"
enum { INDEX_LIMIT = 1024 * 1024, ZIP_LIMIT = 4 * 1024 * 1024, SCRIPT_LIMIT = 2 * 1024 * 1024 };
typedef struct {
    ParseVector catalogue;
    char (*digests)[65];
    int64_t sequence;
} ParseRepository;
ParseStatus pkg_read(const char *path, size_t limit, ParseString *out);
ParseStatus pkg_fetch(const char *base, const char *file, size_t limit, ParseString *out);
bool pkg_hex(const char *text, size_t bytes);
void pkg_hash(const ParseString *s, char hex[65]);
ParseStatus pkg_unpack(const ParseString *archive, const char *digest, ParseString *script);
ParseStatus pkg_verify(ParseRepository *repo, const ParseString *index, const ParseString *sig,
                       const char *key);
void pkg_repository_destroy(ParseRepository *repo);
#endif
