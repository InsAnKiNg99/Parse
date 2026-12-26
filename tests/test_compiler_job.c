#include "parse/platform.h"
#include "parse/services.h"
#include <string.h>

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s (%s) %s\n", __LINE__, #x, job.detail,                     \
                    job.bytes.data ? job.bytes.data : "");                                         \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

static int finish(ParseJob *j) {
    int code = 0;
    for (int i = 0; i < 2000; ++i) {
        if (parse_job_poll(j, &code))
            return code;
        SDL_Delay(5);
    }
    return -999;
}

int main(int argc, char **argv) {
    ParseJob job = {0};
    CHECK(argc >= 2 && SDL_Init(0));
    const char *cc = argv[1], *tcc = argc > 2 ? argv[2] : NULL;
    const char *source = "compiler test/main file.c";
    const char *output = "compiler test/my build";
#ifdef _WIN32
    const char *binary = "compiler test/my build.exe";
#else
    const char *binary = output;
#endif
    const char *good =
        "extern int puts(const char *);\nint main(void){puts(\"C runner passed\");return 7;}\n";
    const char *bad = "int main(void){return missing_name;}\n";
    CHECK(SDL_CreateDirectory("compiler test"));
    CHECK(parse_write_file(source, good, strlen(good)) == PARSE_OK);
    CHECK(parse_job_c(&job, source, NULL, "invalid tool path/not-real", NULL) == PARSE_IO);
    CHECK(strstr(job.detail, "PARSE_CC") && !job.directory.len && !job.process);
    CHECK(parse_job_c(&job, source, NULL, cc, "invalid tool path/not-real") == PARSE_IO);
    CHECK(strstr(job.detail, "PARSE_TCC") && !job.process);
    CHECK(parse_job_c(&job, source, "compiler test/absent/out", cc, NULL) == PARSE_IO);
    CHECK(strstr(job.detail, "directory"));
    CHECK(parse_job_c(&job, source, output, cc, "missing-tcc") == PARSE_OK);
    CHECK(parse_job_c(&job, source, output, cc, NULL) == PARSE_CONFLICT);
    CHECK(finish(&job) == 0 && !job.directory.len);
    CHECK(parse_job_c(&job, source, output, cc, NULL) == PARSE_CONFLICT);
    CHECK(strstr(job.detail, "exists"));
    CHECK(SDL_RemovePath(binary));
    CHECK(parse_job_c(&job, source, output, cc, NULL) == PARSE_OK);
    CHECK(parse_write_file(binary, "untouched", 9) == PARSE_OK);
    CHECK(finish(&job) == -1);
    ParseString file = {0};
    CHECK(parse_read_file(binary, &file) == PARSE_OK && !strcmp(file.data, "untouched"));
    parse_string_destroy(&file);
    CHECK(SDL_RemovePath(binary));

    CHECK(parse_job_c(&job, source, NULL, cc, tcc) == PARSE_OK);
    if (!tcc)
        CHECK(job.compiling &&
              parse_string_set(&file, job.directory.data, job.directory.len) == PARSE_OK);
    CHECK(finish(&job) == 7 && job.bytes.len && strstr(job.bytes.data, "C runner passed"));
    SDL_PathInfo info;
    CHECK(!file.len || !SDL_GetPathInfo(file.data, &info));
    parse_string_destroy(&file);
    CHECK(parse_job_c(&job, source, NULL, NULL, NULL) == PARSE_OK);
    CHECK(finish(&job) == 7 && job.bytes.len && strstr(job.bytes.data, "C runner passed"));
    CHECK(parse_job_c(&job, source, NULL, cc, NULL) == PARSE_OK);
    parse_job_cancel(&job);
    CHECK(finish(&job) != -999 && !job.directory.len &&
          (!job.bytes.len || !strstr(job.bytes.data, "C runner passed")));

    CHECK(parse_write_file(source, bad, strlen(bad)) == PARSE_OK);
    CHECK(parse_job_c(&job, source, NULL, cc, tcc) == PARSE_OK);
    CHECK(finish(&job) != 0 && !job.process && job.bytes.len &&
          strstr(job.bytes.data, "missing_name"));
    CHECK(!job.directory.len);
    CHECK(SDL_RemovePath(source));
    CHECK(SDL_RemovePath("compiler test"));
    parse_job_destroy(&job);
    SDL_Quit();
    puts("C compiler discovery, diagnostics, execution, output protection and cleanup passed");
    return 0;
}
