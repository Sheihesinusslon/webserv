#!/usr/bin/env python3
# Answers with the request body, byte for byte.
import sys

sys.stdout.buffer.write(b"Content-Type: application/octet-stream\r\n\r\n")
sys.stdout.buffer.write(sys.stdin.buffer.read())
