#!/usr/bin/env python3
"""Loopback-only SDCP mock for OrcaSlicer's original Centauri Carbon path."""

import base64
import hashlib
import json
import struct
import threading
from dataclasses import dataclass, field
from email import policy
from email.parser import BytesParser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from uuid import UUID

BIND = ("127.0.0.1", 3030)
CHUNK_SIZE = 1024 * 1024
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def event(name, **details):
    print(json.dumps({"event": name, **details}), flush=True)


def require(condition, message):
    if not condition:
        raise ValueError(message)


@dataclass
class Upload:
    filename: str
    total: int
    checksum: str
    offset: int = 0
    md5: object = field(default_factory=lambda: hashlib.md5(usedforsecurity=False))
    sha256: object = field(default_factory=hashlib.sha256)


class MockPrinter(ThreadingHTTPServer):
    def __init__(self):
        super().__init__(BIND, Handler)
        self.lock = threading.Lock()
        self.uploads = {}
        self.files = set()

    def receive_chunk(self, upload_id, filename, total, checksum, offset, chunk):
        with self.lock:
            if offset == 0:
                require(upload_id not in self.uploads, "reused upload UUID")
                self.uploads[upload_id] = Upload(filename, total, checksum)
            upload = self.uploads[upload_id]
            require(
                (filename, total, checksum)
                == (upload.filename, upload.total, upload.checksum),
                "chunk metadata changed within upload",
            )
            require(offset == upload.offset, "chunk offset is not contiguous")
            require(
                0 < len(chunk) == min(CHUNK_SIZE, total - offset), "wrong chunk size"
            )
            upload.md5.update(chunk)
            upload.sha256.update(chunk)
            upload.offset += len(chunk)
            event(
                "chunk",
                filename=filename,
                uuid=upload_id,
                offset=offset,
                size=len(chunk),
                total_size=total,
            )
            if upload.offset == total:
                require(
                    upload.md5.hexdigest().upper() == checksum, "file checksum mismatch"
                )
                self.files.add("/local/" + filename)
                event(
                    "upload_complete",
                    filename=filename,
                    uuid=upload_id,
                    size=total,
                    md5=checksum,
                    sha256=upload.sha256.hexdigest(),
                )


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    timeout = 15

    def log_message(self, *_args):
        pass  # stdout contains structured test evidence only.

    def reply(self, status, body, content_type):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)
        self.close_connection = True

    def do_GET(self):
        if self.path == "/":
            event("probe")
            self.reply(200, b"ELEGOO Centauri Carbon mock", "text/plain")
        elif self.path == "/websocket":
            self.serve_websocket()
        else:
            self.reject_unknown_path()

    def do_POST(self):
        if self.path != "/uploadFile/upload":
            self.reject_unknown_path()
            return
        try:
            fields, filename, chunk = self.read_multipart()
            require(fields["Check"] == "1", "expected Check=1")
            upload_id = str(UUID(fields["Uuid"]))
            self.server.receive_chunk(
                upload_id,
                filename,
                int(fields["TotalSize"]),
                fields["S-File-MD5"].upper(),
                int(fields["Offset"]),
                chunk,
            )
        except (KeyError, ValueError, OSError) as exc:
            event("error", where="upload", detail=str(exc))
            self.reply(
                400, b'{"error":"invalid upload; see mock events"}', "application/json"
            )
            return
        self.reply(200, b'{"code":"000000"}', "application/json")

    def reject_unknown_path(self):
        event("error", where="http", method=self.command, path=self.path)
        self.reply(404, b"Unsupported mock route", "text/plain")

    def read_multipart(self):
        length = int(self.headers["Content-Length"])
        require(0 < length <= CHUNK_SIZE + 65536, "invalid multipart body length")
        require(
            self.headers.get_content_type() == "multipart/form-data",
            "expected multipart/form-data",
        )
        header = f"Content-Type: {self.headers['Content-Type']}\r\n\r\n".encode("ascii")
        message = BytesParser(policy=policy.default).parsebytes(
            header + self.read_exact(length)
        )
        require(
            message.is_multipart() and not message.defects, "invalid multipart body"
        )
        fields = {}
        filename = None
        chunk = b""
        for part in message.iter_parts():
            name = part.get_param("name", header="Content-Disposition")
            payload = part.get_payload(decode=True)
            if name == "File":
                require(filename is None, "multiple File parts")
                filename = part.get_filename()
                chunk = payload
            else:
                require(name not in fields, "duplicate form field")
                fields[name] = payload.decode("ascii")
        require(
            filename and "/" not in filename and "\\" not in filename,
            "expected a bare file name",
        )
        return fields, filename, chunk

    def serve_websocket(self):
        key = self.headers.get("Sec-WebSocket-Key", "")
        if self.headers.get("Upgrade", "").lower() != "websocket" or not key:
            event("error", where="websocket", detail="expected a WebSocket upgrade")
            self.reply(400, b"Expected a WebSocket upgrade", "text/plain")
            return
        accept = hashlib.sha1(
            (key + WS_GUID).encode("ascii"), usedforsecurity=False
        ).digest()
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header(
            "Sec-WebSocket-Accept", base64.b64encode(accept).decode("ascii")
        )
        self.end_headers()
        self.close_connection = True
        event("websocket_open")
        try:
            status_seen = False
            start_seen = False
            while True:
                opcode, payload = self.read_frame()
                if opcode == 8:
                    self.write_frame(8, payload)
                    return
                if opcode == 9:
                    self.write_frame(10, payload)
                    continue
                require(opcode == 1, "expected an SDCP text frame")
                request = json.loads(payload)["Data"]
                if request["Cmd"] == 0:
                    event("status", cmd=0, current_status=[0])
                    self.write_json({"Status": {"CurrentStatus": [0]}})
                    status_seen = True
                elif request["Cmd"] == 128:
                    require(
                        status_seen and not start_seen,
                        "expected one start after status",
                    )
                    options = request["Data"]
                    filename = options["Filename"]
                    require(options["StartLayer"] == 0, "expected StartLayer=0")
                    for option in (
                        "Calibration_switch",
                        "PrintPlatformType",
                        "Tlp_Switch",
                    ):
                        require(
                            type(options[option]) is int and options[option] in (0, 1),
                            f"expected {option} to be 0 or 1",
                        )
                    with self.server.lock:
                        ack = 0 if filename in self.server.files else 2
                    self.write_json(
                        {
                            "Data": {
                                "Cmd": 128,
                                "Data": {"Ack": ack},
                                "RequestID": request["RequestID"],
                            }
                        }
                    )
                    event("start", cmd=128, options=options, ack=ack)
                    start_seen = True
                else:
                    raise ValueError(f"unsupported SDCP command: {request['Cmd']}")
        except (KeyError, ValueError, TypeError, OSError) as exc:
            event("error", where="websocket", detail=str(exc))

    def read_exact(self, size):
        data = self.rfile.read(size)
        require(len(data) == size, "unexpected end of stream")
        return data

    def read_frame(self):
        first, second = self.read_exact(2)
        require(
            (first & 0xF0) == 0x80 and (second & 0x80), "expected a final, masked frame"
        )
        length = second & 0x7F
        require(length != 127, "WebSocket frame too large")
        if length == 126:
            (length,) = struct.unpack("!H", self.read_exact(2))
        mask = self.read_exact(4)
        payload = self.read_exact(length)
        return first & 0x0F, bytes(byte ^ mask[i % 4] for i, byte in enumerate(payload))

    def write_frame(self, opcode, payload):
        length = len(payload)
        if length < 126:
            header = bytes((0x80 | opcode, length))
        else:
            header = struct.pack("!BBH", 0x80 | opcode, 126, length)
        self.wfile.write(header + payload)

    def write_json(self, body):
        self.write_frame(1, json.dumps(body).encode("utf-8"))


if __name__ == "__main__":
    with MockPrinter() as printer:
        event("ready", host=BIND[0], port=BIND[1])
        try:
            printer.serve_forever()
        except KeyboardInterrupt:
            pass
