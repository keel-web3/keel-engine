"""Bounded output and lifetime for an owned emulator process tree."""
import contextlib
import os
import signal
import subprocess
import threading
import time

TAIL = 16384

@contextlib.contextmanager
def interruptible():
    """Turn wrapper interrupts into exceptions so scratch and outputs are removed."""
    previous = {}
    def interrupted(signum, _frame):
        # A second signal must not interrupt scratch/output cleanup.
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        raise InterruptedError(f'interrupted by signal {signum}')
    try:
        for signum in (signal.SIGINT, signal.SIGTERM):
            previous[signum] = signal.signal(signum, interrupted)
        yield
    finally:
        for signum, handler in previous.items():
            signal.signal(signum, handler)

class WindowsJob:
    def __init__(self):
        import ctypes
        from ctypes import wintypes
        self.ctypes = ctypes
        k = ctypes.WinDLL('kernel32', use_last_error=True)
        self.k = k
        k.CreateJobObjectW.argtypes = (wintypes.LPVOID, wintypes.LPCWSTR)
        k.CreateJobObjectW.restype = wintypes.HANDLE
        k.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD)
        k.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)
        k.TerminateJobObject.argtypes = (wintypes.HANDLE, wintypes.UINT)
        k.CloseHandle.argtypes = (wintypes.HANDLE,)
        class BasicLimit(ctypes.Structure):
            _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64), ('LimitFlags', wintypes.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t), ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wintypes.DWORD), ('Affinity', ctypes.c_size_t), ('PriorityClass', wintypes.DWORD), ('SchedulingClass', wintypes.DWORD)]
        class IoCounters(ctypes.Structure):
            _fields_ = [(n, ctypes.c_uint64) for n in ('ReadOperationCount', 'WriteOperationCount', 'OtherOperationCount', 'ReadTransferCount', 'WriteTransferCount', 'OtherTransferCount')]
        class ExtendedLimit(ctypes.Structure):
            _fields_ = [('BasicLimitInformation', BasicLimit), ('IoInfo', IoCounters), ('ProcessMemoryLimit', ctypes.c_size_t), ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]
        self.handle = k.CreateJobObjectW(None, None)
        if not self.handle:
            raise ctypes.WinError(ctypes.get_last_error())
        limits = ExtendedLimit(); limits.BasicLimitInformation.LimitFlags = 0x2000
        if not k.SetInformationJobObject(self.handle, 9, ctypes.byref(limits), ctypes.sizeof(limits)):
            self.close(); raise ctypes.WinError(ctypes.get_last_error())
    def attach_and_resume(self, proc):
        c = self.ctypes
        if not self.k.AssignProcessToJobObject(self.handle, int(proc._handle)):
            raise c.WinError(c.get_last_error())
        ntdll = c.WinDLL('ntdll'); ntdll.NtResumeProcess.argtypes = (c.c_void_p,); ntdll.NtResumeProcess.restype = c.c_long
        status = ntdll.NtResumeProcess(int(proc._handle))
        if status < 0:
            raise OSError(f'NtResumeProcess failed: {status}')
    def stop(self):
        self.k.TerminateJobObject(self.handle, 1)
    def close(self):
        if self.handle:
            self.k.CloseHandle(self.handle); self.handle = None

def run(args, *, timeout, env=None, cwd=None, grace=2):
    """Run a process tree; return capped combined output and reap it on all exits."""
    job = WindowsJob() if os.name == 'nt' else None
    proc = None
    tail = bytearray()
    def drain(stream):
        while True:
            chunk = stream.read(8192)
            if not chunk:
                break
            tail.extend(chunk)
            if len(tail) > TAIL:
                del tail[:-TAIL]
    try:
        opts = {'creationflags': subprocess.CREATE_NO_WINDOW | 0x4} if job else {'start_new_session': True}
        proc = subprocess.Popen(args, env=env, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, **opts)
        if job:
            job.attach_and_resume(proc)
        reader = threading.Thread(target=drain, args=(proc.stdout,), daemon=True); reader.start()
        proc.wait(timeout=timeout)
    finally:
        # Ignore further interrupts while completing owned cleanup.
        old = {}
        for sig in (signal.SIGINT, signal.SIGTERM):
            old[sig] = signal.signal(sig, signal.SIG_IGN)
        try:
            if proc:
                if job:
                    job.stop()
                    if proc.poll() is None:
                        proc.kill()
                else:
                    try:
                        os.killpg(proc.pid, signal.SIGTERM)
                    except ProcessLookupError:
                        pass
                    # A leader may exit before its descendants, including before cleanup begins.
                    deadline = time.monotonic() + grace
                    while time.monotonic() < deadline:
                        try:
                            os.killpg(proc.pid, 0)
                        except ProcessLookupError:
                            break
                        time.sleep(0.02)
                    try:
                        os.killpg(proc.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                proc.wait()
                if 'reader' in locals():
                    reader.join(timeout=2)
                proc.stdout.close()
            if job:
                job.close()
        finally:
            for sig, handler in old.items():
                signal.signal(sig, handler)
    return subprocess.CompletedProcess(args, proc.returncode, bytes(tail))

@contextlib.contextmanager
def defer_interrupts():
    """Do not interrupt between creating an owned path and recording it."""
    previous = {}; pending = []
    def defer(signum, _frame):
        pending.append(signum)
    try:
        for sig in (signal.SIGINT, signal.SIGTERM):
            previous[sig] = signal.signal(sig, defer)
        yield
    finally:
        for sig, handler in previous.items():
            signal.signal(sig, handler)
        if pending:
            handler = previous[pending[0]]
            if callable(handler):
                handler(pending[0], None)
            else:
                raise InterruptedError(f'interrupted by signal {pending[0]}')

def publish(frames, published=None):
    """Publish completed files without replacing existing names or exposing partial bytes."""
    import tempfile
    temps = []; published = [] if published is None else published
    try:
        for dest, data in frames:
            with defer_interrupts():
                fd, path = tempfile.mkstemp(prefix='.keel-frame-', dir=dest.parent)
                temps.append(path)
            with os.fdopen(fd, 'wb') as f:
                f.write(data)
            with defer_interrupts():
                os.link(path, dest)
                published.append(dest)
        for path in temps:
            os.unlink(path)
        temps.clear()
    except BaseException:
        for path in published:
            path.unlink(missing_ok=True)
        raise
    finally:
        for path in temps:
            try: os.unlink(path)
            except FileNotFoundError: pass
