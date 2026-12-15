# SPDX-License-Identifier: GPL-3.0-or-later
# The ExtraPageFile helper below is from this repository's successful
# Windows run #13, commit 9a48decae0ef723c42082863b370e263d522631a.
# This step is for a disposable GitHub-hosted Windows VM only.
$ErrorActionPreference = 'Stop'
if (!$IsWindows -or $env:GITHUB_ACTIONS -ne 'true' -or
    $env:RUNNER_ENVIRONMENT -ne 'github-hosted' -or
    $env:GITHUB_REPOSITORY -ne 'mimi1337/freshGram-new' -or
    $env:GITHUB_REF -ne 'refs/heads/build/quick-tools-no-commands-x64' -or
    $env:GITHUB_RUN_ID -notmatch '^[0-9]+$' -or
    $env:GITHUB_RUN_ATTEMPT -notmatch '^[0-9]+$') {
    throw 'This step is restricted to the dedicated hosted Windows build.'
}

function Get-CommitLimit {
    $mem = Get-CimInstance -ClassName Win32_PerfRawData_PerfOS_Memory
    if (!$mem.CommitLimit) { throw 'Could not measure the system commit limit.' }
    return [uint64]$mem.CommitLimit
}

$before = Get-CommitLimit
Write-Host ('Commit limit before build: {0:N1} GiB' -f ($before / 1GB))
if ($before -ge 48GB) {
    Write-Host 'Sufficient commit limit; no extra paging file needed.'
    exit 0
}
# Do not replace an existing file, touch the registry or require a reboot.
# Reserve at least 24 GiB for the compiler and final link.
$disk = Get-CimInstance -ClassName Win32_LogicalDisk -Filter 'DriveType=3' |
    Where-Object { $_.DeviceID -in @('C:', 'D:') -and $_.FreeSpace -ge 64GB } |
    Sort-Object FreeSpace -Descending | Select-Object -First 1
if (!$disk) { throw 'Insufficient room to reserve 40 GiB of scratch paging space.' }
$path = $disk.DeviceID + '\fg-page-' + $env:GITHUB_RUN_ID + '-' + $env:GITHUB_RUN_ATTEMPT + '.sys'
if (Test-Path -LiteralPath $path) { throw 'Scratch paging path already exists.' }

$source = @'
using System;
using System.Runtime.InteropServices;

public static class ExtraPageFile {
    [StructLayout(LayoutKind.Sequential)]
    struct UNICODE_STRING {
        public ushort Length;
        public ushort MaximumLength;
        public IntPtr Buffer;
    }

    [StructLayout(LayoutKind.Sequential, Pack = 4)]
    struct TOKEN_PRIVILEGES {
        public uint PrivilegeCount;
        public long Luid;
        public uint Attributes;
    }

    [DllImport("ntdll.dll")]
    static extern int NtCreatePagingFile(ref UNICODE_STRING name, ref long minimum, ref long maximum, uint priority);

    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);

    [DllImport("advapi32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern bool LookupPrivilegeValue(string system, string name, out long luid);

    [DllImport("advapi32.dll", SetLastError = true)]
    static extern bool AdjustTokenPrivileges(IntPtr token, bool disableAll, ref TOKEN_PRIVILEGES state, int length, IntPtr previous, IntPtr returned);

    [DllImport("kernel32.dll")]
    static extern IntPtr GetCurrentProcess();

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);

    public static int Create(string path, long bytes) {
        IntPtr token;
        if (!OpenProcessToken(GetCurrentProcess(), 0x28, out token)) {
            return Marshal.GetLastWin32Error();
        }
        try {
            var state = new TOKEN_PRIVILEGES { PrivilegeCount = 1, Attributes = 2 };
            if (!LookupPrivilegeValue(null, "SeCreatePagefilePrivilege", out state.Luid)) {
                return Marshal.GetLastWin32Error();
            }
            if (!AdjustTokenPrivileges(token, false, ref state, 0, IntPtr.Zero, IntPtr.Zero)) {
                return Marshal.GetLastWin32Error();
            }
            int error = Marshal.GetLastWin32Error();
            if (error != 0) {
                return error;
            }
            var nt = "\\??\\" + path;
            var name = new UNICODE_STRING {
                Length = (ushort)(nt.Length * 2),
                MaximumLength = (ushort)(nt.Length * 2 + 2),
                Buffer = Marshal.StringToHGlobalUni(nt)
            };
            long minimum = bytes;
            long maximum = bytes;
            try {
                return NtCreatePagingFile(ref name, ref minimum, ref maximum, 0);
            } finally {
                Marshal.FreeHGlobal(name.Buffer);
            }
        } finally {
            CloseHandle(token);
        }
    }
}
'@
Add-Type -TypeDefinition $source
$status = [ExtraPageFile]::Create($path, 40GB)
if ($status -ne 0) { throw ('Paging space allocation failed: 0x{0:X}' -f $status) }
for ($i = 0; $i -lt 10; $i++) {
    $after = Get-CommitLimit
    if ($after -ge 48GB -and $after -gt $before) {
        Write-Host ('Verified commit limit: {0:N1} GiB' -f ($after / 1GB))
        exit 0
    }
    Start-Sleep -Seconds 2
}
throw 'Could not verify the new commit limit; not starting a memory-constrained build.'
