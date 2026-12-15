<#
Installs/registers the Stepify APO for the default (or specified) render endpoint (Windows 11).

Usage (elevated PowerShell):
  .\scripts\install.ps1 -DllPath .\build\bin\Release\StepifyApo.dll

Options:
  -DllPath   Path to StepifyApo.dll (required)
  -DeviceId  Specific endpoint ID (optional; defaults to system default render endpoint)

Notes:
- Run as Administrator.
- Registers the COM APO (regsvr32) and sets the endpoint PostMix FX properties.
- Restarts Windows Audio so the endpoint reloads the APO.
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

function Ensure-AudioHelperType {
  if ("StepifyAudio.AudioUtil" -as [type]) { return }
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

namespace StepifyAudio {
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

  [StructLayout(LayoutKind.Explicit, Size = 24)]
  public struct PROPVARIANT {
    [FieldOffset(0)] public ushort vt;
    [FieldOffset(8)] public IntPtr pointerValue;
    [FieldOffset(8)] public uint uintValue;
  }

  public static class AudioUtil {
    private const int STGM_READWRITE = 2;
    private const ushort VT_LPWSTR = 31;

    [DllImport("ole32.dll")]
    private static extern int PropVariantClear(ref PROPVARIANT pvar);

    public static string GetDefaultRenderId() {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      // eRender = 0, eConsole = 0
      int hr = enumerator.GetDefaultAudioEndpoint(0, 0, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      string id;
      hr = device.GetId(out id);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      return id;
    }

    public static void SetStringProperty(string deviceId, Guid fmtid, uint propertyId, string value) {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      int hr = enumerator.GetDevice(deviceId, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);

      IPropertyStore store;
      hr = device.OpenPropertyStore(STGM_READWRITE, out store);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);

      PROPERTYKEY key = new PROPERTYKEY(fmtid, propertyId);
      PROPVARIANT pv = new PROPVARIANT();
      pv.vt = VT_LPWSTR;
      pv.pointerValue = Marshal.StringToCoTaskMemUni(value);
      try {
        hr = store.SetValue(ref key, ref pv);
        if (hr != 0) Marshal.ThrowExceptionForHR(hr);
        hr = store.Commit();
        if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      } finally {
        PropVariantClear(ref pv);
      }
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
if (-not (Test-Path $DllPath)) { throw "DLL not found: $DllPath" }

Write-Host "Registering APO COM server: $DllPath"
$proc = Start-Process -FilePath regsvr32.exe -ArgumentList @('/s', "`"$DllPath`"") -Wait -PassThru
if ($proc.ExitCode -ne 0) { throw "regsvr32 failed with exit code $($proc.ExitCode)" }

$clsid = "{D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}"

if (-not $DeviceId) {
  $DeviceId = [StepifyAudio.AudioUtil]::GetDefaultRenderId()
}
Write-Host "Target render endpoint: $DeviceId"

# PKEY_FX_* from MMDeviceAPI (audio endpoint FX properties)
# fmtid {d04e05a6-594b-4fb6-a80d-01af5eed7d1d}
# 1 = PKEY_FX_PostMixEffectClsid
# 2 = PKEY_FX_PostMixEffectCommonClsid (common)
$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"

Write-Host "Setting endpoint FX properties to $clsid"
[StepifyAudio.AudioUtil]::SetStringProperty($DeviceId, $fxFmt, 1, $clsid)
[StepifyAudio.AudioUtil]::SetStringProperty($DeviceId, $fxFmt, 2, $clsid)

Write-Host "Restarting Windows Audio service (this will briefly interrupt audio)..."
Restart-Service -Name Audiosrv -Force -ErrorAction Stop
Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "Done. Start StepifyTray.exe to adjust parameters."
Write-Host "If you don't hear an effect: open Sound settings for the device and ensure audio enhancements are enabled."
