// ============================================================================
// LightCam Milestone 4 + 4.1 Hardening Automated Test Suite
// Uses always-active LIGHTCAM_CHECK (active in BOTH Debug and Release -DNDEBUG).
// All mocks below are explicitly labelled unit-test-only simulations.
// ============================================================================

#include "mocks/mock_recording_muxer.hpp"
#include "test_check.hpp"

#include "media/framing/packet_protocol.hpp"
#include "media/queues/media_branch_queues.hpp"
#include "media/queues/spsc_ring_buffer.hpp"
#include "media/telemetry/pipeline_telemetry.hpp"
#include "quality_engine/abr_controller.hpp"
#include "recording/recording_coordinator.hpp"
#include "transport/adb_transport.hpp"
#include "transport/network_quality_estimator.hpp"
#include "transport/wireless_transport.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace lightcam::media;
using namespace lightcam::transport;
using namespace lightcam::recording;
using namespace lightcam::quality;
using lightcam::testing::MockContainerMuxer;

namespace {

MediaPacket make_pkt(uint32_t stream_id, uint64_t seq, uint64_t ts_us, bool keyframe = false, size_t len = 32) {
    MediaPacket p;
    p.header.type = (stream_id == 2) ? PacketType::Audio : PacketType::Video;
    p.header.stream_id = stream_id;
    p.header.sequence_number = seq;
    p.header.monotonic_timestamp_us = ts_us;
    p.header.codec = (stream_id == 2) ? PacketCodecId::Opus : PacketCodecId::H264;
    p.header.frame_width = 2560;
    p.header.frame_height = 1440;
    p.header.flags = FlagHasChecksum | FlagColorBT709 | (keyframe ? FlagKeyframe : FlagNone);
    p.payload = make_immutable_buffer(std::vector<uint8_t>(len, static_cast<uint8_t>(seq & 0xFFU)));
    return p;
}

// ---------- 1. M3 Hardening + Fix #9 (uint64 sequence overflow protection) ----------
void test_01_m3_hardening_and_uint64_sequence_overflow() {
    PacketStreamParser parser;
    std::vector<uint8_t> buf;

    // Test exact UINT64_MAX -> 0 consecutive wrap without uint64 overflow!
    std::vector<uint8_t> w_max, w_zero;
    LIGHTCAM_CHECK(serialize_packet(make_pkt(1, std::numeric_limits<uint64_t>::max(), 1000), w_max));
    LIGHTCAM_CHECK(serialize_packet(make_pkt(1, 0ULL, 17667), w_zero));
    buf.insert(buf.end(), w_max.begin(), w_max.end());
    buf.insert(buf.end(), w_zero.begin(), w_zero.end());

    const auto res = parser.feed(buf.data(), buf.size());
    LIGHTCAM_CHECK(res.ok);
    LIGHTCAM_CHECK(res.packets.size() == 2);
    LIGHTCAM_CHECK(res.sequence_discontinuities == 0);

    // Same uint64 overflow check inside RecordingIntegrityMonitor
    RecordingIntegrityMonitor mon;
    mon.observe_packet(make_pkt(1, std::numeric_limits<uint64_t>::max(), 1000, true));
    mon.observe_packet(make_pkt(1, 0ULL, 17667, false));
    const auto rep = mon.finalize_report(false, true);
    LIGHTCAM_CHECK(rep.status == IntegrityStatus::CompleteVerified);
    LIGHTCAM_CHECK(rep.sequence_gaps == 0 && rep.out_of_order_packets == 0);

    // SPSC overflow-safe capacity & unmoved-on-full ownership
    LIGHTCAM_CHECK(SpscRingBuffer<int>::safe_next_power_of_two(std::numeric_limits<size_t>::max()) == SpscRingBuffer<int>::kMaxCapacity);
    SpscRingBuffer<std::string> ring(2);
    std::string a = "first";
    std::string b = "intact_on_full";
    LIGHTCAM_CHECK(ring.try_push(std::move(a)));
    LIGHTCAM_CHECK(!ring.try_push(std::move(b)));
    LIGHTCAM_CHECK(b == "intact_on_full");
}

// ---------- 2. Fix #2 & #10: Resumable ADB Partial Writes with Would-Block ----------
class MockAdbRunner final : public IAdbProcessRunner {
public:
    ProcessResult run(const std::string&, const std::vector<std::string>& args) override {
        if (!args.empty() && args[0] == "version") return {true, 0, "Android Debug Bridge version 1.0.41\n"};
        if (args.size() >= 2 && args[0] == "devices") {
            return {true, 0, "List of devices attached\nDEV12345 device model:SM_M176B\nUNAUTH99 unauthorized\n"};
        }
        return {true, 0, ""};
    }
};

// Scripted socket: returns positive partial writes, then WOULD_BLOCK (0), then resumes!
class ScriptedWouldBlockSocket final : public IStreamSocket {
public:
    bool open_ = false;
    std::vector<int64_t> write_plan = {19, 0, 25, 0, 1000}; // positive -> would-block -> positive -> would-block -> rest
    size_t plan_idx = 0;
    std::vector<uint8_t> transmitted_wire;

