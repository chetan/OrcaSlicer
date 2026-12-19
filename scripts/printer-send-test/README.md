# Test a print on a simulated Elegoo Centauri Carbon

From the repository root:

```sh
scripts/printer-send-test/run.sh orcaslicer:printer-send
```

The test starts a disposable Selkies container with only a loopback interface.
It creates a synthetic printer preset and a 20 mm cube, slices it with the
running OrcaSlicer application, and sends it to a mock on port 3030. Docker
removes the test container and volume on exit. No host profile or printer
credentials are used. Python 3.9+ must be available in the desktop image.

The test rejects submission before slicing and rejects an unconfirmed start.
It verifies that upload-only transfers the G-code without starting a print,
then checks a confirmed upload and the native SDCP start command. The mock
validates chunk offsets, checksums, filenames and the start acknowledgement.
It discards uploaded data. It simulates the original Centauri Carbon protocol,
not CC2 or physical printer behavior.

For troubleshooting, run `python3 mock_printer.py` in a separate disposable
container with OrcaSlicer and only loopback networking. Configure the active
ElegooLink printer there with `http://127.0.0.1:3030`. The mock writes one
JSON event per line to stdout. A successful start includes `upload_complete`,
`websocket_open`, `status` and `start` with command 128 and acknowledgement 0.
An API queue response alone only means the slicer accepted the job.
