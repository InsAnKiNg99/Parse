#include "repository.h"
#include <archive.h>
#include <archive_entry.h>
#include <sodium.h>
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
static int zip_entry(char *data, size_t cap, size_t *len, const char *path, int count) {
    struct archive *a = archive_write_new();
    CHECK(a);
    CHECK(!archive_write_set_format_zip(a));
    CHECK(!archive_write_open_memory(a, data, cap, len));
    for (int i = 0; i < count; i++) {
        struct archive_entry *e = archive_entry_new();
        archive_entry_set_pathname(e, path);
        archive_entry_set_size(e, 4);
        archive_entry_set_filetype(e, AE_IFREG);
        archive_entry_set_perm(e, 0644);
        CHECK(!archive_write_header(a, e));
        CHECK(archive_write_data(a, "(+ 1", 4) == 4);
        archive_entry_free(e);
    }
    CHECK(!archive_write_close(a));
    archive_write_free(a);
    return 0;
}
int main(void) {
    CHECK(sodium_init() >= 0);
    char bytes[4096], digest[65], pkhex[65], data[512];
    size_t n;
    CHECK(!zip_entry(bytes, sizeof bytes, &n, "main.scm", 1));
    ParseString zip = {bytes, n, 0}, script = {0};
    pkg_hash(&zip, digest);
    CHECK(!pkg_unpack(&zip, digest, &script) && script.len == 4);
    bytes[15] ^= 1;
    CHECK(pkg_unpack(&zip, digest, &script) == PARSE_CONFLICT);
    bytes[15] ^= 1;
    unsigned char pk[crypto_sign_PUBLICKEYBYTES], sk[crypto_sign_SECRETKEYBYTES],
        sig[crypto_sign_BYTES];
    CHECK(!crypto_sign_keypair(pk, sk));
    sodium_bin2hex(pkhex, sizeof pkhex, pk, sizeof pk);
    snprintf(data, sizeof data,
             "sequence=1\n[[packages]]\nname='theme'\nversion='1.0.0'\nsha256='%s'\n", digest);
    ParseString index = {data, strlen(data), 0}, signature = {(char *)sig, sizeof sig, 0},
                out = {0};
    CHECK(!crypto_sign_detached(sig, NULL, (unsigned char *)data, index.len, sk));
    sodium_memzero(sk, sizeof sk);
    ParseRepository repo = {0};
    CHECK(!pkg_verify(&repo, &index, &signature, pkhex) && repo.catalogue.len == 1);
    sig[1] ^= 1;
    CHECK(pkg_verify(&repo, &index, &signature, pkhex) == PARSE_CONFLICT);
    CHECK(pkg_fetch("http://invalid.example", "index.toml", 1024, &out) == PARSE_INVALID);
    CHECK(!zip_entry(bytes, sizeof bytes, &zip.len, "../main.scm", 1));
    pkg_hash(&zip, digest);
    CHECK(pkg_unpack(&zip, digest, &script) == PARSE_INVALID);
    CHECK(!zip_entry(bytes, sizeof bytes, &zip.len, "main.scm", 2));
    pkg_hash(&zip, digest);
    CHECK(pkg_unpack(&zip, digest, &script) == PARSE_INVALID);
    parse_string_destroy(&script);
    pkg_repository_destroy(&repo);
    return 0;
}
