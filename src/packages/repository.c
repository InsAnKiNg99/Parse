#include "repository.h"
#include "parse/buffer.h"
#include "parse/platform.h"
#include "tomlc17.h"
#include <archive.h>
#include <archive_entry.h>
#include <curl/curl.h>
#include <errno.h>
#include <sodium.h>
#include <stdlib.h>
#include <string.h>

ParseStatus pkg_read(const char *path, size_t limit, ParseString *out) {
    FILE *f = parse_fopen(path, "rb");
    if (!f)
        return errno == ENOENT ? PARSE_NOTFOUND : PARSE_IO;
    char block[16384];
    ParseStatus r = PARSE_OK;
    size_t n;
    while ((n = fread(block, 1, sizeof block, f))) {
        if (n > limit - out->len) {
            r = PARSE_INVALID;
            break;
        }
        r = parse_string_append(out, block, n);
        if (r)
            break;
    }
    if (ferror(f))
        r = PARSE_IO;
    if (fclose(f))
        r = PARSE_IO;
    return r;
}
typedef struct {
    ParseString *out;
    size_t limit;
} Sink;
static size_t receive(char *p, size_t size, size_t count, void *ctx) {
    Sink *s = ctx;
    size_t n;
    if (!parse_mul_size(size, count, &n) || n > s->limit - s->out->len)
        return 0;
    return parse_string_append(s->out, p, n) ? 0 : n;
}
ParseStatus pkg_fetch(const char *base, const char *file, size_t limit, ParseString *out) {
    if (!base || !*base || !file || !out || out->len)
        return PARSE_INVALID;
    bool remote = !strncmp(base, "https://", 8);
    if ((!remote && strstr(base, "://")) || (remote && strpbrk(base, "?#@\r\n")))
        return PARSE_INVALID;
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/%s", base, file);
    if (n < 0 || (size_t)n >= sizeof path)
        return PARSE_INVALID;
    if (!remote)
        return pkg_read(path, limit, out);
    CURL *c = curl_easy_init();
    if (!c)
        return PARSE_IO;
    Sink sink = {out, limit};
    ParseStatus r = PARSE_IO;
#define OPT(k, v)                                                                                  \
    do {                                                                                           \
        if (curl_easy_setopt(c, k, v) != CURLE_OK)                                                 \
            goto done;                                                                             \
    } while (0)
    OPT(CURLOPT_URL, path);
    OPT(CURLOPT_FOLLOWLOCATION, 0L);
    OPT(CURLOPT_PROTOCOLS_STR, "https");
    const char *ca = getenv("PARSE_REPO_CA");
    if (ca && *ca)
        OPT(CURLOPT_CAINFO, ca);
    OPT(CURLOPT_SSL_VERIFYPEER, 1L);
    OPT(CURLOPT_SSL_VERIFYHOST, 2L);
    OPT(CURLOPT_CONNECTTIMEOUT, 10L);
    OPT(CURLOPT_TIMEOUT, 30L);
    OPT(CURLOPT_WRITEFUNCTION, receive);
    OPT(CURLOPT_WRITEDATA, &sink);
    long code = 0;
    if (curl_easy_perform(c) == CURLE_OK &&
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code) == CURLE_OK && code == 200)
        r = PARSE_OK;
done:
    curl_easy_cleanup(c);
    return r;
