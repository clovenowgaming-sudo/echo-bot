#!/usr/bin/env python3
"""Generate EchoBot premium codes.  Usage: python3 tools/gen_code.py [count]
SECRET must match kSecret in src/Echo.cpp (change both before you release!)."""
import hashlib, secrets, sys

SECRET = "echobot-change-this-secret"

def make_code():
    ident = secrets.token_hex(4).upper()                       # 8 hex chars
    tag = hashlib.sha256(f"{SECRET}:{ident}".encode()).hexdigest()[:8].upper()
    return f"ECHO-{ident[:4]}-{ident[4:]}-{tag[:4]}-{tag[4:]}"

if __name__ == "__main__":
    for _ in range(int(sys.argv[1]) if len(sys.argv) > 1 else 1):
        print(make_code())
