// ============================================================================
// LightCam Milestone 3 — Portable Media Pipeline Automated Test Suite
// Covers all 16 required test areas including multithreaded SPSC concurrency,
// framing robustness, preview stale-discard vs. recording independence,
// immutable buffer lifetimes, audio metadata, and telemetry accuracy.
// ============================================================================

#include "media/audio/audio_pipeline.hpp"
#include "media/decoder/video_decoder_interface.hpp"
#include "media/framing/packet_protocol.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/queues/spsc_ring_buffer.hpp"
#include "media/renderer/video_renderer_interface.hpp"
#include "media/telemetry/pipeline_telemetry.hpp"

#include <atomic>
#include "test_check.hpp"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

using namespace lightcam::media;

namespace {

MediaPacket make_video_packet(uint64_t seq, uint64_t ts_us, size_t payload_len, bool keyframe = false, bool checksum = true) {
    MediaPacket pkt;
    pkt.header.type = PacketType::Video;
    pkt.header.stream_id = 1;
    pkt.header.sequence_number = seq;
    pkt.header.monotonic_timestamp_us = ts_us;
    pkt.header.codec = PacketCodecId::H264;
    pkt.header.orientation = 0;
    pkt.header.frame_width = 3840;
    pkt.header.frame_height = 2160;
    pkt.header.flags = FlagColorBT709 | (keyframe ? FlagKeyframe : FlagNone) | (checksum ? FlagHasChecksum : FlagNone);

    std::vector<uint8_t> data(payload_len);
    for (size_t i = 0; i < payload_len; ++i) {
        data[i] = static_cast<uint8_t>((seq + i) & 0xFFU);
    }
    pkt.payload = make_immutable_buffer(std::move(data));
    return pkt;
}

void test_01_packet_serialization_and_deserialization() {
    const auto orig = make_video_packet(42, 123456789ULL, 512, true, true);
    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(orig, wire));
    LIGHTCAM_CHECK(wire.size() == kPacketHeaderSizeV1 + 512);

    MediaPacket decoded;
    LIGHTCAM_CHECK(deserialize_single_packet(wire.data(), wire.size(), decoded) == ParseError::None);
    LIGHTCAM_CHECK(decoded.header.sequence_number == 42);
    LIGHTCAM_CHECK(decoded.header.monotonic_timestamp_us == 123456789ULL);
    LIGHTCAM_CHECK(decoded.header.frame_width == 3840 && decoded.header.frame_height == 2160);
    LIGHTCAM_CHECK(decoded.header.is_keyframe());
    LIGHTCAM_CHECK(decoded.header.has_checksum());
    LIGHTCAM_CHECK(*decoded.payload == *orig.payload);
}

void test_02_invalid_protocol_version() {
    const auto orig = make_video_packet(1, 1000, 32);
    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(orig, wire));
    wire[4] = 99; // Mutate version low byte
    wire[5] = 0;

    MediaPacket out;
    LIGHTCAM_CHECK(deserialize_single_packet(wire.data(), wire.size(), out) == ParseError::UnsupportedVersion);

    PacketStreamParser parser;
    const auto res = parser.feed(wire.data(), wire.size());
    LIGHTCAM_CHECK(!res.ok && res.error == ParseError::UnsupportedVersion);
}

void test_03_malformed_packets_and_checksum() {
    const auto orig = make_video_packet(7, 7000, 64, false, true);
    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(orig, wire));

    // Bad magic
    auto bad_magic = wire;
    bad_magic[0] ^= 0xFF;
    MediaPacket out;
    LIGHTCAM_CHECK(deserialize_single_packet(bad_magic.data(), bad_magic.size(), out) == ParseError::InvalidMagic);

    // Corrupted payload triggers CRC32 mismatch
    auto bad_crc = wire;
    bad_crc.back() ^= 0x01;
    LIGHTCAM_CHECK(deserialize_single_packet(bad_crc.data(), bad_crc.size(), out) == ParseError::ChecksumMismatch);

    // Invalid packet type
    auto bad_type = wire;
    bad_type[6] = 0xFF;
    bad_type[7] = 0x00;
    LIGHTCAM_CHECK(deserialize_single_packet(bad_type.data(), bad_type.size(), out) == ParseError::MalformedHeader);
}

