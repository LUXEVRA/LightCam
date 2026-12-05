#include "android_windows_session.hpp"

#include "media/framing/control_protocol.hpp"

namespace lightcam::integration {
namespace {

core::VideoCodec to_video_codec(media::PacketCodecId id) {
    if (id == media::PacketCodecId::HEVC) return core::VideoCodec::HEVC;
    if (id == media::PacketCodecId::AV1) return core::VideoCodec::AV1;
    return core::VideoCodec::H264;
}

} // namespace

AndroidWindowsSession::AndroidWindowsSession(
    transport::ITransportAdapter& transport,
    media::MediaPipelineFanout& fanout,
    media::PreviewFrameQueue& preview_queue,
    media::IVideoDecoder& decoder,
    media::IVideoRenderer& renderer,
    core::FrameTelemetryTracker& perf_tracker,
    quality::RuntimePipelineBridge& bridge,
    core::WindowsDecodeCapabilities windows_caps)
    : transport_(transport),
      fanout_(fanout),
      preview_queue_(preview_queue),
      decoder_(decoder),
      renderer_(renderer),
      perf_tracker_(perf_tracker),
      bridge_(bridge),
      windows_caps_(std::move(windows_caps)) {}

bool AndroidWindowsSession::send_receiver_ready(uint64_t now_monotonic_us) {
    media::ControlMessage msg;
    msg.command = media::ControlCommand::ReceiverReady;
    const auto pkt = media::make_control_packet(msg, ++control_seq_, now_monotonic_us);
    return transport_.send_packet(pkt).ok;
}

SessionStepStats AndroidWindowsSession::poll_and_process_once(uint64_t now_monotonic_us) {
    SessionStepStats stats;
    const auto packets = transport_.poll_receive_packets();
    stats.packets_received = packets.size();

    for (const auto& pkt : packets) {
        if (pkt.header.type == media::PacketType::StreamConfig) {
            if (!pkt.payload) continue;
            media::StreamConfigV11 offer;
            const auto dval = media::deserialize_stream_config_v11(pkt.payload->data(), pkt.payload->size(), offer);
            if (!dval.valid) {
                stats.last_event = "Rejected malformed StreamConfig: " + dval.error;
                continue;
            }
            const auto neg = media::negotiate_stream_config(offer, windows_caps_);
            if (!neg.accepted) {
                stats.last_event = neg.explanation;
                continue;
            }
            active_config_ = neg.negotiated_config;
            media::DecoderInitConfig dcfg;
            dcfg.codec = to_video_codec(active_config_.video_codec);
            dcfg.width = active_config_.encoded_width;
            dcfg.height = active_config_.encoded_height;
            dcfg.prefer_hardware = true;
            dcfg.low_latency = (active_config_.supported_capabilities & media::CapLowLatency) != 0;
            dcfg.codec_extradata = active_config_.codec_init_data;

            const auto init_res = decoder_.initialize(dcfg);
            if (init_res.ok) {
                config_negotiated_ = true;
                stats.stream_config_applied = true;
                stats.last_event = neg.explanation;
                bridge_.set_requested_profile(core::make_custom_profile(
                    active_config_.encoded_width, active_config_.encoded_height, active_config_.fps, "Negotiated"));
                bridge_.update_active_decode_path(
                    decoder_.backend_type() == media::DecoderBackendType::D3D11Hardware,
                    decoder_.backend_type() == media::DecoderBackendType::SoftwareFallback,
                    {active_config_.encoded_width, active_config_.encoded_height});

                media::ControlMessage ack_msg;
                ack_msg.command = media::ControlCommand::StreamConfigAck;
                const auto ack_pkt = media::make_control_packet(ack_msg, ++control_seq_, now_monotonic_us);
                stats.stream_config_ack_sent = transport_.send_packet(ack_pkt).ok;
            } else {
                stats.last_event = "Decoder init failed: " + init_res.message;
            }
        } else if (pkt.header.type == media::PacketType::Video) {
            perf_tracker_.record_transmitted();
            fanout_.dispatch(pkt);
        } else if (pkt.header.type == media::PacketType::Audio) {
            fanout_.dispatch(pkt);
        }
    }

    if (!config_negotiated_) {
        return stats;
    }

    if (auto pv = preview_queue_.pop_for_presentation(now_monotonic_us)) {
        if (decoder_.submit_packet(*pv).ok) {
            while (auto frame = decoder_.retrieve_frame()) {
                ++stats.frames_decoded;
                perf_tracker_.record_decoded();
                if (renderer_.render_frame(*frame).ok) {
                    ++stats.frames_rendered;
                    const double interval_ms = (last_render_ts_us_ > 0 && now_monotonic_us > last_render_ts_us_)
                        ? static_cast<double>(now_monotonic_us - last_render_ts_us_) / 1000.0
                        : 16.667;
                    last_render_ts_us_ = now_monotonic_us;
                    perf_tracker_.record_rendered(interval_ms, {2.0, 1.5, 1.0, 0.5});
                }
            }
        }
    }
    return stats;
}

} // namespace lightcam::integration
