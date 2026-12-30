#!/usr/bin/env python3
"""GSR stand-in for isolated desktop tests. Requires a synthetic video fixture."""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys

args = sys.argv[1:]
fixture = Path(os.environ['MEDALLION_TEST_VIDEO'])
out = Path(args[args.index('-o') + 1])
if '-ipc' not in args:
    assert out.suffix == '.png'
    subprocess.run(['ffmpeg', '-v', 'error', '-i', fixture, '-frames:v', '1', '-threads', '1', out], check=True)
    sys.exit(0)

print(args, flush=True, file=sys.stderr)
server = socket.socket(socket.AF_UNIX)
server.bind(args[args.index('-ipc') + 1])
server.listen()
active = False
while True:
    stream, _ = server.accept()
    with stream:
        line = stream.makefile().readline()
        if not line:
            continue
        request = json.loads(line)
        name = request['name']
        response = {'result': 'ok', 'id': request['id']}
        if name == 'start-replay-recording':
            assert not active
            active = True
        elif name in ('stop-replay-recording', 'save-replay'):
            if name == 'stop-replay-recording':
                assert active
                active = False
            path = out / (name + '.mp4')
            shutil.copyfile(fixture, path)
            response['data'] = str(path)
        elif name == 'stop':
            assert not active
        else:
            raise ValueError(request)
        stream.sendall((json.dumps(response) + '\n').encode())
        if name == 'stop':
            break
