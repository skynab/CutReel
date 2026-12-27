#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "zaro/core/render/ColorPipeline.h"
#include "zaro/core/render/ToneMap.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

#include "Ffi.h"

namespace zaro::platform::ffmpeg {
namespace {

/// The encoder's preferred sample format.
///
/// AVCodec::sample_fmts was deprecated in FFmpeg 7.1 in favour of
/// avcodec_get_supported_config. Both are supported here so the Linux builds,
/// which trail Homebrew by a release or two, still compile.
AVSampleFormat preferredSampleFormat(const AVCodec* codec) {
#if LIBAVCODEC_VERSION_MAJOR > 61 || \
    (LIBAVCODEC_VERSION_MAJOR == 61 && LIBAVCODEC_VERSION_MINOR >= 13)
    const void* configs = nullptr;
    int count = 0;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &configs,
                                     &count) >= 0 &&
        configs != nullptr && count > 0) {
        return static_cast<const AVSampleFormat*>(configs)[0];
    }
#else
    if (codec->sample_fmts != nullptr) {
        return codec->sample_fmts[0];
    }
#endif
    return AV_SAMPLE_FMT_FLTP;
}

bool endsWith(const std::string& text, const char* suffix) {
    const std::string tail{suffix};
    return text.size() >= tail.size() &&
           text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

/// The pixel formats an encoder takes, ending in `AV_PIX_FMT_NONE`, for the
/// same two FFmpeg generations `preferredSampleFormat` serves.
std::vector<AVPixelFormat> supportedPixelFormats(const AVCodec* codec) {
    std::vector<AVPixelFormat> out;
#if LIBAVCODEC_VERSION_MAJOR > 61 || \
    (LIBAVCODEC_VERSION_MAJOR == 61 && LIBAVCODEC_VERSION_MINOR >= 13)
    const void* configs = nullptr;
    int count = 0;
    if (avcodec_get_supported_config(nullptr, codec, AV_CODEC_CONFIG_PIX_FORMAT, 0, &configs,
                                     &count) >= 0 &&
        configs != nullptr) {
        const auto* formats = static_cast<const AVPixelFormat*>(configs);
        out.assign(formats, formats + count);
    }
#else
    for (const AVPixelFormat* each = codec->pix_fmts; each != nullptr && *each != AV_PIX_FMT_NONE;
         ++each) {
        out.push_back(*each);
    }
#endif
    out.push_back(AV_PIX_FMT_NONE);
    return out;
}

/// The name of the encoder FFmpeg would pick for this container and this kind
/// of stream, or empty when it has none.
std::string defaultEncoderName(const AVOutputFormat* format, const std::string& path,
                               AVMediaType type) {
    const AVCodecID id = av_guess_codec(format, nullptr, path.c_str(), nullptr, type);
    if (id == AV_CODEC_ID_NONE) {
        return {};
    }
    const AVCodec* codec = avcodec_find_encoder(id);
    return codec != nullptr ? std::string{codec->name} : std::string{};
}

/// The encoder a file is written with when nobody named one. MOV and MP4 keep
/// the choices they always had; anything else takes what FFmpeg pairs with the
/// container -- PNG for .png, TIFF for .tif.
std::string standardVideoEncoder(const std::string& path, OutputKind kind) {
    if (kind == OutputKind::Movie) {
        return endsWith(path, ".mov") ? "prores_ks" : "libx264";
    }
    if (kind == OutputKind::Pictures) {
        return defaultEncoderName(av_guess_format("image2", nullptr, nullptr), path,
                                  AVMEDIA_TYPE_VIDEO);
    }
    return {};
}

/// Bits per channel of a pixel format: its first component's, which for every
/// format chosen here is all of them.
std::int32_t depthOf(AVPixelFormat format) {
    const AVPixFmtDescriptor* descriptor = av_pix_fmt_desc_get(format);
    return descriptor != nullptr ? descriptor->comp[0].depth : 0;
}

/// The pixel format a picture is written in: for this encoder, this kind of
/// file, with or without its coverage, at `bitDepth` bits a channel -- zero
/// for the format's own, which is what every caller got before there was a
/// choice.
///
/// One function, so that the format the encoder opens with and the depths
/// `pictureDepthsFor` offers are the same answer: a depth offered is a depth
/// that opens. A depth the file cannot hold is refused, never padded out or
/// quietly lowered -- an 8-bit picture in a 16-bit file looks like it worked.
Result<AVPixelFormat> pictureFormatFor(const AVCodec* codec, const std::string& name, bool pictures,
                                       bool alpha, std::int32_t bitDepth) {
    const bool prores = name.find("prores") != std::string::npos;
    const std::string depthText = std::to_string(bitDepth);
    // A picture sequence is asked below whether its format holds one.
    if (alpha && !prores && !pictures) {
        return Error{ErrorCode::Unsupported,
                     "only ProRes 4444 and picture sequences carry an alpha channel here; "
                     "asking for one from '" +
                         name + "' would composite the picture onto black and look like it worked"};
    }
    const std::vector<AVPixelFormat> formats = supportedPixelFormats(codec);
    const auto takes = [&](AVPixelFormat format) {
        return std::find(formats.begin(), formats.end(), format) != formats.end();
    };

    if (!pictures) {
        if (prores) {
            // 4444 when the coverage is wanted: prores_ks picks its profile
            // from the pixel format. ProRes is a 10-bit codec, and is written
            // at 10 bits whatever else is asked.
            if (bitDepth != 0 && bitDepth != 10) {
                return Error{ErrorCode::Unsupported,
                             "ProRes is written at 10 bits, not " + depthText};
            }
            return alpha ? AV_PIX_FMT_YUVA444P10LE : AV_PIX_FMT_YUV422P10LE;
        }
        if (bitDepth == 0 || bitDepth == 8) {
            return AV_PIX_FMT_YUV420P;
        }
        // 4:2:0 still, at the depth asked: what H.264 High 10 and HEVC Main 10
        // are. Whether this build's encoder can is its own business -- x264 and
        // x265 are each built for one depth or several -- so it is asked.
        const AVPixelFormat wanted = bitDepth == 10   ? AV_PIX_FMT_YUV420P10
                                     : bitDepth == 12 ? AV_PIX_FMT_YUV420P12
                                                      : AV_PIX_FMT_NONE;
        if (wanted == AV_PIX_FMT_NONE || !takes(wanted)) {
            return Error{ErrorCode::Unsupported, "'" + name +
                                                     "' in this build of FFmpeg cannot write " +
                                                     depthText + "-bit pictures"};
        }
        return wanted;
    }

    // A picture file is RGB, or full-range Y'CbCr for a JPEG: whichever of the
    // encoder's formats loses least from the RGB it is handed -- or from the
    // RGBA, when the coverage is kept, and from 16 bits of either when that
    // many are asked for.
    if (bitDepth != 0 && bitDepth != 8 && bitDepth != 16) {
        return Error{ErrorCode::Unsupported,
                     "a picture sequence is written at 8 or 16 bits a channel, not " + depthText};
    }
    const bool deep = bitDepth == 16;
    const AVPixelFormat given = deep ? (alpha ? AV_PIX_FMT_RGBA64 : AV_PIX_FMT_RGB48)
                                     : (alpha ? AV_PIX_FMT_RGBA : AV_PIX_FMT_RGB24);
    AVPixelFormat chosen =
        avcodec_find_best_pix_fmt_of_list(formats.data(), given, alpha ? 1 : 0, nullptr);
    if (chosen == AV_PIX_FMT_NONE) {
        return Error{ErrorCode::Unsupported,
                     "'" + name + "' takes no picture format this program can give it"};
    }
    // The best a format without alpha can do with RGBA is to drop it, which is
    // the plausible-looking file this refuses to write.
    if (alpha && (av_pix_fmt_desc_get(chosen)->flags & AV_PIX_FMT_FLAG_ALPHA) == 0) {
        return Error{ErrorCode::Unsupported,
                     "'" + name +
                         "' pictures cannot hold an alpha channel; a PNG or TIFF "
                         "sequence can"};
    }
    // The same for depth: the best a JPEG can do with 16 bits is 8 of them.
    if (deep && depthOf(chosen) < 16) {
        return Error{ErrorCode::Unsupported,
                     "'" + name +
                         "' pictures cannot hold 16 bits a channel; a PNG or TIFF "
                         "sequence can"};
    }
    // The "J" formats are full-range Y'CbCr under an old name FFmpeg now warns
    // about; the same layout told it is full range is what it wants instead,
    // where the encoder takes it.
    const std::pair<AVPixelFormat, AVPixelFormat> renamed[] = {
        {AV_PIX_FMT_YUVJ420P, AV_PIX_FMT_YUV420P},
        {AV_PIX_FMT_YUVJ422P, AV_PIX_FMT_YUV422P},
        {AV_PIX_FMT_YUVJ444P, AV_PIX_FMT_YUV444P},
    };
    for (const auto& [old, current] : renamed) {
        if (chosen == old && takes(current)) {
            chosen = current;
        }
    }
    return chosen;
}

}  // namespace

