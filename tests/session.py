#!/usr/bin/env python3
"""Exercise autostart, lock/unlock and commands in a private D-Bus session."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

import dbus
import dbus.service
from dbus.mainloop.glib import DBusGMainLoop
from gi.repository import GLib


NAME = 'org.freedesktop.ScreenSaver'
EXE = Path(__file__).resolve().parents[1] / 'target/release/medallion'


class Saver(dbus.service.Object):
    active = True

    @dbus.service.method(NAME, in_signature='', out_signature='b')
    def GetActive(self):
        return self.active

    @dbus.service.signal(NAME, signature='b')
    def ActiveChanged(self, value):
        self.active = value


def until(condition, seconds=6):
    context = GLib.MainContext.default()
    cutoff = time.monotonic() + seconds
    while time.monotonic() < cutoff:
        while context.pending():
            context.iteration(False)
        if condition():
            return
        time.sleep(.08)
    raise RuntimeError('Condition failed: ' + str(condition))


def test():
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    name = dbus.service.BusName(NAME, bus=bus, do_not_queue=True)
    saver = Saver(name, '/ScreenSaver')
    with tempfile.TemporaryDirectory(prefix='m-session-') as d:
        tmp = Path(d)
        env = dict(os.environ, HOME=d, XDG_CONFIG_HOME=d, XDG_CACHE_HOME=d, XDG_RUNTIME_DIR=d,
                   QT_QPA_PLATFORM='offscreen', XDG_CURRENT_DESKTOP='Test', PATH=d+':'+os.environ['PATH'],
                   MEDALLION_TEST_VIDEO=d+'/video.mp4')
        for key in ('DISPLAY', 'WAYLAND_DISPLAY', 'QT_QPA_PLATFORMTHEME'):
            env.pop(key, None)
        (tmp / 'Medallion').mkdir()
        (tmp / 'Medallion/medallion.conf').write_text(
            f'[General]\nautomatic=true\nmonitor=portal\nfolder={d}/out\nnotify=false\n')
        (tmp / 'gpu-screen-recorder').symlink_to(Path(__file__).resolve().with_name('fake_gsr.py'))
        subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=d=1:s=320x180',
                        '-threads', '1', tmp / 'video.mp4'], check=True)

        def run(cmd):
            return subprocess.check_output([EXE, cmd], env=env, timeout=3, text=True)

        def state():
            return json.loads(run('--status'))['state']

        app = subprocess.Popen([EXE, '--background'], env=env)
        try:
            until(lambda: (tmp / 'medallion-control').exists() and state() == 'Ждём монитор')
            assert not list(tmp.glob('*.sock'))
            saver.ActiveChanged(False)
            until(lambda: state() == 'Буфер активен')
            assert json.loads(run('--status'))['shortcuts'] == 3
            run('--screenshot')
            run('--save')
            until(lambda: (tmp / 'out/save-replay.mp4').exists() and any((tmp / 'out/Screenshots').glob('*.png')))
            run('--record')
            until(lambda: state().startswith('Запись'))
            saver.ActiveChanged(True)
            until(lambda: state() == 'Ждём монитор')
            assert (tmp / 'out/stop-replay-recording.mp4').is_file()
            assert not list(tmp.glob('*.sock'))
            saver.ActiveChanged(False)
            until(lambda: state() == 'Буфер активен')
            run('--quit')
            assert app.wait(timeout=4) == 0
            print('OK: locked launch, resume, screenshot, replay, recording, lock, resume, exit')
        finally:
            if app.poll() is None:
                app.kill()
                app.wait()


if __name__ == '__main__':
    if sys.argv[1:] == ['--isolated']:
        test()
    else:
        subprocess.run(['dbus-run-session', '--', sys.executable, __file__, '--isolated'],
                       timeout=25, check=True)
