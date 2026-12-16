<#
Uninstalls/removes the Stepify APO from a render endpoint (Windows 11).

Usage (elevated PowerShell):
  .\scripts\uninstall.ps1 -DllPath .\build\bin\Release\StepifyApo.dll

Options:
  -DllPath                 Path to StepifyApo.dll (required)
  -DeviceId                Specific endpoint ID (optional; default = default render endpoint)
  -EnableProtectedAudioDG  Re-enable protected AudioDG if you disabled it for testing
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)]
  [string]$DllPath,
  [string]$DeviceId,
  [switch]$EnableProtectedAudioDG
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Assert-Admin {
  $id = [Security.Principal.WindowsIdentity]::GetCurrent()
  $p = New-Object Security.Principal.WindowsPrincipal($id)
  if (-not $p.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this script in an elevated (Administrator) PowerShell."
  }
}

function Ensure-AudioHelperType {
  $required = @('GetDefaultRenderId', 'ClearProperty')
  $type = "StepifyAudioFx.AudioUtil" -as [type]
  if ($type) {
    $missing = @($required | Where-Object { -not $type.GetMethod($_) })
    if ($missing.Count -eq 0) { return }
    throw ("An older StepifyAudioFx.AudioUtil type is already loaded in this PowerShell session (missing: {0}). " +
           "Open a NEW elevated PowerShell window and run the script again. (PowerShell cannot replace a loaded .NET type.)") -f ($missing -join ', ')
  }
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

namespace StepifyAudioFx {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")]
  public class MMDeviceEnumeratorCom {}

  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDeviceEnumerator {
    int EnumAudioEndpoints(int dataFlow, int dwStateMask, out IntPtr ppDevices);
    int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppDevice);
    int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string pwstrId, out IMMDevice ppDevice);
    int RegisterEndpointNotificationCallback(IntPtr pClient);
    int UnregisterEndpointNotificationCallback(IntPtr pClient);
  }

  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDevice {
    int Activate(ref Guid iid, int dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface);
    int OpenPropertyStore(int stgmAccess, out IPropertyStore ppProperties);
    int GetId([MarshalAs(UnmanagedType.LPWStr)] out string ppstrId);
    int GetState(out int pdwState);
  }

  [Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IPropertyStore {
    int GetCount(out uint cProps);
    int GetAt(uint iProp, out PROPERTYKEY pkey);
    int GetValue(ref PROPERTYKEY key, out PROPVARIANT pv);
    int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv);
    int Commit();
  }

  [StructLayout(LayoutKind.Sequential)]
  public struct PROPERTYKEY {
    public Guid fmtid;
    public uint pid;
    public PROPERTYKEY(Guid f, uint p) { fmtid = f; pid = p; }
  }

  [StructLayout(LayoutKind.Explicit)]
  public struct PROPVARIANT {
    [FieldOffset(0)] public ushort vt;
    [FieldOffset(2)] public ushort wReserved1;
    [FieldOffset(4)] public ushort wReserved2;
    [FieldOffset(6)] public ushort wReserved3;
    [FieldOffset(8)] public IntPtr pointerValue;
  }

  public static class AudioUtil {
    private const int STGM_READWRITE = 2;
    [DllImport("ole32.dll")] private static extern int PropVariantClear(ref PROPVARIANT pvar);

    public static string GetDefaultRenderId() {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      int hr = enumerator.GetDefaultAudioEndpoint(0, 0, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      string id; hr = device.GetId(out id);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      return id;
    }

    public static void ClearProperty(string deviceId, Guid fmtid, uint propertyId) {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      int hr = enumerator.GetDevice(deviceId, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      IPropertyStore store;
      hr = device.OpenPropertyStore(STGM_READWRITE, out store);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      PROPERTYKEY key = new PROPERTYKEY(fmtid, propertyId);
      PROPVARIANT pv = new PROPVARIANT();
      pv.vt = 0; // VT_EMPTY
      hr = store.SetValue(ref key, ref pv);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      hr = store.Commit();
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
    }
  }
}
"@
}

Assert-Admin
Ensure-AudioHelperType