Result<OutputKind> outputKindFor(const std::string& path) {
    // A picture first, by the name the image muxer answers to. Asked before
    // guessing a container, because `still.png` with no frame number guesses
    // the animated-PNG muxer, which is a movie nobody meant to make.
    if (const AVOutputFormat* image = av_guess_format("image2", nullptr, nullptr);
        image != nullptr && image->extensions != nullptr &&
        av_match_ext(path.c_str(), image->extensions) != 0) {
        if (av_filename_number_test(path.c_str()) == 0) {
            return Error{ErrorCode::InvalidData,
                         "a picture sequence needs a frame number in its name, such as "
                         "shot_%06d.png: " +
                             path};
        }
        return OutputKind::Pictures;
    }
    const AVOutputFormat* format = av_guess_format(nullptr, path.c_str(), nullptr);
    if (format == nullptr) {
        return Error{ErrorCode::Unsupported, "no container goes by the name " + path};
    }
    // Sound containers that can also carry a cover picture still name a video
    // codec for it, so they are known by name as well as by having none.
    const std::string_view name{format->name};
    if (format->video_codec == AV_CODEC_ID_NONE || name == "wav" || name == "w64" ||
        name == "aiff" || name == "flac" || name == "mp3") {
        return OutputKind::Sound;
    }
    return OutputKind::Movie;
}

