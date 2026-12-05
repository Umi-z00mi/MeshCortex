# Network Statistics Architecture and Development Plan

## Implementation status

The storage foundation is implemented: SQLite configuration, the event tables,
bounded collection queue, node and packet collection, position and telemetry
collection hooks, startup retention cleanup, and systemd storage paths. Query
intent parsing and direct bot integration are implemented for the MVP intents:
active nodes for 24 hours, text-message counts by channel for today, and latest
known position by node name. Active-node questions are also recognized in
English, Bulgarian, and Russian and include a strict instruction not to invent
node names. Active-node list answers are generated directly from stored node
names and packet observations, bypassing Ollama; unknown names are represented
by their hexadecimal node IDs. This avoids fabricated node names in list
responses.

## Goal

Add local mesh-network statistics that can be used by MeshCortex to answer
short, factual questions. The feature will answer from collected data instead
of asking the language model to infer network state.

The first release should support:

- the number of nodes seen in the last hour or 24 hours;
- nodes seen within a configurable time window;
- message counts for a configured channel;
- the latest known position, temperature, humidity, pressure, RSSI, and SNR;
- the latest response time and known status for the local node.

Weather and air-quality sensor types will be added after the core event model
is implemented. No radio settings or mesh traffic will be changed.

## Scope

The statistics extension is read-only with respect to the mesh. It records
events observed by the existing Meshtastic TCP connection and does not transmit
new query packets.

It will not:

- infer that a node is online without an observed event;
- treat a node database entry as a message;
- expose raw prompt or response text beyond the configured retention period;
- require an external database service.

## Component architecture

```mermaid
flowchart LR
    Meshtasticd -->|FromRadio packets| MeshtasticClient
    MeshtasticClient -->|all relevant events| StatisticsCollector
    MeshtasticClient -->|text packets| MessageRouter
    StatisticsCollector -->|persist event| NetworkStore
    MessageRouter -->|eligible prompt| StatsIntentParser
    StatsIntentParser -->|structured query| StatisticsQuery
    NetworkStore -->|query results| StatisticsQuery
    StatisticsQuery -->|verified facts| WorkerPool
    WorkerPool -->|prompt with facts| OllamaClient
    OllamaClient -->|response| WorkerPool
    WorkerPool --> OutboundQueue
    OutboundQueue --> ResponseSender
    ResponseSender --> MeshtasticClient
```

### StatisticsCollector

The collector subscribes to existing packet and node-info events. It normalizes
events once and writes them to a bounded in-process queue. It must not block the
Meshtastic receive loop.

It records:

- node identity and name updates;
- text-message events;
- position updates;
- device and environmental telemetry;
- RSSI and SNR values present on packets;
- channel index and broadcast/private destination metadata.

The collector ignores malformed packets and unsupported telemetry fields.

### NetworkStore

`NetworkStore` persists observations in SQLite. SQLite is proposed because it is
embedded, durable, transaction-safe, and available on Raspberry Pi OS.

The implementation should use its C API or an OSS C++ wrapper already declared
in the FOSS inventory. The selected library and license must be recorded before
implementation.

The store owns:

- schema migrations;
- writes and indexed reads;
- retention cleanup;
- bounded database writes;
- opening and closing the database safely during daemon shutdown.

The store must not run on the Meshtastic receive thread.

### StatisticsQuery

`StatisticsQuery` translates a small set of supported intents into SQL reads.
The language model must not generate SQL or receive unverified network facts.

Initial intents:

- `active_nodes(period)`;
- `node_seen(node_id, period)`;
- `channel_message_count(channel, period)`;
- `latest_message(channel, period)`;
- `latest_position(node_id)`;
- `latest_telemetry(node_id, telemetry_type)`.

Each result includes the observed period, record count, and query time.

### StatsIntentParser

The parser recognizes only narrowly defined natural-language patterns. Unknown
or ambiguous requests fall back to normal Ollama generation.

Examples:

- "How many nodes were active in the last 24 hours?"
- "How many messages were in channel 0 today?"
- "What was the latest temperature from UmiZoomi?"

The parser maps Meshtastic node names to node IDs using the existing node-name
cache or the node database. If a name is ambiguous or unknown, the response
states that and asks for clarification.

### Ollama integration

The existing worker receives a prompt containing verified statistics facts:

```text
Statistics facts:
- window: 2026-12-04 00:00 to 2026-12-04 21:00 UTC
- observed_nodes: 17
- source: local MeshCortex database
Question: How many nodes were active today?
```

Ollama formats the answer. It must not add node counts or telemetry values that
are absent from the facts block.

## Thread and queue model

- `MeshtasticClient` remains the only TCP protocol owner.
- `StatisticsCollector` consumes observed events from one bounded queue.
- `NetworkStore` performs writes on one dedicated writer thread.
- `StatisticsQuery` performs reads on demand with short statement timeouts.
- The existing Ollama worker pool supplies the language-model response.
- Queue overflow drops statistics events and logs a warning; it must not stop
  message receive or Ollama processing.

## Data model

