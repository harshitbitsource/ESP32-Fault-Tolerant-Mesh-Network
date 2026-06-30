# ESP32 Painless Mesh Network

A professional ESP32 mesh network template with automatic leader election, broadcast messaging, and self-healing reconnection.

## Overview

This repository shows a complete ESP32 mesh network solution using:
- `C++` for ESP32 firmware
- `Python` for host-side monitoring and logging
- `SQL` for network state and message archival

## Key features

- Automatic master election among two or more ESP32 nodes
- Broadcast messaging to all connected nodes
- Self-healing mesh reconnection after loss of connectivity
- Application-level leader election separate from mesh routing
- Host-side `SQLite` monitoring with a Python CLI

## Repository structure

- `CMakeLists.txt` — ESP-IDF project entrypoint
- `main/` — ESP32 application source files
- `python/mesh_monitor.py` — host-side monitoring tool
- `sql/mesh_schema.sql` — SQLite schema for nodes and message logs
- `LICENSE` — MIT license

## Setup

### Prerequisites

- ESP-IDF 4.4 or later
- Python 3.8+
- `sqlite3` (standard library)

### Build and flash

```bash
cd /home/harshit/Documents/esp32-mesh-network
idf.py set-target esp32
idf.py menuconfig  # confirm Wi-Fi and mesh settings if needed
idf.py build
idf.py flash monitor
```

### Python monitoring

```bash
python3 python/mesh_monitor.py --db mesh_network.db --summary
```

### SQL schema

Initialize the local database:

```bash
sqlite3 mesh_network.db < sql/mesh_schema.sql
```

## How it works

1. Each ESP32 node joins the Wi-Fi mesh network using a shared SSID and password.
2. Nodes broadcast heartbeat and election messages.
3. The node with the highest stable priority becomes the master.
4. The master sends messages to all slave nodes via broadcast.
5. When a node disconnects, the mesh automatically heals, and a new master election occurs if needed.

## Notes

- This project uses a professional event-driven design for ESP-IDF.
- The mesh logic is intentionally application-level so the election works even if nodes move or reboot.
- The Python monitor can be extended to consume data from serial logs or a remote gateway.
