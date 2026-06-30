#!/usr/bin/env python3
import argparse
import sqlite3
import os
import sys
from datetime import datetime

DB_SCHEMA = "./sql/mesh_schema.sql"

class MeshMonitor:
    def __init__(self, db_path: str):
        self.db_path = db_path
        self.connection = sqlite3.connect(db_path)
        self.connection.row_factory = sqlite3.Row

    def close(self):
        self.connection.close()

    def create_schema(self):
        if not os.path.exists(self.db_path):
            open(self.db_path, "w").close()

        with self.connection:
            with open(DB_SCHEMA, "r", encoding="utf-8") as schema_file:
                self.connection.executescript(schema_file.read())

    def log_node(self, mac: str, node_id: int, priority: int, is_master: bool) -> int:
        with self.connection:
            cursor = self.connection.execute(
                "INSERT INTO nodes (mac_address, node_id, priority, is_master, last_seen) VALUES (?, ?, ?, ?, ?) ",
                (mac, node_id, priority, int(is_master), datetime.utcnow().isoformat()),
            )
            return cursor.lastrowid

    def log_message(self, source_node: str, payload: str) -> int:
        with self.connection:
            cursor = self.connection.execute(
                "INSERT INTO messages (source_node, payload, received_at) VALUES (?, ?, ?) ",
                (source_node, payload, datetime.utcnow().isoformat()),
            )
            return cursor.lastrowid

    def get_nodes(self):
        cursor = self.connection.execute("SELECT * FROM nodes ORDER BY last_seen DESC")
        return cursor.fetchall()

    def get_messages(self, limit: int = 100):
        cursor = self.connection.execute(
            "SELECT * FROM messages ORDER BY received_at DESC LIMIT ?", (limit,)
        )
        return cursor.fetchall()

    def print_summary(self):
        nodes = self.get_nodes()
        messages = self.get_messages(20)

        print("Mesh Monitor Summary")
        print("--------------------")
        print(f"Database: {self.db_path}")
        print("\nNodes:")
        for node in nodes:
            print(
                f"  {node['mac_address']} node_id={node['node_id']} priority={node['priority']} "
                f"master={bool(node['is_master'])} last_seen={node['last_seen']}"
            )

        print("\nRecent messages:")
        for message in messages:
            print(
                f"  [{message['received_at']}] {message['source_node']}: {message['payload']}"
            )


def parse_args():
    parser = argparse.ArgumentParser(description="ESP32 mesh network monitoring tool")
    parser.add_argument("--db", default="mesh_network.db", help="SQLite database path")
    parser.add_argument("--init", action="store_true", help="Initialize the database schema")
    parser.add_argument("--summary", action="store_true", help="Print node and message summary")
    return parser.parse_args()


def main():
    args = parse_args()
    monitor = MeshMonitor(args.db)
    try:
        if args.init:
            monitor.create_schema()
            print(f"Initialized database schema at {args.db}")
        if args.summary:
            monitor.print_summary()
    finally:
        monitor.close()


if __name__ == "__main__":
    main()
