# Bloodstream

Cross-platform live streaming, compositing, and recording studio written in [Blood](https://blood-lang.org).

Targets macOS (Apple Silicon), Linux (`x86_64` and `arm64`, with first-class Raspberry Pi 5 performance), and Windows (`x86_64`, planned).

## Goals

- **Lean, zero-copy media pipeline:** DMA-BUF / V4L2 / PipeWire on Linux and Raspberry Pi 5, AVFoundation / ScreenCaptureKit / VideoToolbox / Metal on macOS.
- **Strict engine/UI separation:** runs headless (dedicated capture/streaming appliance or CLI) or with a native GPU UI built on Blood's `pkg/ui`.
- **Verified real-time core:** effect-isolated services (`needs` / `provide`), property-based tests, finite-state model checking (`pkg/verify`), and zero-allocation hot-path budgets.

## Status

Early scaffolding.

## Building

Install [Blood](https://blood-lang.org) 0.0.25 with Clang 16 or newer, then run `blood pkg fetch` once and `blood build apps/bloodstream-daemon`.

`pkg/ffi/ffmpeg` also needs FFmpeg 6.1 or newer: its development files, and the `ffmpeg` and `ffprobe` programs for its tests.

- macOS: `brew install ffmpeg`
- Arch Linux: `pacman -S ffmpeg`
- Debian and Ubuntu: `apt install ffmpeg libavcodec-dev libavformat-dev libavutil-dev`

Without FFmpeg you can still work on everything else by naming what to test, as in `blood test pkg/audio`.

## License

Dual-licensed under [MIT](LICENSE-MIT) or [Apache-2.0](LICENSE-APACHE), at your option. Unless you explicitly state otherwise, any contribution intentionally submitted for inclusion in Bloodstream is dual-licensed as above, without any additional terms or conditions.

The **Bloodstream** name, logos, icons, and official visual brand assets are excluded from the code license; see [TRADEMARK.md](TRADEMARK.md).

See [ACKNOWLEDGMENTS.md](ACKNOWLEDGMENTS.md) for project credits and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for third-party dependency notices. Bloodstream is an independent project written from scratch in Blood and is not affiliated with or endorsed by OBS Studio or the OBS Project.
