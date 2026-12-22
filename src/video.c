// WMV playback through libavformat/libavcodec from memory. Clips are small (400x384, ~6 s), so
// a clip is read whole into memory and decoded frame by frame as the game clock asks for frames.
#include "video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libswresample/swresample.h>

typedef struct { const uint8_t *d; size_t n, pos; } Src;

struct Video {
	uint8_t *file;
	size_t size;
	Src src;
	AVFormatContext *fmt;
	AVCodecContext *vc, *ac;
	int vstream;
	AVPacket *pkt;
	AVFrame *frame, *shown, *aframe;
	SwrContext *swr;
	double shown_ms, next_ms;
	int have_next, eof;
	float *abuf;          // decoded soundtrack waiting for the mixer
	int afill, acap;
};

static int mem_read(void *opaque, uint8_t *buf, int size)
{
	Src *s = opaque;
	size_t left = s->n - s->pos;
	if (!left) return AVERROR_EOF;
	if ((size_t)size > left) size = (int)left;
	memcpy(buf, s->d + s->pos, (size_t)size);
	s->pos += (size_t)size;
	return size;
}

static int64_t mem_seek(void *opaque, int64_t off, int whence)
{
	Src *s = opaque;
	if (whence == AVSEEK_SIZE) return (int64_t)s->n;
	whence &= ~AVSEEK_FORCE;
	int64_t p = whence == SEEK_SET ? off : whence == SEEK_CUR ? (int64_t)s->pos + off : (int64_t)s->n + off;
	if (p < 0 || p > (int64_t)s->n) return -1;
	s->pos = (size_t)p;
	return p;
}

static AVFormatContext *open_mem(Src *s)
{
	AVFormatContext *fmt = avformat_alloc_context();
	uint8_t *iobuf = av_malloc(32768);
	fmt->pb = avio_alloc_context(iobuf, 32768, 0, s, mem_read, NULL, mem_seek);
	if (avformat_open_input(&fmt, NULL, NULL, NULL) < 0) return NULL;   // frees fmt on failure
	if (avformat_find_stream_info(fmt, NULL) < 0) {
		av_freep(&fmt->pb->buffer);
		avio_context_free(&fmt->pb);
		avformat_close_input(&fmt);
		return NULL;
	}
	return fmt;
}

static void close_mem(AVFormatContext **fmt)
{
	if (!*fmt) return;
	if ((*fmt)->pb) { av_freep(&(*fmt)->pb->buffer); avio_context_free(&(*fmt)->pb); }
	avformat_close_input(fmt);
}

static AVCodecContext *open_codec(AVStream *st)
{
	const AVCodec *c = avcodec_find_decoder(st->codecpar->codec_id);
	if (!c) return NULL;
	AVCodecContext *cc = avcodec_alloc_context3(c);
	if (avcodec_parameters_to_context(cc, st->codecpar) < 0 || avcodec_open2(cc, c, NULL) < 0) {
		avcodec_free_context(&cc);
		return NULL;
	}
	return cc;
}

static void take_audio_frame(Video *v);

// The soundtrack is short (a few seconds of WMA): decode all of it at open with its own demuxer,
// so the mixer never waits on the picture's decoding position.
static void decode_soundtrack(Video *v)
{
	Src s = { v->file, v->size, 0 };
	AVFormatContext *fmt = open_mem(&s);
	if (!fmt) return;
	int as = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
	if (as >= 0 && (v->ac = open_codec(fmt->streams[as]))) {
		AVPacket *pkt = av_packet_alloc();
		while (av_read_frame(fmt, pkt) >= 0) {
			if (pkt->stream_index == as && avcodec_send_packet(v->ac, pkt) >= 0)
				while (avcodec_receive_frame(v->ac, v->aframe) >= 0) take_audio_frame(v);
			av_packet_unref(pkt);
		}
		avcodec_send_packet(v->ac, NULL);
		while (avcodec_receive_frame(v->ac, v->aframe) >= 0) take_audio_frame(v);
		av_packet_free(&pkt);
	}
	close_mem(&fmt);
}

