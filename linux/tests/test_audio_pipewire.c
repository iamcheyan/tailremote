/* Opt-in live sink-monitor integration test; never captures a microphone.
 * Run --fixture while playing a disposable synthetic WAV through pw-play.
 * Requires a running PipeWire session and libopus.so.0 for independent decoding.
 * This is not an automatic CTest: it needs the explicitly supplied playback.
 */
#include "tr_audio.h"

#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct OpusDecoder OpusDecoder;
typedef OpusDecoder *(*decoder_create_fn)(int, int, int *);
typedef int (*decode_float_fn)(OpusDecoder *, const unsigned char *, int,
                               float *, int, int);
typedef void (*decoder_destroy_fn)(OpusDecoder *);

typedef struct {
    OpusDecoder *decoder;
    decode_float_fn decode;
    size_t packets, bytes, samples, audible_packets;
    size_t bad_packets, bad_timestamps;
    int64_t first_pts, last_pts;
    double sum_squares;
    float peak;
} capture_stats_t;

static void on_packet(const uint8_t *data, size_t len, int64_t pts, void *userdata) {
    capture_stats_t *s = userdata;
    if (pts <= 0 || (s->packets && pts - s->last_pts != 20000))
        s->bad_timestamps++;
    if (!s->packets) s->first_pts = pts;
    s->last_pts = pts;
    s->packets++;
    s->bytes += len;
    if (!data || !len || len > 1500) {
        s->bad_packets++;
        return;
    }
    float pcm[960 * 2];
    int frames = s->decode(s->decoder, data, (int)len, pcm, 960, 0);
    if (frames != 960) {
        s->bad_packets++;
        return;
    }
    double energy = 0;
    for (int i = 0; i < frames * 2; i++) {
        if (!isfinite(pcm[i])) {
            s->bad_packets++;
            return;
        }
        float value = fabsf(pcm[i]);
        if (value > s->peak) s->peak = value;
        energy += (double)pcm[i] * pcm[i];
    }
    s->sum_squares += energy;
    s->samples += (size_t)frames * 2;
    if (energy / (frames * 2) > 0.0001) s->audible_packets++;
}

int main(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "--fixture") != 0) {
        fprintf(stderr, "Usage: %s --fixture (7-second opt-in sink monitor test; play synthetic tone concurrently)\n", argv[0]);
        return 2;
    }
    void *lib = dlopen("libopus.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        fprintf(stderr, "Independent Opus decoder unavailable: %s\n", dlerror());
        return 2;
    }
    decoder_create_fn create = (decoder_create_fn)dlsym(lib, "opus_decoder_create");
    decode_float_fn decode = (decode_float_fn)dlsym(lib, "opus_decode_float");
    decoder_destroy_fn destroy = (decoder_destroy_fn)dlsym(lib, "opus_decoder_destroy");
    if (!create || !decode || !destroy) {
        fprintf(stderr, "Missing libopus decoder symbols\n");
        dlclose(lib);
        return 2;
    }
    int error = 0;
    capture_stats_t stats = { .decode = decode };
    stats.decoder = create(48000, 2, &error);
    if (!stats.decoder || error) {
        dlclose(lib);
        return 2;
    }
    tr_audio_t *audio = tr_audio_create(on_packet, &stats);
    if (!audio || tr_audio_start(audio) != 0) {
        fprintf(stderr, "Audio capture start failed\n");
        tr_audio_destroy(audio);
        destroy(stats.decoder);
        dlclose(lib);
        return 1;
    }
    puts("Capture started; waiting 7 seconds for synthetic sink playback");
    fflush(stdout);
    struct timespec wait = { .tv_sec = 7 };
    while (nanosleep(&wait, &wait) != 0 && errno == EINTR) {}
    tr_audio_stop(audio); /* Joins capture thread before inspecting its counters. */
    tr_audio_destroy(audio);
    double rms = stats.samples ? sqrt(stats.sum_squares / stats.samples) : 0;
    printf("packets=%zu bytes=%zu audible_packets=%zu first_pts=%lld last_pts=%lld "
           "bad_timestamps=%zu bad_packets=%zu decoded_rms=%.6f peak=%.6f\n",
           stats.packets, stats.bytes, stats.audible_packets,
           (long long)stats.first_pts, (long long)stats.last_pts,
           stats.bad_timestamps, stats.bad_packets, rms, stats.peak);
    destroy(stats.decoder);
    dlclose(lib);
    if (stats.packets < 25 || stats.audible_packets < 25 ||
        stats.bad_packets || stats.bad_timestamps || rms < 0.01) {
        fprintf(stderr, "FAIL: expected non-silent decoded Opus and continuous 20ms timestamps\n");
        return 1;
    }
    puts("PASS: PipeWire sink monitor -> TailOpus -> independent Opus decoder");
    return 0;
}