std::string pictureFramePath(const std::string& pattern, std::int64_t number) {
    std::vector<char> buffer(pattern.size() + 32);
    if (av_get_frame_filename2(buffer.data(), static_cast<int>(buffer.size()), pattern.c_str(),
                               static_cast<int>(number), 0) < 0) {
        return {};
    }
    return std::string{buffer.data()};
}

PictureDepths pictureDepthsFor(const std::string& path, const std::string& videoCodec, bool alpha) {
    PictureDepths out;
    const auto kind = outputKindFor(path);
    if (!kind || *kind == OutputKind::Sound) {
        return out;
    }
    const std::string name = !videoCodec.empty() ? videoCodec : standardVideoEncoder(path, *kind);
    const AVCodec* codec = avcodec_find_encoder_by_name(name.c_str());
    if (codec == nullptr) {
        return out;
    }
    const bool pictures = *kind == OutputKind::Pictures;
    if (const auto standard = pictureFormatFor(codec, name, pictures, alpha, 0)) {
        out.standard = depthOf(*standard);
    }
    for (const std::int32_t depth : {8, 10, 12, 16}) {
        if (pictureFormatFor(codec, name, pictures, alpha, depth)) {
            out.available.push_back(depth);
        }
    }
    return out;
}

struct Encoder::State {
    AVFormatContext* format{nullptr};
    CodecContextPtr videoCodec;
    CodecContextPtr audioCodec;
    AVStream* videoStream{nullptr};
    AVStream* audioStream{nullptr};

    FramePtr videoFrame;
    FramePtr audioFrame;
    PacketPtr packet;
    SwsContextPtr scaler;
    SwrContextPtr resampler;

    std::vector<std::uint8_t> rgb;
    /// The same at 16 bits a channel, for a file that holds more than 8.
    std::vector<std::uint16_t> deepRgb;
    /// Scratch for the rolloff, kept between frames: a tone-mapped copy is
    /// frame-sized and an export allocating one per frame would spend more time
    /// in the allocator than in the encoder.
    render::RgbaImage toneMapped;
    EncodeSettings settings;
    std::int64_t videoPts{0};
    std::int64_t videoPackets{0};
    std::int64_t audioPts{0};
    bool headerWritten{false};
    bool finished{false};

    ~State() {
        if (format != nullptr) {
            if (headerWritten && !finished) {
                av_write_trailer(format);
            }
            if ((format->oformat->flags & AVFMT_NOFILE) == 0 && format->pb != nullptr) {
                avio_closep(&format->pb);
            }
            avformat_free_context(format);
        }
    }
};