Video *video_open(Pkg *pkg, const char *path, char *err, size_t errlen)
{
	Video *v = calloc(1, sizeof *v);
	v->file = pkg_read(pkg, path, &v->size);
	if (!v->file) { snprintf(err, errlen, "%s: not found", path); free(v); return NULL; }
	v->src = (Src){ v->file, v->size, 0 };
	v->pkt = av_packet_alloc();
	v->frame = av_frame_alloc();
	v->shown = av_frame_alloc();
	v->aframe = av_frame_alloc();
	v->shown_ms = -1;
	v->fmt = open_mem(&v->src);
	if (!v->fmt) {
		snprintf(err, errlen, "%s: not a video FFmpeg can read", path);
		video_close(v);
		return NULL;
	}
	v->vstream = av_find_best_stream(v->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	if (v->vstream < 0 || !(v->vc = open_codec(v->fmt->streams[v->vstream]))) {
		snprintf(err, errlen, "%s: no video decoder", path);
		video_close(v);
		return NULL;
	}
	decode_soundtrack(v);
	return v;
}

void video_close(Video *v)
{
	if (!v) return;
	close_mem(&v->fmt);
	avcodec_free_context(&v->vc);
	avcodec_free_context(&v->ac);
	av_packet_free(&v->pkt);
	av_frame_free(&v->frame);
	av_frame_free(&v->shown);
	av_frame_free(&v->aframe);
	swr_free(&v->swr);
	free(v->abuf);
	free(v->file);
	free(v);
}

int video_width(const Video *v) { return v->vc->width; }
int video_height(const Video *v) { return v->vc->height; }

static void take_audio_frame(Video *v)
{
	AVFrame *f = v->aframe;
	if (!v->swr) {
		AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
		if (swr_alloc_set_opts2(&v->swr, &stereo, AV_SAMPLE_FMT_FLT, 48000, &f->ch_layout, f->format,
			f->sample_rate, 0, NULL) < 0 || swr_init(v->swr) < 0) {
			swr_free(&v->swr);
			return;
		}
	}
	int max = swr_get_out_samples(v->swr, f->nb_samples);
	if (max <= 0) return;
	if (v->afill + max > v->acap) {
		v->acap = (v->afill + max) * 2;
		v->abuf = realloc(v->abuf, (size_t)v->acap * 2 * sizeof(float));
	}
	uint8_t *out = (uint8_t *)(v->abuf + v->afill * 2);
	int got = swr_convert(v->swr, &out, max, (const uint8_t **)f->extended_data, f->nb_samples);
	if (got > 0) v->afill += got;
}

// Reads packets until one more video frame is decoded into v->frame. Returns 0 at the end.
static int decode_next(Video *v)
{
	for (;;) {
		int r = avcodec_receive_frame(v->vc, v->frame);
		if (r == 0) return 1;
		if (r == AVERROR_EOF) return 0;
		if (av_read_frame(v->fmt, v->pkt) < 0) {
			avcodec_send_packet(v->vc, NULL);   // drain
			continue;
		}
		if (v->pkt->stream_index == v->vstream) avcodec_send_packet(v->vc, v->pkt);
		av_packet_unref(v->pkt);
	}
}

static double frame_ms(Video *v, AVFrame *f)
{
	AVStream *st = v->fmt->streams[v->vstream];
	int64_t ts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
	if (ts == AV_NOPTS_VALUE) return 0;
	double ms = (double)ts * av_q2d(st->time_base) * 1000.0;
	if (st->start_time != AV_NOPTS_VALUE) ms -= (double)st->start_time * av_q2d(st->time_base) * 1000.0;
	return ms;
}

int video_frame_at(Video *v, double ms, const uint8_t *plane[3], int stride[3])
{
	int changed = 0;
	for (;;) {
		if (!v->have_next) {
			if (v->eof || !decode_next(v)) { v->eof = 1; break; }
			v->next_ms = frame_ms(v, v->frame);
			v->have_next = 1;
		}
		if (v->next_ms > ms && v->shown_ms >= 0) break;
		av_frame_unref(v->shown);
		av_frame_move_ref(v->shown, v->frame);
		v->shown_ms = v->next_ms;
		v->have_next = 0;
		changed = 1;
	}
	if (v->shown_ms < 0) return -1;
	for (int i = 0; i < 3; i++) { plane[i] = v->shown->data[i]; stride[i] = v->shown->linesize[i]; }
	return changed ? 1 : (v->eof && !v->have_next ? -1 : 0);
}

int video_audio_take(Video *v, float *out, int n)
{
	if (n > v->afill) n = v->afill;
	memcpy(out, v->abuf, (size_t)n * 2 * sizeof(float));
	memmove(v->abuf, v->abuf + n * 2, (size_t)(v->afill - n) * 2 * sizeof(float));
	v->afill -= n;
	return n;
}
