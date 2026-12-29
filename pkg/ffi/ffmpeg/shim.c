/* The only code in Bloodstream that touches FFmpeg's structs. Their layouts change between major
 * versions, so this file is compiled against the installed headers and Blood sees only the flat
 * types declared here and in sys.blood.
 *
 * - A handle is used by one thread at a time, which may change between calls.
 * - No borrowed pointer is kept after a call returns.
 * - Functions answering `int` return a negative AVERROR code on failure. `error_text` then explains
 *   it, when asked on the same thread before any other call.
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avstring.h>
#include <libavutil/channel_layout.h>
#include <libavutil/log.h>
#include <libavutil/macros.h>
#include <libavutil/opt.h>

#if LIBAVCODEC_VERSION_INT < AV_VERSION_INT(60, 31, 0)
#error "bloodstream.ffi.ffmpeg needs FFmpeg 6.1 or newer"
#endif

/* What FFmpeg logged first during the current call. It goes into the error instead of stderr. */
static _Thread_local char logged[512];

static void capture_log(void *source, int level, const char *format, va_list args) {
    (void)source;
    if (level > AV_LOG_ERROR || logged[0] != '\0') return;
    vsnprintf(logged, sizeof logged, format, args);
    logged[strcspn(logged, "\n")] = '\0';
}

static void install_log(void) { av_log_set_callback(capture_log); }

static void begin_call(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, install_log);
    logged[0] = '\0';
}

/* Copies as much of `text` as fits and answers how many bytes that was. */
static size_t copy_text(const char *text, uint8_t *out, size_t capacity) {
    size_t length = strlen(text);
    if (length > capacity) length = capacity;
    if (length > 0) memcpy(out, text, length);
    return length;
}

size_t bloodstream_ffmpeg_error_text(int32_t code, uint8_t *out, size_t capacity) {
    char reason[AV_ERROR_MAX_STRING_SIZE];
    char text[sizeof logged + sizeof reason + 2];
    av_strerror(code, reason, sizeof reason);
    snprintf(text, sizeof text, "%s%s%s", logged, logged[0] ? ": " : "", reason);
    return copy_text(text, out, capacity);
}

enum { TEXT_VERSION, TEXT_LICENSE, TEXT_CONFIGURATION };

size_t bloodstream_ffmpeg_build_text(uint32_t which, uint8_t *out, size_t capacity) {
    switch (which) {
    case TEXT_VERSION: return copy_text(av_version_info(), out, capacity);
    case TEXT_LICENSE: return copy_text(avcodec_license(), out, capacity);
    case TEXT_CONFIGURATION: return copy_text(avcodec_configuration(), out, capacity);
    default: return 0;
    }
}

/* Muxing */

/* How one stream's packet times turn into the file's. */
struct lane {
    /* What packet times count. The muxer may pick another unit for the file. */
    AVRational timebase;
    /* Nanoseconds from the whole unit that packet times start at to the file's zero. */
    int64_t offset;
};

struct muxer {
    AVFormatContext *format;
    AVPacket *packet;
    struct lane *lanes;
    /* -1 when closed. */
    int file;
};

struct video_track {
    uint32_t codec;
    uint32_t width;
    uint32_t height;
    /* ITU-T H.273 code points, which FFmpeg's enums use too. */
    uint32_t primaries;
    uint32_t transfer;
    uint32_t matrix;
    uint32_t full_range;
    uint32_t rate_num;
    uint32_t rate_den;
    uint32_t padding;
    int64_t offset;
};

struct audio_track {
    uint32_t codec;
    uint32_t rate;
    uint32_t channels;
    uint32_t packet_length;
    uint32_t priming;
    uint32_t layout;
    int64_t offset;
};

struct packet_info {
    int64_t pts;
    int64_t dts;
    uint64_t size;
    uint32_t duration;
    uint32_t keyframe;
};

