# MeshCortex Architecture

## Purpose

MeshCortex is a long-running AI agent for Meshtastic and MeshCore LoRa
networks. It receives messages from `meshtasticd` or a MeshCore companion node,
sends eligible prompts to Ollama, and returns short AI responses over the mesh.
One backend is active at a time, selected by `mesh_backend`.

## Components

```mermaid
flowchart LR
    Meshtasticd[meshtasticd] <-->|framed Protobuf over TCP| MeshtasticClient
    Node[MeshCore node] <-->|companion frames over TCP| MeshCoreClient
    MeshtasticClient -->|packet| MessageRouter
    MeshCoreClient -->|text message| MessageRouter
    MessageRouter -->|eligible request| InboundQueue
    InboundQueue --> WorkerPool
    WorkerPool <-->|prompt and response| OllamaClient
    WorkerPool --> OutboundQueue
    OutboundQueue --> ResponseSender
    ResponseSender -->|App selects backend| MeshtasticClient
    ResponseSender -->|App selects backend| MeshCoreClient

    MeshtasticClient -.->|received text| MessageLog
    MeshCoreClient -.->|received text, names| MessageLog
    ResponseSender -.->|sent reply| MessageLog
    MessageLog --> WebServer

    MeshtasticClient -.->|packets, node info| StatisticsCollector
    StatisticsCollector --> NetworkStore
    NetworkStore --> WorkerPool
```

`App` creates all components, reads `Config`, and connects them with callbacks,
so the arrows to and from `MessageLog` pass through `App`.

### Responsibilities

- **App** owns startup, shutdown, and the lifetime of the components. It records
  messages in the history and sends replies through the selected backend.
- **Config** loads and validates the `key=value` configuration file. Unknown and
  duplicate keys are errors.
- **MeshtasticClient** connects to `meshtasticd` over the TCP client API,
  handles four-byte stream framing and Protobuf serialization, requests node
  configuration, sends a heartbeat every five minutes, and exposes packets and
  node information. It logs protocol activity at debug level, with node IDs in
  hexadecimal and long or short names when known. Outgoing packet IDs are random
  non-zero 32-bit values.
- **MeshCoreClient** speaks the MeshCore companion protocol over TCP. It reads
  channel names and contacts, fetches queued messages, drops recent duplicates,
  and sends direct and channel text. It polls every 30 seconds in case a
  notification is lost.
- **MessageRouter** accepts direct text messages, and messages on the configured
  channel that begin with the trigger word. It limits the prompt length.
- **InboundQueue** and **OutboundQueue** are bounded queues. When full, new
  items are dropped with a warning instead of blocking the producer.
- **WorkerPool** runs a configurable number of workers. With statistics enabled,
  a worker first tries to answer from stored facts or adds them to the prompt.
  Ollama errors produce a short unavailable response.
- **OllamaClient** calls the Ollama API using libcurl and nlohmann/json, with a
  request timeout. Debug logs contain the JSON-escaped user prompt and response,
  but not the system prompt.
- **ResponseSender** is the only component that sends replies. It splits long
  replies into UTF-8-safe packets, adds part labels, and applies the packet
  delay.
- **MessageLog** stores received messages and sent replies in SQLite and keeps
  node and channel names in memory.
- **WebServer** serves a read-only page of the latest 500 history entries,
  grouped by channel and by direct conversation. See [web.md](web.md).
- **StatisticsCollector**, **NetworkStore** and **StatisticsQuery** collect and
  query network statistics for the Meshtastic backend. See
  [network-statistics.md](network-statistics.md).

## Classes

```mermaid
classDiagram
    class App {
        +run(stopRequested)
        -sendText(text, destination)
    }
    class MeshtasticClient {
        +connect()
        +run(packetHandler, nodeHandler, stopRequested)
        +sendText(text, nodeNumber)
        +close()
    }
    class MeshCoreClient {
        +connect()
        +run(handler, contactHandler, stopRequested)
        +sendText(text, destination)
        +close()
    }
    class MessageRouter {
        +handlePacket(packet, myNodeNumber)
        +handleText(replyTo, text, isPrivate, channel)
    }
    class MessageLog {
        +open(path)
        +add(outgoing, channel, name, text)
        +latest(limit)
        +setName(address, name)
    }
    class WebServer {
        +start()
        +stop()
    }
    class ResponseSender {
        +start()
        +stop()
    }
    class WorkerPool {
        +start(workerCount)
        +stop()
    }

    App --> MeshtasticClient
    App --> MeshCoreClient
    App --> MessageRouter
    App --> MessageLog
    App --> WebServer
    App --> WorkerPool
    App --> ResponseSender
    WebServer --> MessageLog
    WorkerPool --> OllamaClient
```

`AIRequest` holds a destination and a prompt; `AIResponse` holds a destination
and text. The destination (`NodeAddress`, 64 bits) is a Meshtastic node number
or the 6-byte prefix of a MeshCore public key. The highest bit
(`channelAddress`) marks a MeshCore reply to the configured channel.

## Message flow

1. The active client receives a message on the main thread.
2. `App` stores it in the history, whether or not it will be answered.
3. `MessageRouter` filters it and queues eligible requests.
4. A worker builds an `AIResponse` and puts it on the outbound queue.
5. `ResponseSender` sends the packets, and `App` stores each one after a
   successful write.

Backend differences:

| | Meshtastic | MeshCore |
|---|---|---|
| Direct message | Reply to the sender | Reply to the sender (must be a contact) |
| Triggered channel message | Direct reply to the sender | Reply in the channel |
| Messages queued before startup | Not applicable | Stored, not answered |
| Network statistics | Supported | Not collected |
| `max_packet_size` limit | 479 bytes | 150 bytes |

MeshCore channel text arrives as `sender: message`, and `App` splits off the
sender name. The node name also counts against the MeshCore channel message
limit of 160 bytes, so `max_packet_size=130` is recommended.

## Threads

| Thread | Work |
|---|---|
| Main | Receive loop, history of incoming messages, routing |
| Workers (`worker_count`) | Statistics queries and Ollama requests |
| Response sender | Sending replies and storing them |
| Web server (optional) | One HTTP request at a time |
| Statistics collector (optional) | Writing statistics events |

The queues, `MessageLog`, and MeshCore socket writes are protected by mutexes.

## Lifecycle and errors

Run MeshCortex in the foreground under the included `systemd` unit. SIGINT and
SIGTERM stop the receive loop. On shutdown, queued but unstarted AI requests are
discarded, in-flight Ollama requests are allowed to finish, queued responses are
sent, and then the web server, the connection, and statistics are closed.

- A lost mesh connection exits with an error so `systemd` restarts the process.
- A history or web server startup failure is logged, and the bot keeps running.
- A failed send is logged and not retried. Delivery is not confirmed.

## Configuration and security

The service reads `/etc/meshcortex.conf`; see
[`config/meshcortex.conf.example`](../config/meshcortex.conf.example) and
[meshcore.md](meshcore.md). Text limits are measured in UTF-8 bytes.
The Meshtastic limit of 479 bytes leaves room for the Protobuf envelope within
a 512-byte frame.

The history contains private messages and is not deleted automatically. The web
interface is disabled by default, binds to `127.0.0.1`, and uses plain HTTP with
an optional password. Do not expose it to the internet.

MeshCortex and the pinned Meshtastic protocol definitions are licensed under
GPL-3.0; see the [FOSS component inventory](FOSS-components.md).
