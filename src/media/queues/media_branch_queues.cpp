#include "media_branch_queues.hpp"

#include <algorithm>

namespace lightcam::media {

PreviewFrameQueue::PreviewFrameQueue(PreviewQueueConfig config, PipelineTelemetry& telemetry)
    : config_(config),
      telemetry_(telemetry),
      ring_(config.capacity < 2 ? 2 : config.capacity) {}

bool PreviewFrameQueue::push(MediaPacket packet) {
    if (!ring_.try_push(std::move(packet))) {
        telemetry_.inc_preview_processing_drops();
        telemetry_.set_preview_occupancy(ring_.size_approx());
        return false;
    }
    telemetry_.inc_preview_queued();
    telemetry_.set_preview_occupancy(ring_.size_approx());
    return true;
}

std::optional<MediaPacket> PreviewFrameQueue::pop_for_presentation(uint64_t now_monotonic_us) {
    auto current = ring_.try_pop();
    if (!current.has_value()) {
        telemetry_.set_preview_occupancy(0);
        return std::nullopt;
    }

    if (config_.policy == PreviewDeliveryPolicy::LowLatency) {
        while (auto newer = ring_.try_pop()) {
            telemetry_.inc_preview_stale_discarded();
            current = std::move(newer);
        }
    } else if (config_.max_frame_age_us > 0) {
        while (current.has_value() &&
               now_monotonic_us > current->header.monotonic_timestamp_us &&
               (now_monotonic_us - current->header.monotonic_timestamp_us) > config_.max_frame_age_us) {
            auto next = ring_.try_pop();
            if (!next.has_value()) {
                break;
            }
            telemetry_.inc_preview_stale_discarded();
            current = std::move(next);
        }
    }

    telemetry_.inc_preview_processed();
    telemetry_.set_preview_occupancy(ring_.size_approx());
    if (now_monotonic_us >= current->header.monotonic_timestamp_us) {
        telemetry_.record_pipeline_latency_us(now_monotonic_us - current->header.monotonic_timestamp_us);
    }
    return current;
}

RecordingPacketQueue::RecordingPacketQueue(RecordingQueueConfig config, PipelineTelemetry& telemetry)
    : config_(config),
      telemetry_(telemetry),
      ring_(config.capacity < 4 ? 4 : config.capacity) {
    const size_t max_usable = ring_.max_size();
    if (config_.backpressure_threshold == 0 || config_.backpressure_threshold > max_usable) {
        config_.backpressure_threshold = std::max<size_t>(1, (max_usable * 3) / 4);
    }
}

RecordingPushResult RecordingPacketQueue::push(MediaPacket packet) {
    RecordingPushResult res;
    if (!ring_.try_push(std::move(packet))) {
        telemetry_.inc_recording_backpressure();
        telemetry_.inc_recording_overflow();
        telemetry_.set_recording_occupancy(ring_.size_approx());
        res.accepted = false;
        res.backpressure_active = true;
        res.overflow_occurred = true;
        return res;
    }

    const size_t occ = ring_.size_approx();
    telemetry_.inc_recording_queued();
    telemetry_.set_recording_occupancy(occ);
    res.accepted = true;
    res.backpressure_active = (occ >= config_.backpressure_threshold);
    if (res.backpressure_active) {
        telemetry_.inc_recording_backpressure();
    }
    res.overflow_occurred = false;
    return res;
}

std::optional<MediaPacket> RecordingPacketQueue::pop_next_ordered() {
    auto pkt = ring_.try_pop();
    if (pkt.has_value()) {
        telemetry_.inc_recording_written();
    }
    telemetry_.set_recording_occupancy(ring_.size_approx());
    return pkt;
}

MediaPipelineFanout::MediaPipelineFanout(PreviewFrameQueue& preview, RecordingPacketQueue* recording)
    : preview_(preview),
      recording_(recording) {}

void MediaPipelineFanout::dispatch(const MediaPacket& packet) {
    preview_.push(packet);
    if (recording_ != nullptr) {
        recording_->push(packet);
    }
}

} // namespace lightcam::media
