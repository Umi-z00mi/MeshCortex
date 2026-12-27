# MeshCore backend

MeshCortex can talk to a MeshCore node running the Wi-Fi or Ethernet companion
firmware over TCP.

## Configuration

```
mesh_backend=meshcore
meshcore_host=192.168.1.50
meshcore_port=5000
channel_index=0
max_packet_size=130
```

Change `system_prompt` too: the default text mentions Meshtastic.

## Behavior

- Direct messages are answered directly. The sender must be in the node's
  contact list.
- Channel messages starting with the trigger word are answered in the same
  channel.
- Messages queued on the node before MeshCortex connected are discarded.
- Delivery acknowledgements are not tracked and replies are not retried.
- Network statistics are not collected yet.
- The service exits when the connection is lost; systemd restarts it.
