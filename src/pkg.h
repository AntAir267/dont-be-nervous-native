// The player's copy of the game: an Xbox 360 STFS package (the LIVE file as downloaded) or a folder
// holding its unpacked files. Paths are the package's own, e.g. "584E07D1/Content/title.xnb".
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct Pkg Pkg;

// Opens PATH (package file or folder). Returns NULL and fills err (if given) on failure.
Pkg *pkg_open(const char *path, char *err, size_t errlen);
void pkg_close(Pkg *p);

// Reads a whole file. Case-insensitive, '/' or '\\' separators. Returns malloc'd data or NULL.
uint8_t *pkg_read(Pkg *p, const char *name, size_t *size);

// Lists files (for tools): calls fn for every file path.
void pkg_list(Pkg *p, void (*fn)(const char *path, size_t size, void *ud), void *ud);
