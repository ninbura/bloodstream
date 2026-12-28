# Third-Party Notices

This file tracks third-party open-source software linked into or bundled with official Bloodstream builds.

## Current dependencies

### Blood toolchain and standard library

- **Project:** [Blood](https://github.com/anomalyco/blood)
- **License:** MIT License
- **Upstream notices:** [Blood THIRD-PARTY-NOTICES.md](https://github.com/anomalyco/blood/blob/dev/THIRD-PARTY-NOTICES.md)

Blood's `std` and `pkg/` libraries incorporate or derive from additional permissive third-party works (such as Unicode data, FDLIBM, Zstandard, libdeflate, and others listed in Blood's upstream `THIRD-PARTY-NOTICES.md`). Packaged binary releases of Bloodstream will ship the required notices for all `std`/`pkg` components linked into the release binaries.

```text
MIT License

Copyright (c) 2026 Anomaly

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

*(No native C/C++/Objective-C FFI libraries are linked yet.)*

## Planned dependencies

Bloodstream's own source code is dual-licensed under `MIT OR Apache-2.0`. As host and media packages are introduced in later phases, official builds are planned to link only license-compatible dependencies—such as LGPL-only builds of FFmpeg (not GPL-enabled builds), CEF (BSD-3-Clause), and VST 3 SDK 3.8 or later (MIT)—and to dynamically load user-installed proprietary runtimes (such as the NDI® runtime) rather than redistributing them. Each dependency's exact notice and license text will be added above when linked or bundled.

*NDI® is a registered trademark of Vizrt NDI AB.*
