# CloudStream Native (Multi-Platform)

Native TV clients forked from `sostk/cloudstream-webos-native`.

## Platforms

| Directory | Platform | Status |
| --- | --- | --- |
| [`webos/`](webos/) | LG webOS (C++ / SDL2 / OpenGL ES / ART plugin runtime) | **Implemented** (v1.3.3, preserved verbatim) — see [webos/README.md](webos/README.md) |
| [`android/`](android/) | Android TV (native C++ / Rust, `armeabi-v7a`, GLES 2.0) | Planned — not started |
| [`tvos/`](tvos/) | Apple tvOS | Planned — later phase |
| [`shared/`](shared/) | Shared pure C++ / Rust core | Planned — not started |

Each platform has an independent build system. See [AGENTS.md](AGENTS.md) for repository rules.
