"""Small WSGI position relay for the C3OS co-op client."""

import argparse
import os
import re
import secrets
import struct
import threading
import time
from wsgiref.simple_server import make_server


REQUEST = struct.Struct("<4s8sHH")
POSITION = struct.Struct("<HH")
CAPACITY = 8
PLAYER_TTL = 6.0
ROOM_KEY = re.compile(r"[A-Za-z0-9_-]{8,64}", re.ASCII)


class Room:
    def __init__(self, key):
        if not ROOM_KEY.fullmatch(key):
            raise ValueError("Set C3COOP_ROOM_KEY to 8–64 letters, digits, underscores or hyphens.")
        self.key = "Bearer " + key
        self.players = {}
        self.lock = threading.Lock()

    def __call__(self, environ, respond):
        def reply(status, payload=b""):
            respond(status, [("Content-Type", "application/octet-stream"),
                             ("Content-Length", str(len(payload))), ("Cache-Control", "no-store")])
            return [payload]

        if environ.get("PATH_INFO") != "/players":
            return reply("404 Not Found")
        if environ.get("REQUEST_METHOD") != "POST":
            return reply("405 Method Not Allowed")
        token = environ.get("HTTP_AUTHORIZATION", "")
        if not token.isascii() or not secrets.compare_digest(token, self.key):
            return reply("401 Unauthorized")
        if environ.get("CONTENT_LENGTH") != str(REQUEST.size):
            return reply("400 Bad Request")
        body = environ["wsgi.input"].read(REQUEST.size)
        if len(body) != REQUEST.size:
            return reply("400 Bad Request")
        magic, identity, x, y = REQUEST.unpack(body)
        if magic != b"C3P1" or x >= 400 * 16 or y >= 64 * 16:
            return reply("400 Bad Request")

        with self.lock:
            now = time.monotonic()
            self.players = {player: state for player, state in self.players.items()
                            if now - state[2] < PLAYER_TTL}
            if identity not in self.players and len(self.players) == CAPACITY:
                return reply("503 Service Unavailable")
            self.players[identity] = (x, y, now)
            others = [POSITION.pack(px, py) for player, (px, py, _) in self.players.items()
                      if player != identity]
        return reply("200 OK", bytes((len(others),)) + b"".join(others))


def create_app():
    return Room(os.environ.get("C3COOP_ROOM_KEY", ""))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8766)
    args = parser.parse_args()
    try:
        app = create_app()
        server = make_server(args.bind, args.port, app)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    with server:
        print(f"Local co-op relay: http://{args.bind}:{server.server_port}", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