$DllPath = (Resolve-Path $DllPath).Path
if (-not $DeviceId) { $DeviceId = [StepifyAudioFx.AudioUtil]::GetDefaultRenderId() }
$shortGuid = $DeviceId
$lastDot = $DeviceId.LastIndexOf('.')
if ($lastDot -ge 0) { $shortGuid = $DeviceId.Substring($lastDot + 1) }
Write-Host "Target render endpoint: $DeviceId"
Write-Host "Short endpoint GUID: $shortGuid"

$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
$propIds = @(1, 2, 6, 7, 13, 14, 15, 18, 19)

Write-Host "Clearing endpoint FX properties..."
foreach ($propId in $propIds) {
  try {
    [StepifyAudioFx.AudioUtil]::ClearProperty($DeviceId, $fxFmt, [uint32]$propId)
    Write-Host "  pid $propId cleared (IPropertyStore)"
  } catch {
    Write-Warning "  pid $propId IPropertyStore failed: $_"
  }
}

# Also clear registry FxProperties directly. Resolve the real key by enumeration
# (MMDevice ID may be "{flow}.{guid}" while the registry key is "{guid}").
try {
  $base = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
  $shortGuid = $DeviceId
  $lastDot = $DeviceId.LastIndexOf('.')
  if ($lastDot -ge 0) { $shortGuid = $DeviceId.Substring($lastDot + 1) }
  $shortGuidLower = $shortGuid.ToLowerInvariant()
  $deviceIdLower = $DeviceId.ToLowerInvariant()

  $matched = @()
  if (Test-Path $base) {
    $matched = @(Get-ChildItem -Path $base -ErrorAction SilentlyContinue |
      Where-Object {
        $n = $_.PSChildName.ToLowerInvariant()
        $n -eq $deviceIdLower -or $n -eq $shortGuidLower -or $n.EndsWith('.' + $shortGuidLower)
      })
  }

  foreach ($endpointKey in $matched) {
    $fxRegPath = Join-Path $endpointKey.PSPath 'FxProperties'
    if (Test-Path $fxRegPath) {
      foreach ($propId in $propIds) {
        $valueName = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},$propId"
        Remove-ItemProperty -Path $fxRegPath -Name $valueName -ErrorAction SilentlyContinue
        Write-Host "  reg $valueName removed ($($endpointKey.PSChildName))"
      }
    }
  }

  # Remove legacy phantom endpoint key created by older install scripts (full device ID
  # used as key name, no real Properties sibling).
  $phantom = Join-Path $base $DeviceId
  if ($DeviceId -ne $shortGuid -and (Test-Path $phantom)) {
    $hasProps = Test-Path (Join-Path $phantom 'Properties')
    $isReal = $false
    foreach ($m in $matched) { if ($m.PSChildName.ToLowerInvariant() -eq $deviceIdLower) { $isReal = $true } }
    if (-not $hasProps -and -not $isReal) {
      Write-Host "  Removing legacy phantom endpoint key: $phantom"
      try { Remove-Item -Path $phantom -Recurse -Force -ErrorAction Stop } catch { Write-Warning "  Could not remove phantom key: $_" }
    }
  }

  if ($matched.Count -eq 0) {
    Write-Warning "  No MMDevices Render key matched endpoint '$DeviceId' (short GUID: $shortGuid); registry FxProperties not cleared."
  }
} catch {
  Write-Warning "  Registry FxProperties clear failed: $_"
}

Write-Host "Unregistering APO COM server: $DllPath"
$proc = Start-Process -FilePath regsvr32.exe -ArgumentList @('/u', '/s', "`"$DllPath`"") -Wait -PassThru
if ($proc.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($proc.ExitCode)" }

if ($EnableProtectedAudioDG) {
  Write-Host "Re-enabling protected AudioDG..." -ForegroundColor Yellow
  $audioKey = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio'
  if (Test-Path $audioKey) {
    Remove-ItemProperty -Path $audioKey -Name 'DisableProtectedAudioDG' -ErrorAction SilentlyContinue
  }
  Write-Host "  DisableProtectedAudioDG removed. A REBOOT is required to take effect." -ForegroundColor Yellow
}

Write-Host "Restarting Windows Audio service..."
Restart-Service -Name Audiosrv -Force -ErrorAction Stop
Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue

Write-Host "Done."
