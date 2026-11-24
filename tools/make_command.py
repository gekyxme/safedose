#!/usr/bin/env python3
"""Make a signed command for the box. Pipe it into mosquitto_pub:

  SAFEDOSE_KEY=<64 hex> python3 tools/make_command.py unlock 2 | mosquitto_pub -h <broker> -u ingest -P <MQTT_INGEST_PASSWORD> -t safedose/sd01/cmd -s
  SAFEDOSE_KEY=<64 hex> python3 tools/make_command.py ping    | mosquitto_pub -h <broker> -u ingest -P <MQTT_INGEST_PASSWORD> -t safedose/sd01/cmd -s

The nonce is the current Unix time, so every command is newer than the last and replays are rejected.
"""
import hashlib
import hmac
import json
import os
import sys
import time

key = bytes.fromhex(os.environ.get("SAFEDOSE_KEY", ""))
if len(key) != 32:
    sys.exit("Set SAFEDOSE_KEY to the device key (64 hex characters)")
cmd = sys.argv[1] if len(sys.argv) > 1 else "ping"
body = {"cmd": cmd, "nonce": int(time.time())}
if cmd == "unlock":
    body["min"] = int(sys.argv[2]) if len(sys.argv) > 2 else 2
signed = json.dumps(body, separators=(",", ":"))
sig = hmac.new(key, signed.encode(), hashlib.sha256).hexdigest()
print(signed[:-1] + f',"sig":"{sig}"}}', end="")
