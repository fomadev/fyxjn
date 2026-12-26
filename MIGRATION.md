# Migrating from NyxJ 2.x to FyxJn 3.0.0

FyxJn is the new name of NyxJ. Version 3.0.0 renames every public identifier, file and artifact; the
behavior of the engine is unchanged by the rename itself. This guide lists what changes and how to update
an existing project.

## What is renamed

| NyxJ 2.x | FyxJn 3.0.0 |
|---|---|
| `#include "nyxj.h"`, `nyxj_http.h`, `nyxj_kv.h`, ... | `#include "fyxjn.h"`, `fyxjn_http.h`, `fyxjn_kv.h`, ... |
| Functions and types `nyxj_*` (`nyxj_parse`, `nyxj_value`, ...) | `fyxjn_*` (`fyxjn_parse`, `fyxjn_value`, ...) |
| Macros, flags and error codes `NYXJ_*` | `FYXJN_*` |
| `libnyxj.a` | `libfyxjn.a` (full) and `libfyxjn_core.a` (engine only, no network) |
| `nyxj` CLI, `nyxj-server` | `fyxjn`, `fyxjn-server` |
| Install directory `include/nyxj/` | `include/fyxjn/` |
| WebAssembly `NyxJ` module, `nyxj.js`, `nyxj.wasm`, `nyxj.d.ts` | `FyxJn`, `fyxjn.js`, `fyxjn.wasm`, `fyxjn.d.ts` |
| WebAssembly exports `_nyxj_wasm_*` | `_fyxjn_wasm_*` |
| Prometheus metrics `nyxj_*` | `fyxjn_*` |
| HTTP headers `X-NyxJ-Gate`, `X-NyxJ-Scale-Hint`, `X-NyxJ-Size-Ratio` | `X-FyxJn-Gate`, `X-FyxJn-Scale-Hint`, `X-FyxJn-Size-Ratio` |
| `NYXJ_PLUGIN_API_VERSION` = 1 | `FYXJN_PLUGIN_API_VERSION` = 2 |
| NyxQuery (JSONPath) | FyxQuery (same syntax) |

## Updating your code

The rename is mechanical. From the root of your project (review the diff before committing):

```bash
grep -rlI -i 'nyxj' --exclude-dir=.git . | xargs sed -i 's/NYXJ/FYXJN/g; s/NyxJ/FyxJn/g; s/nyxj/fyxjn/g'
```

On macOS, use `sed -i ''`. Then update your build: link `-lfyxjn` (or `-lfyxjn_core` if you only use the
engine) and point your include path at the FyxJn headers.

## Plugins

The plugin API version is now 2: a plugin built against `nyxj_plugin.h` is refused at load time with a
clear error. Apply the rename above to the plugin sources and rebuild them against `fyxjn_plugin.h`.

## Operations

- **Dashboards and alerts**: rename `nyxj_` to `fyxjn_` in Prometheus queries (for example
  `fyxjn_http_requests_total`).
- **Proxies and clients** that read `X-NyxJ-*` response headers must read `X-FyxJn-*`.
- **Service files and scripts** that start `nyxj-server` must start `fyxjn-server`.
- **Clusters**: gossip messages are now tagged `fyxjn-gossip`, so NyxJ 2.x and FyxJn 3.0.0 nodes do not
  see each other. Upgrade every node of a cluster together.
- **IPC shared memory** segments are now named `fyxjn-<name>`: processes that share a segment must all run
  FyxJn 3.0.0.

## Data files

Key-value snapshots, write-ahead logs and JSON documents written by NyxJ 2.x stay readable: the file
formats do not change in 3.0.0.
