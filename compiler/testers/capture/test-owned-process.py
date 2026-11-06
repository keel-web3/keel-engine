#!/usr/bin/env python3
"""Exercise owned process cleanup, bounded output and interruption."""
import importlib.util
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

spec = importlib.util.spec_from_file_location('owned_process', Path(__file__).with_name('owned-process.py'))
owned = importlib.util.module_from_spec(spec); spec.loader.exec_module(owned)

CHILD = '''import os,signal,sys,time
signal.signal(signal.SIGTERM, signal.SIG_IGN)
open(sys.argv[1], 'w').write(str(os.getpid()))
while True: time.sleep(1)
'''
LEADER = '''import os,signal,subprocess,sys,time
signal.signal(signal.SIGTERM, signal.SIG_IGN)
subprocess.Popen([sys.executable, '-c', %r, sys.argv[1]])
while not os.path.exists(sys.argv[1]): time.sleep(.01)
if sys.argv[2] == 'exit': sys.exit(0)
while True: time.sleep(1)
''' % CHILD

def live(pid):
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        k=ctypes.WinDLL('kernel32',use_last_error=True); k.OpenProcess.argtypes=(wintypes.DWORD,wintypes.BOOL,wintypes.DWORD); k.OpenProcess.restype=wintypes.HANDLE
        h=k.OpenProcess(0x1000,False,pid)
        if not h: return False
        code=wintypes.DWORD(); k.GetExitCodeProcess.argtypes=(wintypes.HANDLE,ctypes.POINTER(wintypes.DWORD));k.GetExitCodeProcess(h,ctypes.byref(code));k.CloseHandle.argtypes=(wintypes.HANDLE,);k.CloseHandle(h)
        return code.value == 259
    try:
        stat=Path(f'/proc/{pid}/stat')
        if stat.exists() and stat.read_text().split()[2] == 'Z': return False
        os.kill(pid,0); return True
    except ProcessLookupError: return False

def wait_dead(pid):
    until=time.monotonic()+3
    while live(pid) and time.monotonic()<until: time.sleep(.02)
    return not live(pid)

class TestOwned(unittest.TestCase):
    def test_output_tail(self):
        p=owned.run([sys.executable,'-c',"import sys; sys.stdout.write('a'*100000+'END')"],timeout=10,grace=.1)
        self.assertEqual(p.returncode,0); self.assertEqual(len(p.stdout),owned.TAIL); self.assertTrue(p.stdout.endswith(b'END'))
    def test_collision_rolls_back_without_overwrite(self):
        with tempfile.TemporaryDirectory() as d:
            first=Path(d)/'first'; existing=Path(d)/'existing'; existing.write_bytes(b'owner')
            with self.assertRaises(FileExistsError): owned.publish([(first,b'new'),(existing,b'bad')])
            self.assertFalse(first.exists()); self.assertEqual(existing.read_bytes(),b'owner')
            self.assertEqual(sorted(p.name for p in Path(d).iterdir()), ['existing'])
    @unittest.skipIf(os.name == 'nt','POSIX signal delivery')
    def test_interrupt_during_publication_rolls_back(self):
        with tempfile.TemporaryDirectory() as d:
            destination=Path(d)/'frame'; real_link=os.link
            def interrupted_link(src, dst):
                real_link(src, dst); os.kill(os.getpid(), signal.SIGTERM)
            try:
                os.link=interrupted_link
                with owned.interruptible():
                    with self.assertRaises(InterruptedError): owned.publish([(destination,b'complete')])
            finally:
                os.link=real_link
            self.assertEqual(list(Path(d).iterdir()),[])
    def test_timeout_kills_group(self):
        with tempfile.TemporaryDirectory() as d:
            marker=Path(d)/'pid'
            with self.assertRaises(subprocess.TimeoutExpired): owned.run([sys.executable,'-c',LEADER,str(marker),'wait'],timeout=1,grace=.2)
            self.assertTrue(wait_dead(int(marker.read_text())))
    def test_leader_exit_kills_descendant(self):
        with tempfile.TemporaryDirectory() as d:
            marker=Path(d)/'pid'; p=owned.run([sys.executable,'-c',LEADER,str(marker),'exit'],timeout=10,grace=.2)
            self.assertEqual(p.returncode,0); self.assertTrue(wait_dead(int(marker.read_text())))
    @unittest.skipUnless(os.name == 'nt','Windows Job Object behavior')
    def test_wrapper_termination_closes_job(self):
        with tempfile.TemporaryDirectory() as d:
            marker=Path(d)/'pid'
            code="""import importlib.util,sys
s=importlib.util.spec_from_file_location('owned',sys.argv[1]); m=importlib.util.module_from_spec(s); s.loader.exec_module(m)
m.run([sys.executable,'-c',sys.argv[3],sys.argv[2],'wait'],timeout=60)
"""
            p=subprocess.Popen([sys.executable,'-c',code,str(Path(__file__).with_name('owned-process.py')),str(marker),LEADER])
            try:
                deadline=time.monotonic()+10
                while not marker.exists() and time.monotonic()<deadline: time.sleep(.02)
                self.assertTrue(marker.exists()); pid=int(marker.read_text()); p.kill(); p.wait(timeout=8)
                self.assertTrue(wait_dead(pid))
            finally:
                if p.poll() is None: p.kill(); p.wait()
    @unittest.skipIf(os.name == 'nt','Windows termination closes the kill-on-close Job; POSIX signal behavior is tested on Linux')
    def test_interrupt_cleans_scratch_and_group(self):
        self.check_interrupt(signal.SIGTERM)
        self.check_interrupt(signal.SIGINT)
    def check_interrupt(self, sig):
        with tempfile.TemporaryDirectory() as d:
            marker=Path(d)/'pid'; scratch=Path(d)/'scratch'; ready=Path(d)/'ready'
            code='''import importlib.util,pathlib,sys,tempfile
s=importlib.util.spec_from_file_location('owned',sys.argv[1]); m=importlib.util.module_from_spec(s); s.loader.exec_module(m)
try:
 with m.interruptible():
  with tempfile.TemporaryDirectory(dir=sys.argv[2]) as d:
   pathlib.Path(sys.argv[4]).write_text(d)
   m.run([sys.executable,'-c',sys.argv[5],sys.argv[3],'wait'],timeout=60,grace=.2)
except InterruptedError: sys.exit(17)
'''
            scratch.mkdir(); p=subprocess.Popen([sys.executable,'-c',code,str(Path(__file__).with_name('owned-process.py')),str(scratch),str(marker),str(ready),LEADER])
            try:
                deadline=time.monotonic()+10
                while not marker.exists() and time.monotonic()<deadline: time.sleep(.02)
                self.assertTrue(marker.exists()); pid=int(marker.read_text()); os.kill(p.pid,sig)
                self.assertEqual(p.wait(timeout=8),17); self.assertTrue(wait_dead(pid)); self.assertEqual(list(scratch.iterdir()),[])
            finally:
                if p.poll() is None: p.kill(); p.wait()

if __name__ == '__main__': unittest.main(verbosity=2)
