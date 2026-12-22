// Minimal ECMA-335 reader: PE sections -> CLI header -> metadata streams (#~, #Strings, #US, #Blob)
// -> Field/MethodDef/MemberRef rows -> IL bodies. Init_Clips is run through a tiny symbolic
// interpreter that understands only the instructions a field-initialising method uses; anything
// else stops it with an error rather than guessing.
// Layout [verified 2026-11-18: REA inspect_managed_artifact on the game's program: metadata v2.0.50727,
// tables Module, TypeRef(81), TypeDef(17), Field(187), MethodDef(69), Param(23), MemberRef(160), ...].
#include "script.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const uint8_t *d;
	size_t n;
	// sections
	int nsec;
	struct { uint32_t va, vsize, raw, rawsize; } sec[16];
	// streams
	const uint8_t *tables, *strings, *us, *blob;
	uint32_t strings_n, us_n, blob_n;
	int str4, guid4, blob4;
	uint32_t rows[64];
	const uint8_t *table_at[64];
	uint32_t row_size[64];
} Meta;

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static const uint8_t *rva(const Meta *m, uint32_t r, uint32_t len)
{
	for (int i = 0; i < m->nsec; i++) {
		uint32_t span = m->sec[i].vsize > m->sec[i].rawsize ? m->sec[i].vsize : m->sec[i].rawsize;
		if (r >= m->sec[i].va && r - m->sec[i].va < span) {
			uint32_t off = m->sec[i].raw + (r - m->sec[i].va);
			if ((size_t)off + len > m->n) return NULL;
			return m->d + off;
		}
	}
	return NULL;
}

// Coded index sizes (ECMA-335 II.24.2.6).
enum { T_MODULE = 0, T_TYPEREF = 1, T_TYPEDEF = 2, T_FIELD = 4, T_METHOD = 6, T_PARAM = 8,
	T_INTERFACEIMPL = 9, T_MEMBERREF = 10, T_MODULEREF = 0x1A, T_TYPESPEC = 0x1B, T_ASSEMBLYREF = 0x23 };

static int idx_size(const Meta *m, int t) { return m->rows[t] < 65536 ? 2 : 4; }

static int coded_size(const Meta *m, const int *tabs, int ntabs, int bits)
{
	uint32_t max = 0;
	for (int i = 0; i < ntabs; i++) if (m->rows[tabs[i]] > max) max = m->rows[tabs[i]];
	return max < (1u << (16 - bits)) ? 2 : 4;
}

static uint32_t rd(const uint8_t **p, int size)
{
	uint32_t v = size == 2 ? le16(*p) : le32(*p);
	*p += size;
	return v;
}

static const char *str_at(const Meta *m, uint32_t off) { return off < m->strings_n ? (const char *)m->strings + off : ""; }

// Compressed unsigned integer (II.23.2).
static uint32_t cuint(const uint8_t **p, const uint8_t *end)
{
	const uint8_t *q = *p;
	if (q >= end) return 0;
	if (!(q[0] & 0x80)) { *p = q + 1; return q[0]; }
	if ((q[0] & 0xC0) == 0x80 && q + 1 < end) { *p = q + 2; return (uint32_t)(q[0] & 0x3F) << 8 | q[1]; }
	if (q + 3 < end) { *p = q + 4; return (uint32_t)(q[0] & 0x1F) << 24 | q[1] << 16 | q[2] << 8 | q[3]; }
	*p = end;
	return 0;
}

