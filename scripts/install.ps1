<# 
Installs/registers the Stepify APO for the current user's default render endpoint (Windows 11).

Usage (elevated PowerShell):
  .\scripts\install.ps1 -DllPath .\build\bin\Release\StepifyApo.dll

What it does:
- regsvr32-registers the APO DLL (COM + AudioEngine\AudioProcessingObjects keys)
- Enables the APO as a system effect on the DEFAULT render endpoint by setting PKEY_FX_* properties
- Restarts Windows Audio so the endpoint reloads the APO

Notes:
- Run as Administrator.
- This targets the default render endpoint. You can pass -DeviceId to target a specific endpoint.
- Some drivers manage effects differently; if you don't hear a change, see README troubleshooting.
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)]
  [string]$DllPath,

  [string]$DeviceId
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

function Get-DefaultRenderDeviceId {
  # Use .NET to query MMDeviceEnumerator for the default render endpoint.
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
namespace Stepify {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] public class MMDeviceEnumerator {}
  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDeviceEnumerator {
    int NotImpl1();
    int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppDevice);
  }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDevice {
    int Activate(ref Guid iid, int dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface);
    int OpenPropertyStore(int stgmAccess, out IPropertyStore ppProperties);
    int GetId([MarshalAs(UnmanagedType.LPWStr)] out string ppstrId);
  }
  [Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IPropertyStore {
    int GetCount(out uint cProps);
    int GetAt(uint iProp, out PROPERTYKEY pkey);
    int GetValue(ref PROPERTYKEY key, out PROPVARIANT pv);
    int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv);
    int Commit();
  }
  [StructLayout(LayoutKind.Sequential)] public struct PROPERTYKEY { public Guid fmtid; public uint pid; public PROPERTYKEY(Guid f, uint p){fmtid=f;pid=p;} }
  [StructLayout(LayoutKind.Explicit)] public struct PROPVARIANT {
    [FieldOffset(0)] public ushort vt;
    [FieldOffset(8)] public IntPtr pointerValue;
  }
  public static class Audio {
    public static string GetDefaultRenderId() {
      var enumObj = (IMMDeviceEnumerator)(new MMDeviceEnumerator());
      IMMDevice device;
      // eRender = 0, eConsole = 0
      int hr = enumObj.GetDefaultAudioEndpoint(0, 0, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      string id;
      hr = device.GetId(out id);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      return id;
    }
  }
}
"@
  return [Stepify.Audio]::GetDefaultRenderId()
}

function Set-EndpointFxProperty {
  param(
    [string]$EndpointId,
    [Guid]$FmtId,
    [uint32]$PropertyId,
    [string]$ClsidString
  )

  # Set via IPropertyStore on the MMDevice. We use a small C# helper for PROPVARIANT VT_LPWSTR.
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
namespace Stepify2 {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] public class MMDeviceEnumerator {}
  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDeviceEnumerator {
    int NotImpl1();
    int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppDevice);
    int EnumAudioEndpoints(int dataFlow, int dwStateMask, out object ppDevices);
    int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string pwstrId, out IMMDevice ppDevice);
  }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDevice {
    int Activate(ref Guid iid, int dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface);
    int OpenPropertyStore(int stgmAccess, out IPropertyStore ppProperties);
    int GetId([MarshalAs(UnmanagedType.LPWStr)] out string ppstrId);
  }
  [Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IPropertyStore {
    int GetCount(out uint cProps);
    int GetAt(uint iProp, out PROPERTYKEY pkey);
    int GetValue(ref PROPERTYKEY key, out PROPVARIANT pv);
    int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv);
    int Commit();
  }
  [StructLayout(LayoutKind.Sequential)] public struct PROPERTYKEY { public Guid fmtid; public uint pid; public PROPERTYKEY(Guid f, uint p){fmtid=f;pid=p;} }
  [StructLayout(LayoutKind.Sequential)] public struct PROPVARIANT {
    public ushort vt; public ushort r1; public ushort r2; public ushort r3;
    public IntPtr p; public int p2;
    public static PROPVARIANT FromString(string s) {
      PROPVARIANT v = new PROPVARIANT();
      v.vt = 31; // VT_LPWSTR
      v.p = Marshal.StringToCoTaskMemUni(s);
      return v;
    }
    public void Clear() { if (vt == 31 && p != IntPtr.Zero) Marshal.FreeCoTaskMem(p); p = IntPtr.Zero; vt = 0; }
  }
  public static class Fx {
    public static void Set(string deviceId, Guid fmtid, uint propertyId, string value) {
      var enumObj = (IMMDeviceEnumerator)(new MMDeviceEnumerator());
      IMMDevice device;
      int hr = enumObj.GetDevice(deviceId, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      IPropertyStore store;
      hr = device.OpenPropertyStore(2 /*STGM_READWRITE*/, out store); // STGM_READWRITE = 2
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      PROPERTYKEY key = new PROPERTYKEY(fmtid, propertyId);
      PROPVARIANT pv = PROPVARIANT.FromString(value);
      try {
        hr = store.SetValue(ref key, ref pv);
        if (hr != 0) Marshal.ThrowExceptionForHR(hr);
        hr = store.Commit();
        if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      } finally {
        pv.Clear();
      }
    }
  }
}
"@ -ErrorAction SilentlyContinue | Out-Null

  [Stepify2.Fx]::Set($EndpointId, $FmtId, $Pid, $ClsidString)
}

Assert-Admin

$DllPath = (Resolve-Path $DllPath).Path
if (-not (Test-Path $DllPath)) { throw "DLL not found: $DllPath" }

Write-Host "Registering APO COM server: $DllPath"
$proc = Start-Process -FilePath regsvr32.exe -ArgumentList @('/s', $DllPath) -Wait -PassThru
if ($proc.ExitCode -ne 0) { throw "regsvr32 failed with exit code $($proc.ExitCode)" }

$clsid = "{D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}"

if (-not $DeviceId) {
  $DeviceId = Get-DefaultRenderDeviceId
}
Write-Host "Target render endpoint: $DeviceId"

# PKEY_FX_PostMixEffectClsid  = {d04e05a6-594b-4fb6-a80d-01af5eed7d1d}, 1
# PKEY_FX_PostMixEffectCommonClsid = {d04e05a6-594b-4fb6-a80d-01af5eed7d1d}, 2
# PKEY_FX_EndpointEffectClsid = {d04e05a6-594b-4fb6-a80d-01af5eed7d1d}, 7 (varies by OS/context)
# We set the common post-mix keys. On Win11 these are the typical ones for system effects.
$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
Write-Host "Setting endpoint FX properties to $clsid"
Set-EndpointFxProperty -EndpointId $DeviceId -FmtId $fxFmt -PropertyId 1 -ClsidString $clsid   # PostMixEffectClsid
Set-EndpointFxProperty -EndpointId $DeviceId -FmtId $fxFmt -PropertyId 2 -ClsidString $clsid   # PostMixEffectCommonClsid (common)

# Also mark effect as present in FxProperties (best-effort; ignore failures on systems that don't use it).
try {
  # PKEY_FX_Association = {d04e05a6-594b-4fb6-a80d-01af5eed7d1d}, 0  (string) not needed here
} catch { }

Write-Host "Restarting Windows Audio service (this will briefly interrupt audio)..."
Restart-Service -Name Audiosrv -Force -ErrorAction Stop
# AudioEndpointBuilder depends on Audiosrv and usually restarts; ensure it's up.
Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue

Write-Host "Done. Start StepifyTray.exe to adjust parameters."
Write-Host "If you don't hear an effect, open Sound settings for the device and ensure audio enhancements are enabled/available."
