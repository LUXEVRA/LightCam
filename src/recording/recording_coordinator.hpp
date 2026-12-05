#pragma once

#include "media/queues/media_branch_queues.hpp"
#include "recording/recording_types.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace lightcam::recording {

struct MuxerStatus {
    bool ok = false;
    std::string message;
};

// Container muxer interface (MP4 / MKV stream-copy passthrough).
// Production FFmpeg (LGPL) muxer plugs in here in a later milestone without altering coordinator logic.
class IRecordingMuxer {
public:
    virtual ~IRecordingMuxer() = default;
    virtual std::string muxer_name() const = 0;
    virtual bool is_production_backend() const = 0;
    virtual MuxerStatus open(const RecordingMetadata& metadata) = 0;
    virtual MuxerStatus write_packet(const media::MediaPacket& packet) = 0;
    virtual MuxerStatus finalize() = 0;
    virtual void abort() = 0;
};

// Honest placeholder for production MP4/MKV muxing until LGPL FFmpeg libavformat is linked.
// Never writes invalid or partial files to claim recording support.
class NotImplementedProductionMuxer final : public IRecordingMuxer {
public:
    std::string muxer_name() const override { return "ProductionMuxer (NOT_IMPLEMENTED)"; }
    bool is_production_backend() const override { return false; }
    bool is_implemented() const noexcept { return false; }
    MuxerStatus open(const RecordingMetadata&) override {
        return {false, "NOT_IMPLEMENTED: Production FFmpeg LGPL MP4/MKV muxer is not yet linked."};
    }
    MuxerStatus write_packet(const media::MediaPacket&) override {
        return {false, "NOT_IMPLEMENTED: Production muxer unavailable."};
    }
    MuxerStatus finalize() override {
        return {false, "NOT_IMPLEMENTED: Production muxer unavailable."};
    }
    void abort() override {}
};

// Verifies per-stream packet ordering (uint64 overflow-safe), timestamp monotonicity,
// keyframes, storage backpressure, and queue overflows.
class RecordingIntegrityMonitor {
public:
    void observe_packet(const media::MediaPacket& packet);
    void observe_queue_overflow(uint64_t overflow_count);
    void observe_backpressure();
    void observe_muxer_error();

    RecordingIntegrityReport finalize_report(bool aborted = false, bool producer_stopped_cleanly = true) const;
    RecordingIntegrityReport current_report() const;
    void reset();

private:
    struct StreamTrackState {
        uint64_t last_seq = 0;
        uint64_t last_pts_us = 0;
    };

    std::unordered_map<uint32_t, StreamTrackState> stream_state_;
    uint64_t packets_processed_ = 0;
    uint64_t keyframes_seen_ = 0;
    uint64_t sequence_gaps_ = 0;
    uint64_t out_of_order_ = 0;
    uint64_t timestamp_regressions_ = 0;
    uint64_t queue_overflows_ = 0;
    uint64_t muxer_errors_ = 0;
    bool backpressure_ = false;
};

using RecordingErrorCallback = std::function<void(const std::string& error_message)>;

class RecordingErrorHandler {
public:
    void set_callback(RecordingErrorCallback cb) { callback_ = std::move(cb); }
    void report_error(const std::string& msg);
    const std::vector<std::string>& errors() const noexcept { return errors_; }
    void clear() { errors_.clear(); }

private:
    RecordingErrorCallback callback_;
    std::vector<std::string> errors_;
};

struct RecordingSession {
    std::string session_id;
    RecordingMetadata metadata;
    bool active = false;
    bool producer_stopped_before_finalize = false;
    RecordingIntegrityReport final_report;
};

// Consumes Milestone 3's independent RecordingPacketQueue, validates metadata,
// wires queue backpressure into RecordingIntegrityMonitor, and enforces a
// producer-stop + full-queue-drain barrier before finalizing the muxer.
class RecordingCoordinator {
public:
    RecordingCoordinator(
        media::RecordingPacketQueue& queue,
        media::PipelineTelemetry& telemetry,
        std::shared_ptr<IRecordingMuxer> muxer);

    MuxerStatus start_session(const std::string& session_id, const RecordingMetadata& metadata);

    // Must be called once the producer thread has stopped pushing into RecordingPacketQueue
    // before calling stop_session() for a clean drain barrier.
    void notify_producer_stopped() noexcept { producer_stopped_.store(true, std::memory_order_release); }
    bool is_producer_stopped() const noexcept { return producer_stopped_.load(std::memory_order_acquire); }

    size_t drain_available_packets();
    RecordingIntegrityReport stop_session();
    RecordingIntegrityReport abort_session(const std::string& reason);

    const RecordingSession& session() const noexcept { return session_; }
    RecordingErrorHandler& error_handler() noexcept { return error_handler_; }

private:
    void sync_queue_telemetry();

    media::RecordingPacketQueue& queue_;
    media::PipelineTelemetry& telemetry_;
    std::shared_ptr<IRecordingMuxer> muxer_;
    RecordingIntegrityMonitor integrity_;
    RecordingErrorHandler error_handler_;
    RecordingSession session_;
    std::atomic<bool> producer_stopped_{false};
    uint64_t baseline_overflow_count_ = 0;
    uint64_t baseline_backpressure_count_ = 0;
};

} // namespace lightcam::recording