static int open_meta(Meta *m, const uint8_t *d, size_t n, char *err, size_t errlen)
{
	memset(m, 0, sizeof *m);
	m->d = d;
	m->n = n;
	if (n < 0x200 || d[0] != 'M' || d[1] != 'Z') { snprintf(err, errlen, "not a program file"); return -1; }
	uint32_t pe = le32(d + 0x3C);
	if (pe + 24 > n || memcmp(d + pe, "PE\0\0", 4)) { snprintf(err, errlen, "no PE header"); return -1; }
	int nsec = le16(d + pe + 6), opt_size = le16(d + pe + 20);
	const uint8_t *opt = d + pe + 24;
	if (le16(opt) != 0x10B || opt_size < 96 + 15 * 8) { snprintf(err, errlen, "not a PE32 .NET program"); return -1; }
	uint32_t cli_rva = le32(opt + 96 + 14 * 8);
	const uint8_t *sh = opt + opt_size;
	m->nsec = nsec > 16 ? 16 : nsec;
	for (int i = 0; i < m->nsec; i++) {
		const uint8_t *s = sh + i * 40;
		if ((size_t)(s + 40 - d) > n) return -1;
		m->sec[i].vsize = le32(s + 8);
		m->sec[i].va = le32(s + 12);
		m->sec[i].rawsize = le32(s + 16);
		m->sec[i].raw = le32(s + 20);
	}
	const uint8_t *cli = rva(m, cli_rva, 72);
	if (!cli) { snprintf(err, errlen, "no CLI header"); return -1; }
	uint32_t md_rva = le32(cli + 8), md_size = le32(cli + 12);
	const uint8_t *md = rva(m, md_rva, md_size);
	if (!md || le32(md) != 0x424A5342) { snprintf(err, errlen, "no metadata"); return -1; }
	uint32_t vlen = le32(md + 12);
	const uint8_t *p = md + 16 + vlen;
	int nstreams = le16(p + 2);
	p += 4;
	for (int i = 0; i < nstreams; i++) {
		uint32_t off = le32(p), size = le32(p + 4);
		const char *name = (const char *)p + 8;
		size_t nl = strnlen(name, 32);
		p += 8 + ((nl + 4) & ~(size_t)3);
		if (off + size > md_size) { snprintf(err, errlen, "bad stream"); return -1; }
		if (!strcmp(name, "#~")) m->tables = md + off;
		else if (!strcmp(name, "#Strings")) { m->strings = md + off; m->strings_n = size; }
		else if (!strcmp(name, "#US")) { m->us = md + off; m->us_n = size; }
		else if (!strcmp(name, "#Blob")) { m->blob = md + off; m->blob_n = size; }
	}
	if (!m->tables || !m->strings || !m->us || !m->blob) { snprintf(err, errlen, "metadata streams missing"); return -1; }
	int heaps = m->tables[6];
	m->str4 = heaps & 1; m->guid4 = (heaps >> 1) & 1; m->blob4 = (heaps >> 2) & 1;
	uint64_t valid = (uint64_t)le32(m->tables + 8) | (uint64_t)le32(m->tables + 12) << 32;
	p = m->tables + 24;
	for (int t = 0; t < 64; t++) if (valid >> t & 1) { m->rows[t] = le32(p); p += 4; }
	int S = m->str4 ? 4 : 2, G = m->guid4 ? 4 : 2, B = m->blob4 ? 4 : 2;
	static const int resolution[] = { T_MODULE, T_MODULEREF, T_ASSEMBLYREF, T_TYPEREF };
	static const int typedeforref[] = { T_TYPEDEF, T_TYPEREF, T_TYPESPEC };
	static const int memberparent[] = { T_TYPEDEF, T_TYPEREF, T_MODULEREF, T_METHOD, T_TYPESPEC };
	// Only the tables up to MemberRef are needed; anything before them must be sized exactly.
	uint32_t size[11] = { 0 };
	size[T_MODULE] = 2 + S + G + G + G;
	size[T_TYPEREF] = coded_size(m, resolution, 4, 2) + S + S;
	size[T_TYPEDEF] = 4 + S + S + coded_size(m, typedeforref, 3, 2) + idx_size(m, T_FIELD) + idx_size(m, T_METHOD);
	size[3] = idx_size(m, T_FIELD);               // FieldPtr
	size[T_FIELD] = 2 + S + B;
	size[5] = idx_size(m, T_METHOD);              // MethodPtr
	size[T_METHOD] = 4 + 2 + 2 + S + B + idx_size(m, T_PARAM);
	size[7] = idx_size(m, T_PARAM);               // ParamPtr
	size[T_PARAM] = 2 + 2 + S;
	size[T_INTERFACEIMPL] = idx_size(m, T_TYPEDEF) + coded_size(m, typedeforref, 3, 2);
	size[T_MEMBERREF] = coded_size(m, memberparent, 5, 3) + S + B;
	for (int t = 0; t <= T_MEMBERREF; t++) {
		m->table_at[t] = p;
		m->row_size[t] = size[t];
		p += (size_t)m->rows[t] * size[t];
	}
	if ((size_t)(p - d) > n) { snprintf(err, errlen, "metadata tables truncated"); return -1; }
	return 0;
}

