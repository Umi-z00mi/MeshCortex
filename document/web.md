# Message history and web interface

MeshCortex stores received text messages and sent replies, with the name, date
and time, in a local SQLite database. An optional web page shows the latest 500
entries and refreshes every 30 seconds.

The `/stats` page shows message totals, activity by day and hour, and the most
active channels and senders. It is built from the latest 100000 history entries.

## Configuration

```
message_log_enabled=true
message_log_database=/var/lib/meshcortex/messages.sqlite3
web_enabled=true
web_bind=0.0.0.0
web_port=8080
web_password=change-me
```

The user name is `admin`. The default `web_bind=127.0.0.1` allows access from
the same machine only. The page uses plain HTTP and contains private messages:
set a password and do not expose the port to the internet.

## Notes

- MeshCore direct message names come from the node's contact list; unknown
  senders are shown by ID.
- Messages queued while MeshCortex was down are stored with the time they were
  fetched, and are not answered.
- A reply split into several packets is stored as several entries.
- History is not deleted automatically.
