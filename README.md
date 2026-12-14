<img src="docs/assets/logme.png" align="left" height="96px">

# logme

<br clear="all" />

[![CI](https://github.com/efmsoft/logme/actions/workflows/ci.yml/badge.svg)](https://github.com/efmsoft/logme/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/efmsoft/logme)](https://github.com/efmsoft/logme/releases)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20Linux%20%7C%20macOS-blue)
![C++](https://img.shields.io/badge/std-C%2B%2B20-blue)
[![Docs](https://img.shields.io/badge/docs-wiki-blue)](https://github.com/efmsoft/logme/wiki)

[![vcpkg](https://img.shields.io/badge/vcpkg-available-blue?logo=vcpkg)](https://vcpkg.io/en/package/logme)
[![Conan Center](https://img.shields.io/badge/conan-center-blue?logo=conan)](https://conan.io/center/recipes/logme)

![Colored console output example](docs/assets/example.png)

**logme** is a cross-platform C/C++ logging framework that allows applications to dynamically control what is logged and where, without restarting or recompiling.

It is designed for both high-load servers and simple applications, providing selective, on-demand logging with minimal overhead and full runtime control.

- 📚 **Documentation (Wiki):** https://github.com/efmsoft/logme/wiki
- 💬 **Support / feedback:** [GitHub issues](https://github.com/efmsoft/logme/issues) and [discussions](https://github.com/efmsoft/logme/discussions) are welcome.
- 🧭 **Feature discovery map:** [docs/feature_discovery.md](docs/feature_discovery.md) maps common logging-library terms such as null sink, rate limiting, duplicate suppression, rotation, and retention to the corresponding logme mechanisms.
- 🗂️ **File lifecycle policies:** [docs/file_backend_lifecycle.md](docs/file_backend_lifecycle.md) describes file rotation, archive naming, retention, and gzip compression.
- 🧯 **Crash logging path:** [docs/crash_logging.md](docs/crash_logging.md) describes `LogmeCrash`, `LogmeCrashRaw`, prepared crash files, and stderr/stdout emergency output.
- 🔎 **Log-source profiling:** [docs/log_statistics.md](docs/log_statistics.md) explains how to use `logstat` to find high-volume or high-frequency log statements and inspect asynchronous file-backend batching, errors, and queue drops.

---

## Why logme is more than a logger

**logme** is designed as a logging infrastructure layer, not just a set of formatting macros. Its core model is built around runtime control: channels, subsystems, links, backends, output flags, and configuration can be changed while the application is running. This makes it useful for production systems where detailed diagnostics must be enabled only when needed and only for the affected component.

The project also includes companion tools and operational features: `logmectl` and `logmeweb` for runtime control, policy-aware control commands, optional startup control from environment variables, `logmefmt` for converting readable logme output to JSON/XML, `logmeobf` for log obfuscation, file rotation and retention, structured output, recent-history capture with `RingBufferBackend`, function tracing/profiling macros, and early/boot logging support.

For the design background, see the logging articles at [tips.efmsoft.com](https://tips.efmsoft.com/tag/logme-en/).

---

## Performance highlights

Performance is one of logme's main design goals, especially when logging is disabled, filtered out, or routed to asynchronous output. The separate [logbench](https://github.com/efmsoft/logbench) repository contains a reproducible benchmark suite and an article with charts and methodology.

The table shows throughput on Windows (MSVC, Release x64, `fmt-build`) with an integer payload and direct console output. Each value is the median number of logging calls across three 10-second runs. The measurements exclude the 100 ms warmup and the final queue drain. Higher values are better.

| Library | null | file | console | file+console |
|---|---:|---:|---:|---:|
| logme (fmt) | 1,333,866,496 | 51,958,784 | 165,888 | 168,960 |
| logme (cpp) | 1,177,847,808 | 13,733,888 | 176,128 | 161,792 |
| logme (c) | 1,159,817,216 | 120,903,680 | 165,888 | 153,600 |
| spdlog (fmt) | 184,524,800 | 41,118,720 | 171,008 | 173,056 |
| quill (fmt) | 160,169,984 | 113,938,432 | 171,008 | 175,104 |
| easylogging++ (cpp) | 11,438,080 | 919,552 | 178,176 | 87,040 |
| plog (c) | 11,108,352 | 1,022,976 | 86,016 | 175,104 |
| plog (cpp) | 10,880,000 | 986,112 | 149,504 | 164,864 |
| boost.log (cpp) | 5,999,616 | 7,841,792 | 148,480 | 40,960 |
| g3log (c) | 4,639,744 | 4,536,320 | 50,176 | 52,224 |
| g3log (cpp) | 4,124,672 | 4,153,344 | 48,128 | 49,152 |

With output disabled (`null`), logme took the top three spots. Its `fmt` frontend handled 1.33 billion calls per run, followed by C++ streams at 1.18 billion and C-style formatting at 1.16 billion. Next was spdlog at 184.5 million.

For `file`, logme (c) led with 120.9 million calls per run, 6.1% more than Quill at 113.9 million. In this scenario, logbench set logme's queue limit to 192 buffers.

We also ran logme (c) and Quill separately with `--cycles` set to their respective `file` counts. Both files contained every message exactly once and in order.

easylogging++ led `console` with 178,176 calls per run. Quill and plog (c) tied for first in `file+console` with 175,104 calls each.

logme combines early filtering, call-site context caching, low-cost disabled paths, multiple formatting APIs, asynchronous file output, and runtime routing designed to avoid doing unnecessary work in hot paths.

See the wiki pages [Performance](https://github.com/efmsoft/logme/wiki/Performance) and [Why logme is fast](https://github.com/efmsoft/logme/wiki/Why-logme-is-fast) for details.

## Key features

- **Runtime control** via a built-in control server: enable, disable, and reconfigure logging dynamically without restarting or recompiling the application.
- **Policy-aware control API**: execute control commands with full, safe, diagnostic, or custom permissions when commands come from less-trusted sources.
- **Startup environment control**: explicitly opt in to `LOGME_CONTROL` / `LOGME_CONTROL_N` commands for startup diagnostics without making environment variables active by default.
- **Channels and subsystems**: logically separate log output by component, module, or functional area.
- **Channel links and routing chains**: redirect or fan-out log messages between channels without treating channels as inherited parent/child configuration trees.
- **Flexible verbosity control**: fine-grained filtering using log levels (Debug / Info / Warn / Error), subsystems, trace points, and channel state.
- **Multiple backends per channel**: console, debugger, file, shared file, buffer, ring buffer, callback, and Windows Event Log destinations.
- **Recent-history capture**: keep the last N formatted records in memory with `RingBufferBackend` and dump them only when needed.
- **On-demand log-site profiling**: use `logstat` through `logmectl` to identify source locations and channels producing the most records or message bytes without disabling production logging.
- **File lifecycle policies**: size-based and time-based rotation, archive naming, retention, startup cleanup, and optional gzip compression for completed archives.
- **Log file obfuscation**: optional obfuscation of log data written to files.
- **Crash logging path**: low-level `LogmeCrash` / `LogmeCrashRaw` macros for emergency output to a prepared crash file, stderr, or stdout without using the normal channel/backend pipeline.
- **Multiple APIs**: C-style macros, C++ stream-style logging, optional `format`-based formatting, glog compatibility macros, and crash-specific macros.
- **Cross-platform**: Windows, Linux and macOS support.

---

## Quick start

### Minimal usage (out of the box)

The simplest possible usage. This works **out of the box** and requires no configuration.

```cpp
#include <Logme/Logme.h>

int main()
{
  LogmeI("Hello from logme (%s style)", "C");
  LogmeW() << "Hello from logme (C++ stream style)";
  fLogmeE("Hello from logme ({} style)", "format");

  return 0;
}
```

This produces colored console output similar to the following:

![Output result](docs/assets/base.png)

---

## Crash logging path

Crash logging is intentionally separate from normal logging. Ordinary `LogmeI` / `LogmeE` / `LogmeC` records go through channels, backends, formatting, runtime control, and optional asynchronous output. That is the right path for normal application code and controlled fatal conditions.

For crash or signal-handler style diagnostics, logme provides a lower-level emergency path:

```cpp
Logme::Instance->OpenCrashLog("crash.log");
Logme::Instance->SetCrashOutputMask(Logme::CRASH_OUTPUT_FILE | Logme::CRASH_OUTPUT_STDERR);

LogmeCrash("fatal error: code=%d", code);
LogmeCrashRaw("SIGABRT received\n");
LogmeCrashToFile("file-only crash marker");
LogmeCrashRawToStderr("stderr-only crash marker\n");
```

`LogmeCrashRaw` writes string literals without formatting. `LogmeCrash` uses C `printf`-style formatting into a fixed buffer. Neither path uses channels, backends, rotation, retention, `std::format`, C++ streams, or the async queue. The crash file must be opened before the crash; `ToFile` macros do not try to open files during an emergency.

See [Crash logging](docs/crash_logging.md) for the full contract and limitations.

---

## Configuration files (recommended)

For most applications, logme is configured via a JSON configuration file, which can describe the following elements:

- channels
- backends
- links
- levels
- flags
- subsystems

This lets you adjust logging behavior at runtime or between runs without recompiling.

For details and examples, see the project [Wiki](https://github.com/efmsoft/logme/wiki/Configuration-JSON). File rotation, archive, retention, and compression options are summarized in [File backend lifecycle policies](docs/file_backend_lifecycle.md). Subsystem allow/block rules and per-subsystem levels are documented in [Subsystem filtering and level overrides](docs/subsystem_filtering.md).

---

### Programmatic configuration (advanced)

All aspects of logme behavior can be configured directly from C++ application code. This approach is useful for small tools, embedded scenarios, or when configuration files are not desired.
```cpp
#include <memory>

#include <Logme/Logme.h>
#include <Logme/Backend/ConsoleBackend.h>

int main()
{
  auto ch = Logme::Instance->CreateChannel("http");
  ch->AddBackend(std::make_shared<Logme::ConsoleBackend>(ch));

  fLogmeI(ch, "GET {} -> {}", "/index.html", 200); // -> GET /index.html -> 200
  return 0;
}
```

---

## Runtime control and startup control

Applications using **logme** can optionally enable a **built-in control server** that allows logging behavior to be **fully managed at runtime**.

The control server exposes a management interface for:

- creating and removing channels,
- attaching or detaching backends,
- enabling, disabling, or blocking channels,
- controlling subsystems, levels, and routing.

A command-line utility is provided with the library to send control commands to a running process, and `logmeweb` can provide browser-based runtime control. The **specific tool is not important** — the key point is that logging can be **reconfigured dynamically while the application is running**.

The same command language can also be used at startup from environment variables, but only when the application explicitly calls `ApplyEnvironmentControl()`. This keeps environment variables inactive by default and lets the application pass a `ControlPolicy` that limits which commands are accepted. For example:

```bash
LOGME_CONTROL="level --channel raw debug; trace enable Raw:*:*"
```

### Why this matters

A common use case is a modular application where each component writes to its own channel.

At startup:
- channels may **not exist at all**,
- messages sent to non-existent or inactive channels are **silently dropped**,
- no log files are created,
- no console output is produced.

When diagnostics are required:
- a channel can be **created remotely**,
- backends can be attached (file, console, debugger),
- messages from the selected component immediately start appearing.

Later:
- the channel can be removed,
- blocked,
- or detached from all backends,
- instantly stopping further output.

### Result

This model allows **selective, on-demand logging**:

- only for specific components,
- only when needed,
- only to selected destinations.

It keeps production systems quiet by default while still allowing **deep, targeted diagnostics** without restarting the application or recompiling it.

---

## Concepts

### Channel

A **channel** is where you write messages. A channel can have:

- one or more **backends** (output destinations),
- optional **links** to other channels (redirect / fan-out).

### Backend

A **backend** defines where messages go (console, debugger, file, etc.).
Multiple backends can be attached to the same channel.

### Subsystem

A **subsystem** is an optional identifier that provides an additional level of classification inside a channel.
Subsystems allow grouping and filtering messages within the same channel, making it possible to enable or disable logging for specific functional parts of a component without affecting the entire channel. A named subsystem can also have its own optional level override. When present, that override replaces the level of each channel receiving the record; when absent, the channel level is used.

For example, a channel can remain at `INFO` while a noisy `CLOUD` subsystem is restricted to `WARN`, or a diagnostic `DSL` subsystem is temporarily opened to `DEBUG`. Blocked and allowed subsystem filters still take priority over level overrides. See [Subsystem filtering and level overrides](docs/subsystem_filtering.md).

### Link (redirect)

A **link** forwards messages from one channel to another after local backends are processed.
This is useful for building routing trees (e.g., `http` → `root`).

---

## Installation

### Option A: CMake FetchContent

```cmake
include(FetchContent)

FetchContent_Declare(
  logme
  GIT_REPOSITORY https://github.com/efmsoft/logme.git
  GIT_TAG        main  # Prefer a release tag when available
)

FetchContent_MakeAvailable(logme)

target_link_libraries(your_target PRIVATE logme)
```

### Option B: Add as a subdirectory

```cmake
add_subdirectory(external/logme)

target_link_libraries(your_target PRIVATE logme)
```
An example of integrating logme as a git submodule can be found here: https://github.com/efmsoft/logme_cmake_submodule_example

---
### Option C: vcpkg

```bash
vcpkg install logme
```

```cmake
find_package(logme CONFIG REQUIRED)
target_link_libraries(your_target PRIVATE logme::logme)
```

---

### Option D: Conan

```bash
conan install --requires=logme/<version>
```

```cmake
find_package(logme REQUIRED)
target_link_libraries(your_target PRIVATE logme::logme)
```

---


## Build

### Configure and build

```bash
cmake -S . -B build
cmake --build build
```

### Tests

```bash
cmake -S . -B build -DLOGME_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build
```

---

## CMake options

- `LOGME_BUILD_EXAMPLES` (ON/OFF)
- `LOGME_BUILD_TESTS` (ON/OFF)
- `LOGME_BUILD_STATIC` (ON/OFF)
- `LOGME_BUILD_DYNAMIC` (ON/OFF)
- `LOGME_BUILD_TOOLS` (ON/OFF)
- `LOGME_ENABLE_INSTALL` (ON/OFF)
- `USE_JSONCPP` (`AUTO`, `ON`, `OFF`)
- `USE_ZLIB` (`AUTO`, `ON`, `OFF`)
- `LOGME_FMT_FORMAT` (`AUTO`, `ON`, `OFF`)
- `LOGME_STD_FORMAT` (`AUTO`, `ON`, `OFF`)

---

## Requirements and compatibility

### Language standard

- C++20 is used.

### `format` support

`format` is optional. If your standard library does not provide `<format>`, disable it via:

- `-DLOGME_FMT_FORMAT=OFF -DLOGME_STD_FORMAT=OFF` (or define `LOGME_DISABLE_STD_FORMAT`)

---

## Roadmap

- More production backends, especially syslog and systemd-journal integration
- Backend-level filtering options for selected advanced routing scenarios
- More documentation, articles, and integration examples

---

## Contributing

Contributions are welcome via issues and pull requests.

Please include:
- OS and compiler version,
- CMake options used,
- minimal reproduction steps if applicable.

---

## License

See the `LICENSE` file.

