// Build program for libtui. Bootstrap it once with
//     cc tools/build.c -o nob
// and it rebuilds itself when this file changes. ./nob --help lists the commands.
//
// Everything it reports goes to stderr: a line per step that ends done, failed
// or skipped with its time, then one summary line. Output is plain when stderr
// is not a terminal, TERM is dumb or CI is set. Exit codes: 0 success, 1 a
// failed step, 2 an unknown command or flag, 130 after Ctrl-C.

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

enum { MAX_ARGS = 256, MAX_SOURCES = 64, PATH_LEN = 1024, LABEL_LEN = 256, LOCK_HASH_LEN = 72 };

static const char USAGE[] = "usage: ./nob [command] [--verbose]\n"
                            "\n"
                            "commands:\n"
                            "  build      library, tests and example with sanitizers in out/debug/ (default)\n"
                            "  test       build, then run the unit tests and compare the snapshots\n"
                            "  check      run the modern-c checker, then test\n"
                            "  ci         check, then compile for every target with zig cc\n"
                            "  graph      print the module include graph as Graphviz DOT to stdout, cycles in red\n"
                            "  bless      build, then rewrite tests/snapshots/ from the example\n"
                            "  clean      remove out/\n"
                            "  hash DIR   print the deps.lock hash of DIR to stdout\n";

static const char *const WARNING_FLAGS[] = {
    "-std=c23", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow", "-Wvla",
    "-Wstrict-prototypes", "-Wimplicit-fallthrough", "-Wno-unused-parameter", "-Iinclude", "-Ideps/libmc/include",
};
static const char *const DEBUG_FLAGS[] = { "-g", "-O0", "-fsanitize=address,undefined", "-fno-omit-frame-pointer" };
// zig cc turns assert off when it optimises; -U turns it back on, since release builds keep it.
static const char *const RELEASE_FLAGS[] = { "-O2", "-UNDEBUG" };
static const char *const LINK_FLAGS[] = { "deps/libmc/out/debug/libmc.a", "-lpthread", "-lm" };

typedef struct {
    const char *name;
    const char *zig_target;
} Target;

static const Target TARGETS[] = {
    { "linux-x86_64", "x86_64-linux-gnu" },
    { "linux-aarch64", "aarch64-linux-gnu" },
    { "macos-aarch64", "aarch64-macos" },
};

// Snapshot is one run of the example without a terminal and the screen it must print.
typedef struct {
    const char *golden;
    const char *args[24];
} Snapshot;

static const Snapshot SNAPSHOTS[] = {
    { "tests/snapshots/80x24.txt", { "--snapshot", "80x24" } },
    { "tests/snapshots/60x15.txt", { "--snapshot", "60x15" } },
    { "tests/snapshots/40x10.txt", { "--snapshot", "40x10" } },
    { "tests/snapshots/help.txt", { "--snapshot", "80x24", "key:?" } },
    { "tests/snapshots/finder.txt", { "--snapshot", "80x24", "key:/", "key:1", "key:2" } },
    { "tests/snapshots/theme.txt", { "--snapshot", "80x24", "key:t" } },
    { "tests/snapshots/acceptance.txt",
      { "--snapshot", "80x24", "key:j", "key:j", "key:down", "click:40,6", "key:z", "click:40,6", "key:z", "key:m",
        "key:?", "key:tab", "resize:60x15", "resize:40x10", "resize:80x24", "key:esc" } },
};

// ---- reporting ----

typedef struct {
    bool live; // steps redraw in place
    bool color;
    bool verbose;
    const char *command;
    double started;
} Report;

typedef struct {
    Report *report;
    char label[LABEL_LEN];
    double started;
} Step;

typedef enum { STEP_DONE, STEP_FAILED, STEP_SKIPPED } Outcome;

static double now_seconds(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (double)time.tv_sec + (double)time.tv_nsec / 1e9;
}

static const char *paint(const Report *report, const char *code)
{
    return report->color ? code : "";
}

static void step_show(const Step *step)
{
    if (step->report->live) {
        fprintf(stderr, "\r\x1b[2K  %s…%s %s", paint(step->report, "\x1b[2m"), paint(step->report, "\x1b[0m"),
                step->label);
        fflush(stderr);
    }
}

[[gnu::format(printf, 2, 3)]] static Step step_start(Report *report, const char *format, ...)
{
    Step step = { .report = report, .started = now_seconds() };
    va_list args;
    va_start(args, format);
    vsnprintf(step.label, sizeof step.label, format, args);
    va_end(args);
    step_show(&step);
    return step;
}

