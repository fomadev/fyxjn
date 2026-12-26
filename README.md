<p align="center">
  <img src="assets/logo/fyxjn.svg" alt="FyxJn logo" width="160">
</p>

# FyxJn Engine

> *FyxJn is not just a parser: it is an architecture for silence and speed in a world saturated with data.*

[![CI](https://github.com/fomadev/fyxjn/actions/workflows/ci.yml/badge.svg)](https://github.com/fomadev/fyxjn/actions/workflows/ci.yml)
![C11](https://img.shields.io/badge/C-C11-blue) ![License: FPL v1.0](https://img.shields.io/badge/license-FPL%20v1.0-orange)

FyxJn is a high-performance JSON engine and micro-service framework written in pure C11. It ships as one
static library with no runtime dependencies, builds natively on Linux, macOS and Windows, and compiles its
core to WebAssembly.

FyxJn is the new name of **NyxJ** from version 3.0.0 on: see [MIGRATION.md](MIGRATION.md) to move an
existing NyxJ 2.x project.

## Features

- **Fast, safe parsing**: thread-safe RFC 8259 parser, SIMD scanning (SSE2 / NEON), line and column on
  every error, built-in JSON denial-of-service limits.
- **Data toolkit**: dot-path getters, builder API, JSON-to-struct mapping, JSON Schema, JSONPath queries,
  JSON Patch, MessagePack and repair of almost-JSON.
- **Big data**: zero-copy token view, constant-memory streaming parser and arena allocator.
- **Web framework**: router with `:params`, middleware, async handlers, HTTPS, OpenAPI with Swagger UI,
  and an HTTP client.
- **Operations**: Prometheus metrics, health and readiness probes, rate limiting, request IDs and W3C
  trace context, embedded key-value store with a write-ahead log, plugins, IPC and gossip clustering.

## Where FyxJn shines

- **Embedded and systems C/C++**: fast, portable JSON with no heavy dependencies and a small RAM
  footprint.
- **Security**: limits on depth, size, strings and element counts, strict UTF-8 validation, the
  Guardian sanitizer, protection against JSON-based attacks, and continuous fuzzing.
- **Critical applications**: checksums, shadow (double) execution and triple modular redundancy.
- **Large-scale data processing**: a constant-memory SAX parser, ideal for very large files and
  continuous streams.
- **Micro-services in C**: HTTP server with rate limiting and request tracing, HTTPS client, key-value
  store with a write-ahead log, metrics, clustering and plugins in a single library.
- **WebAssembly**: run the engine in the browser or in Node.js.

## Quick start

```bash
git clone https://github.com/fomadev/fyxjn.git
cd fyxjn
make
make test
./build/fyxjn-server --port 8000
```

Then open `http://localhost:8000/docs`. You need a C11 compiler (GCC or Clang) and GNU Make; on Windows,
use MinGW-w64 ([w64devkit](https://github.com/skeeto/w64devkit) or MSYS2 UCRT64).

## Example

```c
#include "fyxjn.h"
#include <stdio.h>

int main(void) {
    fyxjn_result r = fyxjn_parse("{\"user\": {\"name\": \"Ada\", \"langs\": [\"c\", \"go\"]}}");
    if (!r.is_valid) {
        printf("error: %s\n", r.error.message);
        return 1;
    }
    printf("%s\n", fyxjn_path_string(r.root, "user.langs[1]", "?"));  /* go */
    fyxjn_free_value(r.root);
    return 0;
}
```

```bash
fyxjn validate data.json                              # syntax check with line and column
fyxjn query '$..book[?(@.price < 10)].title' store.json
fyxjn repair broken.json                              # fix comments, quotes, commas...
fyxjn validate config/*.json                          # several files, exit code 1 if any is invalid
fyxjn minify --sort-keys --ascii data.json            # canonical output
```

## Documentation

- **[DOCUMENTATION.md](DOCUMENTATION.md)**: the complete guide, from your first build to production,
  written so that a beginner can learn FyxJn from start to finish.
- [docs/API.md](docs/API.md) and [docs/SERVER.md](docs/SERVER.md): quick references for the C API and
  `fyxjn-server`.
- [CHANGELOG.md](CHANGELOG.md) and [ROADMAP.md](ROADMAP.md): what changed and what comes next.

## Contributing

Contributions are welcome: read [CONTRIBUTING.md](CONTRIBUTING.md). Commits follow
[Conventional Commits](https://www.conventionalcommits.org/), which feed the automated release notes. For
a specific integration or professional support, open an issue or contact FomaDev, a Fordima Inc. company.

## License

The FyxJn sources are released under the **Fordima Public License (FPL) v1.0**, see [LICENSE](LICENSE).

- **Free use**: free for individuals, education and companies, including embedding FyxJn in commercial
  products and revenue-generating projects.
- **Contributions**: pull requests are welcome via the official repository.
- **Restrictions**: using this source code to build a similar or competing engine, redistributing it as a
  standalone product, or offering a paid hosted version based on it requires a paid commercial license from
  Fordima Inc. For commercial licensing, please contact the management of Fordima Inc.

Versions of this engine before 2.0.0, published under its former name NyxJ, were released under the MIT license and remain available under those terms.

The networking layer (`vendor/mongoose`) is [Mongoose](https://github.com/cesanta/mongoose) by Cesanta,
dual-licensed under GPL-2.0-only or a commercial license. Binaries that include it (`fyxjn-server`, the
HTTP parts of `libfyxjn.a`) are subject to those terms. The core engine and the WebAssembly build do not
use Mongoose.

Copyright (c) 2026 Fordima Inc. All rights reserved.

## Contributors

[@fordimalanda](https://github.com/fordimalanda)
