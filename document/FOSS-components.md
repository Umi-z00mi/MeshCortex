# FOSS Components

This inventory tracks third-party open-source libraries and protocol definitions
used by MeshCortex. Update it whenever a dependency is added, removed, or replaced.

| Component | Version | License | Purpose |
|---|---|---|---|
| [Meshtastic protobuf definitions](https://github.com/meshtastic/protobufs/tree/v2.8.3) | v2.8.3 (`62b09edf40711fd7bd17804b2fa62ba327fcea60`) | [GPL-3.0](https://github.com/meshtastic/protobufs/blob/v2.8.3/LICENSE) | Generate C++ message types for the Meshtastic TCP client protocol |
| [Protocol Buffers C++ runtime and compiler](https://github.com/protocolbuffers/protobuf) | 3.12 or newer | [BSD-3-Clause](https://github.com/protocolbuffers/protobuf/blob/main/LICENSE) | Serialize and parse Meshtastic protocol messages |
| [libcurl](https://curl.se/libcurl/) | 7.68 or newer | [curl](https://curl.se/docs/copyright.html) | Make HTTP requests to the local Ollama API |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.9 or newer | [MIT](https://github.com/nlohmann/json/blob/develop/LICENSE.MIT) | Encode Ollama requests and parse responses |
| [SQLite](https://www.sqlite.org/) | 3.35 or newer | [Public domain](https://www.sqlite.org/copyright.html) | Store Mesh network statistics locally |

These are direct dependencies; the operating system package manager supplies
and tracks any transitive dependencies.
