# LightCam Network Quality Estimation & ABR Integration

**Document:** `docs/NETWORK_QUALITY.md`  
**Implementation:** `src/transport/network_quality_estimator.hpp`, `src/transport/network_quality_estimator.cpp`  
**Date:** 6 December 2026

## 1. Estimator Metrics

`LightCam.Transport.NetworkQualityEstimator` ingests `NetworkObservation` samples and computes EWMA-smoothed:
- Round-trip time (`smoothed_rtt_ms`) and RTT jitter (`jitter_ms`).
- Throughput (`smoothed_throughput_mbps`) and trend (`Improving`, `Stable`, `Degrading`).
- Packet loss percentage (`packet_loss_percent`) and normalized `stability_score` (`[0.0, 1.0]`).

Every report carries `MeasurementOrigin` (`RealTransport` vs. `SimulatedUnitTest`) so simulated unit-test data is never presented as live Wi-Fi/USB measurements.

## 2. Adaptive Bitrate Integration

`NetworkQualityReport::to_abr_sample()` converts smoothed telemetry directly into `quality::BandwidthSample` for `AdaptiveBitrateController` (`Quality First`, `Balanced`, `Smoothness First`, `Manual`), combining EWMA smoothing with cooldown hysteresis to prevent bitrate oscillation.