[[gnu::format(printf, 2, 3)]] static void step_relabel(Step *step, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(step->label, sizeof step->label, format, args);
    va_end(args);
    step_show(step);
}

static void step_end(const Step *step, Outcome outcome)
{
    const Report *report = step->report;
    static const char *const MARKS[] = { "✓", "✗", "-" };
    static const char *const WORDS[] = { "done", "failed", "skipped" };
    static const char *const COLORS[] = { "\x1b[32m", "\x1b[31m", "\x1b[2m" };
    double seconds = now_seconds() - step->started;
    if (report->live) {
        fprintf(stderr, "\r\x1b[2K  %s%s%s %s %s%.1fs%s\n", paint(report, COLORS[outcome]), MARKS[outcome],
                paint(report, "\x1b[0m"), step->label, paint(report, "\x1b[2m"), seconds, paint(report, "\x1b[0m"));
    } else {
        fprintf(stderr, "%s %s (%.1fs)\n", WORDS[outcome], step->label, seconds);
    }
}

static void print_file(const char *path)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return;
    }
    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, file)) > 0) {
        fwrite(chunk, 1, n, stderr);
    }
    fclose(file);
}

typedef struct {
    const char *items[MAX_ARGS];
    size_t count;
} Command;

static void command_text(const Command *command, char *out, size_t size)
{
    size_t at = 0;
    out[0] = '\0';
    for (size_t i = 0; i < command->count && at < size; i++) {
        at += (size_t)snprintf(out + at, size - at, "%s%s", i == 0 ? "" : " ", command->items[i]);
    }
}

// step_fail ends the step and the run: it prints log whole, the command that
// failed and what to do next, then exits with 1.
static void step_fail(const Step *step, const char *log, const Command *command, const char *hint)
{
    step_end(step, STEP_FAILED);
    if (log != NULL) {
        print_file(log);
    }
    if (command != NULL) {
        char text[4096];
        command_text(command, text, sizeof text);
        fprintf(stderr, "\ncommand: %s\n", text);
    }
    if (hint != NULL) {
        fprintf(stderr, "%s\n", hint);
    }
    fprintf(stderr, "%s%s failed%s\n", paint(step->report, "\x1b[31m"), step->report->command,
            paint(step->report, "\x1b[0m"));
    exit(1);
}

// ---- commands ----

static void command_push(Command *command, const char *item)
{
    if (command->count + 1 >= MAX_ARGS) {
        fprintf(stderr, "nob: too many arguments\n");
        exit(1);
    }
    command->items[command->count++] = item;
    command->items[command->count] = NULL;
}

static void command_push_all(Command *command, const char *const *items, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        command_push(command, items[i]);
    }
}

// run runs command with its stdout and stderr in log, or in nob's stderr when
// log is NULL, and returns its exit status. Ctrl-C reaches the command, since
// it shares the terminal, and nob exits with 130 once the command has stopped.
static int run(const Report *report, const Command *command, const char *log)
{
    if (report->verbose) {
        char text[4096];
        command_text(command, text, sizeof text);
        fprintf(stderr, "%s%s%s\n", paint(report, "\x1b[2m"), text, paint(report, "\x1b[0m"));
    }
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (log != NULL) {
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
    } else {
        posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
    }
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t interrupt;
    sigemptyset(&interrupt);
    sigaddset(&interrupt, SIGINT);
    posix_spawnattr_setsigdefault(&attributes, &interrupt);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
    pid_t pid;
    int rc = posix_spawnp(&pid, command->items[0], &actions, &attributes, (char *const *)command->items, environ);
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    if (rc != 0) {
        if (log != NULL) {
            FILE *file = fopen(log, "w");
            if (file != NULL) {
                fprintf(file, "cannot run %s: %s\n", command->items[0], strerror(rc));
                fclose(file);
            }
        }
        return 127;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGINT) {
        fprintf(stderr, "%sinterrupted\n", report->live ? "\n" : "");
        exit(130);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

// run_step runs command for step and fails the run when it fails.
static void run_step(const Step *step, const Command *command, const char *log, const char *hint)
{
    if (run(step->report, command, log) != 0) {
        step_fail(step, log, command, hint);
    }
}

// ---- files ----

static void mkdir_p(const char *path)
{
    char buffer[PATH_LEN];
    snprintf(buffer, sizeof buffer, "%s", path);
    for (char *p = buffer + 1; *p != '\0'; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buffer, 0755);
            *p = '/';
        }
    }
    mkdir(buffer, 0755);
}

static time_t mtime_of(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 ? st.st_mtime : 0;
}

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

typedef struct {
    char items[MAX_SOURCES][PATH_LEN];
    size_t count;
} FileList;