    bool connect_loopback(uint16_t) override { open_ = true; return true; }
    void close() override { open_ = false; }
    bool is_open() const override { return open_; }

    int64_t send_bytes(const uint8_t* data, size_t len) override {
        if (!open_) return -1;
        const int64_t planned = (plan_idx < write_plan.size()) ? write_plan[plan_idx++] : static_cast<int64_t>(len);
        if (planned <= 0) {
            return planned; // 0 == WOULD_BLOCK
        }
        const size_t n = std::min(len, static_cast<size_t>(planned));
        transmitted_wire.insert(transmitted_wire.end(), data, data + n);
        return static_cast<int64_t>(n);
    }

    int64_t recv_bytes(uint8_t*, size_t) override { return 0; }
};

void test_02_adb_resumable_partial_writes_no_retransmission() {
    auto runner = std::make_shared<MockAdbRunner>();
    auto sock = std::make_shared<ScriptedWouldBlockSocket>();
    AdbTransportBridge adb(AdbTransportConfig{}, runner, sock);

    LIGHTCAM_CHECK(adb.connect("DEV12345").ok);

    // Packet total wire length = 48 header + 64 payload = 112 bytes
    const auto pkt = make_pkt(1, 77, 123456, true, 64);
    std::vector<uint8_t> expected_wire;
    LIGHTCAM_CHECK(serialize_packet(pkt, expected_wire));
    LIGHTCAM_CHECK(expected_wire.size() == 112);

    // 1st attempt: writes 19 bytes, then hits WOULD_BLOCK (0)
    const auto s1 = adb.send_packet(pkt);
    LIGHTCAM_CHECK(!s1.ok);
    LIGHTCAM_CHECK(adb.has_pending_writes());
    LIGHTCAM_CHECK(adb.pending_tx_bytes() == 112 - 19);
    LIGHTCAM_CHECK(adb.diagnostics().bytes_sent == 19);
    LIGHTCAM_CHECK(adb.diagnostics().packets_sent == 0);

    // Sending another packet while blocked must NOT overwrite or corrupt the in-flight packet
    const auto s_blocked = adb.send_packet(make_pkt(1, 78, 140000, false, 16));
    LIGHTCAM_CHECK(!s_blocked.ok);
    // Note: flush inside send_packet advanced by 25 bytes before hitting second WOULD_BLOCK
    LIGHTCAM_CHECK(adb.has_pending_writes());
    LIGHTCAM_CHECK(adb.pending_tx_bytes() == 112 - 19 - 25);

    // Resume via flush_pending_writes(): finishes remaining 68 bytes cleanly
    const auto s_done = adb.flush_pending_writes();
    LIGHTCAM_CHECK(s_done.ok);
    LIGHTCAM_CHECK(!adb.has_pending_writes());
    LIGHTCAM_CHECK(adb.diagnostics().bytes_sent == 112);
    LIGHTCAM_CHECK(adb.diagnostics().packets_sent == 1);

    // Verify ZERO retransmitted or missing bytes: exact byte-for-byte wire match!
    LIGHTCAM_CHECK(sock->transmitted_wire == expected_wire);
}

// ---------- 3. Fix #1 & #4: Wireless Honest TLS Channel I/O + Challenge/OOB Pairing ----------
class MockEncryptedChannel final : public ISecureTransportChannel {
public:
    std::vector<uint8_t> wire_buf;
    bool is_encrypted() const override { return true; }
    std::string cipher_suite() const override { return "TLS_AES_256_GCM_SHA384 (Mock)"; }
    int64_t write_bytes(const uint8_t* src, size_t len) override {
        wire_buf.insert(wire_buf.end(), src, src + len);
        return static_cast<int64_t>(len);
    }
    int64_t read_bytes(uint8_t* dst, size_t max_len) override {
        if (wire_buf.empty()) return 0;
        const size_t n = std::min(max_len, wire_buf.size());
        std::copy_n(wire_buf.begin(), n, dst);
        wire_buf.erase(wire_buf.begin(), wire_buf.begin() + static_cast<std::ptrdiff_t>(n));
        return static_cast<int64_t>(n);
    }
};

class MockTlsProviderWithChannel final : public ITlsProvider {
public:
    bool provide_channel = true;
    std::shared_ptr<MockEncryptedChannel> chan = std::make_shared<MockEncryptedChannel>();

