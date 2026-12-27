#!/usr/bin/env python3
"""Small process fixture used by the dependency-free Automatia runner self-test."""

from __future__ import annotations

import json
import os
from pathlib import Path
import sys
import time


def write_result(directory: Path, status: str, message: str, controlled_exit: bool = False, tick: int = 1) -> None:
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / "result.json"
    with path.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump({
            "result_version": 1,
            "status": status,
            "message": message,
            "start_tick": 0,
            "end_tick": tick,
            "controlled_exit": controlled_exit,
            "controlled_exit_tick": tick if controlled_exit else 0,
        }, stream, indent=2)
        stream.write("\n")


def multiplayer_main(arguments: list[str]) -> int:
    """UDP lifecycle fixture, explicitly not Barony gameplay acceptance."""
    import socket
    if len(arguments) != 4:
        print("usage: fixture multiplayer <server|client> <scenario> <evidence-dir> <port>", file=sys.stderr)
        return 2
    role, scenario, directory_text, port_text = arguments
    directory = Path(directory_text)
    directory.mkdir(parents=True, exist_ok=True)
    participant = "SERVER" if role == "server" else "CLIENT_1"
    port = int(port_text)
    tick = 0
    sequence = 0

    def append(name: str, value: dict) -> None:
        with (directory / name).open("a", encoding="utf-8", newline="\n") as stream:
            stream.write(json.dumps(value, sort_keys=True) + "\n")
            stream.flush()

    def progress(event: str, fields: dict | None = None) -> None:
        record = {
            "automatia_network_progress_version": 1, "event": event,
            "participant": participant, "server_tick": tick, "local_tick": tick,
            "last_network_event": last_event,
        }
        if fields:
            record.update(fields)
        append("progress.jsonl", record)

    def network(message: str, direction: str) -> None:
        nonlocal sequence, last_event
        sequence += 1
        last_event = message
        append("network_timeline.jsonl", {
            "server_tick": tick, "participant": "CLIENT_1", "direction": direction,
            "message_type": message, "sequence": sequence, "reliability": "reliable",
        })

    def state(x: int, yaw: int) -> None:
        category = "SERVER_PLAYERS" if role == "server" else "CLIENT_PLAYER"
        append("timeline.jsonl", {
            "record_type": "state", "server_tick": tick, "tick": tick,
            "root_hash": tick * 100 + x * 10 + yaw,
            "categories": {category: x * 10 + yaw, "SERVER_MAP" if role == "server" else "CLIENT_WORLD_VIEW": 1},
        })

    def complete() -> None:
        if scenario != f"missing_{role}_evidence":
            write_result(directory, "PASS", "UDP runner fixture only; not Barony gameplay")
        progress("SESSION_COMPLETE")

    def receive(sock: socket.socket) -> tuple[dict, tuple]:
        payload, peer = sock.recvfrom(4096)
        return json.loads(payload), peer

    last_event = "NONE"
    (directory / "metadata.json").write_text(json.dumps({
        "fixture": True, "gameplay_acceptance": False, "participant": participant,
        "pid": os.getpid(), "port": port, "host": "127.0.0.1", "cwd": str(Path.cwd()),
    }), encoding="utf-8")
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.settimeout(4)
        if role == "server":
            progress("SERVER_STARTING")
            if scenario == "server_crash":
                os._exit(7)
            if scenario == "server_startup_timeout":
                time.sleep(20)
                return 0
            if scenario == "invalid_progress":
                with (directory / "progress.jsonl").open("a", encoding="utf-8") as stream:
                    stream.write("{invalid}\n")
                time.sleep(20)
                return 0
            if scenario == "future_progress":
                append("progress.jsonl", {"automatia_network_progress_version": 999, "event": "SERVER_READY"})
                time.sleep(5)
                return 0
            sock.bind(("127.0.0.1", port))
            progress("SERVER_READY")
            if scenario == "controlled_server_exit":
                write_result(directory, "FAIL", "controlled server termination", True, 2)
                # Give the readiness-driven runner time to launch the client
                # and create its own metadata before the controlled exit is
                # observed.  This is fixture synchronization, not gameplay.
                time.sleep(1)
                os._exit(70)
            if scenario == "connection_timeout":
                time.sleep(20)
                return 0
            request, peer = receive(sock)
            assert request["type"] == "CONNECT"
            network("CONNECT", "CLIENT_TO_SERVER")
            sock.sendto(json.dumps({"type": "CONNECTED", "slot": 1}).encode(), peer)
            if scenario == "join_timeout":
                time.sleep(20)
                return 0
            request, peer = receive(sock)
            assert request["type"] == "JOIN"
            network("JOIN", "CLIENT_TO_SERVER")
            progress("CLIENT_JOINED")
            progress("MAP_LOADED")
            progress("GAME_STARTED")
            state(0, 0)
            sock.sendto(json.dumps({"type": "JOINED"}).encode(), peer)
            progress("REPLAY_STARTED")
            if scenario == "session_timeout":
                time.sleep(20)
                return 0
            x, yaw = 0, 0
            for expected in range(1, 5):
                request, peer = receive(sock)
                assert request["type"] == "INPUT" and request["sequence"] == expected
                tick = expected
                if request["action"] == "MOVE_FORWARD":
                    x += 1
                elif request["action"] == "TURN":
                    yaw = 1
                network(request["action"], "CLIENT_TO_SERVER")
                state(x, yaw)
                sock.sendto(json.dumps({"type": "ACK", "server_tick": tick, "x": x, "yaw": yaw}).encode(), peer)
            request, peer = receive(sock)
            assert request["type"] == "DISCONNECT"
            network("DISCONNECT", "CLIENT_TO_SERVER")
            progress("CLIENT_DISCONNECTED")
            sock.sendto(json.dumps({"type": "DISCONNECTED"}).encode(), peer)
            progress("REPLAY_COMPLETE")
            progress("SERVER_SHUTDOWN")
            complete()
            if scenario == "shutdown_timeout":
                time.sleep(20)
            return 0
        progress("CLIENT_CONNECTING")
        if scenario == "connection_timeout":
            time.sleep(20)
            return 0
        peer = ("127.0.0.1", port)
        sock.sendto(json.dumps({"type": "CONNECT"}).encode(), peer)
        response, _ = receive(sock)
        assert response["type"] == "CONNECTED" and response["slot"] == 1
        network("CONNECTED", "SERVER_TO_CLIENT")
        progress("CLIENT_CONNECTED", {"assigned_player_slot": response["slot"]})
        if scenario == "client_crash":
            os._exit(9)
        if scenario == "controlled_client_exit":
            write_result(directory, "FAIL", "controlled client termination", True, 1)
            os._exit(70)
        if scenario == "join_timeout":
            time.sleep(20)
            return 0
        sock.sendto(json.dumps({"type": "JOIN"}).encode(), peer)
        response, _ = receive(sock)
        assert response["type"] == "JOINED"
        progress("CLIENT_JOINED")
        progress("MAP_LOADED")
        progress("GAME_STARTED")
        progress("REPLAY_STARTED")
        if scenario == "session_timeout":
            time.sleep(20)
            return 0
        for number, action in enumerate(("MOVE_FORWARD", "MOVE_FORWARD", "TURN", "STOP"), 1):
            sock.sendto(json.dumps({"type": "INPUT", "sequence": number, "action": action}).encode(), peer)
            response, _ = receive(sock)
            assert response["type"] == "ACK"
            tick = response["server_tick"]
            network(action, "CLIENT_TO_SERVER")
            state(response["x"], response["yaw"])
        sock.sendto(json.dumps({"type": "DISCONNECT"}).encode(), peer)
        response, _ = receive(sock)
        assert response["type"] == "DISCONNECTED"
        progress("CLIENT_DISCONNECTED")
        progress("REPLAY_COMPLETE")
        complete()
        return 0


def main() -> int:
    if len(sys.argv) < 3:
        print("usage: automatia_runner_fixture.py <pass|fail|timeout|crash> <evidence-dir>", file=sys.stderr)
        return 2
    if sys.argv[1] == "multiplayer":
        return multiplayer_main(sys.argv[2:])
    scenario = sys.argv[1]
    evidence_directory = Path(sys.argv[2])
    if scenario == "pass":
        write_result(evidence_directory, "PASS", "fixture pass")
        return 0
    if scenario == "fail":
        write_result(evidence_directory, "FAIL", "fixture assertion failure")
        return 0
    if scenario == "timeout":
        time.sleep(5)
        return 0
    if scenario == "crash":
        os._exit(7)
    print(f"unknown fixture scenario: {scenario}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
