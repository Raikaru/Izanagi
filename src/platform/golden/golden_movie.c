/* Native VP9 + M8d HCA/ADX, no libavformat. */
#include "p4pc/golden_movie.h"
#include "p4pc/golden_audio.h"
#include "p4pc/game_mode.h"
#include "../../movie/mpeg2_dec.h"
#include <libavcodec/avcodec.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
#include <errno.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

struct P4GoldenMovie {
    P4Usm *demux;
    AVCodecContext *codec;
    AVFrame *frame;
    AVPacket *packet;
    P4GoldenHca *hca;
    P4GoldenAdx *adx;
    uint8_t *audio;
    unsigned channel;
    uint32_t sent, received, audio_position;
    int flushed;
    atomic_int failed;
};
int p4_golden_movie_open(P4GoldenMovie **out, P4UsmRead read, void *context,
                          uint64_t size, unsigned channel, uint64_t user_key)
{
    /* No source read, allocation, decoder registration or key use in PS2 mode. */
    if (p4_game_mode()!=P4_GAME_MODE_GOLDEN) return -1;
    if (!out || channel>=P4_USM_AUDIO_TRACKS) return -1;
    *out=NULL;
    P4GoldenMovie *m=calloc(1,sizeof *m);
    if (!m) return -1;
    atomic_init(&m->failed,0);
    m->channel=channel;
    if (p4_usm_open(&m->demux,read,context,size)) goto fail;
    const P4UsmInfo *i=p4_usm_info(m->demux);
    const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_VP9);
    if (!codec) goto fail;
    m->codec=avcodec_alloc_context3(codec);
    m->frame=av_frame_alloc(); m->packet=av_packet_alloc();
    if (!m->codec || !m->frame || !m->packet) goto fail;
    m->codec->thread_count=1;
    m->codec->err_recognition=AV_EF_EXPLODE;
    m->codec->pkt_timebase=(AVRational){(int)i->fps_d,(int)i->fps_n};
    if (avcodec_open2(m->codec,codec,NULL)<0) goto fail;
    const P4UsmAudioInfo *a=&i->audio[channel];
    if (a->present) {
        size_t n;
        if (p4_usm_audio(m->demux,channel,&m->audio,&n)) goto fail;
        if (n>=4 && (m->audio[0]&0x7f)=='H' && (m->audio[1]&0x7f)=='C' && (m->audio[2]&0x7f)=='A') {
            if (a->codec!=4 || p4_golden_hca_open(&m->hca,m->audio,n,user_key,0,NULL,0)) goto fail;
            const P4GoldenHcaInfo *h=p4_golden_hca_format(m->hca);
            if (h->rate!=a->rate || h->channels!=a->channels || h->frames<a->samples) goto fail;
        } else {
            if (p4_golden_adx_open(&m->adx,m->audio,n)) goto fail;
            const P4GoldenAdxInfo *h=p4_golden_adx_format(m->adx);
            if (h->rate!=a->rate || h->channels!=a->channels || h->frames<a->samples) goto fail;
        }
    } else {
        /* Silent movies are valid only if no alternative language track was ignored. */
        for (unsigned j=0;j<P4_USM_AUDIO_TRACKS;++j) if (i->audio[j].present) goto fail;
    }
    *(volatile uint64_t *)&user_key=0;
    p4_usm_rewind(m->demux);
    *out=m; return 0;