void test_04_oversized_packet_rejection_and_overflow_guard() {
    const auto orig = make_video_packet(1, 1000, 128);
    std::vector<uint8_t> wire;
    // Reject at serialization when max_payload_bytes is smaller than payload
    LIGHTCAM_CHECK(!serialize_packet(orig, wire, 64));

    // Serialize normally, then feed into parser with tighter cap
    LIGHTCAM_CHECK(serialize_packet(orig, wire, 1024));
    ParserConfig cfg;
    cfg.max_payload_bytes = 64;
    PacketStreamParser parser(cfg);
    const auto res = parser.feed(wire.data(), wire.size());
    LIGHTCAM_CHECK(!res.ok && res.error == ParseError::PayloadTooLarge);

    // Declared 0xFFFFFFFF payload_size must be rejected immediately without allocating memory
    auto huge_hdr = wire;
    huge_hdr[12] = 0xFF; huge_hdr[13] = 0xFF; huge_hdr[14] = 0xFF; huge_hdr[15] = 0xFF;
    PacketStreamParser parser2;
    const auto res2 = parser2.feed(huge_hdr.data(), huge_hdr.size());
    LIGHTCAM_CHECK(!res2.ok && res2.error == ParseError::PayloadTooLarge);
}

void test_05_partial_packet_parsing_byte_by_byte() {
    const auto orig = make_video_packet(10, 50000, 100, true, true);
    std::vector<uint8_t> wire;
    LIGHTCAM_CHECK(serialize_packet(orig, wire));

    PacketStreamParser parser;
    size_t parsed_count = 0;
    for (size_t i = 0; i < wire.size(); ++i) {
        const auto res = parser.feed(&wire[i], 1);
        LIGHTCAM_CHECK(res.ok);
        parsed_count += res.packets.size();
        if (i + 1 < wire.size()) {
            LIGHTCAM_CHECK(res.packets.empty());
        } else {
            LIGHTCAM_CHECK(res.packets.size() == 1);
            LIGHTCAM_CHECK(res.packets[0].header.sequence_number == 10);
            LIGHTCAM_CHECK(res.packets[0].header.monotonic_timestamp_us == 50000);
        }
    }
    LIGHTCAM_CHECK(parsed_count == 1);
    LIGHTCAM_CHECK(parser.buffered_bytes() == 0);
}

void test_06_multiple_packets_in_one_buffer_and_sequence_timestamp() {
    std::vector<uint8_t> combined;
    for (uint64_t seq = 1; seq <= 4; ++seq) {
        std::vector<uint8_t> w;
        // Intentionally jump from seq 2 to seq 4 to verify discontinuity detection
        const uint64_t actual_seq = (seq == 3) ? 5 : seq;
        LIGHTCAM_CHECK(serialize_packet(make_video_packet(actual_seq, seq * 16667ULL, 40), w));
        combined.insert(combined.end(), w.begin(), w.end());
    }

    PacketStreamParser parser;
    const auto res = parser.feed(combined.data(), combined.size());
    LIGHTCAM_CHECK(res.ok);
    LIGHTCAM_CHECK(res.packets.size() == 4);
    LIGHTCAM_CHECK(res.packets[0].header.sequence_number == 1);
    LIGHTCAM_CHECK(res.packets[1].header.monotonic_timestamp_us == 33334ULL);
    LIGHTCAM_CHECK(res.packets[2].header.sequence_number == 5);
    LIGHTCAM_CHECK(res.sequence_discontinuities >= 1);
}

