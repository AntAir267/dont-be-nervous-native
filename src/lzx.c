// LZX decoder for XNA content (written for this project from the published LZX format: Microsoft's
// "LZX DELTA" / CAB LZX documentation). XNA frames the stream as chunks: a 2-byte big-endian block
// size, or 0xFF + 2-byte frame size + 2-byte block size; each chunk decodes one frame (32 KiB unless
// given) and the bit reader restarts at every chunk. Decoder state (window, trees, repeated
// offsets, the current block) carries across chunks.
#include "lzx.h"

#include <string.h>

enum { WINDOW_BITS = 16, WINDOW_SIZE = 1 << WINDOW_BITS, POSN_SLOTS = 32 };
enum { MAIN_MAX = 256 + POSN_SLOTS * 8, LEN_MAX = 249, PRE_MAX = 20, ALIGN_MAX = 8 };
enum { VERBATIM = 1, ALIGNED = 2, UNCOMPRESSED = 3 };

typedef struct {
	uint16_t count[17];   // codes per length
	uint16_t sym[MAIN_MAX];
	int n;
} Huff;

typedef struct {
	const uint8_t *p, *end;
	uint32_t buf;
	int bits;
} Bits;

typedef struct {
	uint8_t window[WINDOW_SIZE];
	uint32_t pos;
	uint32_t r0, r1, r2;
	int header_read, block_type;
	uint32_t block_length, block_remaining;
	uint8_t main_len[MAIN_MAX], len_len[LEN_MAX], align_len[ALIGN_MAX];
	Huff main_t, len_t, align_t;
} State;

static uint8_t extra_bits[52];
static uint32_t position_base[52];

static void init_tables(void)
{
	if (position_base[51]) return;
	for (int i = 0, j = 0; i < 51; i += 2) {
		extra_bits[i] = extra_bits[i + 1] = (uint8_t)j;
		if (i != 0 && j < 17) j++;
	}
	for (int i = 0, j = 0; i < 51; i++) {
		position_base[i] = (uint32_t)j;
		j += 1 << extra_bits[i];
	}
}

static void bits_init(Bits *b, const uint8_t *p, const uint8_t *end) { b->p = p; b->end = end; b->buf = 0; b->bits = 0; }

static void bits_need(Bits *b, int n)
{
	while (b->bits < n) {
		uint32_t lo = b->p < b->end ? *b->p++ : 0;
		uint32_t hi = b->p < b->end ? *b->p++ : 0;
		b->buf |= (hi << 8 | lo) << (16 - b->bits);
		b->bits += 16;
	}
}

static uint32_t bits_peek(Bits *b, int n) { bits_need(b, n); return b->buf >> (32 - n); }
static void bits_drop(Bits *b, int n) { b->buf <<= n; b->bits -= n; }

static uint32_t bits_read(Bits *b, int n)
{
	if (!n) return 0;
	uint32_t v = bits_peek(b, n);
	bits_drop(b, n);
	return v;
}

// Canonical Huffman: codes assigned shortest first, by symbol order within a length.
static int huff_build(Huff *h, const uint8_t *len, int n)
{
	uint16_t offs[18];
	memset(h->count, 0, sizeof h->count);
	h->n = n;
	for (int i = 0; i < n; i++) h->count[len[i]]++;
	h->count[0] = 0;
	offs[1] = 0;
	for (int l = 1; l < 17; l++) offs[l + 1] = offs[l] + h->count[l];
	for (int i = 0; i < n; i++)
		if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
	// Over-subscribed code check.
	int left = 1;
	for (int l = 1; l < 17; l++) {
		left <<= 1;
		left -= h->count[l];
		if (left < 0) return -1;
	}
	return 0;
}

