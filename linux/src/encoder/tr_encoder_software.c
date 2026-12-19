#define _POSIX_C_SOURCE 200809L
#include "tr_encoder.h"
#include <x264.h>
#include <stdlib.h>
#include <time.h>

struct soft_ctx {
    x264_t *enc;
    x264_picture_t pic;
    uint8_t *yuv;
    size_t ysz, usz;
    tr_packet_cb cb;
    void *ud;
    uint32_t w, h;
    uint32_t bitrate;
};

static double ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void sample_bgra(const tr_frame_t *f, double x, double y, int *r, int *g, int *b) {
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > f->width - 1) x = f->width - 1;
    if (y > f->height - 1) y = f->height - 1;
    uint32_t x0 = (uint32_t)x, y0 = (uint32_t)y;
    uint32_t x1 = x0 + 1 < f->width ? x0 + 1 : x0;
    uint32_t y1 = y0 + 1 < f->height ? y0 + 1 : y0;
    double ax = x - x0, ay = y - y0;
    const uint8_t *p00 = f->shm_data + (size_t)y0 * f->stride + (size_t)x0 * 4;
    const uint8_t *p10 = f->shm_data + (size_t)y0 * f->stride + (size_t)x1 * 4;
    const uint8_t *p01 = f->shm_data + (size_t)y1 * f->stride + (size_t)x0 * 4;
    const uint8_t *p11 = f->shm_data + (size_t)y1 * f->stride + (size_t)x1 * 4;
    int *out[3] = {b, g, r};
    for (int c = 0; c < 3; c++) {
        double a = p00[c] * (1-ax) + p10[c] * ax;
        double z = p01[c] * (1-ax) + p11[c] * ax;
        *out[c] = (int)(a * (1-ay) + z * ay + 0.5);
    }
}

static void bgra_to_i420(struct soft_ctx *s, const tr_frame_t *f) {
    uint8_t *yplane = s->yuv, *uplane = yplane + s->ysz, *vplane = uplane + s->usz;
    for (uint32_t y = 0; y < s->h; y++) for (uint32_t x = 0; x < s->w; x++) {
        int r,g,b;
        sample_bgra(f, ((x + 0.5) * f->width / s->w) - 0.5,
                       ((y + 0.5) * f->height / s->h) - 0.5, &r,&g,&b);
        yplane[(size_t)y*s->w+x] = (uint8_t)(((66*r + 129*g + 25*b + 128) >> 8) + 16);
    }
    for (uint32_t y = 0; y < s->h; y += 2) for (uint32_t x = 0; x < s->w; x += 2) {
        int su=0, sv=0;
        for (uint32_t dy=0; dy<2; dy++) for (uint32_t dx=0; dx<2; dx++) {
            int r,g,b;
            sample_bgra(f, ((x+dx+0.5)*f->width/s->w)-0.5,
                           ((y+dy+0.5)*f->height/s->h)-0.5, &r,&g,&b);
            su += ((-38*r - 74*g + 112*b + 128) >> 8) + 128;
            sv += ((112*r - 94*g - 18*b + 128) >> 8) + 128;
        }
        size_t i=(size_t)(y/2)*(s->w/2)+x/2;
        uplane[i]=(uint8_t)(su/4); vplane[i]=(uint8_t)(sv/4);
    }
}

void *tr_software_create(const tr_encoder_cfg_t *c, tr_packet_cb cb, void *ud) {
    if (!c || !cb || c->codec != TR_CODEC_H264 || c->width < 2 || c->height < 2 || (c->width&1) || (c->height&1)) return NULL;
    struct soft_ctx *s=calloc(1,sizeof(*s)); if (!s) return NULL;
    x264_param_t p; x264_param_default_preset(&p,"veryfast","zerolatency");
    p.i_csp=X264_CSP_I420; p.i_width=(int)c->width; p.i_height=(int)c->height;
    p.i_fps_num=c->fps?c->fps:60; p.i_fps_den=1; p.i_keyint_max=(int)(c->fps?c->fps:60)*2;
    p.i_keyint_min=1; p.b_repeat_headers=1; p.b_annexb=1; p.b_vfr_input=1;
    p.rc.i_rc_method=X264_RC_ABR; p.rc.i_bitrate=(int)((c->bitrate_bps?c->bitrate_bps:4000000)/1000);
    const char *profile = c->h264_profile_idc == 100 ? "high" : c->h264_profile_idc == 77 ? "main" : "baseline";
    if (x264_param_apply_profile(&p,profile)<0) goto fail;
    s->enc=x264_encoder_open(&p); if(!s->enc) goto fail;
    s->w=c->width; s->h=c->height; s->bitrate=c->bitrate_bps; s->cb=cb; s->ud=ud;
    s->ysz=(size_t)s->w*s->h; s->usz=s->ysz/4; s->yuv=malloc(s->ysz+2*s->usz); if(!s->yuv) goto fail;
    x264_picture_init(&s->pic);
    return s;
fail:
    if(s->enc) x264_encoder_close(s->enc);
    free(s->yuv); free(s); return NULL;
}

int tr_software_encode(void *v,const tr_frame_t *f,bool idr) {
    struct soft_ctx *s=v;
    if(!s||!f||f->is_dmabuf||!f->shm_data||f->width<1||f->height<1||f->stride<(size_t)f->width*4) return -1;
    double t=ms(); bgra_to_i420(s,f);
    s->pic.img.i_csp=X264_CSP_I420; s->pic.img.i_plane=3;
    s->pic.img.plane[0]=s->yuv; s->pic.img.plane[1]=s->yuv+s->ysz; s->pic.img.plane[2]=s->yuv+s->ysz+s->usz;
    s->pic.img.i_stride[0]=(int)s->w; s->pic.img.i_stride[1]=s->pic.img.i_stride[2]=(int)s->w/2;
    s->pic.i_pts=f->pts_us; s->pic.i_type=idr?X264_TYPE_IDR:X264_TYPE_AUTO;
    x264_nal_t *n=NULL; int nn=0; x264_picture_t out;
    int bytes=x264_encoder_encode(s->enc,&n,&nn,&s->pic,&out); if(bytes<0) return -1;
    if(bytes) { tr_encoded_pkt_t p={.data=n[0].p_payload,.size=(size_t)bytes,.pts_us=f->pts_us,.is_keyframe=out.b_keyframe!=0,.encode_ms=ms()-t}; s->cb(&p,s->ud); }
    return 0;
}
int tr_software_set_bitrate(void*v,uint32_t b) { struct soft_ctx*s=v; if(!s||!b)return -1; x264_param_t p; x264_encoder_parameters(s->enc,&p); p.rc.i_bitrate=(int)(b/1000); if(x264_encoder_reconfig(s->enc,&p)<0)return -1; s->bitrate=b; return 0; }
const char *tr_software_backend_name(const void*v) { return v?"software_x264":"software"; }
void tr_software_destroy(void*v) { struct soft_ctx*s=v; if(!s)return; if(s->enc)x264_encoder_close(s->enc); free(s->yuv); free(s); }
