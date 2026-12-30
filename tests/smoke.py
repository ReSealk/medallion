#!/usr/bin/env python3
"""Offline integration test. Uses a private runtime directory and synthetic video only."""
import json
import os
from pathlib import Path
import subprocess
import tempfile


root = Path(__file__).resolve().parents[1]
exe = root / 'target/release/medallion'
with tempfile.TemporaryDirectory(prefix='medallion-') as directory:
    tmp = Path(directory)
    fixture = tmp / 'тест видео.mp4'
    out = tmp / 'short.mp4'
    subprocess.run([
        'ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=s=640x360:r=30:d=6',
        '-f', 'lavfi', '-i', 'anullsrc=r=48000:cl=stereo:d=6',
        '-c:v', 'libx264', '-threads', '2', '-preset', 'ultrafast', '-c:a', 'aac', fixture,
    ], check=True)

    def inspect(path):
        return json.loads(subprocess.check_output([exe, '--inspect', path]))

    original = inspect(fixture)
    assert original['audio'] == 'aac'
    job = dict(input=str(fixture), output=str(out), start=0.5, end=5.5, speed=1.25,
               volume=0, limit=1_000_000, cpu=True)
    subprocess.run([exe, '--render', json.dumps(job)], check=True, stdout=subprocess.DEVNULL)
    clip = inspect(out)
    assert clip['bytes'] <= job['limit'] and abs(clip['duration'] - 4) < 0.06
    assert clip['audio'] is None and clip['codec'] == 'h264'
    assert subprocess.run([exe, '--discord', fixture, out], capture_output=True).returncode != 0
    assert inspect(out) == clip and inspect(fixture) == original
    shared = tmp / 'discord.mp4'
    subprocess.run([exe, '--discord', fixture, shared], check=True, stdout=subprocess.DEVNULL)
    assert inspect(shared)['bytes'] <= 19_000_000
    assert inspect(shared)['audio'] == 'aac'

    (tmp / 'gpu-screen-recorder').symlink_to(root / 'tests/fake_gsr.py')
    config = dict(folder=str(tmp), runtime=str(tmp), monitor='virtual-output', fps=30,
                  mbps=8, seconds=30, desktop=True, mic=False, cursor=True, size='1920x1080')
    env = dict(os.environ, PATH=f'{tmp}:{os.environ["PATH"]}', MEDALLION_TEST_VIDEO=str(fixture))
    capture = subprocess.run([exe, '--capture', json.dumps(config)], env=env,
                             input='record\nsave\nstop\n', text=True, capture_output=True,
                             timeout=12, check=True)
    events = [json.loads(line)['event'] for line in capture.stdout.splitlines()]
    assert events == ['ready', 'recording', 'saved', 'ended'], events
    assert inspect(tmp / 'save-replay.mp4') == original
    assert inspect(tmp / 'stop-replay-recording.mp4') == original
    assert not list(tmp.glob('*.part')) and not list(tmp.glob('*.sock'))
    print('OK: inspect, trim, tempo, mute, file limit, original protection, MP4, replay, recording')
