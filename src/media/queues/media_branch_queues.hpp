#pragma once

#include "media/framing/packet_protocol.hpp"
#include "media/queues/spsc_ring_buffer.hpp"
#include "media/telemetry/pipeline_telemetry.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

namespace lightcam::media {

enum class PreviewDeliveryPolicy {
    Normal,     // Bounded queue; preserves order up to capacity
    LowLatency  // Consumer drains stale frames to present the newest frame
};

struct PreviewQueueConfig {
    size_t capacity = 8;
    PreviewDeliveryPolicy policy = PreviewDeliveryPolicy::LowLatency;
    uint64_t max_frame_age_us = 100000; // 100 ms stale threshold
};

// Independent preview queue. Intentional stale-frame discards are counted
// separately from processing failures so overloaded preview never accumulates unbounded latency.
class PreviewFrameQueue {
public:
    PreviewFrameQueue(PreviewQueueConfig config, PipelineTelemetry& telemetry);

    bool push(MediaPacket packet);

    // Consumer pops next playable packet. Under LowLatency or when frame age exceeds
    // max_frame_age_us, older stale frames are intentionally discarded and counted separately.
    std::optional<MediaPacket> pop_for_presentation(uint64_t now_monotonic_us);

    size_t occupancy() const noexcept { return ring_.size_approx(); }
    size_t max_capacity() const noexcept { return ring_.max_size(); }
    PreviewDeliveryPolicy policy() const noexcept { return config_.policy; }

private:
    PreviewQueueConfig config_;
    PipelineTelemetry& telemetry_;
    SpscRingBuffer<MediaPacket> ring_;
};

struct RecordingQueueConfig {
    size_t capacity = 128;              // Deeper bounded queue for storage I/O burst tolerance
    size_t backpressure_threshold = 96; // Triggers storage backpressure signal
};

struct RecordingPushResult {
    bool accepted = false;
    bool backpressure_active = false;
    bool overflow_occurred = false;
};

// Completely independent recording queue & passthrough branch.
// Does NOT share the preview queue's stale-discard policy.
// Explicitly flags recording_integrity_compromised on any packet overflow.
class RecordingPacketQueue {
public:
    RecordingPacketQueue(RecordingQueueConfig config, PipelineTelemetry& telemetry);

    RecordingPushResult push(MediaPacket packet);
    std::optional<MediaPacket> pop_next_ordered();

    bool is_integrity_compromised() const noexcept {
        return telemetry_.snapshot().recording_integrity_compromised;
    }
    size_t occupancy() const noexcept { return ring_.size_approx(); }
    size_t max_capacity() const noexcept { return ring_.max_size(); }

private:
    RecordingQueueConfig config_;
    PipelineTelemetry& telemetry_;
    SpscRingBuffer<MediaPacket> ring_;
};

// Single-producer fan-out distributing immutable SharedImmutableBuffer packets
// to preview and (optional) recording branches without copying payload bytes.
class MediaPipelineFanout {
public:
    MediaPipelineFanout(PreviewFrameQueue& preview, RecordingPacketQueue* recording = nullptr);

    void dispatch(const MediaPacket& packet);
    void set_recording_queue(RecordingPacketQueue* recording) noexcept { recording_ = recording; }

private:
    PreviewFrameQueue& preview_;
    RecordingPacketQueue* recording_;
};

} // namespace lightcam::media