static const uint8_t *row(const Meta *m, int t, uint32_t r)   // r is 1-based
{
	if (r == 0 || r > m->rows[t]) return NULL;
	return m->table_at[t] + (size_t)(r - 1) * m->row_size[t];
}

static const char *field_name(const Meta *m, uint32_t r)
{
	const uint8_t *p = row(m, T_FIELD, r);
	if (!p) return "";
	p += 2;
	return str_at(m, rd(&p, m->str4 ? 4 : 2));
}

static const char *memberref_name(const Meta *m, uint32_t r, int *nparams)
{
	static const int memberparent[] = { T_TYPEDEF, T_TYPEREF, T_MODULEREF, T_METHOD, T_TYPESPEC };
	const uint8_t *p = row(m, T_MEMBERREF, r);
	if (!p) return "";
	p += coded_size(m, memberparent, 5, 3);
	const char *name = str_at(m, rd(&p, m->str4 ? 4 : 2));
	uint32_t sig = rd(&p, m->blob4 ? 4 : 2);
	if (nparams && sig < m->blob_n) {
		const uint8_t *b = m->blob + sig, *end = m->blob + m->blob_n;
		cuint(&b, end);              // blob length
		uint8_t conv = b < end ? *b++ : 0;
		if (conv & 0x10) cuint(&b, end);   // generic parameter count
		*nparams = (int)cuint(&b, end);
	}
	return name;
}

// Finds a method of the program by name and returns its IL code.
static const uint8_t *method_il(const Meta *m, const char *want, uint32_t *code_size)
{
	for (uint32_t r = 1; r <= m->rows[T_METHOD]; r++) {
		const uint8_t *p = row(m, T_METHOD, r);
		uint32_t mrva = le32(p);
		p += 8;
		const char *name = str_at(m, rd(&p, m->str4 ? 4 : 2));
		if (strcmp(name, want) || !mrva) continue;
		const uint8_t *h = rva(m, mrva, 1);
		if (!h) return NULL;
		if ((h[0] & 3) == 2) {
			*code_size = h[0] >> 2;
			return rva(m, mrva + 1, *code_size);
		}
		const uint8_t *fat = rva(m, mrva, 12);
		if (!fat || (fat[0] & 3) != 3) return NULL;
		*code_size = le32(fat + 4);
		uint32_t hsize = (uint32_t)(fat[1] >> 4) * 4;
		return rva(m, mrva + hsize, *code_size);
	}
	return NULL;
}

// #US string -> UTF-8 (malloc'd).
static char *user_string(const Meta *m, uint32_t off)
{
	if (off >= m->us_n) return NULL;
	const uint8_t *p = m->us + off, *end = m->us + m->us_n;
	uint32_t len = cuint(&p, end);
	if (p + len > end) return NULL;
	uint32_t units = len / 2;
	char *o = malloc((size_t)units * 3 + 1), *q = o;
	for (uint32_t i = 0; i < units; i++) {
		uint32_t c = le16(p + i * 2);
		if (c < 0x80) *q++ = (char)c;
		else if (c < 0x800) { *q++ = (char)(0xC0 | c >> 6); *q++ = (char)(0x80 | (c & 63)); }
		else { *q++ = (char)(0xE0 | c >> 12); *q++ = (char)(0x80 | ((c >> 6) & 63)); *q++ = (char)(0x80 | (c & 63)); }
	}
	*q = 0;
	return o;
}