#undef OPT
}
bool pkg_hex(const char *s, size_t bytes) {
    return s && strlen(s) == bytes * 2 && strspn(s, "0123456789abcdef") == bytes * 2;
}
void pkg_hash(const ParseString *s, char hex[65]) {
    unsigned char digest[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(digest, (const unsigned char *)s->data, s->len);
    sodium_bin2hex(hex, 65, digest, sizeof digest);
}
/* An archive only carries one code entry. No archive path is ever used as a filesystem path. */
ParseStatus pkg_unpack(const ParseString *zip, const char *digest, ParseString *script) {
    if (!zip || !zip->len || zip->len > ZIP_LIMIT || !pkg_hex(digest, 32))
        return PARSE_INVALID;
    char actual[65];
    pkg_hash(zip, actual);
    if (strcmp(actual, digest))
        return PARSE_CONFLICT;
    struct archive *a = archive_read_new();
    if (!a)
        return PARSE_NOMEM;
    ParseStatus r = PARSE_INVALID;
    struct archive_entry *entry = NULL;
    ParseString tmp = {0};
    if (archive_read_support_format_zip_seekable(a) != ARCHIVE_OK ||
        archive_read_open_memory(a, zip->data, zip->len) != ARCHIVE_OK ||
        archive_read_next_header(a, &entry) != ARCHIVE_OK ||
        archive_entry_filetype(entry) != AE_IFREG || archive_entry_symlink(entry) ||
        archive_entry_hardlink(entry) || archive_entry_is_encrypted(entry) ||
        !archive_entry_pathname(entry) || strcmp(archive_entry_pathname(entry), "main.scm") ||
        archive_entry_size(entry) <= 0 || archive_entry_size(entry) > SCRIPT_LIMIT)
        goto done;
    size_t expected = (size_t)archive_entry_size(entry);
    char block[8192];
    la_ssize_t n;
    while ((n = archive_read_data(a, block, sizeof block)) > 0) {
        if ((size_t)n > expected - tmp.len)
            goto done;
        if (parse_string_append(&tmp, block, (size_t)n)) {
            r = PARSE_NOMEM;
            goto done;
        }
    }
    if (n < 0 || tmp.len != expected || !parse_utf8_valid(tmp.data, tmp.len) ||
        archive_read_next_header(a, &entry) != ARCHIVE_EOF)
        goto done;
    parse_string_destroy(script);
    *script = tmp;
    tmp = (ParseString){0};
    r = PARSE_OK;
done:
    parse_string_destroy(&tmp);
    archive_read_free(a);
    return r;
}
void pkg_repository_destroy(ParseRepository *r) {
    parse_free(r->digests);
    parse_package_index_destroy(&r->catalogue);
    *r = (ParseRepository){0};
}
ParseStatus pkg_verify(ParseRepository *repo, const ParseString *index, const ParseString *sig,
                       const char *key) {
    if (!repo || !index || !index->len || index->len > INDEX_LIMIT || !sig ||
        sig->len != crypto_sign_BYTES || !pkg_hex(key, crypto_sign_PUBLICKEYBYTES))
        return PARSE_INVALID;
    unsigned char pk[crypto_sign_PUBLICKEYBYTES];
    if (sodium_hex2bin(pk, sizeof pk, key, strlen(key), NULL, NULL, NULL) ||
        crypto_sign_verify_detached((const unsigned char *)sig->data,
                                    (const unsigned char *)index->data, index->len, pk))
        return PARSE_CONFLICT;
    ParseRepository t = {0};
    parse_vector_init(&t.catalogue, sizeof(ParsePackage));
    ParseStatus r = parse_package_index_parse(index->data, index->len, &t.catalogue);
    if (r)
        return r;
    toml_result_t parsed = toml_parse(index->data, (int)index->len);
    if (!parsed.ok) {
        r = PARSE_INVALID;
        goto done;
    }
    toml_datum_t seq = toml_get(parsed.toptab, "sequence"),
                 arr = toml_get(parsed.toptab, "packages");
    if (seq.type != TOML_INT64 || seq.u.int64 <= 0) {
        r = PARSE_INVALID;
        goto done;
    }
    t.sequence = seq.u.int64;
    t.digests = parse_alloc(sizeof *t.digests * t.catalogue.len);
    if (!t.digests) {
        r = PARSE_NOMEM;
        goto done;
    }
    for (size_t i = 0; i < t.catalogue.len; i++) {
        toml_datum_t h = toml_get(arr.u.arr.elem[i], "sha256");
        if (h.type != TOML_STRING || h.u.str.len != 64 || !pkg_hex(h.u.s, 32)) {
            r = PARSE_INVALID;
            goto done;
        }
        memcpy(t.digests[i], h.u.s, 65);
    }
    pkg_repository_destroy(repo);
    *repo = t;
    t = (ParseRepository){0};
done:
    toml_free(parsed);
    pkg_repository_destroy(&t);
    return r;
}
