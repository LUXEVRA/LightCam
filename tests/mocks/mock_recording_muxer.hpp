#pragma once

#include "recording/recording_coordinator.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lightcam::testing {

// Strictly unit-test-only mock muxer (separated from production src/recording/).
// Never writes fake or invalid MP4/MKV files to disk.
class MockContainerMuxer final : public recording::IRecordingMuxer {
public:
    explicit MockContainerMuxer(bool simulate_write_error_after = false, uint64_t fail_at_packet = 0)
        : simulate_error_(simulate_write_error_after),
          fail_at_packet_(fail_at_packet) {}

    std::string muxer_name() const override { return "MockContainerMuxer (Unit Test Only)"; }
    bool is_production_backend() const override { return false; }

    recording::MuxerStatus open(const recording::RecordingMetadata& metadata) override {
        const auto val = recording::validate_recording_metadata(metadata);
        if (!val.sufficient_for_muxing) {
            return {false, "MockContainerMuxer rejected incomplete recording metadata."};
        }
        open_ = true;
        finalized_ = false;
        written_sequences_.clear();
        return {true, "MockContainerMuxer opened (unit-test only)."};
    }

    recording::MuxerStatus write_packet(const media::MediaPacket& packet) override {
        if (!open_) {
            return {false, "MockContainerMuxer is not open."};
        }
        if (simulate_error_ && written_sequences_.size() >= fail_at_packet_) {
            return {false, "Simulated storage write failure in MockContainerMuxer."};
        }
        written_sequences_.push_back(packet.header.sequence_number);
        return {true, {}};
    }

    recording::MuxerStatus finalize() override {
        if (!open_) {
            return {false, "MockContainerMuxer cannot finalize: not open."};
        }
        open_ = false;
        finalized_ = true;
        return {true, "MockContainerMuxer finalized cleanly."};
    }

    void abort() override {
        open_ = false;
        finalized_ = false;
    }

    bool is_open() const noexcept { return open_; }
    bool is_finalized() const noexcept { return finalized_; }
    uint64_t written_count() const noexcept { return written_sequences_.size(); }
    const std::vector<uint64_t>& written_sequences() const noexcept { return written_sequences_; }

private:
    bool simulate_error_ = false;
    uint64_t fail_at_packet_ = 0;
    bool open_ = false;
    bool finalized_ = false;
    std::vector<uint64_t> written_sequences_;
};

} // namespace lightcam::testing