static int compare_names(const void *a, const void *b)
{
    return strcmp(a, b);
}

// list_files lists directory/*extension, sorted.
static void list_files(FileList *list, const char *directory, const char *extension)
{
    DIR *dir = opendir(directory);
    struct dirent *entry;
    while (dir != NULL && (entry = readdir(dir)) != NULL) {
        size_t len = strlen(entry->d_name);
        size_t ext = strlen(extension);
        if (len > ext && strcmp(entry->d_name + len - ext, extension) == 0 && list->count < MAX_SOURCES) {
            snprintf(list->items[list->count++], PATH_LEN, "%s/%s", directory, entry->d_name);
        }
    }
    if (dir != NULL) {
        closedir(dir);
    }
    qsort(list->items, list->count, PATH_LEN, compare_names);
}

static bool same_bytes(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb");
    FILE *fb = fopen(b, "rb");
    bool same = fa != NULL && fb != NULL;
    while (same) {
        int ca = fgetc(fa);
        int cb = fgetc(fb);
        same = ca == cb;
        if (ca == EOF || cb == EOF) {
            break;
        }
    }
    if (fa != NULL) {
        fclose(fa);
    }
    if (fb != NULL) {
        fclose(fb);
    }
    return same;
}

static bool file_holds(const char *path, const char *text)
{
    FILE *file = fopen(path, "r");
    if (file == NULL) {
        return false;
    }
    char buffer[8192];
    size_t n = fread(buffer, 1, sizeof buffer - 1, file);
    fclose(file);
    buffer[n] = '\0';
    return strcmp(buffer, text) == 0;
}

static void write_text(const char *path, const char *text)
{
    FILE *file = fopen(path, "w");
    if (file != NULL) {
        fputs(text, file);
        fclose(file);
    }
}

// ---- dependency hash ----

// deps.lock pins libmc by the `modern-c hash` of its directory: SHA-256 over
// each file's relative path, a NUL, the hex SHA-256 of its content and a
// newline, in byte order of path, skipping .DS_Store and, at the top, .git and
// what libmc's own build creates, deps/, out/ and nob. This copy of SHA-256 is
// libmc's, since this program builds libmc and cannot link it.

enum { SHA256_LEN = 32, SHA256_BLOCK_LEN = 64, SHA256_HEX_LEN = 2 * SHA256_LEN };

typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t buffer[SHA256_BLOCK_LEN];
    size_t buffered;
} Sha256;

