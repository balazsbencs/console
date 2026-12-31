#include "asset_directory.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int rs_asset_directory(const char *override, const char *bank, char **directory) {
    *directory = NULL;
    const char *base = getenv(override);
    const bool explicit_path = base && *base;
    const char *suffix = "";
    if (!explicit_path) {
#ifdef __APPLE__
        base = getenv("HOME");
        suffix = "/Library/Application Support/RetroStudy/";
#else
        base = getenv("XDG_DATA_HOME");
        suffix = "/RetroStudy/";
        if (!base || !*base) {
            base = getenv("HOME");
            suffix = "/.local/share/RetroStudy/";
        }
#endif
    }
    if (!base || !*base)
        return 1;
    const char *name = explicit_path ? "" : bank;
    size_t length = strlen(base) + strlen(suffix) + strlen(name) + 1;
    char *path = malloc(length);
    if (!path)
        return 0;
    snprintf(path, length, "%s%s%s", base, suffix, name);
    struct stat status;
    if (!explicit_path && (stat(path, &status) != 0 || !S_ISDIR(status.st_mode))) {
        free(path);
        return 1;
    }
    *directory = path;
    return 1;
}