Encoder::Encoder() = default;
Encoder::~Encoder() = default;

Result<std::unique_ptr<Encoder>> Encoder::open(const EncodeSettings& settings) {
    const auto kind = outputKindFor(settings.path);
    if (!kind) {
        return kind.error();
    }
    const bool pictures = *kind == OutputKind::Pictures;
    const bool picture = *kind != OutputKind::Sound;
    const bool sound = *kind != OutputKind::Pictures && settings.includeAudio;
    if (*kind == OutputKind::Sound && !settings.includeAudio) {
        return Error{ErrorCode::InvalidData,
                     "a sound file with the sound left out would be empty: " + settings.path};
    }
    if (picture && (settings.width <= 0 || settings.height <= 0)) {
        return Error{ErrorCode::InvalidData, "the output has no frame size"};
    }
    // Encoders overwhelmingly require even dimensions for subsampled formats,
    // and a confusing failure deep inside libavcodec is worse than saying so.
    if (picture && (settings.width % 2 != 0 || settings.height % 2 != 0)) {
        return Error{ErrorCode::Unsupported, "output dimensions must be even"};
    }

    auto encoder = std::unique_ptr<Encoder>(new Encoder());
    encoder->state_ = std::make_unique<State>();
    State& state = *encoder->state_;

    // The image muxer named outright for pictures: guessed from the name, a
    // .png that happened to suit the animated-PNG muxer better would be one.
    if (const int rc = avformat_alloc_output_context2(
            &state.format, nullptr, pictures ? "image2" : nullptr, settings.path.c_str());
        rc < 0 || state.format == nullptr) {
        return toError(rc, "choosing a container for " + settings.path);
    }

    // MOV and MP4 keep the choices they always had. Anything else takes what
    // FFmpeg pairs with the container: PNG for .png, PCM for .wav.
    const bool isMov = endsWith(settings.path, ".mov");
    const bool isMovie = *kind == OutputKind::Movie;
    std::string videoName = settings.videoCodec;
    if (videoName.empty() && picture) {
        videoName = standardVideoEncoder(settings.path, *kind);
    }
    // PCM by default in MOV: it has no encoder delay and no padding, so the
    // sample count out equals the sample count in and drift is measurable
    // rather than merely plausible.
    std::string audioName = settings.audioCodec;
    if (audioName.empty() && sound) {
        audioName = isMov     ? "pcm_s16le"
                    : isMovie ? "aac"
                              : defaultEncoderName(state.format->oformat, settings.path,
                                                   AVMEDIA_TYPE_AUDIO);
    }

    // The picture, unless the file is sound alone.
    if (picture) {
        const AVCodec* videoCodec = avcodec_find_encoder_by_name(videoName.c_str());
        if (videoCodec == nullptr) {
            return Error{ErrorCode::Unsupported,
                         "this FFmpeg build has no encoder '" + videoName + "'"};
        }

        state.videoStream = avformat_new_stream(state.format, nullptr);
        state.videoCodec.reset(avcodec_alloc_context3(videoCodec));
        if (state.videoStream == nullptr || !state.videoCodec) {
            return Error{ErrorCode::Internal, "out of memory setting up the video stream"};
        }

        AVCodecContext& video = *state.videoCodec;
        video.width = settings.width;
        video.height = settings.height;
        video.time_base = AVRational{static_cast<int>(settings.frameRate.den()),
                                     static_cast<int>(settings.frameRate.num())};
        video.framerate = toAv(settings.frameRate);
        const bool prores = videoName.find("prores") != std::string::npos;
        const auto format =
            pictureFormatFor(videoCodec, videoName, pictures, settings.alpha, settings.bitDepth);
        if (!format) {
            return format.error();
        }
        video.pix_fmt = *format;
        // Its own profile with the coverage, besides the pixel format: being
        // explicit is the difference between a file that carries alpha and one
        // that quietly does not.
        if (settings.alpha && prores) {
            video.profile = 4;  // FF_PROFILE_PRORES_4444
        }
        video.colorspace = AVCOL_SPC_BT709;
        video.color_primaries = AVCOL_PRI_BT709;
        video.color_trc = AVCOL_TRC_BT709;
        video.color_range = AVCOL_RANGE_MPEG;
        if (pictures) {
            video.color_range = AVCOL_RANGE_JPEG;
            if ((av_pix_fmt_desc_get(video.pix_fmt)->flags & AV_PIX_FMT_FLAG_RGB) != 0) {
                video.colorspace = AVCOL_SPC_RGB;
            }
        }
        if (settings.videoBitRate > 0) {
            video.bit_rate = settings.videoBitRate;
        }
        if ((state.format->oformat->flags & AVFMT_GLOBALHEADER) != 0) {
            video.flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }

        // Let the encoder use the machine. libavcodec's default thread count is
        // one, and it is only read at open time -- so an export that never said
        // otherwise encoded on a single core no matter how many the machine had.
        // The decoder has always asked for this (DecoderOptions::threadCount is 0,
        // which is the same "decide for yourself"); the encoder was simply never
        // told, and on a 1080x1920 timeline that was the difference between an
        // export running at a tenth of realtime and one that keeps up.
        //
        // Zero rather than a number of our own: FFmpeg counts the cores, and a
        // count picked here would be wrong on the next machine. Frame and slice
        // threading both, because which one an encoder can actually use is the
        // encoder's business -- x264 slices, others do not, and asking for both
        // lets each take what it has.
        video.thread_count = 0;
        video.thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;

        if (const int rc = avcodec_open2(state.videoCodec.get(), videoCodec, nullptr); rc < 0) {
            return toError(rc, "opening the video encoder");
        }
        if (const int rc = avcodec_parameters_from_context(state.videoStream->codecpar,
                                                           state.videoCodec.get());
            rc < 0) {
            return toError(rc, "describing the video stream");
        }
        state.videoStream->time_base = video.time_base;
    }

    if (sound) {
        const AVCodec* audioCodec = avcodec_find_encoder_by_name(audioName.c_str());
        if (audioCodec == nullptr) {
            return Error{ErrorCode::Unsupported,
                         "this FFmpeg build has no encoder '" + audioName + "'"};
        }
        state.audioStream = avformat_new_stream(state.format, nullptr);
        state.audioCodec.reset(avcodec_alloc_context3(audioCodec));
        if (state.audioStream == nullptr || !state.audioCodec) {
            return Error{ErrorCode::Internal, "out of memory setting up the audio stream"};
        }

        AVCodecContext& audio = *state.audioCodec;
        audio.sample_rate = static_cast<int>(settings.audioSampleRate.roundToInt());
        av_channel_layout_default(&audio.ch_layout, settings.audioChannels);
        audio.sample_fmt = preferredSampleFormat(audioCodec);
        audio.time_base = AVRational{1, audio.sample_rate};
        if ((state.format->oformat->flags & AVFMT_GLOBALHEADER) != 0) {
            audio.flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }
        if (const int rc = avcodec_open2(state.audioCodec.get(), audioCodec, nullptr); rc < 0) {
            return toError(rc, "opening the audio encoder");
        }
        if (const int rc = avcodec_parameters_from_context(state.audioStream->codecpar,
                                                           state.audioCodec.get());
            rc < 0) {
            return toError(rc, "describing the audio stream");
        }
        state.audioStream->time_base = audio.time_base;
    }

    if (pictures) {
        // Numbered by where each frame sits in the sequence, so a range from
        // the middle lands under the numbers its frames have on the timeline.
        if (const int rc = av_opt_set_int(state.format->priv_data, "start_number",
                                          settings.firstFrameNumber, 0);
            rc < 0) {
            return toError(rc, "numbering the picture sequence");
        }
    }

    if ((state.format->oformat->flags & AVFMT_NOFILE) == 0) {
        if (const int rc = avio_open(&state.format->pb, settings.path.c_str(), AVIO_FLAG_WRITE);
            rc < 0) {
            return toError(rc, "opening " + settings.path + " for writing");
        }
    }
    if (const int rc = avformat_write_header(state.format, nullptr); rc < 0) {
        return toError(rc, "writing the container header");
    }
    state.headerWritten = true;

    state.videoFrame = makeFrame();
    state.audioFrame = makeFrame();
    state.packet = makePacket();
    if (!state.videoFrame || !state.audioFrame || !state.packet) {
        return Error{ErrorCode::Internal, "out of memory allocating encoder scratch"};
    }
    state.settings = settings;
    if (!picture) {
        return encoder;
    }
    state.videoFrame->format = state.videoCodec->pix_fmt;
    state.videoFrame->width = state.videoCodec->width;
    state.videoFrame->height = state.videoCodec->height;
    if (const int rc = av_frame_get_buffer(state.videoFrame.get(), 32); rc < 0) {
        return toError(rc, "allocating an encoder frame");
    }
    // Four components when the coverage is kept, three otherwise. Sized from
    // the same flag the writer reads, so the buffer cannot be a component
    // narrower than what is about to be written into it.
    // Sixteen bits a channel when the file holds more than eight, so that what
    // the working space has is what reaches the encoder's conversion.
    const std::size_t samples = static_cast<std::size_t>(settings.width) *
                                (settings.alpha ? 4U : 3U) *
                                static_cast<std::size_t>(settings.height);
    if (depthOf(state.videoCodec->pix_fmt) > 8) {
        state.deepRgb.resize(samples);
    } else {
        state.rgb.resize(samples);
    }
    return encoder;
}