void test_07_spsc_concurrency_and_ordering() {
    static_assert(SpscRingBuffer<MediaPacket>::is_always_lock_free(),
                  "std::atomic<size_t> must be lock-free on x86_64");

    constexpr uint64_t kTotalItems = 25000;
    SpscRingBuffer<MediaPacket> ring(64);
    LIGHTCAM_CHECK(ring.max_size() == 63);

    std::atomic<bool> producer_done{false};
    uint64_t consumed = 0;

    std::thread producer([&]() {
        for (uint64_t i = 0; i < kTotalItems; ++i) {
            auto pkt = make_video_packet(i, i * 1000ULL, 16, (i % 60 == 0), false);
            while (!ring.try_push(std::move(pkt))) {
                std::this_thread::yield();
            }
        }
        producer_done.store(true, std::memory_order_release);
    });

    std::thread consumer([&]() {
        while (consumed < kTotalItems) {
            auto item = ring.try_pop();
            if (item.has_value()) {
                LIGHTCAM_CHECK(item->header.sequence_number == consumed);
                LIGHTCAM_CHECK(item->header.monotonic_timestamp_us == consumed * 1000ULL);
                ++consumed;
            } else {
                std::this_thread::yield();
            }
        }
    });

    producer.join();
    consumer.join();
    LIGHTCAM_CHECK(producer_done.load());
    LIGHTCAM_CHECK(consumed == kTotalItems);
    LIGHTCAM_CHECK(ring.empty_approx());
}

void test_08_preview_stale_discard_and_queue_overflow() {
    PipelineTelemetry telemetry;
    PreviewQueueConfig cfg;
    cfg.capacity = 4; // Usable slots = 3
    cfg.policy = PreviewDeliveryPolicy::LowLatency;
    PreviewFrameQueue preview(cfg, telemetry);

    LIGHTCAM_CHECK(preview.push(make_video_packet(1, 10000, 32)));
    LIGHTCAM_CHECK(preview.push(make_video_packet(2, 26667, 32)));
    LIGHTCAM_CHECK(preview.push(make_video_packet(3, 43333, 32)));
    // 4th push overflows bounded queue -> counted as processing drop (NOT stale discard)
    LIGHTCAM_CHECK(!preview.push(make_video_packet(4, 60000, 32)));

    // LowLatency pop drains frames 1 & 2 as intentional stale discards and returns newest (3)
    const auto presented = preview.pop_for_presentation(50000);
    LIGHTCAM_CHECK(presented.has_value());
    LIGHTCAM_CHECK(presented->header.sequence_number == 3);

    const auto snap = telemetry.snapshot();
    LIGHTCAM_CHECK(snap.preview_frames_queued == 3);
    LIGHTCAM_CHECK(snap.preview_processing_drops == 1);
    LIGHTCAM_CHECK(snap.preview_stale_discarded == 2);
    LIGHTCAM_CHECK(snap.preview_frames_processed == 1);
    LIGHTCAM_CHECK(snap.preview_high_water_mark == 3);
    LIGHTCAM_CHECK(snap.last_pipeline_latency_us == 50000 - 43333);
}