#if LIBAVFORMAT_VERSION_MAJOR >= 61
static int write_file(void *source, const uint8_t *bytes, int size) {
#else
static int write_file(void *source, uint8_t *bytes, int size) {
#endif
    const struct muxer *muxer = source;
    int written = 0;
    while (written < size) {
        ssize_t count = write(muxer->file, bytes + written, (size_t)(size - written));
        if (count >= 0) written += (int)count;
        else if (errno != EINTR) return AVERROR(errno);
    }
    return size;
}

static int64_t seek_file(void *source, int64_t offset, int whence) {
    const struct muxer *muxer = source;
    /* FFmpeg also asks for the size this way, which it can do without. */
    if (whence != SEEK_SET && whence != SEEK_CUR && whence != SEEK_END) return AVERROR(ENOSYS);
    off_t at = lseek(muxer->file, offset, whence);
    return at < 0 ? AVERROR(errno) : at;
}

/* Writes out what FFmpeg buffered and closes the file, if one is open. */
static int close_file(struct muxer *muxer) {
    int code = 0;
    AVIOContext *io = muxer->format ? muxer->format->pb : NULL;
    if (io) {
        avio_flush(io);
        code = io->error;
        av_freep(&io->buffer);
        avio_context_free(&muxer->format->pb);
    }
    if (muxer->file >= 0 && close(muxer->file) < 0 && code >= 0) code = AVERROR(errno);
    muxer->file = -1;
    return code;
}

void bloodstream_ffmpeg_muxer_free(struct muxer *muxer) {
    close_file(muxer);
    avformat_free_context(muxer->format);
    av_packet_free(&muxer->packet);
    av_free(muxer->lanes);
    av_free(muxer);
}

struct muxer *bloodstream_ffmpeg_muxer_new(uint32_t container) {
    static const char *const names[] = {"mp4", "mov", "matroska"};
    begin_call();
    if (container >= FF_ARRAY_ELEMS(names)) return NULL;
    struct muxer *muxer = av_mallocz(sizeof *muxer);
    if (!muxer) return NULL;
    muxer->file = -1;
    muxer->packet = av_packet_alloc();
    if (!muxer->packet ||
        avformat_alloc_output_context2(&muxer->format, NULL, names[container], NULL) < 0) {
        bloodstream_ffmpeg_muxer_free(muxer);
        return NULL;
    }
    /* Finished fragments and clusters reach the OS at once, so they outlive a crash. */
    muxer->format->flags |= AVFMT_FLAG_FLUSH_PACKETS;
    return muxer;
}

static int push_stream(struct muxer *muxer, struct lane lane, const uint8_t *config,
                       size_t config_size, const uint8_t *name, size_t name_size,
                       AVStream **pushed) {
    unsigned index = muxer->format->nb_streams;
    struct lane *lanes = av_realloc_array(muxer->lanes, index + 1, sizeof *lanes);
    if (!lanes) return AVERROR(ENOMEM);
    lanes[index] = lane;
    muxer->lanes = lanes;

    AVStream *stream = avformat_new_stream(muxer->format, NULL);
    if (!stream) return AVERROR(ENOMEM);
    stream->time_base = lane.timebase;
    if (config_size > 0) {
        if (config_size > INT32_MAX - AV_INPUT_BUFFER_PADDING_SIZE) return AVERROR(EINVAL);
        stream->codecpar->extradata = av_mallocz(config_size + AV_INPUT_BUFFER_PADDING_SIZE);
        if (!stream->codecpar->extradata) return AVERROR(ENOMEM);
        memcpy(stream->codecpar->extradata, config, config_size);
        stream->codecpar->extradata_size = (int)config_size;
    }
    if (name_size > 0) {
        char *title = av_strndup((const char *)name, name_size);
        if (!title) return AVERROR(ENOMEM);
        /* Matroska shows the first, MP4 and MOV the second. */
        int code = av_dict_set(&stream->metadata, "title", title, 0);
        if (code >= 0) code = av_dict_set(&stream->metadata, "handler_name", title, 0);
        av_free(title);
        if (code < 0) return code;
    }
    *pushed = stream;
    return 0;
}

int32_t bloodstream_ffmpeg_muxer_push_video(struct muxer *muxer, const struct video_track *track,
                                            const uint8_t *config, size_t config_size,
                                            const uint8_t *name, size_t name_size) {
    static const enum AVCodecID codecs[] = {AV_CODEC_ID_H264, AV_CODEC_ID_HEVC, AV_CODEC_ID_AV1};
    begin_call();
    if (track->codec >= FF_ARRAY_ELEMS(codecs)) return AVERROR(EINVAL);
    if (track->rate_num > INT32_MAX || track->rate_den > INT32_MAX) return AVERROR(EINVAL);
    AVRational rate = {(int)track->rate_num, (int)track->rate_den};
    struct lane lane = {av_inv_q(rate), track->offset};
    AVStream *stream;
    int code = push_stream(muxer, lane, config, config_size, name, name_size, &stream);
    if (code < 0) return code;
    stream->avg_frame_rate = rate;
    AVCodecParameters *parameters = stream->codecpar;
    parameters->codec_type = AVMEDIA_TYPE_VIDEO;
    parameters->codec_id = codecs[track->codec];
    parameters->width = (int)track->width;
    parameters->height = (int)track->height;
    parameters->color_primaries = (enum AVColorPrimaries)track->primaries;
    parameters->color_trc = (enum AVColorTransferCharacteristic)track->transfer;
    parameters->color_space = (enum AVColorSpace)track->matrix;
    parameters->color_range = track->full_range ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
    /* Apple players refuse the default `hev1`. */
    if (parameters->codec_id == AV_CODEC_ID_HEVC && strcmp(muxer->format->oformat->name, "matroska"))
        parameters->codec_tag = MKTAG('h', 'v', 'c', '1');
    return 0;
}

static const enum AVCodecID AUDIO_CODECS[] = {AV_CODEC_ID_AAC, AV_CODEC_ID_OPUS, AV_CODEC_ID_FLAC};

enum { LAYOUT_MONO, LAYOUT_STEREO, LAYOUT_SURROUND51, LAYOUT_SURROUND71, LAYOUT_DISCRETE };

static AVChannelLayout channel_layout(uint32_t layout, uint32_t channels) {
    switch (layout) {
    case LAYOUT_MONO: return (AVChannelLayout)AV_CHANNEL_LAYOUT_MONO;
    case LAYOUT_STEREO: return (AVChannelLayout)AV_CHANNEL_LAYOUT_STEREO;
    /* The codecs have one kind of 5.1 surround channel, which FFmpeg calls "back". */
    case LAYOUT_SURROUND51: return (AVChannelLayout)AV_CHANNEL_LAYOUT_5POINT1_BACK;
    case LAYOUT_SURROUND71: return (AVChannelLayout)AV_CHANNEL_LAYOUT_7POINT1;
    default:
        return (AVChannelLayout){.order = AV_CHANNEL_ORDER_UNSPEC, .nb_channels = (int)channels};
    }
}

int32_t bloodstream_ffmpeg_muxer_push_audio(struct muxer *muxer, const struct audio_track *track,
                                            const uint8_t *config, size_t config_size,
                                            const uint8_t *name, size_t name_size) {
    begin_call();
    if (track->codec >= FF_ARRAY_ELEMS(AUDIO_CODECS)) return AVERROR(EINVAL);
    if (track->packet_length > INT32_MAX || track->priming > INT32_MAX) return AVERROR(EINVAL);
    struct lane lane = {{1, (int)track->rate}, track->offset};
    AVStream *stream;
    int code = push_stream(muxer, lane, config, config_size, name, name_size, &stream);
    if (code < 0) return code;
    AVCodecParameters *parameters = stream->codecpar;
    parameters->codec_type = AVMEDIA_TYPE_AUDIO;
    parameters->codec_id = AUDIO_CODECS[track->codec];
    parameters->sample_rate = (int)track->rate;
    parameters->frame_size = (int)track->packet_length;
    parameters->initial_padding = (int)track->priming;
    /* RFC 7845 asks players to decode 80 ms before a seek target. */
    if (parameters->codec_id == AV_CODEC_ID_OPUS) parameters->seek_preroll = 3840;
    parameters->ch_layout = channel_layout(track->layout, track->channels);
    return 0;
}

/* Writes the header of a file just created. */
static int start_file(struct muxer *muxer, uint32_t has_video) {
    enum { BUFFER_SIZE = 256 * 1024 };
    uint8_t *buffer = av_malloc(BUFFER_SIZE);
    if (!buffer) return AVERROR(ENOMEM);
    muxer->format->pb = avio_alloc_context(buffer, BUFFER_SIZE, 1, muxer, NULL, write_file, seek_file);
    if (!muxer->format->pb) {
        av_free(buffer);
        return AVERROR(ENOMEM);
    }
    AVDictionary *options = NULL;
    int code = 0;
    if (strcmp(muxer->format->oformat->name, "matroska")) {
        /* `delay_moov` waits for the first packets, whose times the priming edit list needs. */
        code = av_dict_set(&options, "movflags", "frag_keyframe+delay_moov+default_base_moof", 0);
        /* Microseconds. Without video there are no keyframes to cut at. */
        if (code >= 0 && !has_video) code = av_dict_set(&options, "frag_duration", "2000000", 0);
    }
    if (code >= 0) code = avformat_write_header(muxer->format, &options);
    av_dict_free(&options);
    if (code < 0) return code;
    /* Matroska's header does not report a full disk by itself. */
    avio_flush(muxer->format->pb);
    return muxer->format->pb->error;
}

/* Creates the file, refusing one that exists, and writes its header. Leaves no file on failure. */
int32_t bloodstream_ffmpeg_muxer_start(struct muxer *muxer, const uint8_t *path, size_t path_size,
                                       uint32_t has_video) {
    begin_call();
    if (path_size == 0) return AVERROR(ENOENT);
    if (muxer->file >= 0 || memchr(path, '\0', path_size)) return AVERROR(EINVAL);
    char *name = av_strndup((const char *)path, path_size);
    if (!name) return AVERROR(ENOMEM);
    int code;
    /* FFmpeg writes through this descriptor. Its own opening by name would replace a file. */
    muxer->file = open(name, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
    if (muxer->file < 0) {
        code = AVERROR(errno);
    } else {
        code = start_file(muxer, has_video);
        if (code < 0) {
            close_file(muxer);
            unlink(name);
        }
    }
    av_free(name);
    return code;
}

int32_t bloodstream_ffmpeg_muxer_write(struct muxer *muxer, uint32_t track,
                                       const struct packet_info *info, const uint8_t *bytes,
                                       size_t size) {
    begin_call();
    if (track >= muxer->format->nb_streams || size > INT32_MAX) return AVERROR(EINVAL);
    AVPacket *packet = muxer->packet;
    int code = av_new_packet(packet, (int)size);
    if (code < 0) return code;
    if (size > 0) memcpy(packet->data, bytes, size);
    packet->stream_index = (int)track;
    packet->pts = info->pts;
    packet->dts = info->dts;
    packet->duration = info->duration;
    if (info->keyframe) packet->flags |= AV_PKT_FLAG_KEY;
    AVRational unit = muxer->format->streams[track]->time_base;
    av_packet_rescale_ts(packet, muxer->lanes[track].timebase, unit);
    int64_t offset = av_rescale_q(muxer->lanes[track].offset, (AVRational){1, 1000000000}, unit);
    packet->pts -= offset;
    packet->dts -= offset;
    return av_interleaved_write_frame(muxer->format, packet);
}

/* Writes what is still queued and the index, and closes the file. */
int32_t bloodstream_ffmpeg_muxer_finish(struct muxer *muxer) {
    begin_call();
    int code = av_write_trailer(muxer->format);
    int closed = close_file(muxer);
    return code < 0 ? code : closed;
}

/* Audio encoding */

struct encoder {
    AVCodecContext *context;
    AVFrame *frame;
    AVPacket *packet;
};

struct encoder_info {
    uint32_t packet_length;
    uint32_t priming;
    uint64_t config_size;
};

void bloodstream_ffmpeg_encoder_free(struct encoder *encoder) {
    avcodec_free_context(&encoder->context);
    av_frame_free(&encoder->frame);
    av_packet_free(&encoder->packet);
    av_free(encoder);
}

struct encoder *bloodstream_ffmpeg_encoder_new(void) {
    begin_call();
    struct encoder *encoder = av_mallocz(sizeof *encoder);
    if (!encoder) return NULL;
    encoder->frame = av_frame_alloc();
    encoder->packet = av_packet_alloc();
    if (!encoder->frame || !encoder->packet) {
        bloodstream_ffmpeg_encoder_free(encoder);
        return NULL;
    }
    return encoder;
}

/* `bit_rate` is ignored by FLAC. */
int32_t bloodstream_ffmpeg_encoder_open(struct encoder *encoder, uint32_t codec, uint32_t rate,
                                        uint32_t layout, uint32_t channels, uint32_t bit_rate,
                                        struct encoder_info *info) {
    /* Every encoder Bloodstream may use, in the order of `AUDIO_CODECS`. Never add a GPL one. */
    static const struct {
        const char *name;
        enum AVSampleFormat format;
    } encoders[] = {
        {"aac", AV_SAMPLE_FMT_FLTP},
        {"libopus", AV_SAMPLE_FMT_FLT},
        {"flac", AV_SAMPLE_FMT_S32},
    };
    begin_call();
    if (codec >= FF_ARRAY_ELEMS(encoders) || encoder->context) return AVERROR(EINVAL);
    const AVCodec *found = avcodec_find_encoder_by_name(encoders[codec].name);
    if (!found) return AVERROR_ENCODER_NOT_FOUND;
    AVCodecContext *context = encoder->context = avcodec_alloc_context3(found);
    if (!context) return AVERROR(ENOMEM);
    context->sample_fmt = encoders[codec].format;
    if (context->sample_fmt == AV_SAMPLE_FMT_S32) context->bits_per_raw_sample = 24;
    context->sample_rate = (int)rate;
    context->time_base = (AVRational){1, (int)rate};
    context->bit_rate = bit_rate;
    context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    context->ch_layout = channel_layout(layout, channels);
    int code = 0;
    /* Opus otherwise assigns speakers to channels that have none. */
    if (found->id == AV_CODEC_ID_OPUS && layout == LAYOUT_DISCRETE)
        code = av_opt_set_int(context->priv_data, "mapping_family", 255, 0);
    if (code < 0) return code;
    code = avcodec_open2(context, found, NULL);
    if (code < 0) return code;

    encoder->frame->format = context->sample_fmt;
    encoder->frame->sample_rate = context->sample_rate;
    encoder->frame->nb_samples = context->frame_size;
    code = av_channel_layout_copy(&encoder->frame->ch_layout, &context->ch_layout);
    if (code < 0) return code;
    code = av_frame_get_buffer(encoder->frame, 0);
    if (code < 0) return code;
    info->packet_length = (uint32_t)context->frame_size;
    info->priming = (uint32_t)context->initial_padding;
    info->config_size = (uint64_t)context->extradata_size;
    return 0;
}

int32_t bloodstream_ffmpeg_encoder_config(struct encoder *encoder, uint8_t *out, size_t size) {
    begin_call();
    if (size != (size_t)encoder->context->extradata_size) return AVERROR(EINVAL);
    if (size > 0) memcpy(out, encoder->context->extradata, size);
    return 0;
}

/* Takes at most one packet's worth of interleaved samples, each in -1..=1. None ends the stream. */
int32_t bloodstream_ffmpeg_encoder_send(struct encoder *encoder, const float *samples, size_t count,
                                        int64_t pts) {
    begin_call();
    AVCodecContext *context = encoder->context;
    if (count == 0) return avcodec_send_frame(context, NULL);
    AVFrame *frame = encoder->frame;
    size_t channels = (size_t)context->ch_layout.nb_channels;
    size_t length = count / channels;
    if (length * channels != count || length > (size_t)context->frame_size) return AVERROR(EINVAL);
    int code = av_frame_make_writable(frame);
    if (code < 0) return code;
    frame->nb_samples = (int)length;
    frame->pts = pts;
    if (context->sample_fmt == AV_SAMPLE_FMT_FLTP) {
        for (size_t channel = 0; channel < channels; channel++) {
            float *plane = (float *)frame->extended_data[channel];
            for (size_t i = 0; i < length; i++) plane[i] = samples[i * channels + channel];
        }
    } else if (context->sample_fmt == AV_SAMPLE_FMT_FLT) {
        memcpy(frame->data[0], samples, count * sizeof *samples);
    } else {
        /* 24 bits in the high end of 32. Full scale up is one step short of full scale down. */
        int32_t *out = (int32_t *)frame->data[0];
        for (size_t i = 0; i < count; i++) {
            long value = lrintf(samples[i] * 8388608.0f);
            out[i] = (int32_t)(value > 8388607 ? 8388607 : value) * 256;
        }
    }
    return avcodec_send_frame(context, frame);
}

/* Answers 1 with a packet that `encoder_read` then copies out, or 0 when there is none yet. */
int32_t bloodstream_ffmpeg_encoder_receive(struct encoder *encoder, struct packet_info *info) {
    begin_call();
    AVPacket *packet = encoder->packet;
    int code;
    /* FLAC ends with an empty packet that only carries a checksum. */
    do code = avcodec_receive_packet(encoder->context, packet);
    while (code >= 0 && packet->size == 0);
    if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return 0;
    if (code < 0) return code;
    info->pts = packet->pts;
    info->dts = packet->dts;
    info->size = (uint64_t)packet->size;
    info->duration = (uint32_t)packet->duration;
    info->keyframe = (packet->flags & AV_PKT_FLAG_KEY) != 0;
    return 1;
}

int32_t bloodstream_ffmpeg_encoder_read(struct encoder *encoder, uint8_t *out, size_t size) {
    begin_call();
    AVPacket *packet = encoder->packet;
    if (size != (size_t)packet->size) return AVERROR(EINVAL);
    memcpy(out, packet->data, size);
    av_packet_unref(packet);
    return 0;
}