// --- Init_Clips interpreter ---

enum { V_INT, V_STR, V_THIS, V_GIRLS, V_GIRL, V_CLIPS, V_CLIP, V_OPAQUE };
typedef struct { int kind, a, b; char *s; } Val;

static char *concat(char **parts, int n)
{
	size_t len = 1;
	for (int i = 0; i < n; i++) len += parts[i] ? strlen(parts[i]) : 0;
	char *o = malloc(len);
	o[0] = 0;
	for (int i = 0; i < n; i++) if (parts[i]) strcat(o, parts[i]);
	return o;
}

static int store(Script *s, Val obj, const char *field, Val v)
{
	if (obj.kind != V_CLIP || obj.a < 0 || obj.a >= SCRIPT_GIRLS || obj.b < 0 || obj.b >= SCRIPT_MAX_CLIPS) return -1;
	ScriptClip *c = &s->clip[obj.a][obj.b];
	if (obj.b + 1 > s->clip_count[obj.a]) s->clip_count[obj.a] = obj.b + 1;
	if (v.kind == V_INT) {
		if (!strcmp(field, "Response_A")) c->response_a = v.a;
		else if (!strcmp(field, "Response_B")) c->response_b = v.a;
		else return -1;
		return 0;
	}
	if (v.kind != V_STR) return -1;
	char **slot = !strcmp(field, "Talk") ? &c->talk : !strcmp(field, "Option_A") ? &c->option_a
		: !strcmp(field, "Option_B") ? &c->option_b : !strcmp(field, "Minigame_Question") ? &c->mg_question
		: !strcmp(field, "Minigame_Answer_A") ? &c->mg_a : !strcmp(field, "Minigame_Answer_B") ? &c->mg_b
		: !strcmp(field, "Minigame_Answer_X") ? &c->mg_x : !strcmp(field, "Minigame_Answer_Y") ? &c->mg_y : NULL;
	if (!slot) return -1;
	free(*slot);
	*slot = v.s ? strdup(v.s) : NULL;
	return 0;
}

