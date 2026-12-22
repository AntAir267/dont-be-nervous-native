// LZX decompression as used by XNA's compressed .xnb files (64 KiB window, 32 KiB frames).
#pragma once
#include <stddef.h>
#include <stdint.h>

// Decompresses an XNB payload (the bytes after the 14-byte header) into out (out_size bytes,
// the header's decompressed size). Returns 0 on success, -1 on corrupt data.
int lzx_xnb_decompress(const uint8_t *in, size_t in_size, uint8_t *out, size_t out_size);
