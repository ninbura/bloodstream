# Bloodstream

Cross-platform live streaming, compositing, and recording studio written in [Blood](https://blood-lang.org).

Targets macOS (Apple Silicon), Linux (`x86_64` and `arm64`, with first-class Raspberry Pi 5 performance), and Windows (`x86_64`, planned).

## Goals

- **Lean, zero-copy media pipeline:** DMA-BUF / V4L2 / PipeWire on Linux and Raspberry Pi 5, AVFoundation / ScreenCaptureKit / VideoToolbox / Metal on macOS.
- **Strict engine/UI separation:** runs headless (dedicated capture/streaming appliance or CLI) or with a native GPU UI built on Blood's `pkg/ui`.
- **Verified real-time core:** effect-isolated services (`needs` / `provide`), property-based tests, finite-state model checking (`pkg/verify`), and zero-allocation hot-path budgets.

## Status

Early scaffolding.

Bloodstream is an independent project written from scratch in Blood and is not affiliated with or endorsed by OBS Studio or the OBS Project.
