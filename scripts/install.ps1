<#
Installs/registers the Stepify APO for a render endpoint (Windows 11).

Usage (elevated PowerShell):
  .\scripts\install.ps1 -DllPath .\build\bin\Release\StepifyApo.dll

Options:
  -DllPath                Path to StepifyApo.dll (required)
  -DeviceId               Specific endpoint ID (optional; default = default render endpoint)
  -DisableProtectedAudioDG  Disable protected AudioDG so unsigned APOs can load (DEV/TEST ONLY; requires reboot)

Notes:
- Run as Administrator.
- Registers the COM APO (regsvr32) and sets endpoint FX properties.
- Restarts Windows Audio so the endpoint reloads the APO.
- On Windows 11, unsigned APOs are NOT loaded by protected AudioDG. For local testing,
  use -DisableProtectedAudioDG and reboot once, or test-sign the DLL.
#>
[CmdletBinding()]
param(
  [Parameter(Mandatory=$true)]
  [string]$DllPath,

  [string]$DeviceId,

  [switch]$DisableProtectedAudioDG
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
  $required = @('GetDefaultRenderId', 'GetDeviceFriendlyName', 'GetStringProperty', 'SetStringProperty', 'ClearProperty')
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
using System.Collections.Generic;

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
    [FieldOffset(8)] public uint uintValue;
  }

  public static class AudioUtil {
    private const int STGM_READWRITE = 2;
    private const ushort VT_LPWSTR = 31;
    private const ushort VT_EMPTY = 0;

    [DllImport("ole32.dll")]
    private static extern int PropVariantClear(ref PROPVARIANT pvar);

    public static string GetDefaultRenderId() {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      int hr = enumerator.GetDefaultAudioEndpoint(0, 0, out device); // eRender, eConsole
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      string id;
      hr = device.GetId(out id);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      return id;
    }

    public static string GetDeviceFriendlyName(string deviceId) {
      try {
        var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
        IMMDevice device;
        int hr = enumerator.GetDevice(deviceId, out device);
        if (hr != 0) return deviceId;
        IPropertyStore store;
        hr = device.OpenPropertyStore(0 /*STGM_READ*/, out store);
        if (hr != 0) return deviceId;
        // PKEY_Device_FriendlyName = {a45c254e-df1c-4efd-8020-67d146a850e0}, 14
        PROPERTYKEY key = new PROPERTYKEY(new Guid("a45c254e-df1c-4efd-8020-67d146a850e0"), 14);
        PROPVARIANT pv = new PROPVARIANT();
        hr = store.GetValue(ref key, out pv);
        if (hr != 0) return deviceId;
        try {
          if (pv.vt == VT_LPWSTR && pv.pointerValue != IntPtr.Zero) {
            return Marshal.PtrToStringUni(pv.pointerValue);
          }
          return deviceId;
        } finally { PropVariantClear(ref pv); }
      } catch { return deviceId; }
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

    public static string GetStringProperty(string deviceId, Guid fmtid, uint propertyId) {
      try {
        var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
        IMMDevice device;
        int hr = enumerator.GetDevice(deviceId, out device);
        if (hr != 0) return null;
        IPropertyStore store;
        hr = device.OpenPropertyStore(0, out store);
        if (hr != 0) return null;
        PROPERTYKEY key = new PROPERTYKEY(fmtid, propertyId);
        PROPVARIANT pv = new PROPVARIANT();
        hr = store.GetValue(ref key, out pv);
        if (hr != 0) return null;
        try {
          if (pv.vt == VT_LPWSTR && pv.pointerValue != IntPtr.Zero) return Marshal.PtrToStringUni(pv.pointerValue);
          return null;
        } finally { PropVariantClear(ref pv); }
      } catch { return null; }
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
      pv.vt = VT_EMPTY;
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
  $DeviceId = [StepifyAudioFx.AudioUtil]::GetDefaultRenderId()
}
$name = $DeviceId
try {
  # GetDeviceFriendlyName may be missing if an older StepifyAudioFx.AudioUtil type
  # was loaded earlier in this same PowerShell session (Add-Type can't replace it).
  $name = [StepifyAudioFx.AudioUtil]::GetDeviceFriendlyName($DeviceId)
} catch {
  $name = $DeviceId
}
Write-Host "Target render endpoint: $name"
Write-Host "Endpoint ID: $DeviceId (IMMDevice::GetId; may include a device-instance prefix)"
$shortGuid = $DeviceId
$lastDot = $DeviceId.LastIndexOf('.')
if ($lastDot -ge 0) { $shortGuid = $DeviceId.Substring($lastDot + 1) }
$renderBase = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
$matchedKeyNames = @()
if (Test-Path $renderBase) {
  $matchedKeyNames = @(Get-ChildItem -Path $renderBase -ErrorAction SilentlyContinue |
    Where-Object {
      $n = $_.PSChildName.ToLowerInvariant()
      $n -eq $DeviceId.ToLowerInvariant() -or $n -eq $shortGuid.ToLowerInvariant() -or $n.EndsWith('.' + $shortGuid.ToLowerInvariant())
    } | Select-Object -ExpandProperty PSChildName)
}
if ($matchedKeyNames.Count -gt 0) {
  Write-Host "Registry endpoint key(s): $($matchedKeyNames -join ', ')"
} else {
  Write-Warning "Registry endpoint key: no matching MMDevices key found under $renderBase for $shortGuid"
}

# FX property keys (fmtid {d04e05a6-594b-4fb6-a80d-01af5eed7d1d})
# Legacy: 1=PostMixEffectClsid, 2=PostMixEffectCommonClsid, 6=ModeEffectClsid, 7=EndpointEffectClsid
# Composite (Win10/11): 13=StreamEffectClsid, 14=ModeEffectClsid, 15=EndpointEffectClsid
# Also set 18/19 (mode composite/cluster) for completeness on newer stacks.
$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
$propIds = @(1, 2, 6, 7, 13, 14, 15, 18, 19)

Write-Host "Setting endpoint FX properties to $clsid"
$anyIPropOk = $false
$ipropFailures = @()
foreach ($propId in $propIds) {
  try {
    $old = [StepifyAudioFx.AudioUtil]::GetStringProperty($DeviceId, $fxFmt, [uint32]$propId)
    if ($old) { Write-Host "  pid $propId current: $old" }
    [StepifyAudioFx.AudioUtil]::SetStringProperty($DeviceId, $fxFmt, [uint32]$propId, $clsid)
    $readBack = [StepifyAudioFx.AudioUtil]::GetStringProperty($DeviceId, $fxFmt, [uint32]$propId)
    if ($readBack -and $readBack.ToUpper() -eq $clsid.ToUpper()) {
      Write-Host "  pid $propId -> $readBack (IPropertyStore) [OK]"
      $anyIPropOk = $true
    } else {
      $shown = $readBack
      if (-not $shown) { $shown = "(empty/not set)" }
      Write-Warning "  pid $propId IPropertyStore readback mismatch: $shown (write did not stick)"
      $ipropFailures += "pid ${propId}: readback mismatch ($shown)"
    }
  } catch {
    Write-Warning "  pid $propId IPropertyStore failed: $_"
    $ipropFailures += "pid ${propId}: $_"
  }
}

if ($anyIPropOk) {
  $anyOk = $true
} else {
  Write-Warning "IPropertyStore writes did not stick for this endpoint. Will attempt direct FxProperties registry write as fallback."
  Write-Warning "IPropertyStore details: $($ipropFailures -join '; ')"
}

# Write directly to the endpoint FxProperties registry key.
# The MMDevice endpoint ID (IMMDevice::GetId) is often "{flow}.{guid}" while the
# MMDevices registry key is named just "{guid}" (varies by system/driver). Resolve
# the real key by enumeration; never create a phantom endpoint key.
try {
  $base = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render"
  $shortGuidLower = $shortGuid.ToLowerInvariant()
  $deviceIdLower = $DeviceId.ToLowerInvariant()

  $endpointKeys = @()
  if (Test-Path $base) {
    $endpointKeys = @(Get-ChildItem -Path $base -ErrorAction SilentlyContinue |
      Where-Object {
        $n = $_.PSChildName.ToLowerInvariant()
        $n -eq $deviceIdLower -or $n -eq $shortGuidLower -or $n.EndsWith('.' + $shortGuidLower)
      })
  }

  if ($endpointKeys.Count -eq 0) {
    Write-Warning "  No MMDevices Render key matched endpoint '$DeviceId' (short GUID: $shortGuid) under $base"
    if (Test-Path $base) {
      Write-Warning "  Available render endpoint keys (name -> friendly name):"
      foreach ($k in (Get-ChildItem -Path $base -ErrorAction SilentlyContinue)) {
        $fname = $null
        try {
          $p = Get-ItemProperty -Path (Join-Path $k.PSPath 'Properties') -ErrorAction SilentlyContinue
          if ($p) { $fname = $p.'{a45c254e-df1c-4efd-8020-67d146a850e0},2' }
        } catch {}
        if (-not $fname) { $fname = '(unknown)' }
        Write-Warning ("    {0}  ->  {1}" -f $k.PSChildName, $fname)
      }
    }
    throw "No matching endpoint registry key found; refusing to create a phantom endpoint key."
  }

  $regWritten = $false
  foreach ($endpointKey in $endpointKeys) {
    $fxRegPath = Join-Path $endpointKey.PSPath 'FxProperties'
    try {
      if (-not (Test-Path $fxRegPath)) {
        New-Item -Path $fxRegPath -Force | Out-Null
        Write-Host "  Created FxProperties key: $($endpointKey.PSChildName)\FxProperties"
      } else {
        Write-Host "  Using existing FxProperties key: $($endpointKey.PSChildName)\FxProperties"
      }
      foreach ($propId in $propIds) {
        $valueName = "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},$propId"
        New-ItemProperty -Path $fxRegPath -Name $valueName -PropertyType String -Value $clsid -Force | Out-Null
        Write-Host "  reg $valueName = $clsid (ok)"
      }
      Write-Host "  FxProperties registry path: $fxRegPath"
      $regWritten = $true
    } catch {
      Write-Warning "  Registry write failed for ${fxRegPath}: $_"
    }
  }

  # Clean up legacy phantom key created by older versions of this script
  # (full device ID used as key name, with no Properties sibling = not a real endpoint).
  $phantom = Join-Path $base $DeviceId
  if ($DeviceId -ne $shortGuid -and (Test-Path $phantom)) {
    $hasProps = Test-Path (Join-Path $phantom 'Properties')
    $isReal = $false
    foreach ($ek in $endpointKeys) { if ($ek.PSChildName.ToLowerInvariant() -eq $deviceIdLower) { $isReal = $true } }
    if (-not $hasProps -and -not $isReal) {
      Write-Warning "  Removing legacy phantom endpoint key created by an older install script: $phantom"
      try { Remove-Item -Path $phantom -Recurse -Force -ErrorAction Stop } catch { Write-Warning "  Could not remove phantom key: $_" }
    }
  }

  if ($regWritten) {
    $anyOk = $true
    if (-not $anyIPropOk) {
      Write-Warning "Registry FxProperties were written, but IPropertyStore readback did not confirm. The APO may still not attach on this system."
      Write-Warning "After a reboot (required if DisableProtectedAudioDG was just enabled), run scripts\status.ps1 and check the log for DllGetClassObject/Initialize."
    }
  } else {
    throw "No FxProperties registry keys could be written."
  }
} catch {
  Write-Warning "  Registry FxProperties write failed: $_"
  Write-Warning "  The MMDevices endpoint FxProperties key is often ACL-locked (even for Administrators)."
  Write-Warning "  If you need the registry mirror, grant Administrators FullControl on the endpoint key, then re-run install."
  Write-Warning "  In regedit (as Administrator): navigate to the endpoint key under MMDevices\Audio\Render, take ownership if needed, grant Administrators Full Control, create the FxProperties subkey if missing, then re-run install."
}

if (-not $anyOk) {
  Write-Warning "No FX properties could be written. The APO may not be attached to this endpoint."
}

if ($DisableProtectedAudioDG) {
  Write-Host ""
  Write-Host "Disabling protected AudioDG (dev/test only)..." -ForegroundColor Yellow
  $audioKey = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio'
  if (-not (Test-Path $audioKey)) { New-Item -Path $audioKey -Force | Out-Null }
  New-ItemProperty -Path $audioKey -Name 'DisableProtectedAudioDG' -PropertyType DWord -Value 1 -Force | Out-Null
  Write-Host "  DisableProtectedAudioDG=1 set. A REBOOT is required for this to take effect." -ForegroundColor Yellow
}

Write-Host ""
Write-Host "Restarting Windows Audio service (this will briefly interrupt audio)..."
try {
  Restart-Service -Name Audiosrv -Force -ErrorAction Stop
  Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue
} catch {
  Write-Warning "Could not restart Audiosrv: $_"
  Write-Warning "Reboot or restart audio manually."
}

Write-Host ""
Write-Host "Done."
Write-Host "Next: run StepifyTray.exe and play audio."
Write-Host "If you still hear no effect on Windows 11, the unsigned APO may be blocked by protected AudioDG."
Write-Host "  Re-run with: .\scripts\install.ps1 -DllPath .\build\bin\Release\StepifyApo.dll -DisableProtectedAudioDG"
Write-Host "  then REBOOT (required). This is a dev/test-only setting."
