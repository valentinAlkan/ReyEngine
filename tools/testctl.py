#!/usr/bin/env python3
"""Send commands to a running program's test server (start it with --test-port <port>; see test/TestHarness.h and
ReyEngine::TestServer) and print the replies.

    tools/testctl.py [--port 7777] [--host 127.0.0.1] "widgets" "widget pushbutton" "screenshot /tmp/a.png"
    echo -e "help\\nwidgets" | tools/testctl.py

Each command's output is printed under a "> command" line. Exits 1 if any command replied with an error, 2 if it
couldn't connect. With --wait, keeps trying to connect for that many seconds (for a program that's still starting).

Commands are sent all at once, and the program runs as many as it can each frame, so they often share one. They always
run in order, but no frame passes between them unless a command takes one: "wait", "screenshot", "key tap", "type" and
"mouse click" do; "mouse move", "key down" and commands like "widgets" don't. So give it a frame before asking
what it has seen since: "mouse move 640 400" "wait 1" "widgets".
"""
import argparse
import socket
import sys
import threading
import time


def send(sock, commands):
    """On its own thread, so a big batch can't fill the socket while nothing is reading the replies."""
    try:
        sock.sendall("".join(command + "\n" for command in commands).encode())
    except OSError:
        pass  # the connection's gone: reading the replies will report it


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=7777)
    parser.add_argument("--wait", type=float, default=0, help="seconds to keep trying to connect")
    parser.add_argument("--timeout", type=float, default=60, help="seconds to wait for each reply")
    parser.add_argument("commands", nargs="*", help="commands; read from stdin, one per line, if none")
    args = parser.parse_args()
    commands = args.commands or [line.rstrip("\n") for line in sys.stdin if line.strip()]

    deadline = time.monotonic() + args.wait
    while True:
        try:
            sock = socket.create_connection((args.host, args.port), timeout=args.timeout)
            break
        except OSError as e:
            if time.monotonic() >= deadline:
                print(f"can't connect to {args.host}:{args.port}: {e}", file=sys.stderr)
                return 2
            time.sleep(0.25)

    failed = False
    reader = sock.makefile("r", encoding="utf-8", newline="\n")
    with sock:
        threading.Thread(target=send, args=(sock, commands), daemon=True).start()
        for command in commands:
            print(f"> {command}")
            while True:
                line = reader.readline()
                if not line:
                    print("connection closed", file=sys.stderr)
                    return 1
                line = line.rstrip("\n")
                if line == "ok":
                    break
                if line.startswith("error"):
                    print(line)
                    failed = True
                    break
                print(line)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
