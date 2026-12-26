#!/usr/bin/env python3
"""Open two OGAN windows with a controllable local network between them.

Both use Room preview. Only the guest listing points at this loopback UDP
relay, so loss and delay affect real packets, acknowledgements and retries.
"""
import argparse
import heapq
import json
import os
from pathlib import Path
import queue
import random
import select
import socket
import subprocess
import sys
import tempfile
import threading
import time

# Round trip in ms, uniform jitter per leg in ms, loss per datagram in percent.
PROFILES = {"clean": (0, 0, 0), "home": (60, 5, 0), "wifi": (120, 20, 2),
            "rough": (200, 40, 5)}
IP = "127.0.0.1"
ROOT = Path(__file__).resolve().parents[1]


class Link:
    def __init__(self, udp, profile, seed):
        self.socket = udp
        self.profile = profile
        self.random = random.Random(seed)
        self.host = self.guest = None
        self.unlisted_at = None
        self.pending = []
        self.cut_until = 0
        self.received = self.dropped = self.sent = 0

    def change_room(self, port):
        if port is None and self.host:
            # The room listing disappears as soon as the host exits. Leave
            # enough time for its delayed ENet close packet to reach the guest.
            if self.unlisted_at is None:
                self.unlisted_at = time.monotonic()
            if time.monotonic() - self.unlisted_at < .5:
                return
        self.unlisted_at = None
        destination = (IP, port) if port else None
        if destination != self.host:
            self.host = destination
            self.guest = None
            self.pending.clear()

    def cut(self, duration):
        self.cut_until = time.monotonic() + duration
        self.dropped += len(self.pending)
        self.pending.clear()

    def status(self):
        delay, jitter, loss = PROFILES[self.profile]
        print(f"{self.profile}   {delay} ms RTT, ±{jitter} ms per leg, {loss}% loss   "
              f"{self.sent} sent   {self.dropped} dropped   {len(self.pending)} waiting", flush=True)

    def pump(self):
        now = time.monotonic()
        while self.pending and self.pending[0][0] <= now:
            _, _, destination, data = heapq.heappop(self.pending)
            try:
                self.socket.sendto(data, destination)
                self.sent += 1
            except (BlockingIOError, ConnectionResetError, ConnectionRefusedError):
                self.dropped += 1
        delay, jitter, loss = PROFILES[self.profile]
        for _ in range(256):
            try:
                data, source = self.socket.recvfrom(65536)
            except (BlockingIOError, ConnectionResetError, ConnectionRefusedError):
                break
            if source[0] != IP or not data or not self.host:
                continue
            if source != self.host:
                if self.unlisted_at is not None:
                    continue
                self.guest = source
            destination = self.guest if source == self.host else self.host
            if not destination:
                continue
            self.received += 1
            if now < self.cut_until or self.random.randrange(100) < loss or len(self.pending) >= 4096:
                self.dropped += 1
                continue
            wait_ms = delay / 2 + self.random.randint(-jitter, jitter)
            heapq.heappush(self.pending, (now + wait_ms / 1000, self.received, destination, data))
        timeout = min(.01, max(0, self.pending[0][0] - now)) if self.pending else .01
        select.select([self.socket], [], [], timeout)


def mirror(link, host_dir, guest_dir):
    """Maintain the test guest's private browser, including invite-only codes."""
    found = None
    for src in host_dir.glob("??????.room"):
        try:
            if time.time() - src.stat().st_mtime > 6:
                continue
            data = json.loads(src.read_bytes())
            port = data["port"]
            if data["game"] != "ogan" or not 1 <= port <= 65535:
                continue
            link.change_room(port)
            data["port"] = link.socket.getsockname()[1]
            found = guest_dir / src.name
            temporary = found.with_suffix(".relay")
            temporary.write_text(json.dumps(data, separators=(",", ":"), ensure_ascii=False), encoding="utf-8")
            temporary.replace(found)
            break
        except (OSError, ValueError, TypeError, KeyError):
            # A room may disappear while the game is writing its new listing.
            continue
    for path in guest_dir.glob("??????.room"):
        if path != found:
            path.unlink(missing_ok=True)
    if found is None:
        link.change_room(None)


def launch(game, path, host):
    path.mkdir()
    (path / "preview").mkdir()
    settings = dict(player_name="Host" if host else "Guest", window_width=1280, window_height=720,
                    fullscreen=False, target_fps=60, show_network_debug_panel=True, show_fps=True,
                    master_volume=0.0 if host else 0.6)
    (path / "config.json").write_text(json.dumps(settings), encoding="utf-8")
    with (path / "console.txt").open("wb") as stream:
        return subprocess.Popen([str(game), "--windowed"], cwd=game.parent, stdin=subprocess.DEVNULL,
                                stdout=stream, stderr=subprocess.STDOUT, env=dict(os.environ, OGAN_CONFIG_DIR=str(path)))


def read_commands(commands):
    while True:
        line = sys.stdin.readline()
        if not line:
            return
        commands.put(line.strip().lower())


def run_pair(args):
    game = args.game.resolve(strict=True)
    args.output.mkdir(parents=True, exist_ok=True)
    base = Path(tempfile.mkdtemp(prefix="pair-", dir=str(args.output.resolve())))
    print("Logs and isolated settings in", base, flush=True)
    host, guest = base / "host", base / "guest"
    commands = queue.Queue()
    threading.Thread(target=read_commands, args=(commands,), daemon=True).start()
    children = []
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
        udp.bind((IP, 0))
        udp.setblocking(False)
        link = Link(udp, args.profile, args.seed)
        try:
            children.append(launch(game, guest, False))
            children.append(launch(game, host, True))
            print("In each window choose Play → Room preview. Check the name under Play.\n"
                  "Create a room as Host. Select it as Guest, then Join. The host is muted.\n"
                  "Commands   clean   home   wifi   rough   cut (350 ms)   drop (15 s)   stats   quit")
            link.status()
            refresh = 0
            while any(child.poll() is None for child in children):
                if time.monotonic() >= refresh:
                    mirror(link, host / "preview", guest / "preview")
                    refresh = time.monotonic() + .2
                if not commands.empty():
                    command = commands.get_nowait()
                    if command == "quit":
                        break
                    if command in PROFILES:
                        link.profile = command
                    elif command in ("cut", "drop"):
                        link.cut(.35 if command == "cut" else 15)
                    link.status()
                link.pump()
            return int(any(child.poll() not in (0, None) for child in children))
        except KeyboardInterrupt:
            return 0
        finally:
            link.status()
            for child in children:
                if child.poll() is None:
                    child.terminate()
                    try:
                        child.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        child.kill()
                        child.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    executable = "rune_arena.exe" if os.name == "nt" else "rune_arena"
    default_game = ROOT / "build" / executable
    if os.name == "nt" and not default_game.is_file():
        default_game = ROOT / "build" / "Release" / executable
    parser.add_argument("--game", type=Path, default=default_game)
    parser.add_argument("--profile", choices=PROFILES, default="wifi")
    parser.add_argument("--seed", type=int, default=193)
    parser.add_argument("--output", type=Path, default=ROOT / "build/playtest-pairs")
    try:
        sys.exit(run_pair(parser.parse_args()))
    except OSError as error:
        parser.error(str(error))
