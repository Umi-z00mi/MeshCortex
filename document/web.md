# Message history and web interface

MeshCortex stores received text messages and sent replies, with the name, date
and time, in a local SQLite database. An optional web page shows the latest 500
entries and refreshes every 30 seconds.

The `/stats` page shows message totals, activity by day and hour, the most
active channels and senders, reception quality, and the collection location. It
is built from the latest 100000 history entries.

The `/nodes` page lists the contacts of the MeshCore node with their type, last
advert time and location. The time comes from the advertising node's clock.

## Signal values

SNR and hop counts are recorded for MeshCore messages received since 0.11.0.
With repeaters on the path, SNR describes the link to the last repeater, so the
statistics average it only for messages heard directly.

## Location

With `gps_enabled=true`, MeshCortex reads position fixes from `gpsd` and stores
the position with each history entry, rounded to three decimals (about 100
metres). Nothing is stored without a fix from the last two minutes.

```
gps_enabled=true
gps_host=127.0.0.1
gps_port=2947
```

Check that `gpsd` delivers a fix with `gpspipe -w -n 10` (package
`gpsd-clients`).

The statistics page adds the district, town or village next to the coordinates.
The browser asks the OpenStreetMap Nominatim service for it, so the viewing
device needs internet access and the coordinates are sent to that service.
Names are cached in the browser. Data © OpenStreetMap contributors (ODbL).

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
the same machine only. The page uses plain HTTP and contains private messages
and your location: set a password and do not expose the port to the internet.

## Notes

- MeshCore direct message names come from the node's contact list; unknown
  senders are shown by ID.
- Messages queued while MeshCortex was down are stored with the time and
  position at which they were fetched, and are not answered.
- A reply split into several packets is stored as several entries.
- History is not deleted automatically.