static int run_init_clips(const Meta *m, const uint8_t *il, uint32_t n, Script *s, char *err, size_t errlen)
{
	Val st[16];
	int sp = 0;
#define PUSH(v) do { if (sp >= 16) goto bad; st[sp++] = (v); } while (0)
#define POP() (sp > 0 ? st[--sp] : (Val){ V_OPAQUE, 0, 0, NULL })
	for (uint32_t pc = 0; pc < n;) {
		uint8_t op = il[pc++];
		if (op == 0x00) continue;                               // nop
		if (op == 0x2A) return 0;                               // ret
		if (op == 0x02) { PUSH(((Val){ V_THIS, 0, 0, NULL })); continue; }      // ldarg.0
		if (op >= 0x15 && op <= 0x1E) { PUSH(((Val){ V_INT, op - 0x16, 0, NULL })); continue; }  // ldc.i4.m1..8
		if (op == 0x1F) { PUSH(((Val){ V_INT, (int8_t)il[pc], 0, NULL })); pc += 1; continue; }  // ldc.i4.s
		if (op == 0x20) { PUSH(((Val){ V_INT, (int32_t)le32(il + pc), 0, NULL })); pc += 4; continue; }
		if (op == 0x72) {                                       // ldstr
			char *t = user_string(m, le32(il + pc) & 0xFFFFFF);
			pc += 4;
			if (!t) goto bad;
			PUSH(((Val){ V_STR, 0, 0, t }));
			continue;
		}
		if (op == 0x14) { PUSH(((Val){ V_STR, 0, 0, NULL })); continue; }      // ldnull
		if (op == 0x7B) {                                       // ldfld
			uint32_t tok = le32(il + pc);
			pc += 4;
			Val o = POP();
			const char *f = (tok >> 24) == 0x04 ? field_name(m, tok & 0xFFFFFF) : "";
			if (o.kind == V_THIS && !strcmp(f, "Girl")) PUSH(((Val){ V_GIRLS, 0, 0, NULL }));
			else if (o.kind == V_GIRL && !strcmp(f, "Clip")) PUSH(((Val){ V_CLIPS, o.a, 0, NULL }));
			else if (o.kind == V_THIS && !strcmp(f, "Primary_Pad")) PUSH(((Val){ V_OPAQUE, 0, 0, NULL }));
			else goto bad;
			continue;
		}
		if (op == 0x9A) {                                       // ldelem.ref
			Val i = POP(), a = POP();
			if (i.kind != V_INT) goto bad;
			if (a.kind == V_GIRLS) PUSH(((Val){ V_GIRL, i.a, 0, NULL }));
			else if (a.kind == V_CLIPS) PUSH(((Val){ V_CLIP, a.a, i.a, NULL }));
			else goto bad;
			continue;
		}
		if (op == 0x7D) {                                       // stfld
			uint32_t tok = le32(il + pc);
			pc += 4;
			Val v = POP(), o = POP();
			const char *f = (tok >> 24) == 0x04 ? field_name(m, tok & 0xFFFFFF) : "";
			int rc = store(s, o, f, v);
			if (v.kind == V_STR) free(v.s);
			if (rc) goto bad;
			continue;
		}
		if (op == 0x28 || op == 0x6F) {                         // call / callvirt
			uint32_t tok = le32(il + pc);
			pc += 4;
			int np = 0;
			const char *name = (tok >> 24) == 0x0A ? memberref_name(m, tok & 0xFFFFFF, &np) : "";
			if (!strcmp(name, "get_SignedInGamers")) PUSH(((Val){ V_OPAQUE, 0, 0, NULL }));
			else if (!strcmp(name, "get_Item")) { POP(); POP(); PUSH(((Val){ V_OPAQUE, 0, 0, NULL })); }
			else if (!strcmp(name, "get_Gamertag")) { POP(); PUSH(((Val){ V_STR, 0, 0, strdup(SCRIPT_NAME_MARK) })); }
			else if (!strcmp(name, "Concat") && np >= 2 && np <= 4 && sp >= np) {
				char *parts[4];
				for (int i = np - 1; i >= 0; i--) { Val v = POP(); if (v.kind != V_STR) goto bad; parts[i] = v.s; }
				char *c = concat(parts, np);
				for (int i = 0; i < np; i++) free(parts[i]);
				PUSH(((Val){ V_STR, 0, 0, c }));
			} else goto bad;
			continue;
		}
		if (op == 0x74) { pc += 4; continue; }                  // castclass (the (Gamer) cast)
	bad:
		snprintf(err, errlen, "Init_Clips: unexpected IL 0x%02X at %u", op, pc - 1);
		for (int i = 0; i < sp; i++) if (st[i].kind == V_STR) free(st[i].s);
		return -1;
	}
	snprintf(err, errlen, "Init_Clips: no ret");
	return -1;
#undef PUSH
#undef POP
}

// Operand size of the instruction at il[pc] (opcode byte(s) already consumed up to pc-1 for op).
static uint32_t operand_size(uint8_t op, const uint8_t *il, uint32_t pc, uint32_t n)
{
	if ((op >= 0x0E && op <= 0x13) || op == 0x1F || (op >= 0x2B && op <= 0x37) || op == 0xDE) return 1;
	if (op == 0x20 || op == 0x22 || op == 0x27 || op == 0x28 || op == 0x29 || (op >= 0x38 && op <= 0x44)
		|| (op >= 0x6F && op <= 0x75) || op == 0x79 || (op >= 0x7B && op <= 0x81) || op == 0x8C
		|| op == 0x8D || op == 0x8F || (op >= 0xA3 && op <= 0xA5) || op == 0xC2 || op == 0xC6
		|| op == 0xD0 || op == 0xDD)
		return 4;
	if (op == 0x21 || op == 0x23) return 8;
	if (op == 0x45) return pc + 4 <= n ? 4 + 4 * le32(il + pc) : n - pc;
	if (op == 0xFE && pc < n) {
		uint8_t b = il[pc];
		if (b == 0x06 || b == 0x07 || b == 0x15 || b == 0x16 || b == 0x1C) return 5;
		if (b >= 0x09 && b <= 0x0E) return 3;
		if (b == 0x12) return 2;
		return 1;
	}
	return 0;
}