namespace {

/// Pull finished packets out of an encoder and hand them to the muxer.
///
/// `defaultDuration` is in the codec's timebase and fills in for encoders that
/// do not set one. It matters more than it looks: the muxer otherwise infers
/// each packet's duration from the gap to the next, and the final packet has no
/// next -- so it lands in the file with a duration of zero, inside the sample
/// index but outside the stream's declared duration. The file then looks
/// complete and decodes one frame short.
Status drain(AVFormatContext* format, AVCodecContext* codec, AVStream* stream, AVPacket* packet,
             std::int64_t defaultDuration, std::int64_t* counter = nullptr) {
    while (true) {
        const int rc = avcodec_receive_packet(codec, packet);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) {
            return {};
        }
        if (rc < 0) {
            return toError(rc, "receiving an encoded packet");
        }
        if (packet->duration == 0) {
            packet->duration = defaultDuration;
        }
        av_packet_rescale_ts(packet, codec->time_base, stream->time_base);
        packet->stream_index = stream->index;
        if (counter != nullptr) {
            ++(*counter);
        }
        const int written = av_interleaved_write_frame(format, packet);
        av_packet_unref(packet);
        if (written < 0) {
            return toError(written, "writing a packet");
        }
    }
}

}  // namespace

Status Encoder::writeVideo(const render::RgbaImage& frame) {
    State& state = *state_;
    if (!state.videoCodec) {
        return Error{ErrorCode::InvalidData, "this output has no picture"};
    }
    if (!frame.isValid()) {
        return Error{ErrorCode::InvalidData, "cannot encode an invalid frame"};
    }
    if (frame.width() != state.videoCodec->width || frame.height() != state.videoCodec->height) {
        return Error{ErrorCode::InvalidData, "frame size does not match the output"};
    }

    // Tone mapped before encoding, not inside it. The encoder's job is to
    // write what it is given and clip what does not fit; making sure nothing
    // needs clipping is a separate decision, and keeping the two apart is what
    // lets a project with nothing above white go through unchanged.
    const render::RgbaImage* toEncode = &frame;
    if (state.settings.highlightKnee < 1.0) {
        state.toneMapped = frame.clone();
        render::toneMap(state.toneMapped, static_cast<float>(state.settings.highlightKnee));
        toEncode = &state.toneMapped;
    }

    // At 16 bits a channel when the file holds more than 8. Handing a 10-bit
    // ProRes or a 16-bit PNG 8 bits padded out is a file that says it is deep
    // and bands like one that is not -- which is what every ProRes this program
    // wrote was, until the conversion was given what the working space has.
    const bool keepAlpha = state.settings.alpha;
    const bool deep = !state.deepRgb.empty();
    const std::int32_t components = keepAlpha ? 4 : 3;
    const std::int32_t stride = frame.width() * components * (deep ? 2 : 1);
    const auto transfer = state.settings.transfer;
    Status converted =
        deep ? (keepAlpha
                    ? render::toDisplayRgba64(*toEncode, state.deepRgb.data(), stride, transfer)
                    : render::toDisplayRgb48(*toEncode, state.deepRgb.data(), stride, transfer))
             : (keepAlpha ? render::toDisplayRgba32(*toEncode, state.rgb.data(), stride, transfer)
                          : render::toDisplayRgb24(*toEncode, state.rgb.data(), stride, transfer));
    if (!converted) {
        return converted;
    }
    const AVPixelFormat given = deep ? (keepAlpha ? AV_PIX_FMT_RGBA64 : AV_PIX_FMT_RGB48)
                                     : (keepAlpha ? AV_PIX_FMT_RGBA : AV_PIX_FMT_RGB24);

    state.scaler.reset(sws_getCachedContext(
        state.scaler.release(), frame.width(), frame.height(), given, frame.width(), frame.height(),
        state.videoCodec->pix_fmt, SWS_BICUBIC, nullptr, nullptr, nullptr));
    if (!state.scaler) {
        return Error{ErrorCode::Unsupported, "no conversion to the encoder's pixel format"};
    }
    // RGB in is full range; the encoder is told the output is limited, so the
    // conversion has to be told as well or every export is washed out. A
    // picture file is the exception: full range out, as its encoder was told.
    const int fullOut = state.videoCodec->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
    sws_setColorspaceDetails(state.scaler.get(), sws_getCoefficients(SWS_CS_DEFAULT), 1,
                             sws_getCoefficients(SWS_CS_ITU709), fullOut, 0, 1 << 16, 1 << 16);

    if (const int rc = av_frame_make_writable(state.videoFrame.get()); rc < 0) {
        return toError(rc, "preparing an encoder frame");
    }
    const std::uint8_t* sourcePlanes[1] = {
        deep ? reinterpret_cast<const std::uint8_t*>(state.deepRgb.data()) : state.rgb.data()};
    const int sourceStrides[1] = {stride};
    if (const int rc = sws_scale(state.scaler.get(), sourcePlanes, sourceStrides, 0, frame.height(),
                                 state.videoFrame->data, state.videoFrame->linesize);
        rc < 0) {
        return toError(rc, "converting for the encoder");
    }

    // The timestamp is the frame counter, not a running sum of durations.
    // Nothing accumulates, so nothing can drift.
    state.videoFrame->pts = state.videoPts++;
    if (const int rc = avcodec_send_frame(state.videoCodec.get(), state.videoFrame.get()); rc < 0) {
        return toError(rc, "encoding a video frame");
    }
    // One frame, in the video codec's timebase.
    return drain(state.format, state.videoCodec.get(), state.videoStream, state.packet.get(), 1,
                 &state.videoPackets);
}

