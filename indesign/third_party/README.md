# Third-party code

## quickjs

[QuickJS](https://bellard.org/quickjs/) by Fabrice Bellard and Charlie Gordon, MIT licence (`quickjs/LICENSE`): the JavaScript engine that runs the demo's modifier files in the plug-in.

- Release 2025-04-26, from `https://bellard.org/quickjs/quickjs-2025-04-26.tar.xz` (SHA-256 `2f20074c25166ef6f781f381c50d57b502cb85d470d639abccebbef7954c83bf`).
- Only the engine's files, unmodified: `quickjs.c`, `dtoa.c`, `libregexp.c`, `libunicode.c`, `cutils.c` and their headers, `LICENSE` and `VERSION`. Not the `qjs` shell or `quickjs-libc`, which gives scripts files, timers and the OS: modules are loaded by Untext, from the modifier files' folder only.
- `build-quickjs.sh` builds it as a universal static library, `../build/quickjs/libquickjs.a` (arm64 and x86_64, macOS 13), with `NDEBUG` so a leaked value can't abort InDesign as it quits. The Xcode targets run it through `build/mac/prebuild.sh`, and so does `tests/run.sh`. `prebuild.sh` also copies its `LICENSE` into the plug-in, as `Resources/QuickJS-LICENSE.txt`, beside Untext's own.

To update, replace those files with a new release's and update this note.
