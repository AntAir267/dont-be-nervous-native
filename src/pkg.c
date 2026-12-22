// STFS (CON/LIVE/PIRS) reader, read-only, and plain-folder access.
// STFS layout [verified 2026-11-18 on the game's LIVE package: work/tools/stfs.py lists and
// extracts all 300 entries, and FNA loads every extracted .xnb]: header size at 0x340, volume
// descriptor at 0x379 (block separation, file table block count/start), 4 KiB blocks after the
// header with hash tables interleaved; file table entries are 0x40 bytes.
#include "pkg.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef struct {
	char path[256];
	uint32_t size, start, blocks;
	int consecutive;
} Entry;

struct Pkg {
	char root[1024];      // folder mode: the folder; empty for a package
	uint8_t *data;        // package mode: the whole file
	size_t data_size;
	uint32_t first;       // address of the first hash table
	int sex;              // 0: one hash table per level ("female"), 1: two
	Entry *entries;
	int count;
};

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t le24(const uint8_t *p) { return p[0] | p[1] << 8 | (uint32_t)p[2] << 16; }
static uint32_t be24(const uint8_t *p) { return (uint32_t)p[0] << 16 | p[1] << 8 | p[2]; }

static uint32_t backing_block(const Pkg *p, uint32_t b)
{
	uint32_t r = (((b + 0xAA) / 0xAA) << p->sex) + b;
	if (b < 0xAA) return r;
	if (b < 0x70E4) return r + (((b + 0x70E4) / 0x70E4) << p->sex);
	return (1u << p->sex) + r + (((b + 0x70E4) / 0x70E4) << p->sex);
}

static size_t block_addr(const Pkg *p, uint32_t b) { return ((size_t)backing_block(p, b) << 12) + p->first; }

static uint32_t level0_hash_block(const Pkg *p, uint32_t b)
{
	static const uint32_t step[2][2] = { { 0xAB, 0x718F }, { 0xAC, 0x723A } };
	if (b < 0xAA) return 0;
	uint32_t n = (b / 0xAA) * step[p->sex][0] + (((b / 0x70E4) + 1) << p->sex);
	if (b / 0x70E4 == 0) return n;
	return n + (1u << p->sex);
}

// Next block of a non-consecutive chain, from the level-0 hash entry. Only one-table ("female")
// packages, which read-only LIVE/PIRS packages are; two-table packages need the active-table bit.
static int next_block(const Pkg *p, uint32_t b, uint32_t *next)
{
	if (p->sex) return 0;
	size_t a = ((size_t)level0_hash_block(p, b) << 12) + p->first + (b % 0xAA) * 0x18;
	if (a + 0x18 > p->data_size) return 0;
	*next = be24(p->data + a + 0x15);
	return 1;
}

// Copies COUNT blocks starting at START into out (out holds count*4096 bytes).
static int read_blocks(const Pkg *p, uint32_t start, uint32_t count, int consecutive, uint8_t *out)
{
	uint32_t b = start;
	for (uint32_t i = 0; i < count; i++) {
		size_t a = block_addr(p, b);
		if (a + 4096 > p->data_size) {
			// The last block of the package may be short.
			if (a >= p->data_size) return 0;
			memcpy(out + (size_t)i * 4096, p->data + a, p->data_size - a);
			memset(out + (size_t)i * 4096 + (p->data_size - a), 0, 4096 - (p->data_size - a));
		} else {
			memcpy(out + (size_t)i * 4096, p->data + a, 4096);
		}
		if (i + 1 < count) {
			if (consecutive) b++;
			else if (!next_block(p, b, &b)) return 0;
		}
	}
	return 1;
}

static uint8_t *slurp(const char *path, size_t *size)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *d = malloc(n > 0 ? (size_t)n : 1);
	if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
	fclose(f);
	if (d && size) *size = (size_t)n;
	return d;
}

static void set_err(char *err, size_t len, const char *msg)
{
	if (err && len) snprintf(err, len, "%s", msg);
}