Status Encoder::writeAudio(const media::AudioBuffer& samples) {
    State& state = *state_;
    if (state.audioStream == nullptr) {
        return Error{ErrorCode::InvalidData, "this output has no audio stream"};
    }
    if (samples.sampleCount() == 0) {
        return {};
    }

    AVCodecContext& codec = *state.audioCodec;
    if (!state.resampler) {
        SwrContext* raw = nullptr;
        AVChannelLayout inLayout{};
        av_channel_layout_default(&inLayout, samples.channelCount());
        const int rc = swr_alloc_set_opts2(
            &raw, &codec.ch_layout, codec.sample_fmt, codec.sample_rate, &inLayout,
            AV_SAMPLE_FMT_FLTP, static_cast<int>(samples.sampleRate().roundToInt()), 0, nullptr);
        av_channel_layout_uninit(&inLayout);
        if (rc < 0) {
            return toError(rc, "configuring the audio output converter");
        }
        state.resampler.reset(raw);
        if (const int init = swr_init(state.resampler.get()); init < 0) {
            return toError(init, "initialising the audio output converter");
        }
    }

    // Some encoders demand a fixed block size; PCM and the like accept any.
    const int blockSize =
        codec.frame_size > 0 ? codec.frame_size : static_cast<int>(samples.sampleCount());

    std::vector<const std::uint8_t*> inputPlanes(static_cast<std::size_t>(samples.channelCount()));
    for (std::int32_t channel = 0; channel < samples.channelCount(); ++channel) {
        inputPlanes[static_cast<std::size_t>(channel)] =
            reinterpret_cast<const std::uint8_t*>(samples.channel(channel));
    }

    // Feed the converter, then pull fixed-size blocks out of it. swr buffers the
    // remainder internally, so a block boundary never falls between two calls.
    if (const int rc = swr_convert(state.resampler.get(), nullptr, 0, inputPlanes.data(),
                                   static_cast<int>(samples.sampleCount()));
        rc < 0) {
        return toError(rc, "buffering audio for the encoder");
    }

    while (swr_get_out_samples(state.resampler.get(), 0) >= blockSize) {
        av_frame_unref(state.audioFrame.get());
        state.audioFrame->format = codec.sample_fmt;
        state.audioFrame->nb_samples = blockSize;
        if (const int rc = av_channel_layout_copy(&state.audioFrame->ch_layout, &codec.ch_layout);
            rc < 0) {
            return toError(rc, "setting the audio channel layout");
        }
        if (const int rc = av_frame_get_buffer(state.audioFrame.get(), 0); rc < 0) {
            return toError(rc, "allocating an audio frame");
        }
        const int produced =
            swr_convert(state.resampler.get(), state.audioFrame->data, blockSize, nullptr, 0);
        if (produced < 0) {
            return toError(produced, "converting audio for the encoder");
        }
        if (produced == 0) {
            break;
        }
        state.audioFrame->nb_samples = produced;
        state.audioFrame->pts = state.audioPts;
        state.audioPts += produced;

        if (const int rc = avcodec_send_frame(state.audioCodec.get(), state.audioFrame.get());
            rc < 0) {
            return toError(rc, "encoding audio");
        }
        if (Status status = drain(state.format, state.audioCodec.get(), state.audioStream,
                                  state.packet.get(), produced);
            !status) {
            return status;
        }
    }
    return {};
}