    std::string provider_name() const override { return "MockTlsProvider (Unit Test Only)"; }
    lightcam::core::CapabilityState capability_state() const override { return lightcam::core::CapabilityState::NotTested; }

    TlsHandshakeOutcome perform_handshake(const std::string&, const std::string& expected_fp) override {
        TransportSecurityStatus sec;
        sec.is_encrypted = true;
        sec.peer_authenticated = true;
        sec.tls_provider_name = provider_name();
        sec.tls_version = "TLS 1.3 (Mock)";
        sec.cipher_suite = "TLS_AES_256_GCM_SHA384 (Mock)";
        sec.peer_fingerprint = expected_fp;
        return {true, TlsHandshakeState::Established, sec, provide_channel ? chan : nullptr, "Mock TLS"};
    }
    void close_session() override {}
};

void test_03_wireless_honest_channel_and_oob_pairing() {
    const std::string valid_fp = "SHA256:0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";

    // A. PIN-only pair_device MUST be rejected; challenge + OOB confirmation required
    auto tls = std::make_shared<MockTlsProviderWithChannel>();
    WirelessTransportManager wm(WirelessConfig{}, tls);
    LIGHTCAM_CHECK(wm.register_discovered_peer({"lan1", "M17", "192.168.1.42:9000", TransportMode::WirelessLan, DeviceAuthState::Unknown, false, ""}));
    LIGHTCAM_CHECK(!wm.pair_device("lan1", "123456", valid_fp).ok);

    std::string nonce;
    LIGHTCAM_CHECK(wm.begin_pairing("lan1", nonce).ok);
    // Reject without OOB confirmation
    LIGHTCAM_CHECK(!wm.complete_pairing("lan1", nonce, nonce + ":" + valid_fp, valid_fp, false).ok);
    // Reject wrong challenge response
    LIGHTCAM_CHECK(!wm.complete_pairing("lan1", nonce, "BAD_RESPONSE", valid_fp, true).ok);
    // Re-issue challenge and complete with OOB confirmation
    LIGHTCAM_CHECK(wm.begin_pairing("lan1", nonce).ok);
    LIGHTCAM_CHECK(wm.complete_pairing("lan1", nonce, nonce + ":" + valid_fp, valid_fp, true).ok);
    LIGHTCAM_CHECK(wm.is_device_trusted("lan1"));

    // B. If provider returns null channel, connect MUST fail and send_packet MUST NOT increment bytes_sent
    tls->provide_channel = false;
    LIGHTCAM_CHECK(!wm.connect("lan1").ok);
    LIGHTCAM_CHECK(!wm.send_packet(make_pkt(1, 1, 1000)).ok);
    LIGHTCAM_CHECK(wm.diagnostics().bytes_sent == 0);

    // C. With encrypted channel bound, send_packet & poll_receive_packets actually transmit bytes
    tls->provide_channel = true;
    LIGHTCAM_CHECK(wm.connect("lan1").ok);
    LIGHTCAM_CHECK(wm.send_packet(make_pkt(1, 9, 9000, true, 48)).ok);
    LIGHTCAM_CHECK(wm.diagnostics().bytes_sent == 48 + 48);
    const auto rx = wm.poll_receive_packets();
    LIGHTCAM_CHECK(rx.size() == 1 && rx[0].header.sequence_number == 9);
}

// ---------- 4. Fix #5, #6, #7: Recording Backpressure, Drain Barrier, Metadata & Production Stub ----------
void test_04_recording_backpressure_barrier_and_metadata() {
    // Fix #7: Strict metadata validation & honest NotImplementedProductionMuxer
    RecordingMetadata meta;
    meta.container = RecordingContainer::MP4;
    meta.output_path = "test.mp4";
    meta.video_codec = PacketCodecId::H264;
    meta.width = 1920;
    meta.height = 1080;
    meta.video_codec_config = make_immutable_buffer({0xFF, 0xFE, 0xFD, 0xFC}); // Invalid non-AnnexB/AVCC header
    LIGHTCAM_CHECK(!validate_recording_metadata(meta).sufficient_for_muxing);

    meta.video_codec_config = make_immutable_buffer({0x00, 0x00, 0x00, 0x01, 0x67, 0x42}); // Valid Annex-B SPS
    meta.has_audio = true;
    meta.audio_codec = PacketCodecId::PCM; // Raw PCM unsupported in MP4
    meta.audio_sample_rate_hz = 48000;
    meta.audio_channels = 2;
    meta.audio_sample_duration_us = 20000;
    LIGHTCAM_CHECK(!validate_recording_metadata(meta).sufficient_for_muxing);

    meta.audio_codec = PacketCodecId::AAC; // Valid in MP4
    LIGHTCAM_CHECK(validate_recording_metadata(meta).sufficient_for_muxing);

    PipelineTelemetry tel;
    RecordingPacketQueue rq({4, 2}, tel); // max_size == 3, backpressure_threshold == 2

    // Production muxer MUST honestly report NOT_IMPLEMENTED
    auto prod_mux = std::make_shared<NotImplementedProductionMuxer>();
    RecordingCoordinator prod_coord(rq, tel, prod_mux);
    const auto prod_st = prod_coord.start_session("prod_1", meta);
    LIGHTCAM_CHECK(!prod_st.ok && prod_st.message.find("NOT_IMPLEMENTED") != std::string::npos);

    // Fix #6: Calling stop_session() WITHOUT producer-stop barrier MUST NOT claim CompleteVerified
    auto mock_mux1 = std::make_shared<MockContainerMuxer>();
    RecordingCoordinator c1(rq, tel, mock_mux1);
    LIGHTCAM_CHECK(c1.start_session("s1", meta).ok);
    rq.push(make_pkt(1, 1, 1000, true));
    const auto r_no_barrier = c1.stop_session();
    LIGHTCAM_CHECK(r_no_barrier.status == IntegrityStatus::IncompleteCorrupted);

    // Fix #5 & #6: Backpressure reaches RecordingIntegrityMonitor AND clean barrier -> CompleteVerified
    auto mock_mux2 = std::make_shared<MockContainerMuxer>();
    RecordingCoordinator c2(rq, tel, mock_mux2);
    LIGHTCAM_CHECK(c2.start_session("s2", meta).ok);
    rq.push(make_pkt(1, 1, 1000, true));
    rq.push(make_pkt(1, 2, 17667, false)); // Hits backpressure_threshold (2) without overflowing!
    c2.notify_producer_stopped();
    const auto r_clean = c2.stop_session();
    LIGHTCAM_CHECK(r_clean.status == IntegrityStatus::CompleteVerified);
    LIGHTCAM_CHECK(r_clean.backpressure_observed == true);
    LIGHTCAM_CHECK(r_clean.packets_processed == 2);
}

// ---------- 5. Fix #8: Invalid & Non-Finite Network Measurements ----------
void test_05_non_finite_and_invalid_network_measurements() {
    NetworkQualityEstimator est(0.30);
    const double nan_val = std::numeric_limits<double>::quiet_NaN();
    const double inf_val = std::numeric_limits<double>::infinity();

    LIGHTCAM_CHECK(!est.ingest({1000, nan_val, 1000, 1000, 10, 0, 0, MeasurementOrigin::SimulatedUnitTest}));
    LIGHTCAM_CHECK(!est.ingest({1000, inf_val, 1000, 1000, 10, 0, 0, MeasurementOrigin::SimulatedUnitTest}));
    LIGHTCAM_CHECK(!est.ingest({1000, -5.0,    1000, 1000, 10, 0, 0, MeasurementOrigin::SimulatedUnitTest}));
    LIGHTCAM_CHECK(!est.ingest({1000, 10.0,    1000, 0,    10, 0, 0, MeasurementOrigin::SimulatedUnitTest})); // bytes>0, interval==0
    LIGHTCAM_CHECK(!est.ingest({1000, 10.0,    1000, 1000, 10, 15, 0, MeasurementOrigin::SimulatedUnitTest})); // lost>expected
    LIGHTCAM_CHECK(est.report().sample_count == 0);
    LIGHTCAM_CHECK(est.report().invalid_samples_rejected == 5);

    // ABR controller also rejects NaN/Inf/negative samples directly without mutating bitrate/FPS
    AbrConfig cfg;
    cfg.policy = AbrPolicy::Balanced;
    cfg.target_bitrate_mbps = 25.0;
    cfg.target_fps = 60;
    AdaptiveBitrateController abr(cfg);

    const auto a_nan = abr.evaluate({1000, nan_val, 15.0, 0.0, 0});
    const auto a_inf = abr.evaluate({2000, 20.0, inf_val, 0.0, 0});
    const auto a_neg = abr.evaluate({3000, -10.0, 10.0, 0.0, 0});
    LIGHTCAM_CHECK(!a_nan.changed && !a_inf.changed && !a_neg.changed);
    LIGHTCAM_CHECK(abr.current_bitrate_mbps() == 25.0 && abr.current_fps() == 60);
}

} // namespace

int main() {
    test_01_m3_hardening_and_uint64_sequence_overflow();
    test_02_adb_resumable_partial_writes_no_retransmission();
    test_03_wireless_honest_channel_and_oob_pairing();
    test_04_recording_backpressure_barrier_and_metadata();
    test_05_non_finite_and_invalid_network_measurements();
    std::cout << "[PASS] All Milestone 4.1 correctness and integration hardening tests passed.\n";
    return 0;
}
