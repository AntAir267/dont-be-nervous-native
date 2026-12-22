// XACT bank reading and wave decoding. Layouts [verified 2026-11-18: work/ bank dumps, matching
// FAudio's FACT_internal.c parsers]:
//   .xwb v45: "DNBW", version, header version, 5 segments (offset,length); bank data: flags, entry
//            count, name[64], entry size (offset 72); entries: flags|duration<<4, format (codec 2
//            bits, channels 3, rate 18, block align 8, bits 1), play region offset/length, loop region.
//   .xsb v45: counts at 0x13 (simple, complex, unknown, align, wave banks u8, sounds), offsets at
//            0x22 (simple cues, complex cues, cue names, ...); simple cue = flags u8 + sound offset;
//            simple sound = flags, category u16, volume byte, pitch s16, priority, length u16, wave
//            u16, bank u8.
#include "audio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void le32w(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void le16w(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; }

float audio_volbyte_gain(uint8_t b)
{
	if (!b) return 0.0f;
	double db = 3969.0 * log10(b / 28240.0) + 8715.0;   // hundredths of a dB
	return (float)pow(10.0, db / 2000.0);
}

int audio_cue_index(const Audio *a, const char *name)
{
	for (int i = 0; i < a->cue_count; i++) if (!strcmp(a->cue[i].name, name)) return i;
	return -1;
}

// --- decoding ---

// Converts interleaved samples at any rate/layout to AUDIO_RATE stereo float via libswresample.
static int resample(const AVChannelLayout *in_layout, enum AVSampleFormat in_fmt, int in_rate,
	const uint8_t **in, int in_frames, AudioWave *w, SwrContext **ctx)
{
	if (!*ctx) {
		AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
		if (swr_alloc_set_opts2(ctx, &stereo, AV_SAMPLE_FMT_FLT, AUDIO_RATE, in_layout, in_fmt, in_rate, 0, NULL) < 0
			|| swr_init(*ctx) < 0)
			return -1;
	}
	int max_out = swr_get_out_samples(*ctx, in_frames);
	if (max_out < 0) return -1;
	float *grow = realloc(w->pcm, (size_t)(w->frames + max_out) * 2 * sizeof(float));
	if (!grow) return -1;
	w->pcm = grow;
	uint8_t *out = (uint8_t *)(w->pcm + w->frames * 2);
	int got = swr_convert(*ctx, &out, max_out, in, in_frames);
	if (got < 0) return -1;
	w->frames += got;
	return 0;
}

static int decode_pcm(const uint8_t *data, uint32_t len, int channels, int bits16, int rate, AudioWave *w)
{
	SwrContext *ctx = NULL;
	AVChannelLayout layout;
	av_channel_layout_default(&layout, channels);
	int bytes = bits16 ? 2 : 1;
	int frames = (int)(len / (uint32_t)(bytes * channels));
	uint8_t *tmp = malloc((size_t)frames * bytes * channels + 1);
	memcpy(tmp, data, (size_t)frames * bytes * channels);
	if (bits16)   // Xbox 360 banks hold big-endian samples
		for (int i = 0; i < frames * channels; i++) { uint8_t t = tmp[i * 2]; tmp[i * 2] = tmp[i * 2 + 1]; tmp[i * 2 + 1] = t; }
	const uint8_t *in[1] = { tmp };
	int rc = resample(&layout, bits16 ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_U8, rate, in, frames, w, &ctx);
	if (!rc) rc = resample(&layout, bits16 ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_U8, rate, NULL, 0, w, &ctx);   // flush
	swr_free(&ctx);
	free(tmp);
	return rc;
}

typedef struct { const uint8_t *d; size_t n, pos; } MemIO;

static int mem_read(void *opaque, uint8_t *buf, int size)
{
	MemIO *m = opaque;
	size_t left = m->n - m->pos;
	if (!left) return AVERROR_EOF;
	if ((size_t)size > left) size = (int)left;
	memcpy(buf, m->d + m->pos, (size_t)size);
	m->pos += (size_t)size;
	return size;
}

static int64_t mem_seek(void *opaque, int64_t off, int whence)
{
	MemIO *m = opaque;
	if (whence == AVSEEK_SIZE) return (int64_t)m->n;
	whence &= ~AVSEEK_FORCE;
	int64_t p = whence == SEEK_SET ? off : whence == SEEK_CUR ? (int64_t)m->pos + off : (int64_t)m->n + off;
	if (p < 0 || p > (int64_t)m->n) return -1;
	m->pos = (size_t)p;
	return p;
}