static Pkg *open_stfs(Pkg *p, char *err, size_t errlen)
{
	const uint8_t *d = p->data;
	if (p->data_size < 0xA000 || (memcmp(d, "LIVE", 4) && memcmp(d, "PIRS", 4) && memcmp(d, "CON ", 4))) {
		set_err(err, errlen, "not an Xbox 360 package (LIVE/PIRS/CON)");
		return NULL;
	}
	uint32_t hdr = be32(d + 0x340);
	const uint8_t *vd = d + 0x379;
	p->sex = (~vd[2]) & 1;
	p->first = (hdr + 0xFFF) & 0xFFFFF000u;
	uint32_t ft_count = vd[3] | vd[4] << 8;
	uint32_t ft_block = le24(vd + 5);
	uint8_t *ft = malloc((size_t)ft_count * 4096);
	if (!ft || !read_blocks(p, ft_block, ft_count, 0, ft)) {
		free(ft);
		set_err(err, errlen, "package file table unreadable");
		return NULL;
	}
	int cap = (int)(ft_count * 4096 / 0x40);
	Entry *raw = calloc((size_t)cap, sizeof *raw);
	int16_t *parent = calloc((size_t)cap, sizeof *parent);
	uint8_t *isdir = calloc((size_t)cap, 1);
	int n = 0;
	for (; n < cap; n++) {
		const uint8_t *e = ft + n * 0x40;
		if (!e[0]) break;
		int flags = e[0x28];
		int len = flags & 0x3F;
		memcpy(raw[n].path, e, (size_t)len);
		raw[n].path[len] = 0;
		raw[n].blocks = le24(e + 0x29);
		raw[n].start = le24(e + 0x2F);
		parent[n] = (int16_t)(e[0x32] << 8 | e[0x33]);
		raw[n].size = be32(e + 0x34);
		raw[n].consecutive = (flags & 0x40) != 0;
		isdir[n] = (flags & 0x80) != 0;
	}
	free(ft);
	p->entries = calloc((size_t)(n ? n : 1), sizeof *p->entries);
	for (int i = 0; i < n; i++) {
		if (isdir[i]) continue;
		Entry *o = &p->entries[p->count++];
		*o = raw[i];
		// Build the full path from the parent chain (depth is small).
		char full[256];
		snprintf(full, sizeof full, "%s", raw[i].path);
		for (int q = parent[i], guard = 0; q >= 0 && q < n && guard < 32; q = parent[q], guard++) {
			char tmp[256];
			if (snprintf(tmp, sizeof tmp, "%s/%s", raw[q].path, full) >= (int)sizeof tmp) {
				full[0] = 0;   // too long to be a real XBLIG path: leave the entry unfindable, not wrong
				break;
			}
			memcpy(full, tmp, sizeof full);
		}
		snprintf(o->path, sizeof o->path, "%s", full);
	}
	free(raw);
	free(parent);
	free(isdir);
	return p;
}

Pkg *pkg_open(const char *path, char *err, size_t errlen)
{
	struct stat st;
	if (stat(path, &st) != 0) {
		set_err(err, errlen, "not found");
		return NULL;
	}
	Pkg *p = calloc(1, sizeof *p);
	if (S_ISDIR(st.st_mode)) {
		snprintf(p->root, sizeof p->root, "%s", path);
		return p;
	}
	p->data = slurp(path, &p->data_size);
	if (!p->data || !open_stfs(p, err, errlen)) {
		if (p->data && err && !err[0]) set_err(err, errlen, "unreadable package");
		pkg_close(p);
		return NULL;
	}
	return p;
}

void pkg_close(Pkg *p)
{
	if (!p) return;
	free(p->data);
	free(p->entries);
	free(p);
}

static int name_eq(const char *a, const char *b)
{
	for (;; a++, b++) {
		char x = *a == '\\' ? '/' : (char)tolower((unsigned char)*a);
		char y = *b == '\\' ? '/' : (char)tolower((unsigned char)*b);
		if (x != y) return 0;
		if (!x) return 1;
	}
}

// Folder mode: resolve each path component case-insensitively.
static int resolve_folder(const char *root, const char *name, char *out, size_t outlen)
{
	char cur[1024];
	snprintf(cur, sizeof cur, "%s", root);
	const char *s = name;
	while (*s) {
		while (*s == '/' || *s == '\\') s++;
		const char *e = s;
		while (*e && *e != '/' && *e != '\\') e++;
		if (e == s) break;
		char part[256];
		snprintf(part, sizeof part, "%.*s", (int)(e - s), s);
		DIR *d = opendir(cur);
		if (!d) return 0;
		struct dirent *de;
		int found = 0;
		while ((de = readdir(d))) {
			if (name_eq(de->d_name, part)) {
				size_t l = strlen(cur);
				snprintf(cur + l, sizeof cur - l, "/%s", de->d_name);
				found = 1;
				break;
			}
		}
		closedir(d);
		if (!found) return 0;
		s = e;
	}
	snprintf(out, outlen, "%s", cur);
	return 1;
}

uint8_t *pkg_read(Pkg *p, const char *name, size_t *size)
{
	if (p->root[0]) {
		char full[1024];
		if (!resolve_folder(p->root, name, full, sizeof full)) return NULL;
		return slurp(full, size);
	}
	for (int i = 0; i < p->count; i++) {
		Entry *e = &p->entries[i];
		if (!name_eq(e->path, name)) continue;
		uint8_t *buf = malloc((size_t)e->blocks * 4096 + 1);
		if (!buf || !read_blocks(p, e->start, e->blocks, e->consecutive, buf)) {
			free(buf);
			return NULL;
		}
		if (size) *size = e->size;
		return buf;
	}
	return NULL;
}

static void list_folder(const char *root, const char *rel, void (*fn)(const char *, size_t, void *), void *ud)
{
	char dir[1024];
	snprintf(dir, sizeof dir, "%s%s%s", root, rel[0] ? "/" : "", rel);
	DIR *d = opendir(dir);
	if (!d) return;
	struct dirent *de;
	while ((de = readdir(d))) {
		if (de->d_name[0] == '.') continue;
		char r[1024], full[2048];
		snprintf(r, sizeof r, "%s%s%s", rel, rel[0] ? "/" : "", de->d_name);
		snprintf(full, sizeof full, "%s/%s", root, r);
		struct stat st;
		if (stat(full, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) list_folder(root, r, fn, ud);
		else fn(r, (size_t)st.st_size, ud);
	}
	closedir(d);
}

void pkg_list(Pkg *p, void (*fn)(const char *path, size_t size, void *ud), void *ud)
{
	if (p->root[0]) {
		list_folder(p->root, "", fn, ud);
		return;
	}
	for (int i = 0; i < p->count; i++) fn(p->entries[i].path, p->entries[i].size, ud);
}
