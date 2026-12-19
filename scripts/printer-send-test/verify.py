"""Exercise the running C++ API against a loopback-only native ElegooLink mock."""

import json
import socket
import subprocess
import sys
import time
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.request import ProxyHandler, Request, build_opener

if {name for _, name in socket.if_nameindex()} != {"lo"}:
    sys.exit("Refusing to test with a network interface other than loopback")

opener = build_opener(ProxyHandler({}))


def request(path, body=None, expected=(200,)):
    data = json.dumps(body).encode() if body is not None else None
    req = Request(
        "http://127.0.0.1:13130/api/v1/" + path,
        data=data,
        headers={
            "Content-Type": "application/json",
            "X-Api-Token": "isolated-offline-test",
        },
    )
    try:
        response = opener.open(req, timeout=15)
    except HTTPError as exc:
        response = exc
    with response:
        result = json.load(response)
        if response.status not in expected:
            raise AssertionError((path, response.status, result))
        return result


def wait_for(check, description, timeout=60):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(0.25)
    raise TimeoutError(description)


def ready():
    try:
        status = request("status")
    except URLError:
        return False
    assert status["presets"]["printer"] == "Loopback Centauri", status["presets"]
    assert "printer_send" in status["capabilities"], "printer_send missing from status"
    return True


def slice_cube():
    vertices = [(x, y, z) for z in (0, 20) for y in (0, 20) for x in (0, 20)]
    faces = [
        (1, 3, 4, 2),
        (5, 6, 8, 7),
        (1, 2, 6, 5),
        (3, 7, 8, 4),
        (1, 5, 7, 3),
        (2, 4, 8, 6),
    ]
    model = Path("/config/cube.obj")
    model.write_text(
        "".join("v {} {} {}\n".format(*v) for v in vertices)
        + "".join("f {} {} {} {}\n".format(*f) for f in faces)
    )
    request("model", {"path": str(model)})
    request("slice", {}, (200, 202))
    wait_for(lambda: request("status")["slice_result_valid"], "slice did not finish")


def verify():
    events = Path("/tmp/printer-events.jsonl")

    def records():
        rows = [
            json.loads(line)
            for line in events.read_text().splitlines(keepends=True)
            if line.endswith("\n")
        ]
        assert not any(row["event"] == "error" for row in rows), rows
        return rows

    def count(name):
        return sum(row["event"] == name for row in records())

    with events.open("w") as log:
        mock = subprocess.Popen([sys.executable, "/tmp/mock_printer.py"], stdout=log)
    try:
        wait_for(lambda: count("ready"), "mock startup")
        wait_for(ready, "desktop startup", timeout=120)
        route = "printer/send"
        upload = {
            "filename": "part.gcode",
            "start_print": False,
            "confirm_start": False,
        }
        request(route, upload, (409, 422))
        slice_cube()
        request(route, {**upload, "start_print": True}, (400, 403, 422))
        assert count("chunk") == 0
        request(route, upload, (200, 202))
        wait_for(lambda: count("upload_complete") == 1, "upload only")
        assert count("websocket_open") == 0
        start = {
            "filename": "confirmed.gcode",
            "start_print": True,
            "confirm_start": True,
        }
        token = request("status")["printer_send_token"]
        assert token and request("status")["printer_send_token"] == token
        for invalid in (
            start,
            {
                **start,
                "submission_token": ("a" if token[0] != "a" else "b") + token[1:],
            },
        ):
            assert request(route, invalid, (409,))["error"] == "submission_token_stale"
        start["submission_token"] = token
        request(route, start, (202,))
        wait_for(lambda: count("start") == 1, "confirmed start")
        wait_for(
            lambda: request("status").get("printer_send_token") != token,
            "consumed confirmation remained valid",
        )
        replay = request(route, start, (409,))
        assert replay["error"] in {"busy", "submission_token_stale"}, replay
        rows = records()
        uploads = [row for row in rows if row["event"] == "upload_complete"]
        assert [row["filename"] for row in uploads] == [
            "part.gcode",
            "confirmed.gcode",
        ], rows
        assert uploads[0]["sha256"] == uploads[1]["sha256"], uploads
        starts = [row for row in rows if row["event"] == "start"]
        assert len(starts) == 1 and starts[0]["ack"] == 0, rows
        assert starts[0]["options"]["Filename"] == "/local/confirmed.gcode", starts
        print(
            "PASS: invalid slice and unconfirmed start rejected; two uploads, one mock start"
        )
    finally:
        mock.terminate()
        mock.wait()


verify()
