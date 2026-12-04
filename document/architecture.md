# MeshCortex Architecture

## Purpose

MeshCortex is a long-running AI agent for a Meshtastic LoRa network. It receives
messages from `meshtasticd`, sends eligible prompts to Ollama, and returns short
AI responses over the mesh.

## Components

```mermaid
flowchart LR
    Meshtasticd -->|framed Protobuf over TCP| MeshtasticClient
    MeshtasticClient -->|decoded text packet| MessageRouter
    MessageRouter -->|eligible request| InboundQueue
    InboundQueue --> WorkerPool
    WorkerPool -->|prompt| OllamaClient
    OllamaClient -->|response| WorkerPool
    WorkerPool --> OutboundQueue
    OutboundQueue --> ResponseSender
    ResponseSender -->|text packet| MeshtasticClient
    MeshtasticClient -->|framed Protobuf over TCP| Meshtasticd

    Config[Config file]
    App[App lifecycle and signal handling]
    Config --> App
    App --> MeshtasticClient
    App --> MessageRouter
    App --> InboundQueue
    App --> WorkerPool
    App --> OutboundQueue
    App --> ResponseSender
    App --> OllamaClient
```

### Responsibilities

- **App** owns startup, shutdown, and the lifetime of the components.
- **Config** loads connection settings, trigger word, model, queue capacity,
  worker count, response limits, and packet delay.
- **MeshtasticClient** connects to `meshtasticd` over the TCP client API,
  handles four-byte stream framing and Protobuf serialization, requests node
  configuration, sends a heartbeat every five minutes to keep the TCP API
  connection active, exposes decoded packets to the application, and logs
  protocol activity at debug level. It caches node names from node-info updates
  for log output; node IDs are displayed in hexadecimal with long names, or
  short names when long names are unavailable. Outgoing packet IDs are
  randomly generated non-zero 32-bit values to reduce mesh-wide collisions.
- **MessageRouter** filters non-text messages and this node's own messages.
  It accepts private text messages and channel text messages on the configured
  channel when they begin with the trigger word.
- **InboundQueue** is bounded to prevent unbounded memory use when requests arrive
  faster than they can be handled. Full queues reject new requests without
  blocking the receive loop.
- **WorkerPool** runs a configurable number of workers. Each worker takes a
  request from the inbound queue, obtains a response, and places it on the
  outbound queue. Ollama errors are logged and produce a short unavailable
  response.
- **OllamaClient** makes requests to the configured Ollama API and handles
  response parsing and request timeouts using libcurl and nlohmann/json. It logs
  request timing, the user prompt, and the generated response. Prompt and
  response text is JSON-escaped in debug logs; the system prompt is not logged.
- **OutboundQueue** buffers responses until they can be sent.
- **ResponseSender** is the single component that sends replies through
  `MeshtasticClient`, splitting long replies, enforcing the packet delay, and
  logging response-send progress at debug level.

## Classes

```mermaid
classDiagram
    class App {
        +run(stopRequested)
        -stopComponents()
    }

    class Config {
        +meshtasticHost: string
        +meshtasticPort: int
        +channelIndex: uint8
        +ollamaUrl: string
        +ollamaModel: string
        +triggerWord: string
        +workerCount: int
        +maxQueueSize: size_t
        +load(path)$
        +validate()
    }

    class AIRequest {
        +destination: uint32
        +prompt: string
    }

    class AIResponse {
        +destination: uint32
        +text: string
    }

    class MeshtasticClient {
        +connect()
        +run(handler, stopRequested)
        +sendText(text, nodeNumber)
        +close()
        -readFrame()
        -sendToRadio(message)
    }

    class MessageRouter {
        +handlePacket(packet)
        -requests: MessageQueue
    }

    class MessageQueue {
        +push(item) bool
        +pop(item) bool
        +close(discardPending)
        +size() size_t
    }

    class WorkerPool {
        +start(workerCount)
        +stop()
        -workerLoop()
    }

    class OllamaClient {
        +generate(prompt)
    }

    class ResponseSender {
        +start()
        +stop()
        -sendLoop()
        -sendResponse(response)
    }

    App --> Config
    App --> MeshtasticClient
    App --> MessageRouter
    App --> WorkerPool
    App --> ResponseSender
    MessageRouter --> MeshtasticClient : receives packets
    MessageRouter --> MessageQueue : queues request
    MessageQueue ..> AIRequest : inbound
    MessageQueue ..> AIResponse : outbound
    WorkerPool --> MessageQueue : consumes inbound
    WorkerPool --> OllamaClient : generates response
    WorkerPool --> MessageQueue : queues outbound response
    ResponseSender --> MeshtasticClient : sends reply
```

`App` owns one bounded request queue and one bounded response queue. The
`MessageQueue` instances in the diagram represent those two typed queues.

## Message and thread flow

1. `MeshtasticClient` requests the node configuration, reads framed Protobuf
   messages, records the local node number, and sends a heartbeat every five
   minutes while receiving to prevent the server's idle connection timeout.
2. The receive loop passes each mesh packet to `MessageRouter`. The router
   filters it and adds eligible requests to the bounded inbound queue; it does
   not call Ollama.
3. A worker removes each request, calls `OllamaClient`, and pushes an
   `AIResponse` to the bounded outbound queue.
4. `ResponseSender` is the only sender. It splits replies into UTF-8-safe
   packets, adds part labels when needed, and applies the configured delay.

Ollama requests have a finite timeout. Queue pushes are non-blocking; when a
queue is full, the request or response is dropped and a warning is logged.

## Network statistics extension

Network statistics are a separate domain planned as an extension to the current
daemon. A `StatisticsCollector` receives Meshtastic packets and node database
updates, a bounded local store persists events, and a `StatisticsQuery` service
answers questions using facts from the persisted data.

The first implementation will support active-node counts, channel-message
counts, and recent telemetry summaries. Weather and air-quality sensors will be
added after the core event model is stable.

See [Network statistics architecture and development plan](network-statistics.md)
for the component design, data model, threading, configuration, security,
retention, and staged implementation plan.

## Daemon lifecycle

Run MeshCortex in the foreground under the included `systemd` unit. SIGINT and
SIGTERM stop the receive loop. On shutdown, queued but unstarted AI requests are
discarded, in-flight Ollama requests are allowed to finish, queued responses
are sent, and then the Meshtastic connection is closed. A lost Meshtastic
connection exits with an error so `systemd` can restart the process.

The service reads `/etc/meshcortex.conf`; see
[`config/meshcortex.conf.example`](../config/meshcortex.conf.example) for all
settings. Prompt, response, and packet text limits are measured in UTF-8 bytes.
`max_packet_size` is capped at 479 bytes to leave room for the Protobuf envelope
within Meshtastic's 512-byte frame limit.
MeshCortex and the pinned Meshtastic protocol definitions are licensed
under GPL-3.0; see the [FOSS component inventory](FOSS-components.md).