// XMA: wrap the wave in a RIFF file with an XMA2WAVEFORMATEX header and let FFmpeg's wav demuxer
// and xma2 decoder take it (the method vgmstream uses for XACT banks).
static int decode_xma(const uint8_t *data, uint32_t len, int channels, int rate, int64_t samples, AudioWave *w,
	char *err, size_t errlen)
{
	enum { BLOCK = 0x10000 };
	size_t riff_n = 12 + 8 + 52 + 8 + len;
	uint8_t *riff = calloc(1, riff_n);
	memcpy(riff, "RIFF", 4); le32w(riff + 4, (uint32_t)riff_n - 8); memcpy(riff + 8, "WAVE", 4);
	uint8_t *f = riff + 12;
	memcpy(f, "fmt ", 4); le32w(f + 4, 52);
	f += 8;
	le16w(f, 0x166); le16w(f + 2, (uint32_t)channels); le32w(f + 4, (uint32_t)rate);
	le32w(f + 8, (uint32_t)rate * 2 * (uint32_t)channels); le16w(f + 12, 2048); le16w(f + 14, 16);
	le16w(f + 16, 34);
	le16w(f + 18, (uint32_t)(channels + 1) / 2);                          // NumStreams
	le32w(f + 20, channels == 1 ? 0x4 : 0x3);                             // ChannelMask
	le32w(f + 24, (uint32_t)samples);                                      // SamplesEncoded
	le32w(f + 28, BLOCK);                                                  // BytesPerBlock
	le32w(f + 32, 0); le32w(f + 36, (uint32_t)samples);                    // PlayBegin, PlayLength
	le32w(f + 40, 0); le32w(f + 44, 0); f[48] = 0; f[49] = 4;              // loop, encoder version
	le16w(f + 50, (len + BLOCK - 1) / BLOCK);                              // BlockCount
	f += 52;
	memcpy(f, "data", 4); le32w(f + 4, len);
	memcpy(f + 8, data, len);

	MemIO io = { riff, riff_n, 0 };
	AVFormatContext *fmt = avformat_alloc_context();
	uint8_t *iobuf = av_malloc(65536);
	fmt->pb = avio_alloc_context(iobuf, 65536, 0, &io, mem_read, NULL, mem_seek);
	AVCodecContext *cc = NULL;
	AVPacket *pkt = av_packet_alloc();
	AVFrame *fr = av_frame_alloc();
	SwrContext *swr = NULL;
	int rc = -1;
	if (avformat_open_input(&fmt, NULL, NULL, NULL) < 0 || avformat_find_stream_info(fmt, NULL) < 0
		|| fmt->nb_streams < 1) {
		snprintf(err, errlen, "XMA: FFmpeg can't read the wave");
		goto out;
	}
	const AVCodec *codec = avcodec_find_decoder(fmt->streams[0]->codecpar->codec_id);
	cc = avcodec_alloc_context3(codec);
	if (!codec || avcodec_parameters_to_context(cc, fmt->streams[0]->codecpar) < 0 || avcodec_open2(cc, codec, NULL) < 0) {
		snprintf(err, errlen, "XMA: no decoder (%s)", avcodec_get_name(fmt->streams[0]->codecpar->codec_id));
		goto out;
	}
	while (av_read_frame(fmt, pkt) >= 0) {
		if (avcodec_send_packet(cc, pkt) < 0) { av_packet_unref(pkt); continue; }
		av_packet_unref(pkt);
		while (avcodec_receive_frame(cc, fr) >= 0) {
			if (resample(&fr->ch_layout, fr->format, fr->sample_rate, (const uint8_t **)fr->extended_data,
				fr->nb_samples, w, &swr)) { snprintf(err, errlen, "XMA: resampling failed"); goto out; }
		}
	}
	avcodec_send_packet(cc, NULL);
	while (avcodec_receive_frame(cc, fr) >= 0)
		resample(&fr->ch_layout, fr->format, fr->sample_rate, (const uint8_t **)fr->extended_data, fr->nb_samples, w, &swr);
	if (swr) resample(NULL, 0, 0, NULL, 0, w, &swr);
	rc = w->frames > 0 ? 0 : -1;
	if (rc) snprintf(err, errlen, "XMA: decoded nothing");
out:
	swr_free(&swr);
	av_frame_free(&fr);
	av_packet_free(&pkt);
	avcodec_free_context(&cc);
	if (fmt) { av_freep(&fmt->pb->buffer); avio_context_free(&fmt->pb); avformat_close_input(&fmt); }
	free(riff);
	return rc;
}

static uint8_t *read_content(Pkg *pkg, const char *dir, const char *name, size_t *n)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	return pkg_read(pkg, path, n);
}