fail:
    *(volatile uint64_t *)&user_key=0;
    p4_golden_movie_close(m); return -1;
}
const P4UsmInfo *p4_golden_movie_info(const P4GoldenMovie *m)
{ return m ? p4_usm_info(m->demux) : NULL; }
int p4_golden_movie_next(P4GoldenMovie *m, P4Mpeg2Frame *out)
{
    if (!m || !out || atomic_load(&m->failed)) return -1;
    const P4UsmInfo *i=p4_usm_info(m->demux);
    for (;;) {
        av_frame_unref(m->frame);
        int rc=avcodec_receive_frame(m->codec,m->frame);
        if (!rc) {
            AVFrame *f=m->frame;
            if (f->format!=AV_PIX_FMT_YUV420P || f->width!=(int)i->width || f->height!=(int)i->height ||
                m->received>=i->frames) goto fail;
            memset(out,0,sizeof *out);
            out->width=(int)i->display_width; out->height=(int)i->display_height;
            for (int c=0;c<3;++c) { out->plane[c]=f->data[c]; out->stride[c]=f->linesize[c]; }
            out->pict_type=f->pict_type;
            out->pts=av_rescale_q(m->received,(AVRational){(int)i->fps_d,(int)i->fps_n},(AVRational){1,90000});
            out->color_range=f->color_range==AVCOL_RANGE_JPEG ? 2 : 1;
            out->colorspace=f->colorspace;
            /* Owner-approved BT.709 fallback for unspecified HD metadata; explicit signalling wins. */
            if (out->colorspace==AVCOL_SPC_UNSPECIFIED) out->colorspace=AVCOL_SPC_BT709;
            out->av=f;
            ++m->received;
            return 1;
        }
        if (rc==AVERROR_EOF) {
            if (m->received!=i->frames) goto fail;
            return 0;
        }
        if (rc!=AVERROR(EAGAIN) || m->flushed) goto fail;
        P4UsmPacket p;
        rc=p4_usm_next_video(m->demux,&p);
        if (rc<0) goto fail;
        if (!rc) {
            if (avcodec_send_packet(m->codec,NULL)<0) goto fail;
            m->flushed=1; continue;
        }
        P4GoldenSpan frame; uint64_t pts;
        if (p4_usm_video(i,&p,m->sent,&frame,&pts)) goto fail;
        av_packet_unref(m->packet);
        m->packet->data=(uint8_t *)frame.bytes; m->packet->size=(int)frame.size;
        m->packet->pts=(int64_t)pts;
        if (avcodec_send_packet(m->codec,m->packet)<0) goto fail;
        ++m->sent;
    }
fail:
    atomic_store(&m->failed,1); return -1;
}
int p4_golden_movie_audio(P4GoldenMovie *m, int16_t *pcm, uint32_t frames)
{
    if (!m || !pcm || atomic_load(&m->failed)) return -1;
    const P4UsmAudioInfo *a=&p4_usm_info(m->demux)->audio[m->channel];
    uint32_t left=a->samples-m->audio_position;
    if (frames>left) frames=left;
    if (!frames) return 0;
    int rc=m->hca ? p4_golden_hca_pull(m->hca,pcm,frames) :
                   m->adx ? p4_golden_adx_pull(m->adx,pcm,frames) : 0;
    if (rc<=0) { atomic_store(&m->failed,1); return -1; }
    m->audio_position+=(uint32_t)rc;
    return rc;
}
void p4_golden_movie_close(P4GoldenMovie *m)
{
    if (!m) return;
    p4_golden_hca_close(m->hca); p4_golden_adx_close(m->adx);
    av_packet_free(&m->packet); av_frame_free(&m->frame); avcodec_free_context(&m->codec);
    p4_usm_close(m->demux); free(m->audio); free(m);
}
int p4_golden_movie_rgba(struct SwsContext **context, const P4Mpeg2Frame *f,
                          uint8_t *rgba, int width, int height)
{
    if (!context || !f || !rgba || width<=0 || width>8192 || height<=0 || height>8192) return -1;
    *context=sws_getCachedContext(*context,f->width,f->height,AV_PIX_FMT_YUV420P,
                                  width,height,AV_PIX_FMT_RGBA,SWS_BILINEAR,NULL,NULL,NULL);
    if (!*context) return -1;
    int matrix=f->colorspace==AVCOL_SPC_BT709 ? SWS_CS_ITU709 :
               f->colorspace==AVCOL_SPC_BT2020_NCL ? SWS_CS_BT2020 : SWS_CS_ITU601;
    if (sws_setColorspaceDetails(*context,sws_getCoefficients(matrix),f->color_range==2,
                                 sws_getCoefficients(matrix),1,0,1<<16,1<<16)<0) return -1;
    const uint8_t *src[4]={f->plane[0],f->plane[1],f->plane[2],NULL};
    int stride[4]={f->stride[0],f->stride[1],f->stride[2],0};
    uint8_t *dst[4]={rgba,NULL,NULL,NULL};
    int dst_stride[4]={width*4,0,0,0};
    return sws_scale(*context,src,stride,0,f->height,dst,dst_stride)==height ? 0 : -1;
}
