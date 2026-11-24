#!/usr/bin/env python3
"""Check SafeDose message signatures as they arrive.

  mosquitto_sub -h <broker> -u ingest -P <MQTT_INGEST_PASSWORD> -v -t 'safedose/#' | SAFEDOSE_KEY=<64 hex> python3 tools/verify.py [--ack <broker>]

Debugging aid: the server's ingest service does this job for real.
--ack (with MQTT_INGEST_PASSWORD set) publishes each verified event's seq on safedose/<dev>/ack (needed when MQTT_REQUIRE_ACK is 1).
"""
import hashlib
import hmac
import json
import os
import subprocess
import sys

KEY = bytes.fromhex(os.environ.get("SAFEDOSE_KEY", ""))
ACK_HOST = sys.argv[sys.argv.index("--ack") + 1] if "--ack" in sys.argv else None
MARK = ',"sig":"'


def check(message: str):
    """Return (ok, parsed_json). The signed text is the message without its sig field."""
    cut = message.rfind(MARK)
    if cut < 0:
        return False, None
    signed = message[:cut] + "}"
    given = message[cut + len(MARK):].rstrip('"} \n')
    expected = hmac.new(KEY, signed.encode(), hashlib.sha256).hexdigest()
    return hmac.compare_digest(given, expected), json.loads(message)


def main():
    if len(KEY) != 32:
        sys.exit("Set SAFEDOSE_KEY to the same 64-hex-character key as DEVICE_HMAC_KEY_HEX in secrets.h")
    for line in sys.stdin:
        topic, _, payload = line.strip().partition(" ")
        if not payload.startswith("{"):
            print(f"{topic:28} {payload}")
            continue
        ok, data = check(payload)
        kind = data.get("type") if data else "?"
        seq = data.get("seq", data.get("hb")) if data else "?"
        print(f"{'OK ' if ok else 'BAD'} {topic:28} #{seq} {kind}  {payload}")
        if ok and ACK_HOST and topic.endswith("/event"):
            ack_topic = topic.rsplit("/", 1)[0] + "/ack"
            subprocess.run(["mosquitto_pub", "-h", ACK_HOST, "-u", "ingest", "-P", os.environ.get("MQTT_INGEST_PASSWORD", ""),
                            "-t", ack_topic, "-m", str(data["seq"])], check=False)
        sys.stdout.flush()


if __name__ == "__main__":
    main()