int audio_load(Audio *a, Pkg *pkg, const char *content_dir, int decode, char *err, size_t errlen)
{
	memset(a, 0, sizeof *a);
	size_t sn = 0, wn = 0;
	uint8_t *sb = read_content(pkg, content_dir, "Sound Bank.xsb", &sn);
	uint8_t *wb = read_content(pkg, content_dir, "Wave Bank.xwb", &wn);
	int rc = -1;
	if (!sb || !wb) { snprintf(err, errlen, "sound banks missing"); goto out; }
	if (sn < 0x4A || memcmp(sb, "KBDS", 4) || wn < 60 || memcmp(wb, "DNBW", 4)) {
		snprintf(err, errlen, "sound banks aren't Xbox 360 XACT banks");
		goto out;
	}
	// Wave bank.
	uint32_t bank = be32(wb + 12), entries = be32(wb + 20), data = be32(wb + 44);   // segments 0, 1, 4
	if (bank + 76 > wn) { snprintf(err, errlen, "wave bank truncated"); goto out; }
	a->wave_count = (int)be32(wb + bank + 4);
	uint32_t esize = be32(wb + bank + 72);
	if (a->wave_count <= 0 || a->wave_count > 256 || esize < 24 || entries + esize * (uint32_t)a->wave_count > wn) {
		snprintf(err, errlen, "wave bank entries unreadable");
		goto out;
	}
	a->wave = calloc((size_t)a->wave_count, sizeof *a->wave);
	for (int i = 0; i < a->wave_count; i++) {
		const uint8_t *e = wb + entries + (size_t)i * esize;
		uint32_t fmt = be32(e + 4), off = be32(e + 8), len = be32(e + 12);
		AudioWave *w = &a->wave[i];
		w->samples = be32(e) >> 4;
		w->codec = fmt & 3;
		w->rate = (int)((fmt >> 5) & 0x3FFFF);
		int channels = (int)((fmt >> 2) & 7), bits16 = (int)(fmt >> 31);
		if (!decode) continue;
		if ((size_t)data + off + len > wn) { snprintf(err, errlen, "wave %d outside the bank", i); goto out; }
		const uint8_t *src = wb + data + off;
		if (w->codec == 0) {
			if (decode_pcm(src, len, channels, bits16, w->rate, w)) { snprintf(err, errlen, "wave %d: PCM convert failed", i); goto out; }
		} else if (w->codec == 1) {
			if (decode_xma(src, len, channels, w->rate, w->samples, w, err, errlen)) goto out;
		} else {
			snprintf(err, errlen, "wave %d: codec %d not supported", i, w->codec);
			goto out;
		}
	}
	// Sound bank: simple cues only (this game has no complex ones).
	int simple = be16(sb + 0x13), complex = be16(sb + 0x15);
	uint32_t cue_simple = be32(sb + 0x22), cue_names = be32(sb + 0x2A);
	if (complex || simple > AUDIO_MAX_CUES || cue_simple + (uint32_t)simple * 5 > sn || cue_names >= sn) {
		snprintf(err, errlen, "sound bank layout not supported");
		goto out;
	}
	const char *name = (const char *)sb + cue_names;
	for (int i = 0; i < simple; i++) {
		uint32_t sound = be32(sb + cue_simple + (uint32_t)i * 5 + 1);
		if (sound + 12 > sn || (sb[sound] & 1)) { snprintf(err, errlen, "cue %d: sound not simple", i); goto out; }
		AudioCue *c = &a->cue[a->cue_count++];
		snprintf(c->name, sizeof c->name, "%s", name);
		name += strnlen(name, (size_t)((const char *)sb + sn - name)) + 1;
		c->gain = audio_volbyte_gain(sb[sound + 3]);
		c->wave = be16(sb + sound + 9);
		if (c->wave >= a->wave_count) { snprintf(err, errlen, "cue %s: no wave %d", c->name, c->wave); goto out; }
	}
	rc = 0;
out:
	free(sb);
	free(wb);
	if (rc) audio_free(a);
	return rc;
}

void audio_free(Audio *a)
{
	for (int i = 0; i < a->wave_count && a->wave; i++) free(a->wave[i].pcm);
	free(a->wave);
	memset(a, 0, sizeof *a);
}

int audio_play(Audio *a, int cue)
{
	if (cue < 0 || cue >= a->cue_count) return -1;
	for (int v = 0; v < AUDIO_MAX_VOICES; v++)
		if (!a->voice[v].active) {
			a->voice[v].wave = a->cue[cue].wave;
			a->voice[v].gain = a->cue[cue].gain;
			a->voice[v].pos = 0;
			a->voice[v].paused = 0;
			a->voice[v].active = 1;
			return v;
		}
	return -1;
}

void audio_stop(Audio *a, int v) { if (v >= 0 && v < AUDIO_MAX_VOICES) a->voice[v].active = 0; }
void audio_pause(Audio *a, int v, int paused) { if (v >= 0 && v < AUDIO_MAX_VOICES) a->voice[v].paused = paused; }

void audio_mix(Audio *a, float *out, int n)
{
	for (int v = 0; v < AUDIO_MAX_VOICES; v++) {
		if (!a->voice[v].active || a->voice[v].paused) continue;
		const AudioWave *w = &a->wave[a->voice[v].wave];
		int64_t pos = a->voice[v].pos;
		float g = a->voice[v].gain;
		int k = 0;
		for (; k < n && pos < w->frames; k++, pos++) {
			out[k * 2] += w->pcm[pos * 2] * g;
			out[k * 2 + 1] += w->pcm[pos * 2 + 1] * g;
		}
		a->voice[v].pos = pos;
		if (pos >= w->frames) a->voice[v].active = 0;
	}
}