void test_09_recording_independence_overflow_and_buffer_lifetime() {
    PipelineTelemetry telemetry;
    PreviewQueueConfig pcfg{4, PreviewDeliveryPolicy::LowLatency, 50000};
    RecordingQueueConfig rcfg{8, 5}; // Usable slots = 7
    PreviewFrameQueue preview(pcfg, telemetry);
    RecordingPacketQueue recording(rcfg, telemetry);
    MediaPipelineFanout fanout(preview, &recording);

    std::weak_ptr<const std::vector<uint8_t>> weak_buf;
    {
        auto pkt1 = make_video_packet(1, 1000, 128, true, false);
        weak_buf = pkt1.payload;
        LIGHTCAM_CHECK(pkt1.payload.use_count() == 1);

        // Zero-copy fan-out shares immutable buffer across both branches
        fanout.dispatch(pkt1);
        LIGHTCAM_CHECK(pkt1.payload.use_count() == 3); // local + preview + recording
    }
    // Local pkt1 gone; preview & recording still own immutable buffer
    LIGHTCAM_CHECK(weak_buf.use_count() == 2);

    // Push 2 more frames into both branches
    fanout.dispatch(make_video_packet(2, 17667, 128));
    fanout.dispatch(make_video_packet(3, 34333, 128));

    // Preview drains 1 & 2 as stale discards, releasing its ref to pkt1
    const auto pv = preview.pop_for_presentation(40000);
    LIGHTCAM_CHECK(pv.has_value() && pv->header.sequence_number == 3);
    LIGHTCAM_CHECK(weak_buf.use_count() == 1); // Recording STILL owns pkt1 intact!

    // Recording pops ALL 3 packets in exact original order without losing 1 or 2!
    for (uint64_t expected = 1; expected <= 3; ++expected) {
        const auto rec_pkt = recording.pop_next_ordered();
        LIGHTCAM_CHECK(rec_pkt.has_value());
        LIGHTCAM_CHECK(rec_pkt->header.sequence_number == expected);
    }
    LIGHTCAM_CHECK(weak_buf.expired()); // Buffer memory freed immediately after both consumers finish
    LIGHTCAM_CHECK(!recording.is_integrity_compromised());

    // Now intentionally saturate recording queue to verify explicit overflow & integrity flag
    bool saw_backpressure = false;
    bool saw_overflow = false;
    for (uint64_t seq = 10; seq < 25; ++seq) {
        const auto r = recording.push(make_video_packet(seq, seq * 1000, 64));
        if (r.backpressure_active) saw_backpressure = true;
        if (r.overflow_occurred) saw_overflow = true;
    }
    LIGHTCAM_CHECK(saw_backpressure);
    LIGHTCAM_CHECK(saw_overflow);
    LIGHTCAM_CHECK(recording.is_integrity_compromised());
    LIGHTCAM_CHECK(telemetry.snapshot().recording_overflow_events > 0);
}

void test_10_audio_metadata_and_placeholder_interfaces() {
    AudioPacket ap;
    ap.sequence_number = 101;
    ap.sample_rate_hz = 48000;
    ap.channel_count = 2;
    ap.frame_samples_per_channel = 960;
    ap.codec = AudioCodec::Opus;
    ap.sync.capture_timestamp_us = 200000;
    ap.sync.reference_video_timestamp_us = 195000;
    ap.sync.av_sync_offset_us = ap.sync.computed_offset_us();
    ap.payload = make_immutable_buffer(std::vector<uint8_t>{1, 2, 3, 4});

    LIGHTCAM_CHECK(std::abs(ap.duration_ms() - 20.0) < 0.001);
    LIGHTCAM_CHECK(ap.sync.av_sync_offset_us == 5000);
    LIGHTCAM_CHECK(to_string(ap.codec) == "Opus");

    // Verify placeholder decoder/renderer honestly report NOT TESTED on Linux
    PlaceholderDecoderBackend d3d_dec(DecoderBackendType::D3D11Hardware);
    LIGHTCAM_CHECK(d3d_dec.capability_state() == lightcam::core::CapabilityState::NotTested);
    LIGHTCAM_CHECK(!d3d_dec.initialize({}).ok);

    PlaceholderRendererBackend d3d_ren(RendererBackendType::D3D11Renderer);
    LIGHTCAM_CHECK(d3d_ren.capability_state() == lightcam::core::CapabilityState::NotTested);
    LIGHTCAM_CHECK(!d3d_ren.initialize({}).ok);
}

} // namespace

int main() {
    test_01_packet_serialization_and_deserialization();
    test_02_invalid_protocol_version();
    test_03_malformed_packets_and_checksum();
    test_04_oversized_packet_rejection_and_overflow_guard();
    test_05_partial_packet_parsing_byte_by_byte();
    test_06_multiple_packets_in_one_buffer_and_sequence_timestamp();
    test_07_spsc_concurrency_and_ordering();
    test_08_preview_stale_discard_and_queue_overflow();
    test_09_recording_independence_overflow_and_buffer_lifetime();
    test_10_audio_metadata_and_placeholder_interfaces();
    std::cout << "[PASS] All Milestone 3 Portable Media Pipeline tests passed.\n";
    return 0;
}