Status Encoder::finish() {
    State& state = *state_;
    if (state.finished) {
        return {};
    }

    if (state.resampler) {
        // Whatever the converter is still holding, padded out to one last block.
        while (swr_get_out_samples(state.resampler.get(), 0) > 0) {
            const int remaining = swr_get_out_samples(state.resampler.get(), 0);
            av_frame_unref(state.audioFrame.get());
            state.audioFrame->format = state.audioCodec->sample_fmt;
            state.audioFrame->nb_samples = remaining;
            if (av_channel_layout_copy(&state.audioFrame->ch_layout, &state.audioCodec->ch_layout) <
                0) {
                break;
            }
            if (av_frame_get_buffer(state.audioFrame.get(), 0) < 0) {
                break;
            }
            const int produced =
                swr_convert(state.resampler.get(), state.audioFrame->data, remaining, nullptr, 0);
            if (produced <= 0) {
                break;
            }
            state.audioFrame->nb_samples = produced;
            state.audioFrame->pts = state.audioPts;
            state.audioPts += produced;
            if (avcodec_send_frame(state.audioCodec.get(), state.audioFrame.get()) < 0) {
                break;
            }
            if (Status status = drain(state.format, state.audioCodec.get(), state.audioStream,
                                      state.packet.get(), produced);
                !status) {
                return status;
            }
        }
    }

    if (state.videoCodec) {
        if (const int rc = avcodec_send_frame(state.videoCodec.get(), nullptr); rc < 0) {
            return toError(rc, "flushing the video encoder");
        }
        if (Status status = drain(state.format, state.videoCodec.get(), state.videoStream,
                                  state.packet.get(), 1, &state.videoPackets);
            !status) {
            return status;
        }
    }
    if (state.audioCodec) {
        avcodec_send_frame(state.audioCodec.get(), nullptr);
        if (Status status = drain(state.format, state.audioCodec.get(), state.audioStream,
                                  state.packet.get(), 0);
            !status) {
            return status;
        }
    }

    if (const int rc = av_write_trailer(state.format); rc < 0) {
        return toError(rc, "finalising the file");
    }
    state.finished = true;

    // And close the file, here rather than in ~State. finish() is what says the
    // export is done, and on Windows a file that is still open is a file that
    // cannot be renamed, moved or deleted -- so leaving the handle alive until
    // the encoder happens to go out of scope makes "done" mean nothing to the
    // caller. Every one of ours reads the file straight afterwards.
    //
    // avio_closep nulls the pointer, so ~State's own close is a no-op after
    // this and a finish() that returned early above still closes there.
    if ((state.format->oformat->flags & AVFMT_NOFILE) == 0 && state.format->pb != nullptr) {
        if (const int rc = avio_closep(&state.format->pb); rc < 0) {
            return toError(rc, "closing the file");
        }
    }
    return {};
}

std::int64_t Encoder::framesWritten() const {
    return state_->videoPts;
}
std::int64_t Encoder::videoPacketsWritten() const {
    return state_->videoPackets;
}
std::int64_t Encoder::samplesWritten() const {
    return state_->audioPts;
}

}  // namespace zaro::platform::ffmpeg
