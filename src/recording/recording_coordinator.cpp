#include "recording_coordinator.hpp"

#include <limits>

namespace lightcam::recording {
namespace {

bool has_valid_codec_config_header(const media::SharedImmutableBuffer& cfg) {
    if (!cfg || cfg->size() < 4) {
        return false;
    }
    const auto& b = *cfg;
    // Accept Annex-B start codes (00 00 01 or 00 00 00 01) or AVCC/HVCC config version byte (0x01).
    const bool annexb_3 = (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x01);
    const bool annexb_4 = (b[0] == 0x00 && b[1] == 0x00 && b[2] == 0x00 && b[3] == 0x01);
    const bool avcc_hvcc = (b[0] == 0x01 && cfg->size() >= 7);
    return annexb_3 || annexb_4 || avcc_hvcc;
}

} // namespace

MetadataValidationResult validate_recording_metadata(const RecordingMetadata& meta) {
    MetadataValidationResult res;

    if (meta.output_path.empty()) {
        res.missing_fields.push_back("output_path");
    }
    if (meta.video_codec == media::PacketCodecId::Unknown) {
        res.missing_fields.push_back("video_codec");
    }
    if (meta.width < 160 || meta.height < 160 || (meta.width % 2) != 0 || (meta.height % 2) != 0) {
        res.missing_fields.push_back("video_dimensions (must be >= 160 and even-aligned)");
    }
    if (meta.timebase_num == 0 || meta.timebase_den == 0) {
        res.missing_fields.push_back("timebase (non-zero rational num/den required)");
    }
    if (meta.video_codec == media::PacketCodecId::H264 || meta.video_codec == media::PacketCodecId::HEVC) {
        if (!has_valid_codec_config_header(meta.video_codec_config)) {
            res.missing_fields.push_back("video_codec_config (valid SPS/PPS/VPS Annex-B or AVCC/HVCC header required)");
        }
    }
    if (meta.has_b_frames_requiring_dts && !meta.dts_available) {
        res.missing_fields.push_back("dts (decode timestamps required when B-frames are present)");
    }
    if (meta.has_audio) {
        if (meta.audio_codec == media::PacketCodecId::Unknown) {
            res.missing_fields.push_back("audio_codec");
        }
        if (meta.audio_sample_rate_hz < 8000 || meta.audio_sample_rate_hz > 192000) {
            res.missing_fields.push_back("audio_sample_rate_hz (must be 8000..192000 Hz)");
        }
        if (meta.audio_channels == 0 || meta.audio_channels > 8) {
            res.missing_fields.push_back("audio_channels (must be 1..8)");
        }
        if (meta.audio_sample_duration_us == 0) {
            res.missing_fields.push_back("audio_sample_duration_us");
        }
        if (meta.container == RecordingContainer::MP4 && meta.audio_codec == media::PacketCodecId::PCM) {
            res.missing_fields.push_back("container_audio_compatibility (raw PCM unsupported in MP4; use MKV or AAC/Opus)");
        }
    }
    if (meta.default_frame_duration_us == 0) {
        res.warnings.push_back("default_frame_duration_us is 0; container will rely on inter-packet PTS deltas.");
    }

    res.sufficient_for_muxing = res.missing_fields.empty();
    return res;
}

void RecordingIntegrityMonitor::observe_packet(const media::MediaPacket& packet) {
    ++packets_processed_;
    if (packet.header.is_keyframe()) {
        ++keyframes_seen_;
    }

    const uint32_t sid = packet.header.stream_id;
    const uint64_t seq = packet.header.sequence_number;
    const uint64_t pts = packet.header.monotonic_timestamp_us;

    auto it = stream_state_.find(sid);
    if (it != stream_state_.end()) {
        // Hardening Fix #9: uint64_t overflow-safe per-stream sequence arithmetic.
        if (it->second.last_seq == std::numeric_limits<uint64_t>::max()) {
            if (seq != 0U) {
                ++out_of_order_;
            }
        } else if (seq <= it->second.last_seq) {
            ++out_of_order_;
        } else {
            const uint64_t diff = seq - it->second.last_seq;
            if (diff > 1U) {
                sequence_gaps_ += (diff - 1U);
            }
        }

        if (pts < it->second.last_pts_us) {
            ++timestamp_regressions_;
        }
        it->second.last_seq = seq;
        it->second.last_pts_us = pts;
    } else {
        stream_state_[sid] = StreamTrackState{seq, pts};
    }
}

void RecordingIntegrityMonitor::observe_queue_overflow(uint64_t overflow_count) {
    queue_overflows_ += overflow_count;
}

void RecordingIntegrityMonitor::observe_backpressure() {
    backpressure_ = true;
}

void RecordingIntegrityMonitor::observe_muxer_error() {
    ++muxer_errors_;
}

RecordingIntegrityReport RecordingIntegrityMonitor::current_report() const {
    RecordingIntegrityReport r;
    r.status = IntegrityStatus::InProgress;
    r.packets_processed = packets_processed_;
    r.keyframes_seen = keyframes_seen_;
    r.sequence_gaps = sequence_gaps_;
    r.out_of_order_packets = out_of_order_;
    r.timestamp_regressions = timestamp_regressions_;
    r.queue_overflow_events = queue_overflows_;
    r.muxer_write_errors = muxer_errors_;
    r.backpressure_observed = backpressure_;
    return r;
}

RecordingIntegrityReport RecordingIntegrityMonitor::finalize_report(bool aborted, bool producer_stopped_cleanly) const {
    RecordingIntegrityReport r = current_report();
    if (aborted || muxer_errors_ > 0) {
        r.status = IntegrityStatus::AbortedError;
        r.summary = "Recording aborted or encountered muxer write errors; file is incomplete.";
        return r;
    }
    if (!producer_stopped_cleanly) {
        r.status = IntegrityStatus::IncompleteCorrupted;
        r.summary = "Recording finalized without producer-stop drain barrier; trailing packets may be missing.";
        return r;
    }
    if (packets_processed_ == 0 ||
        sequence_gaps_ > 0 ||
        out_of_order_ > 0 ||
        timestamp_regressions_ > 0 ||
        queue_overflows_ > 0) {
        r.status = IntegrityStatus::IncompleteCorrupted;
        r.summary = "Recording integrity compromised (gaps=" + std::to_string(sequence_gaps_) +
                    ", out_of_order=" + std::to_string(out_of_order_) +
                    ", ts_regressions=" + std::to_string(timestamp_regressions_) +
                    ", overflows=" + std::to_string(queue_overflows_) +
                    "); NOT reported as complete.";
        return r;
    }
    r.status = IntegrityStatus::CompleteVerified;
    r.summary = "Recording finalized cleanly after producer-stop drain barrier with zero packet gaps, overflows, or timestamp regressions.";
    return r;
}

void RecordingIntegrityMonitor::reset() {
    stream_state_.clear();
    packets_processed_ = 0;
    keyframes_seen_ = 0;
    sequence_gaps_ = 0;
    out_of_order_ = 0;
    timestamp_regressions_ = 0;
    queue_overflows_ = 0;
    muxer_errors_ = 0;
    backpressure_ = false;
}

void RecordingErrorHandler::report_error(const std::string& msg) {
    errors_.push_back(msg);
    if (callback_) {
        callback_(msg);
    }
}

RecordingCoordinator::RecordingCoordinator(
    media::RecordingPacketQueue& queue,
    media::PipelineTelemetry& telemetry,
    std::shared_ptr<IRecordingMuxer> muxer)
    : queue_(queue),
      telemetry_(telemetry),
      muxer_(std::move(muxer)) {}

MuxerStatus RecordingCoordinator::start_session(const std::string& session_id, const RecordingMetadata& metadata) {
    if (session_.active) {
        return {false, "A recording session is already active."};
    }
    if (!muxer_) {
        error_handler_.report_error("No IRecordingMuxer configured.");
        return {false, "No IRecordingMuxer configured."};
    }

    const auto val = validate_recording_metadata(metadata);
    if (!val.sufficient_for_muxing) {
        std::string msg = "Insufficient recording metadata for valid " + to_string(metadata.container) + " muxing: ";
        for (size_t i = 0; i < val.missing_fields.size(); ++i) {
            msg += val.missing_fields[i];
            if (i + 1 < val.missing_fields.size()) msg += ", ";
        }
        error_handler_.report_error(msg);
        return {false, msg};
    }

    const auto open_st = muxer_->open(metadata);
    if (!open_st.ok) {
        error_handler_.report_error(open_st.message);
        return open_st;
    }

    integrity_.reset();
    producer_stopped_.store(false, std::memory_order_release);
    const auto snap = telemetry_.snapshot();
    baseline_overflow_count_ = snap.recording_overflow_events;
    baseline_backpressure_count_ = snap.recording_backpressure_events;

    session_.session_id = session_id;
    session_.metadata = metadata;
    session_.active = true;
    session_.producer_stopped_before_finalize = false;
    session_.final_report = integrity_.current_report();
    return {true, "Recording session " + session_id + " started."};
}

void RecordingCoordinator::sync_queue_telemetry() {
    const auto snap = telemetry_.snapshot();
    if (snap.recording_backpressure_events > baseline_backpressure_count_) {
        integrity_.observe_backpressure();
        baseline_backpressure_count_ = snap.recording_backpressure_events;
    }
    if (snap.recording_overflow_events > baseline_overflow_count_) {
        integrity_.observe_queue_overflow(snap.recording_overflow_events - baseline_overflow_count_);
        baseline_overflow_count_ = snap.recording_overflow_events;
        error_handler_.report_error("Recording queue overflow detected; recording integrity compromised.");
    }
}

size_t RecordingCoordinator::drain_available_packets() {
    if (!session_.active || !muxer_) {
        return 0;
    }

    size_t drained = 0;
    while (auto pkt = queue_.pop_next_ordered()) {
        integrity_.observe_packet(*pkt);
        const auto wst = muxer_->write_packet(*pkt);
        if (!wst.ok) {
            integrity_.observe_muxer_error();
            error_handler_.report_error(wst.message);
            abort_session(wst.message);
            return drained;
        }
        ++drained;
    }

    sync_queue_telemetry();
    return drained;
}

RecordingIntegrityReport RecordingCoordinator::stop_session() {
    if (!session_.active) {
        return session_.final_report;
    }

    const bool barrier_satisfied = producer_stopped_.load(std::memory_order_acquire);
    session_.producer_stopped_before_finalize = barrier_satisfied;
    if (!barrier_satisfied) {
        error_handler_.report_error("stop_session() called before notify_producer_stopped() drain barrier.");
    }

    // Drain completely until queue is empty.
    drain_available_packets();
    if (!session_.active) {
        return session_.final_report;
    }

    const auto fin = muxer_->finalize();
    if (!fin.ok) {
        integrity_.observe_muxer_error();
        error_handler_.report_error(fin.message);
    }

    session_.active = false;
    session_.final_report = integrity_.finalize_report(!fin.ok, barrier_satisfied);
    return session_.final_report;
}

RecordingIntegrityReport RecordingCoordinator::abort_session(const std::string& reason) {
    if (muxer_) {
        muxer_->abort();
    }
    error_handler_.report_error("Recording aborted: " + reason);
    session_.active = false;
    session_.final_report = integrity_.finalize_report(true, false);
    return session_.final_report;
}

} // namespace lightcam::recording