static int huff_decode(Huff *h, Bits *b)
{
	bits_need(b, 16);
	int code = 0, first = 0, index = 0;
	for (int l = 1; l <= 16; l++) {
		code |= (int)((b->buf >> (31 - (l - 1))) & 1);
		int count = h->count[l];
		if (code - first < count) {
			bits_drop(b, l);
			return h->sym[index + (code - first)];
		}
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	return -1;
}

// Reads code lengths for len[first..last) as deltas against the previous tree, via a pretree.
static int read_lengths(Bits *b, uint8_t *len, int first, int last)
{
	uint8_t pre_len[PRE_MAX];
	Huff pre;
	for (int i = 0; i < PRE_MAX; i++) pre_len[i] = (uint8_t)bits_read(b, 4);
	if (huff_build(&pre, pre_len, PRE_MAX)) return -1;
	for (int x = first; x < last;) {
		int z = huff_decode(&pre, b);
		if (z < 0) return -1;
		if (z == 17) {
			int run = 4 + (int)bits_read(b, 4);
			while (run-- && x < last) len[x++] = 0;
		} else if (z == 18) {
			int run = 20 + (int)bits_read(b, 5);
			while (run-- && x < last) len[x++] = 0;
		} else if (z == 19) {
			int run = 4 + (int)bits_read(b, 1);
			z = huff_decode(&pre, b);
			if (z < 0) return -1;
			int v = len[x] - z;
			if (v < 0) v += 17;
			while (run-- && x < last) len[x++] = (uint8_t)v;
		} else {
			int v = len[x] - z;
			if (v < 0) v += 17;
			len[x++] = (uint8_t)v;
		}
	}
	return 0;
}

// Decodes one chunk: in[0..in_size) to out_len bytes appended at the window position.
static int decode_frame(State *s, const uint8_t *in, size_t in_size, uint8_t *out, uint32_t out_len)
{
	Bits b;
	bits_init(&b, in, in + in_size);
	if (!s->header_read) {
		if (bits_read(&b, 1)) return -1;   // E8 call translation: XNA content never sets it
		s->header_read = 1;
	}
	int32_t togo = (int32_t)out_len;
	while (togo > 0) {
		if (s->block_remaining == 0) {
			if (s->block_type == UNCOMPRESSED) {
				if (s->block_length & 1) b.p++;      // uncompressed blocks are word aligned
				b.buf = 0;
				b.bits = 0;
			}
			s->block_type = (int)bits_read(&b, 3);
			uint32_t hi = bits_read(&b, 16), lo = bits_read(&b, 8);
			s->block_length = s->block_remaining = hi << 8 | lo;
			switch (s->block_type) {
			case ALIGNED:
				for (int i = 0; i < ALIGN_MAX; i++) s->align_len[i] = (uint8_t)bits_read(&b, 3);
				if (huff_build(&s->align_t, s->align_len, ALIGN_MAX)) return -1;
				__attribute__((fallthrough));   // the rest is a verbatim block header
			case VERBATIM:
				if (read_lengths(&b, s->main_len, 0, 256)) return -1;
				if (read_lengths(&b, s->main_len, 256, MAIN_MAX)) return -1;
				if (huff_build(&s->main_t, s->main_len, MAIN_MAX)) return -1;
				if (read_lengths(&b, s->len_len, 0, LEN_MAX)) return -1;
				if (huff_build(&s->len_t, s->len_len, LEN_MAX)) return -1;
				break;
			case UNCOMPRESSED: {
				// Align to 16 bits; give back a word the bit reader fetched ahead.
				bits_need(&b, 16);
				if (b.bits > 16) b.p -= 2;
				b.buf = 0;
				b.bits = 0;
				if (b.p + 12 > b.end) return -1;
				s->r0 = b.p[0] | b.p[1] << 8 | b.p[2] << 16 | (uint32_t)b.p[3] << 24;
				s->r1 = b.p[4] | b.p[5] << 8 | b.p[6] << 16 | (uint32_t)b.p[7] << 24;
				s->r2 = b.p[8] | b.p[9] << 8 | b.p[10] << 16 | (uint32_t)b.p[11] << 24;
				b.p += 12;
				break;
			}
			default:
				return -1;
			}
		}
		while (s->block_remaining > 0 && togo > 0) {
			int32_t run = (int32_t)s->block_remaining;
			if (run > togo) run = togo;
			togo -= run;
			s->block_remaining -= (uint32_t)run;
			s->pos &= WINDOW_SIZE - 1;
			if (s->pos + (uint32_t)run > WINDOW_SIZE) return -1;
			if (s->block_type == UNCOMPRESSED) {
				if (b.p + run > b.end) return -1;
				memcpy(s->window + s->pos, b.p, (size_t)run);
				b.p += run;
				s->pos += (uint32_t)run;
				continue;
			}
			while (run > 0) {
				int m = huff_decode(&s->main_t, &b);
				if (m < 0) return -1;
				if (m < 256) {
					s->window[s->pos++] = (uint8_t)m;
					run--;
					continue;
				}
				m -= 256;
				int mlen = m & 7;
				if (mlen == 7) {
					int l = huff_decode(&s->len_t, &b);
					if (l < 0) return -1;
					mlen += l;
				}
				mlen += 2;
				uint32_t slot = (uint32_t)m >> 3, off;
				if (slot > 2) {
					int extra = extra_bits[slot];
					off = position_base[slot] - 2;
					if (s->block_type == ALIGNED && extra >= 3) {
						if (extra > 3) off += bits_read(&b, extra - 3) << 3;
						int a = huff_decode(&s->align_t, &b);
						if (a < 0) return -1;
						off += (uint32_t)a;
					} else {
						off += bits_read(&b, extra);
					}
					s->r2 = s->r1;
					s->r1 = s->r0;
					s->r0 = off;
				} else if (slot == 0) {
					off = s->r0;
				} else if (slot == 1) {
					off = s->r1;
					s->r1 = s->r0;
					s->r0 = off;
				} else {
					off = s->r2;
					s->r2 = s->r0;
					s->r0 = off;
				}
				if (s->pos + (uint32_t)mlen > WINDOW_SIZE) return -1;
				for (int k = 0; k < mlen; k++, s->pos++)
					s->window[s->pos] = s->window[(s->pos - off) & (WINDOW_SIZE - 1)];
				run -= mlen;
			}
			// A match may run past this chunk's share of the block.
			if (run < 0) {
				if ((uint32_t)-run > s->block_remaining) return -1;
				s->block_remaining -= (uint32_t)-run;
			}
		}
	}
	if (togo != 0) return -1;
	// Frames are 32 KiB in a 64 KiB window, so a frame never wraps: it ends at the position.
	uint32_t end = s->pos == 0 ? WINDOW_SIZE : s->pos;
	if (end < out_len) return -1;
	memcpy(out, s->window + (end - out_len), out_len);
	return 0;
}

int lzx_xnb_decompress(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size)
{
	static State s;   // 64 KiB window; one decompression at a time (content loads on one thread)
	init_tables();
	memset(&s, 0, sizeof s);
	s.r0 = s.r1 = s.r2 = 1;   // LZX starts the repeated offsets at 1 (thanks: babymaker-native)
	size_t ip = 0, op = 0;
	while (ip + 2 <= in_size && op < out_size) {
		uint32_t frame = 0x8000, block;
		uint32_t hi = in[ip++], lo = in[ip++];
		if (hi == 0xFF) {
			if (ip + 3 > in_size) return -1;
			frame = lo << 8 | in[ip++];
			hi = in[ip++];
			lo = in[ip++];
		}
		block = hi << 8 | lo;
		if (!block || !frame) break;
		if (frame > out_size - op) frame = (uint32_t)(out_size - op);
		if (ip + block > in_size) return -1;
		if (decode_frame(&s, in + ip, block, out + op, frame)) return -1;
		ip += block;
		op += frame;
	}
	return op == out_size ? 0 : -1;
}