```mermaid
erDiagram
    nodes {
        INTEGER node_id PK
        TEXT long_name
        TEXT short_name
        INTEGER first_seen_unix
        INTEGER last_seen_unix
        TEXT user_id
    }

    observations {
        INTEGER id PK
        INTEGER node_id FK
        TEXT kind
        INTEGER channel
        INTEGER observed_at
        TEXT payload_json
    }

    packet_events {
        INTEGER id PK
        INTEGER packet_id
        INTEGER from_node_id
        INTEGER to_node_id
        INTEGER channel
        INTEGER rssi
        REAL snr
        INTEGER hop_limit
        INTEGER observed_at
    }

    text_messages {
        INTEGER id PK
        INTEGER from_node_id
        INTEGER channel
        INTEGER observed_at
        INTEGER byte_length
        INTEGER portnum
    }

    telemetry {
        INTEGER id PK
        INTEGER node_id FK
        TEXT telemetry_type
        REAL value
        TEXT unit
        INTEGER observed_at
    }

    position_events {
        INTEGER id PK
        INTEGER node_id FK
        REAL latitude
        REAL longitude
        REAL altitude
        INTEGER observed_at
    }

    nodes ||--o{ observations : has
    nodes ||--o{ packet_events : sends
    nodes ||--o{ text_messages : sends
    nodes ||--o{ telemetry : reports
    nodes ||--o{ position_events : reports
}
```

`payload_json` is reserved for structured, non-sensitive protocol fields.
Raw text prompts and generated AI responses are not stored by the statistics
feature. Text-message byte length and routing metadata are stored, not message
content.

## Configuration

Planned settings:

- `statistics_enabled=true`
- `statistics_database=/var/lib/meshcortex/mesh-statistics.sqlite3`
- `statistics_retention_days=30`
- `statistics_event_queue_size=1000`
- `statistics_cleanup_interval_hours=24`
- `channel_message_stats_enabled=true`
- `telemetry_stats_enabled=true`

Configuration changes require tests and documentation updates. Retention and
database paths must be systemd-safe and writable by the service account.

## Privacy and security

- Node IDs and names are network data, not secrets, but they are persistent
  information and should be protected by filesystem permissions.
- Database and WAL files should be owned by the service account.
- Text message content is excluded from storage.
- Ollama receives only a compact facts block and the current question.
- Log output must continue to avoid raw database rows and prompt contents except
  where explicitly enabled by existing debug behavior.
- A future export feature must require an explicit opt-in.

## Retention

The default design keeps 30 days of observations and 90 days of node identity
updates. Message, telemetry, position, and packet rows are cleaned by the
scheduled cleanup task.

Retention is configurable. Cleanup must be transactional and delete by
`observed_at` indexes. It must leave node identity records only when the
configured cleanup policy does not require their removal.

## Failure behavior

- Store unavailable: log an error and disable statistics writes, but continue
  normal AI and Meshtastic operations.
- Database corrupt or migration fails: fail startup with a clear error.
- Collector queue full: drop new statistics events, log a warning, and continue.
- Unknown node name: return no name or state the node ID only.
- Ambiguous or unsupported question: fall back to normal Ollama handling.
- Ollama unavailable: return the existing short unavailable response.

## Development plan

### Phase 1: Storage foundation

1. Add SQLite as an OSS dependency and update the FOSS inventory.
2. Create the store interface and migration system.
3. Add `nodes`, `packet_events`, `text_messages`, `telemetry`, and
   `position_events` tables.
4. Add unit tests for schema creation, migration, insert, retention, and
   database reopen.
5. Use the service account and `/var/lib/meshcortex` as the runtime data path.

### Phase 2: Event collection

1. Extend `MeshtasticClient` event callbacks for node info and relevant
   `FromRadio` payload variants.
2. Add `StatisticsCollector` with a bounded queue and dedicated writer thread.
3. Record packet metadata without text content.
4. Parse supported telemetry and position fields from Meshtastic protobuf types.
5. Add tests for malformed packets, duplicate events, unsupported fields, and
   queue overflow.

### Phase 3: Statistics queries

1. Implement fixed, parameterized SQL queries.
2. Add active-node counts for 1 hour and 24 hours.
3. Add channel-message counts and latest channel activity.
4. Add latest telemetry and position results.
5. Add tests for time boundaries and UTC period calculations.

### Phase 4: Bot integration

1. Add a small intent parser for statistics questions.
2. Build a compact facts block for Ollama.
3. Prevent Ollama from inventing values absent from the facts block.
4. Return short answers within Meshtastic packet limits.
5. Add integration tests for private messages and channel triggers.

### Phase 5: Weather and air quality

1. Map Meshtastic telemetry field names to normalized sensor types.
2. Add temperature, humidity, pressure, and nearby-node location display.
3. Add PM2.5, PM10, CO2, VOC, and other fields only when confirmed by the
   received protobuf schema.
4. Add unit and nearest-node tests.
5. Document sensor compatibility and missing-data behavior.

## MVP acceptance criteria

- The daemon records node, packet, channel, and position observations.
- "How many nodes were active in the last 24 hours?" returns a count from the
  local store.
- "How many messages were in channel 0 today?" returns a count from stored
  message metadata.
- "Where is X?" returns the latest position only when observations exist.
- The database cleans records after the configured retention period.
- A full store or queue does not interrupt incoming mesh messages.
- The service restarts and reopens an existing database successfully.
- The FOSS inventory includes every added dependency.
- A new statistics query never executes user-generated SQL.
