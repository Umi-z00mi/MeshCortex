# MeshCortex
MeshCortex is a long-running AI agent for Meshtastic and MeshCore LoRa
networks. It receives messages from `meshtasticd` or a MeshCore companion node,
sends eligible prompts to Ollama, and returns short AI responses over the mesh.

## MeshCore

Set `mesh_backend=meshcore` to use a MeshCore node over TCP. See
[the MeshCore backend document](document/meshcore.md) for configuration and
limitations. The default backend is Meshtastic.

## Build on Raspberry Pi OS

Install the build dependencies:

```bash
sudo apt update
sudo apt install build-essential cmake git protobuf-compiler libprotobuf-dev \
  libcurl4-openssl-dev nlohmann-json3-dev libsqlite3-dev
```

Configure and build. CMake downloads the pinned Meshtastic protobuf
definitions during the first configure:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j2
ctest --test-dir build --output-on-failure
```

Generated Meshtastic protobuf headers are treated as system headers, so warnings
from deprecated symbols in upstream-generated code do not obscure warnings in
MeshCortex sources.

For development on macOS, install dependencies with:

```bash
brew install cmake protobuf curl nlohmann-json
```

## Configure and run

Copy and edit the example configuration:

```bash
sudo cp config/meshcortex.conf.example /etc/meshcortex.conf
```

Set the mesh node address, Ollama model, channel, and prompt to match your
network. Run in the foreground while testing:

```bash
./build/MeshCortex --config /etc/meshcortex.conf
```

To install the executable and systemd service:

```bash
sudo cmake --install build --prefix /usr
sudo systemctl daemon-reload
sudo systemctl enable --now meshcortex
```

The service runs MeshCortex in the foreground, restarts it after failures, and
expects Ollama on port 11434 by default. With the Meshtastic backend it expects
`meshtasticd` on TCP port 4403; the service does not start `meshtasticd`, so
enable it separately with `sudo systemctl enable --now meshtasticd`.
With the Meshtastic backend, MeshCortex sends a heartbeat every five minutes to
prevent `meshtasticd` from closing an inactive TCP API connection.
Debug logs report Meshtastic frame and packet activity, Ollama request timing,
and response sending progress. They include the user prompt sent to Ollama and
its generated response, JSON-escaped to keep each message on one log line; the
configured system prompt is not logged. Avoid sending sensitive content if
these logs may be accessible to others. MeshCortex log lines omit timestamps;
the system journal provides them when running as a service. Meshtastic packet
and node IDs in logs use hexadecimal; known node IDs include the node's long
name, falling back to its short name.
Outgoing Meshtastic packet IDs are randomly generated as non-zero 32-bit values
to reduce collisions with packets elsewhere on the mesh.
The default systemd stop timeout is 200 seconds; increase it if you raise
`ollama_timeout_seconds` or tune response length and packet delay to allow
multi-packet replies to finish during shutdown.
See [the architecture document](document/architecture.md) for message flow,
queue behavior, and shutdown details.
See [network statistics architecture and development plan](document/network-statistics.md)
for the planned mesh telemetry and statistics extension.
The initial statistics implementation (Meshtastic only) answers active-node,
channel-message, and latest-position questions from local SQLite facts.
Recognized active-node questions include "How many nodes", "Which nodes are
available", and the same intent in Bulgarian and Russian. Node-list answers use
stored Meshtastic names directly and fall back to hexadecimal IDs, rather than
asking Ollama to invent names.
The `max_packet_size` setting limits UTF-8 text bytes per radio packet. It is
capped at 479 bytes for Meshtastic, to leave room for the Protobuf envelope,
and at 150 bytes for MeshCore.

## License

MeshCortex is licensed under the GNU General Public License, version 3. See
[LICENSE](LICENSE) and [FOSS component inventory](document/FOSS-components.md).