static const uint32_t SHA256_ROUND_CONSTANTS[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static uint32_t rotate_right(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

static void sha256_transform(Sha256 *hash, const uint8_t block[SHA256_BLOCK_LEN])
{
    uint32_t w[64];
    for (size_t i = 0; i < 16; i++) {
        w[i] = (uint32_t)block[i * 4] << 24 | (uint32_t)block[i * 4 + 1] << 16 | (uint32_t)block[i * 4 + 2] << 8 |
               block[i * 4 + 3];
    }
    for (size_t i = 16; i < 64; i++) {
        uint32_t s0 = rotate_right(w[i - 15], 7) ^ rotate_right(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotate_right(w[i - 2], 17) ^ rotate_right(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t v[8];
    memcpy(v, hash->state, sizeof v);
    for (size_t i = 0; i < 64; i++) {
        uint32_t s1 = rotate_right(v[4], 6) ^ rotate_right(v[4], 11) ^ rotate_right(v[4], 25);
        uint32_t choice = (v[4] & v[5]) ^ (~v[4] & v[6]);
        uint32_t t1 = v[7] + s1 + choice + SHA256_ROUND_CONSTANTS[i] + w[i];
        uint32_t s0 = rotate_right(v[0], 2) ^ rotate_right(v[0], 13) ^ rotate_right(v[0], 22);
        uint32_t majority = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += t1;
        v[0] = t1 + s0 + majority;
    }
    for (size_t i = 0; i < 8; i++) {
        hash->state[i] += v[i];
    }
}

static void sha256_init(Sha256 *hash)
{
    static const uint32_t initial[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    memcpy(hash->state, initial, sizeof initial);
    hash->length = 0;
    hash->buffered = 0;
}

static void sha256_update(Sha256 *hash, const void *data, size_t len)
{
    const uint8_t *bytes = data;
    hash->length += len;
    while (len > 0) {
        size_t take = SHA256_BLOCK_LEN - hash->buffered < len ? SHA256_BLOCK_LEN - hash->buffered : len;
        memcpy(hash->buffer + hash->buffered, bytes, take);
        hash->buffered += take;
        bytes += take;
        len -= take;
        if (hash->buffered == SHA256_BLOCK_LEN) {
            sha256_transform(hash, hash->buffer);
            hash->buffered = 0;
        }
    }
}

static void sha256_final_hex(Sha256 *hash, char hex[SHA256_HEX_LEN + 1])
{
    uint64_t bits = hash->length * 8;
    uint8_t padding[SHA256_BLOCK_LEN + 8] = { 0x80 };
    size_t pad_len = hash->buffered < 56 ? 56 - hash->buffered : SHA256_BLOCK_LEN + 56 - hash->buffered;
    for (size_t i = 0; i < 8; i++) {
        padding[pad_len + i] = (uint8_t)(bits >> (56 - i * 8));
    }
    sha256_update(hash, padding, pad_len + 8);
    for (size_t i = 0; i < 8; i++) {
        snprintf(hex + i * 8, 9, "%08x", hash->state[i]);
    }
}

static bool hash_file(const char *path, char hex[SHA256_HEX_LEN + 1])
{
    FILE *file = fopen(path, "rb");
    if (file == NULL) {
        return false;
    }
    Sha256 hash;
    sha256_init(&hash);
    uint8_t chunk[16384];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, file)) > 0) {
        sha256_update(&hash, chunk, n);
    }
    fclose(file);
    sha256_final_hex(&hash, hex);
    return true;
}

typedef struct {
    char **items;
    size_t count;
    size_t capacity;
} PathList;

static void path_list_add(PathList *list, const char *path)
{
    if (list->count == list->capacity) {
        list->capacity = list->capacity == 0 ? 256 : list->capacity * 2;
        list->items = realloc(list->items, list->capacity * sizeof *list->items);
    }
    if (list->items == NULL || (list->items[list->count] = strdup(path)) == NULL) {
        fprintf(stderr, "nob: out of memory\n");
        exit(1);
    }
    list->count++;
}

static void list_tree(PathList *list, const char *root, const char *relative)
{
    static const char *const SKIPPED_AT_TOP[] = { ".git", "deps", "out", "nob" };
    char directory[PATH_LEN];
    snprintf(directory, sizeof directory, "%s/%s", root, relative);
    DIR *dir = opendir(directory);
    struct dirent *entry;
    while (dir != NULL && (entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;
        bool skipped = strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || strcmp(name, ".DS_Store") == 0;
        for (size_t i = 0; relative[0] == '\0' && i < sizeof SKIPPED_AT_TOP / sizeof *SKIPPED_AT_TOP; i++) {
            skipped = skipped || strcmp(name, SKIPPED_AT_TOP[i]) == 0;
        }
        if (skipped) {
            continue;
        }
        char child[PATH_LEN];
        snprintf(child, sizeof child, "%s%s%s", relative, relative[0] == '\0' ? "" : "/", name);
        char path[PATH_LEN];
        snprintf(path, sizeof path, "%s/%s", root, child);
        struct stat st;
        if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            list_tree(list, root, child);
        } else if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            path_list_add(list, child);
        }
    }
    if (dir != NULL) {
        closedir(dir);
    }
}

static int compare_paths(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// tree_hash stores the deps.lock hash of root; a missing root hashes as an empty one.
static void tree_hash(const char *root, char out[LOCK_HASH_LEN])
{
    PathList files = { 0 };
    list_tree(&files, root, "");
    qsort(files.items, files.count, sizeof *files.items, compare_paths);
    Sha256 hash;
    sha256_init(&hash);
    for (size_t i = 0; i < files.count; i++) {
        char path[PATH_LEN];
        snprintf(path, sizeof path, "%s/%s", root, files.items[i]);
        char file_hex[SHA256_HEX_LEN + 1] = { 0 };
        hash_file(path, file_hex);
        sha256_update(&hash, files.items[i], strlen(files.items[i]) + 1);
        sha256_update(&hash, file_hex, SHA256_HEX_LEN);
        sha256_update(&hash, "\n", 1);
        free(files.items[i]);
    }
    free(files.items);
    char hex[SHA256_HEX_LEN + 1];
    sha256_final_hex(&hash, hex);
    snprintf(out, LOCK_HASH_LEN, "sha256:%s", hex);
}

// ---- libmc ----

typedef struct {
    char name[128];
    char version[128];
    char url[PATH_LEN];
    char hash[LOCK_HASH_LEN];
} Locked;

// read_lock reads the deps.lock line of name, or fails step.
static Locked read_lock(const Step *step, const char *name)
{
    FILE *lock = fopen("deps.lock", "r");
    char line[2 * PATH_LEN];
    Locked locked = { 0 };
    while (lock != NULL && fgets(line, sizeof line, lock) != NULL) {
        if (line[0] != '#' && sscanf(line, "%127s %127s %1023s %71s", locked.name, locked.version, locked.url,
                                     locked.hash) == 4 &&
            strcmp(locked.name, name) == 0) {
            fclose(lock);
            return locked;
        }
    }
    if (lock != NULL) {
        fclose(lock);
    }
    step_fail(step, NULL, NULL, "deps.lock needs a line: <name> <version> <url> sha256:<hash>");
    return locked;
}

static void remove_tree(const Report *report, const char *path)
{
    Command command = { 0 };
    command_push(&command, "rm");
    command_push(&command, "-rf");
    command_push(&command, path);
    run(report, &command, NULL);
}

// fetch_libmc makes deps/libmc match deps.lock, downloading it when it does not.
static void fetch_libmc(Report *report)
{
    Step step = step_start(report, "Fetch libmc");
    Locked libmc = read_lock(&step, "libmc");
    step_relabel(&step, "Fetch libmc %s", libmc.version);
    char actual[LOCK_HASH_LEN];
    tree_hash("deps/libmc", actual);
    if (strcmp(actual, libmc.hash) == 0) {
        step_end(&step, STEP_SKIPPED);
        return;
    }
    const char *staging = "out/fetch/libmc";
    const char *archive = "out/fetch/libmc.tar.gz";
    const char *log = "out/logs/fetch.log";
    remove_tree(report, staging);
    mkdir_p(staging);
    Command download = { 0 };
    command_push(&download, "curl");
    command_push(&download, "-fsSL");
    command_push(&download, "-o");
    command_push(&download, archive);
    command_push(&download, libmc.url);
    run_step(&step, &download, log, "fetching libmc needs the network and curl");
    Command unpack = { 0 };
    command_push(&unpack, "tar");
    command_push(&unpack, "-xzf");
    command_push(&unpack, archive);
    command_push(&unpack, "-C");
    command_push(&unpack, staging);
    run_step(&step, &unpack, log, NULL);

    DIR *dir = opendir(staging);
    struct dirent *entry;
    char unpacked[PATH_LEN] = { 0 };
    size_t count = 0;
    while (dir != NULL && (entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] != '.') {
            snprintf(unpacked, sizeof unpacked, "%s/%s", staging, entry->d_name);
            count++;
        }
    }
    if (dir != NULL) {
        closedir(dir);
    }
    if (count != 1) {
        step_fail(&step, NULL, NULL, "the archive must hold one top-level directory");
    }
    tree_hash(unpacked, actual);
    if (strcmp(actual, libmc.hash) != 0) {
        char hint[512];
        snprintf(hint, sizeof hint, "%s holds %s,\ndeps.lock says %s", libmc.url, actual, libmc.hash);
        step_fail(&step, NULL, NULL, hint);
    }
    mkdir_p("deps");
    remove_tree(report, "deps/libmc");
    if (rename(unpacked, "deps/libmc") != 0) {
        step_fail(&step, NULL, NULL, strerror(errno));
    }
    remove_tree(report, "out/fetch");
    step_end(&step, STEP_DONE);
}

// build_libmc runs libmc's own build program, which fetches its dependencies
// and builds deps/libmc/out/debug/libmc.a incrementally.
static void build_libmc(Report *report)
{
    Step step = step_start(report, "Build libmc");
    char root[PATH_LEN];
    char log[PATH_LEN];
    if (getcwd(root, sizeof root) == NULL || chdir("deps/libmc") != 0) {
        step_fail(&step, NULL, NULL, "cannot enter deps/libmc");
    }
    snprintf(log, sizeof log, "%s/out/logs/libmc.log", root);
    Command bootstrap = { 0 };
    command_push(&bootstrap, "cc");
    command_push(&bootstrap, "tools/build.c");
    command_push(&bootstrap, "-o");
    command_push(&bootstrap, "nob");
    Command build = { 0 };
    command_push(&build, "./nob");
    int status = exists("nob") ? 0 : run(report, &bootstrap, log);
    status = status != 0 ? status : run(report, &build, log);
    if (chdir(root) != 0 || status != 0) {
        step_fail(&step, log, status != 0 ? &build : NULL, NULL);
    }
    step_end(&step, STEP_DONE);
}

// ---- libtui ----

// Config is one way of compiling: the host's compiler with sanitizers, or zig
// cc for a target with optimisation.
typedef struct {
    const char *out_dir;
    const Target *target; // NULL for the host
} Config;

static void push_compiler(Command *command, const Report *report, const Config *config)
{
    if (config->target != NULL) {
        command_push(command, "zig");
        command_push(command, "cc");
        command_push(command, "-target");
        command_push(command, config->target->zig_target);
    } else {
        const char *cc = getenv("CC");
        command_push(command, cc != NULL && cc[0] != '\0' ? cc : "cc");
    }
    command_push_all(command, WARNING_FLAGS, sizeof WARNING_FLAGS / sizeof *WARNING_FLAGS);
    if (config->target != NULL) {
        command_push_all(command, RELEASE_FLAGS, sizeof RELEASE_FLAGS / sizeof *RELEASE_FLAGS);
    } else {
        command_push_all(command, DEBUG_FLAGS, sizeof DEBUG_FLAGS / sizeof *DEBUG_FLAGS);
    }
    if (report->color) {
        command_push(command, "-fdiagnostics-color=always");
    }
}

// newest_input is the newest header the sources include, or deps.lock, which
// pins libmc's headers.
static time_t newest_input(void)
{
    FileList headers = { 0 };
    list_files(&headers, "include/tui", ".h");
    list_files(&headers, "src", ".h");
    time_t newest = mtime_of("deps.lock");
    for (size_t i = 0; i < headers.count; i++) {
        time_t t = mtime_of(headers.items[i]);
        newest = t > newest ? t : newest;
    }
    return newest;
}

static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

// compile_library compiles each src/*.c that changed into <out>/obj and
// archives them as <out>/libtui.a. A changed compile command recompiles all.
static void compile_library(Report *report, const Config *config)
{
    FileList sources = { 0 };
    list_files(&sources, "src", ".c");
    char obj_dir[PATH_LEN];
    snprintf(obj_dir, sizeof obj_dir, "%s/obj", config->out_dir);
    mkdir_p(obj_dir);

    Command prefix = { 0 };
    push_compiler(&prefix, report, config);
    char flags[8192];
    command_text(&prefix, flags, sizeof flags);
    char flags_path[PATH_LEN];
    snprintf(flags_path, sizeof flags_path, "%s/flags", config->out_dir);
    bool same_flags = file_holds(flags_path, flags);
    time_t headers = newest_input();

    const char *suffix = config->target != NULL ? config->target->name : "";
    const char *joiner = config->target != NULL ? " for " : "";
    Step step = step_start(report, "Compile libtui%s%s 0/%zu", joiner, suffix, sources.count);
    FileList objects = { 0 };
    bool changed = false;
    for (size_t i = 0; i < sources.count; i++) {
        char *object = objects.items[objects.count++];
        snprintf(object, PATH_LEN, "%s/%.*s.o", obj_dir, (int)strlen(base_name(sources.items[i])) - 2,
                 base_name(sources.items[i]));
        time_t built = mtime_of(object);
        if (same_flags && built >= mtime_of(sources.items[i]) && built >= headers) {
            continue;
        }
        char log[PATH_LEN];
        snprintf(log, sizeof log, "out/logs/%s.log", base_name(object));
        Command command = prefix;
        command_push(&command, "-c");
        command_push(&command, sources.items[i]);
        command_push(&command, "-o");
        command_push(&command, object);
        step_relabel(&step, "Compile libtui%s%s %zu/%zu", joiner, suffix, i + 1, sources.count);
        run_step(&step, &command, log, NULL);
        changed = true;
    }
    write_text(flags_path, flags);
    step_relabel(&step, "Compile libtui%s%s %zu/%zu", joiner, suffix, sources.count, sources.count);

    char library[PATH_LEN];
    snprintf(library, sizeof library, "%s/libtui.a", config->out_dir);
    if (!changed && exists(library)) {
        step_end(&step, STEP_SKIPPED);
        return;
    }
    remove(library);
    Command archive = { 0 };
    if (config->target != NULL) {
        command_push(&archive, "zig");
    }
    command_push(&archive, "ar");
    command_push(&archive, "rcs");
    command_push(&archive, library);
    for (size_t i = 0; i < objects.count; i++) {
        command_push(&archive, objects.items[i]);
    }
    run_step(&step, &archive, "out/logs/archive.log", NULL);
    step_end(&step, STEP_DONE);
}

// link_program compiles the one translation unit source with libtui and libmc into out/debug/name.
static void link_program(Report *report, const Config *config, const char *source, const char *name)
{
    Step step = step_start(report, "Link %s", name);
    char binary[PATH_LEN];
    char library[PATH_LEN];
    char log[PATH_LEN];
    snprintf(binary, sizeof binary, "%s/%s", config->out_dir, name);
    snprintf(library, sizeof library, "%s/libtui.a", config->out_dir);
    snprintf(log, sizeof log, "out/logs/%s.log", name);
    Command command = { 0 };
    push_compiler(&command, report, config);
    command_push(&command, source);
    command_push(&command, library);
    command_push_all(&command, LINK_FLAGS, sizeof LINK_FLAGS / sizeof *LINK_FLAGS);
    command_push(&command, "-o");
    command_push(&command, binary);
    run_step(&step, &command, log, NULL);
    step_end(&step, STEP_DONE);
}

static const Config HOST = { "out/debug", NULL };

static void build(Report *report)
{
    mkdir_p("out/logs");
    fetch_libmc(report);
    build_libmc(report);
    compile_library(report, &HOST);
    link_program(report, &HOST, "tests/main.c", "tests");
    link_program(report, &HOST, "examples/layers.c", "layers");
}

static void run_unit_tests(Report *report)
{
    Step step = step_start(report, "Run unit tests");
    Command command = { 0 };
    command_push(&command, "out/debug/tests");
    run_step(&step, &command, "out/logs/unit-tests.log", NULL);
    step_end(&step, STEP_DONE);
}

// copy_file writes the bytes of from to to, or appends them with mode "a",
// and reports whether it could open both.
static bool copy_file(const char *from, const char *to, const char *mode)
{
    FILE *in = fopen(from, "rb");
    FILE *out = fopen(to, mode);
    bool opened = in != NULL && out != NULL;
    char chunk[4096];
    size_t n;
    while (in != NULL && out != NULL && (n = fread(chunk, 1, sizeof chunk, in)) > 0) {
        fwrite(chunk, 1, n, out);
    }
    if (in != NULL) {
        fclose(in);
    }
    if (out != NULL) {
        fclose(out);
    }
    return opened;
}

// run_snapshots runs the example for each snapshot; with bless it rewrites the
// golden files, else it compares against them and fails with their diffs.
static void run_snapshots(Report *report, bool bless)
{
    size_t total = sizeof SNAPSHOTS / sizeof *SNAPSHOTS;
    const char *verb = bless ? "Bless" : "Compare";
    Step step = step_start(report, "%s snapshots 0/%zu", verb, total);
    mkdir_p("out/debug/snapshots");
    mkdir_p("tests/snapshots");
    const char *diffs = "out/logs/snapshots.diff";
    remove(diffs);
    size_t failed = 0;
    for (size_t i = 0; i < total; i++) {
        const Snapshot *snapshot = &SNAPSHOTS[i];
        char output[PATH_LEN];
        snprintf(output, sizeof output, "out/debug/snapshots/%s", base_name(snapshot->golden));
        Command command = { 0 };
        command_push(&command, "out/debug/layers");
        for (size_t a = 0; snapshot->args[a] != NULL; a++) {
            command_push(&command, snapshot->args[a]);
        }
        step_relabel(&step, "%s snapshots %zu/%zu", verb, i + 1, total);
        run_step(&step, &command, output, NULL);
        if (bless) {
            if (!copy_file(output, snapshot->golden, "w")) {
                step_fail(&step, NULL, NULL, snapshot->golden);
            }
        } else if (!same_bytes(output, snapshot->golden)) {
            failed++;
            Command diff = { 0 };
            command_push(&diff, "diff");
            command_push(&diff, "-u");
            command_push(&diff, snapshot->golden);
            command_push(&diff, output);
            const char *one = "out/logs/snapshot.diff";
            run(report, &diff, one);
            copy_file(one, diffs, "a");
        }
    }
    if (failed > 0) {
        char hint[256];
        snprintf(hint, sizeof hint, "%zu of %zu snapshots differ; once the change is right, ./nob bless rewrites them",
                 failed, total);
        step_fail(&step, diffs, NULL, hint);
    }
    step_end(&step, STEP_DONE);
}

static void checker_path(char path[PATH_LEN])
{
    const char *home = getenv("HOME");
    snprintf(path, PATH_LEN, "%s/.agents/tools/modern-c/modern-c", home == NULL ? "" : home);
}

static void check_contract(Report *report)
{
    Step step = step_start(report, "Check modern-c contract");
    char checker[PATH_LEN];
    checker_path(checker);
    Command command = { 0 };
    command_push(&command, "ruby");
    command_push(&command, checker);
    command_push(&command, "check");
    command_push(&command, ".");
    run_step(&step, &command, "out/logs/check.log", "the check needs Ruby and the modern-c checker");
    step_end(&step, STEP_DONE);
}

// print_graph becomes the checker printing the module graph, so the graph is
// all that reaches stdout.
static int print_graph(void)
{
    char checker[PATH_LEN];
    checker_path(checker);
    char *const command[] = { "ruby", checker, "graph", ".", NULL };
    execvp(command[0], command);
    fprintf(stderr, "nob: cannot run ruby: %s; the graph needs Ruby and the modern-c checker\n", strerror(errno));
    return 1;
}

// cross_compile compiles libtui.a and the example for target, without linking:
// that would need libmc built for every target too.
static void cross_compile(Report *report, const Target *target)
{
    char out_dir[PATH_LEN];
    snprintf(out_dir, sizeof out_dir, "out/%s", target->name);
    Config config = { out_dir, target };
    compile_library(report, &config);
    Step step = step_start(report, "Compile layers for %s", target->name);
    char object[PATH_LEN];
    snprintf(object, sizeof object, "%s/layers.o", out_dir);
    Command command = { 0 };
    push_compiler(&command, report, &config);
    command_push(&command, "-c");
    command_push(&command, "examples/layers.c");
    command_push(&command, "-o");
    command_push(&command, object);
    run_step(&step, &command, "out/logs/cross.log", "cross builds need zig 0.15.2 on PATH, as mise.toml pins");
    step_end(&step, STEP_DONE);
}

static void rebuild_self_if_needed(char **argv)
{
    if (mtime_of("tools/build.c") <= mtime_of(argv[0])) {
        return;
    }
    fprintf(stderr, "nob: rebuilding itself\n");
    pid_t pid;
    char *const command[] = { "cc", "tools/build.c", "-o", argv[0], NULL };
    int status = 0;
    if (posix_spawnp(&pid, "cc", NULL, NULL, command, environ) != 0 || waitpid(pid, &status, 0) < 0 ||
        !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "nob: cannot rebuild itself; run: cc tools/build.c -o nob\n");
        exit(1);
    }
    execv(argv[0], argv);
    fprintf(stderr, "nob: cannot restart: %s\n", strerror(errno));
    exit(1);
}

static bool env_set(const char *name)
{
    const char *value = getenv(name);
    return value != NULL && value[0] != '\0';
}

int main(int argc, char **argv)
{
    rebuild_self_if_needed(argv);
    signal(SIGINT, SIG_IGN);

    Report report = { .command = "build", .started = now_seconds() };
    const char *operand = NULL;
    bool command_given = false;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(USAGE, stdout);
            return 0;
        }
        if (strcmp(argv[i], "--verbose") == 0) {
            report.verbose = true;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "nob: unknown flag %s\n\n%s", argv[i], USAGE);
            return 2;
        } else if (!command_given) {
            report.command = argv[i];
            command_given = true;
        } else if (operand == NULL) {
            operand = argv[i];
        } else {
            fprintf(stderr, "nob: unexpected argument %s\n\n%s", argv[i], USAGE);
            return 2;
        }
    }
    const char *term = getenv("TERM");
    report.live = isatty(STDERR_FILENO) && !(term != NULL && strcmp(term, "dumb") == 0) && !env_set("CI");
    const char *force = getenv("FORCE_COLOR");
    report.color = force != NULL ? strcmp(force, "0") != 0 && strcmp(force, "false") != 0
                                 : !env_set("NO_COLOR") && report.live;

    const char *command = report.command;
    bool takes_operand = strcmp(command, "hash") == 0;
    if (takes_operand != (operand != NULL)) {
        fprintf(stderr, "nob: %s %s\n\n%s", command, takes_operand ? "needs a directory" : "takes no argument", USAGE);
        return 2;
    }
    if (strcmp(command, "hash") == 0) {
        char hash[LOCK_HASH_LEN];
        tree_hash(operand, hash);
        printf("%s\n", hash);
        return 0;
    }
    if (strcmp(command, "graph") == 0) {
        return print_graph();
    }
    if (strcmp(command, "clean") == 0) {
        remove_tree(&report, "out");
    } else if (strcmp(command, "build") == 0) {
        build(&report);
    } else if (strcmp(command, "test") == 0 || strcmp(command, "check") == 0 || strcmp(command, "ci") == 0) {
        build(&report);
        if (strcmp(command, "test") != 0) {
            check_contract(&report);
        }
        run_unit_tests(&report);
        run_snapshots(&report, false);
        for (size_t i = 0; strcmp(command, "ci") == 0 && i < sizeof TARGETS / sizeof *TARGETS; i++) {
            cross_compile(&report, &TARGETS[i]);
        }
    } else if (strcmp(command, "bless") == 0) {
        build(&report);
        run_snapshots(&report, true);
    } else {
        fprintf(stderr, "nob: unknown command %s\n\n%s", command, USAGE);
        return 2;
    }
    fprintf(stderr, "%s%s passed%s in %.1fs\n", paint(&report, "\x1b[32m"), command, paint(&report, "\x1b[0m"),
            now_seconds() - report.started);
    return 0;
}
