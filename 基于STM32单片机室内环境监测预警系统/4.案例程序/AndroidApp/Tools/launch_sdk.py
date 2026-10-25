"""Launch SDK validation without inheriting the desktop app's MSIX identity."""
import argparse
import ctypes
from ctypes import wintypes as W
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('mode', choices=['emulator', 'verify'])
parser.add_argument('--tools-root', type=Path, default=Path(r'D:\Android_APP_DevTools'))
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
work = args.tools_root / 'build-workspaces'
work.mkdir(parents=True, exist_ok=True)
script = work / ('run_environment_emulator.ps1' if args.mode == 'emulator' else 'verify_environment_android.ps1')
if args.mode == 'emulator':
    script.write_text((root / 'Tools/run_emulator.ps1').read_text(encoding='utf-8-sig'), encoding='utf-8-sig')
else:
    import sys
    text = "$env:PYTHONUTF8='1'\n[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)\n$OutputEncoding = [Console]::OutputEncoding\n"
    text += "& '" + str(args.tools_root / 'Android/Sdk/platform-tools/adb.exe') + "' start-server *> '" + str(work / 'environment-monitor-adb-start.log') + "'\n"
    text += "& '" + sys.executable + "' -X utf8 -B '" + str(root / 'Tools/verify_android.py') + "' --serial emulator-5580 --cloud --screenshots *> '" + str(work / 'environment-monitor-android-verification.log') + "'\n"
    script.write_text(text, encoding='utf-8-sig')


class StartupInfo(ctypes.Structure):
    _fields_ = [('cb', W.DWORD), ('reserved', W.LPWSTR), ('desktop', W.LPWSTR), ('title', W.LPWSTR),
                ('x', W.DWORD), ('y', W.DWORD), ('width', W.DWORD), ('height', W.DWORD),
                ('charsX', W.DWORD), ('charsY', W.DWORD), ('fill', W.DWORD), ('flags', W.DWORD),
                ('show', W.WORD), ('reservedSize', W.WORD), ('reservedBytes', ctypes.c_void_p),
                ('stdin', W.HANDLE), ('stdout', W.HANDLE), ('stderr', W.HANDLE)]


class StartupInfoEx(ctypes.Structure):
    _fields_ = [('base', StartupInfo), ('attributes', ctypes.c_void_p)]


class ProcessInfo(ctypes.Structure):
    _fields_ = [('process', W.HANDLE), ('thread', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]


kernel = ctypes.WinDLL('kernel32', use_last_error=True)
kernel.InitializeProcThreadAttributeList.argtypes = [ctypes.c_void_p, W.DWORD, W.DWORD, ctypes.POINTER(ctypes.c_size_t)]
kernel.UpdateProcThreadAttribute.argtypes = [ctypes.c_void_p, W.DWORD, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_void_p]
kernel.DeleteProcThreadAttributeList.argtypes = [ctypes.c_void_p]
kernel.CreateProcessW.argtypes = [W.LPCWSTR, W.LPWSTR, ctypes.c_void_p, ctypes.c_void_p, W.BOOL, W.DWORD, ctypes.c_void_p, W.LPCWSTR, ctypes.POINTER(StartupInfoEx), ctypes.POINTER(ProcessInfo)]
kernel.GetPackageFullName.argtypes = [W.HANDLE, ctypes.POINTER(W.DWORD), W.LPWSTR]
kernel.CloseHandle.argtypes = [W.HANDLE]
size = ctypes.c_size_t()
kernel.InitializeProcThreadAttributeList(None, 1, 0, ctypes.byref(size))
attributes = ctypes.create_string_buffer(size.value)
if not kernel.InitializeProcThreadAttributeList(attributes, 1, 0, ctypes.byref(size)):
    raise ctypes.WinError(ctypes.get_last_error())
try:
    # Documented PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY; no elevation or OS setting changes.
    policy = W.DWORD(1)
    if not kernel.UpdateProcThreadAttribute(attributes, 0, 0x20012, ctypes.byref(policy), ctypes.sizeof(policy), None, None):
        raise ctypes.WinError(ctypes.get_last_error())
    info = StartupInfoEx()
    info.base.cb = ctypes.sizeof(info)
    info.attributes = ctypes.addressof(attributes)
    process = ProcessInfo()
    exe = r'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe'
    command = ctypes.create_unicode_buffer(subprocess.list2cmdline([exe, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(script)]))
    if not kernel.CreateProcessW(exe, command, None, None, False, 0x80000 | 0x08000000 | 0x01000000, None, str(work), ctypes.byref(info), ctypes.byref(process)):
        raise ctypes.WinError(ctypes.get_last_error())
    length = W.DWORD(512)
    package = ctypes.create_unicode_buffer(512)
    package_result = kernel.GetPackageFullName(process.process, ctypes.byref(length), package)
    print('SDK validation process:', process.pid, 'package status:', package_result)
    kernel.CloseHandle(process.thread)
    kernel.CloseHandle(process.process)
finally:
    kernel.DeleteProcThreadAttributeList(attributes)
