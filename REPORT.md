## Failure Reproduction

Running the following command reproduces the failure, where the upstream server never finishes receiving the message and the client times out after 30 seconds:

```bash
python simulator/client.py --host 127.0.0.1 --port 8584 --spec simulator/specs/nibss-v1.16.json --rules simulator/client-rules/network-sign-on.json --framing binary-2 --timeout 40
```

### Client Output
```text
[2026-12-08T19:16:38.116] CLIENT SENT LEG 1
spec        : simulator/specs/nibss-v1.16.json
wire length : 60 bytes
raw         : 080022380000008000009D000012081916388000011916381208TERM0001
parsed      :
{
  "3": "9D0000",
  "7": "1208191638",
  "11": "800001",
  "12": "191638",
  "13": "1208",
  "41": "TERM0001",
  "t": "0800",
  "p": "2238000000800000"
}
[2026-12-08T19:17:08.207] CLIENT CONNECTION ERROR: connection closed before the complete frame arrived
```

### Server Output
```text
[2026-12-08T19:15:27.566] SERVER: client closed the connection
[2026-12-08T19:17:08.203] SERVER: client closed the connection
```

---

## Diagnosis Evidence

### 1. Socket State Inspection (`ss`)
```text
State     Recv-Q Send-Q Local Address:Port   Peer Address:Port
LISTEN    0      4096   127.0.0.1:8584       0.0.0.0:*
LISTEN    0      5      127.0.0.1:8583       0.0.0.0:*
TIME-WAIT 0      0      127.0.0.1:42826      127.0.0.1:8583
TIME-WAIT 0      0      127.0.0.1:8584       127.0.0.1:47968
```
* **What this shows:** Both the gateway (`8584`) and the upstream simulator (`8583`) are up and listening normally. Because TCP `TIME-WAIT` appears on the side that initiates closing a connection, seeing `TIME-WAIT` on both the gateway's listening port (`8584 -> 47968`) and its ephemeral upstream port (`42826 -> 8583`) proves that **the gateway itself closed both connections** when its upstream timeout expired, ruling out a crash or premature disconnect from the client or server.

### 2. System Call Trace (`strace`)
The gateway was executed under `strace` to inspect the exact bytes read from the client and sent to the upstream server:

```bash
ISO8583_DB_PATH="$PWD/gateway/lab.sqlite" ISO8583_UPSTREAM_TIMEOUT_MS=30000 \
strace -f -tt -T -s 128 -o trace.log \
gateway/build/gateway 127.0.0.1:8584 127.0.0.1:8583
```

**Relevant `trace.log` excerpt:**
```text
# 1. Gateway receives from client (fd=7): header "\0<" (0x003C = 60 bytes) + 60-byte payload
905 20:09:37.833947 recvfrom(7, "\0<", 2, 0, NULL, NULL) = 2
905 20:09:37.835967 recvfrom(7, "080022380000008000009D000012082009378000012009371208TERM0001", 60, 0, NULL, NULL) = 60

# 2. Gateway sends to upstream (fd=13): header "\0>" (0x003E = 62 bytes) + 60-byte payload
905 20:09:37.858452 sendto(13, "\0>080022380000008000009D000012082009378000012009371208TERM0001", 62, MSG_NOSIGNAL, NULL, 0) = 62

# 3. Gateway waits 30s for a response, times out, and closes both sockets
905 20:09:37.860782 poll([{fd=13, events=POLLIN}], 1, 29999) = 0 (Timeout) <30.044508>
905 20:10:07.947267 close(7)  = 0
905 20:10:07.954632 close(13) = 0
```
* **What this shows:** The gateway correctly received a 2-byte length header `\0<` (`0x003C` = **60 bytes**) followed by the 60-byte payload from the client (`fd=7`). However, when forwarding to the upstream server (`fd=13`), it sent `\0>` (`0x003E` = **62 bytes**) as the length header while still only sending 60 bytes of payload. This caused the upstream server to block waiting for 2 additional bytes that never arrived, leading `poll()` on `fd=13` to time out after 30 seconds and close both sockets.

### 3. Debugger Inspection (`gdb`)
The gateway was run in GDB with a breakpoint at `session.cpp:236` to inspect variables and trace how the upstream frame length was being constructed.
* **What this shows:** Stepping into `prepare_upstream_frame` and inspecting the buffer sizes confirmed that `message.size()` (62 bytes, including the 2-byte header) was being passed as the frame length instead of `body.size()` (60 bytes, payload only).

---

## Root Cause

In `std::string prepare_upstream_frame` (line 39), the return statement called `encode_frame(body, message.size())`. Passing `message.size()` instead of `body.size()` set the 2-byte length header to **62 bytes** (2 bytes higher than the actual 60-byte payload). As a result, the upstream server blocked waiting for 2 additional bytes until the gateway timed out after 30 seconds.

---

## Solution

Updated the call in `prepare_upstream_frame` from:

```cpp
encode_frame(body, message.size())
```

to:

```cpp
encode_frame(body, body.size())
```

so the `binary-2` header accurately reflects the payload length.

---

## Verification / Proof of Fix

### Client Output
```text
[2026-12-08T20:45:44.638] CLIENT SENT LEG 1
spec        : simulator/specs/nibss-v1.16.json
wire length : 60 bytes
raw         : 080022380000008000009D000012082045448000012045441208TERM0001
parsed      :
{
  "3": "9D0000",
  "7": "1208204544",
  "11": "800001",
  "12": "204544",
  "13": "1208",
  "41": "TERM0001",
  "t": "0800",
  "p": "2238000000800000"
}

[2026-12-08T20:45:44.775] CLIENT RECEIVED LEG 2
spec        : simulator/specs/nibss-v1.16.json
wire length : 56 bytes
raw         : 081002380000028000001208204544800001204544120800TERM0001
parsed      :
{
  "t": "0810",
  "p": "0238000002800000",
  "7": "1208204544",
  "11": "800001",
  "12": "204544",
  "13": "1208",
  "39": "00",
  "41": "TERM0001"
}
[2026-12-08T20:45:44.779] CLIENT RULE: default
[2026-12-08T20:45:44.779] FLOW COMPLETE after leg 2
```

### Server Output
```text
wire length : 60 bytes
raw         : 080022380000008000009D000012082045448000012045441208TERM0001
parsed      :
{
  "t": "0800",
  "p": "2238000000800000",
  "3": "9D0000",
  "7": "1208204544",
  "11": "800001",
  "12": "204544",
  "13": "1208",
  "41": "TERM0001"
}
[2026-12-08T20:45:44.774] RULE: acknowledge network sign-on; template=/workspace/simulator/rules/responses/network-sign-on-approved.json

[2026-12-08T20:45:44.775] SERVER SENT LEG 2
spec        : simulator/specs/nibss-v1.16.json
wire length : 56 bytes
raw         : 081002380000028000001208204544800001204544120800TERM0001
parsed      :
{
  "7": "1208204544",
  "11": "800001",
  "12": "204544",
  "13": "1208",
  "39": "00",
  "41": "TERM0001",
  "t": "0810",
  "p": "0238000002800000"
}
[2026-12-08T20:45:44.781] SERVER: client closed the connection
```