// Titles: in the constructor, the ldstr operands between "newarr" and "stfld Titles", in order.
static int read_titles(const Meta *m, Script *s, char *err, size_t errlen)
{
	// Several types have constructors; scan each until one stores Titles.
	for (uint32_t r = 1; r <= m->rows[T_METHOD]; r++) {
		const uint8_t *p = row(m, T_METHOD, r);
		uint32_t mrva = le32(p), n;
		p += 8;
		if (strcmp(str_at(m, rd(&p, m->str4 ? 4 : 2)), ".ctor") || !mrva) continue;
		const uint8_t *h = rva(m, mrva, 1), *il;
		if (!h) continue;
		if ((h[0] & 3) == 2) { n = h[0] >> 2; il = rva(m, mrva + 1, n); }
		else {
			if (!(h = rva(m, mrva, 12))) continue;
			n = le32(h + 4);
			il = rva(m, mrva + (uint32_t)(h[1] >> 4) * 4, n);
		}
		if (!il) continue;
		int count = 0, in_array = 0;
		char *found[SCRIPT_MAX_TITLES];
		for (uint32_t pc = 0; pc < n;) {
			uint8_t op = il[pc++];
			uint32_t opsize = operand_size(op, il, pc, n);
			if (pc + opsize > n) break;
			if (op == 0x8D) { for (int i = 0; i < count; i++) free(found[i]); in_array = 1; count = 0; }   // newarr
			else if (op == 0x72 && in_array && count < SCRIPT_MAX_TITLES)                                 // ldstr
				found[count++] = user_string(m, le32(il + pc) & 0xFFFFFF);
			else if (op == 0x7D) {                                                                       // stfld
				uint32_t tok = le32(il + pc);
				if (in_array && (tok >> 24) == 0x04 && !strcmp(field_name(m, tok & 0xFFFFFF), "Titles")) {
					s->title_count = count;
					memcpy(s->title, found, sizeof(char *) * (size_t)count);
					return 0;
				}
				for (int i = 0; i < count; i++) free(found[i]);
				in_array = 0;
				count = 0;
			}
			pc += opsize;
		}
		for (int i = 0; i < count; i++) free(found[i]);
	}
	snprintf(err, errlen, "titles not found");
	return -1;
}

int script_load(const uint8_t *exe, size_t size, Script *s, char *err, size_t errlen)
{
	Meta m;
	memset(s, 0, sizeof *s);
	if (open_meta(&m, exe, size, err, errlen)) return -1;
	uint32_t n;
	const uint8_t *il = method_il(&m, "Init_Clips", &n);
	if (!il) { snprintf(err, errlen, "Init_Clips not found"); return -1; }
	if (run_init_clips(&m, il, n, s, err, errlen) || read_titles(&m, s, err, errlen)) {
		script_free(s);
		return -1;
	}
	return 0;
}

void script_free(Script *s)
{
	for (int g = 0; g < SCRIPT_GIRLS; g++)
		for (int c = 0; c < SCRIPT_MAX_CLIPS; c++) {
			ScriptClip *k = &s->clip[g][c];
			free(k->option_a); free(k->option_b); free(k->talk);
			free(k->mg_question); free(k->mg_a); free(k->mg_b); free(k->mg_x); free(k->mg_y);
		}
	for (int i = 0; i < s->title_count; i++) free(s->title[i]);
	memset(s, 0, sizeof *s);
}
