<#
Shows Stepify APO registration and endpoint FX configuration status.

Usage (PowerShell):
  .\scripts\status.ps1
  .\scripts\status.ps1 -DeviceId <endpoint-id>
#>
[CmdletBinding()]
param([string]$DeviceId)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Ensure-AudioHelperType {
  $required = @('GetDefaultRenderId', 'GetStringProperty')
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
  [StructLayout(LayoutKind.Sequential)] public struct PROPERTYKEY { public Guid fmtid; public uint pid; public PROPERTYKEY(Guid f, uint p){ fmtid=f; pid=p; } }
  [StructLayout(LayoutKind.Explicit)] public struct PROPVARIANT { [FieldOffset(0)] public ushort vt; [FieldOffset(8)] public IntPtr pointerValue; }
  public static class AudioUtil {
    [DllImport("ole32.dll")] private static extern int PropVariantClear(ref PROPVARIANT pvar);
    public static string GetDefaultRenderId() {
      var e = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice d; int hr = e.GetDefaultAudioEndpoint(0,0,out d); if (hr!=0) Marshal.ThrowExceptionForHR(hr);
      string id; hr = d.GetId(out id); if (hr!=0) Marshal.ThrowExceptionForHR(hr); return id;
    }
    public static string GetStringProperty(string deviceId, Guid fmtid, uint propertyId) {
      try {
        var e = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
        IMMDevice d; int hr = e.GetDevice(deviceId, out d); if (hr!=0) return null;
        IPropertyStore s; hr = d.OpenPropertyStore(0, out s); if (hr!=0) return null;
        PROPERTYKEY k = new PROPERTYKEY(fmtid, propertyId);
        PROPVARIANT pv = new PROPVARIANT(); hr = s.GetValue(ref k, out pv); if (hr!=0) return null;
        try { if (pv.vt==31 && pv.pointerValue!=IntPtr.Zero) return Marshal.PtrToStringUni(pv.pointerValue); return null; }
        finally { PropVariantClear(ref pv); }
      } catch { return null; }
    }
  }
}
"@
}

Ensure-AudioHelperType

$clsid = "{D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}"
Write-Host "== Stepify APO status =="

Write-Host "`nCOM registration (machine):"
$clsidKey = "HKLM:\SOFTWARE\Classes\CLSID\$clsid\InprocServer32"
if (Test-Path $clsidKey) {
  Get-ItemProperty $clsidKey | Select-Object '(default)', ThreadingModel | Format-List
} else {
  Write-Host "  NOT FOUND: $clsidKey"
}

$apoKey = "HKLM:\SOFTWARE\Classes\AudioEngine\AudioProcessingObjects\$clsid"
Write-Host "AudioEngine APO registration:"
if (Test-Path $apoKey) {
  Get-ItemProperty $apoKey | Format-List
} else {
  Write-Host "  NOT FOUND: $apoKey"
}

Write-Host "DisableProtectedAudioDG setting:"
$audioKey = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Audio'
if (Test-Path $audioKey) {
  $v = Get-ItemProperty $audioKey -Name DisableProtectedAudioDG -ErrorAction SilentlyContinue
  if ($null -ne $v) { Write-Host "  DisableProtectedAudioDG = $($v.DisableProtectedAudioDG) (0/absent = protected, 1 = disabled for dev)" }
  else { Write-Host "  DisableProtectedAudioDG = (not set) -> protected AudioDG is enabled (unsigned APOs will NOT load)" }
} else {
  Write-Host "  Audio key not found"
}

if (-not $DeviceId) { $DeviceId = [StepifyAudioFx.AudioUtil]::GetDefaultRenderId() }
Write-Host "`nTarget endpoint: $DeviceId"

$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
$names = @{
  1="PKEY_FX_PostMixEffectClsid"; 2="PKEY_FX_PostMixEffectCommonClsid";
  6="PKEY_FX_ModeEffectClsid"; 7="PKEY_FX_EndpointEffectClsid";
  13="PKEY_FX_StreamEffectClsid"; 14="PKEY_FX_ModeEffectClsid (composite)"; 15="PKEY_FX_EndpointEffectClsid (composite)";
  18="PKEY_FX_ModeEffectClsid (cluster)"; 19="PKEY_FX_EndpointEffectClsid (cluster)"
}
foreach ($propId in ($names.Keys | Sort-Object)) {
  $val = [StepifyAudioFx.AudioUtil]::GetStringProperty($DeviceId, $fxFmt, [uint32]$propId)
  $mark = ""
  if ($val -and $val.ToUpper() -eq $clsid.ToUpper()) { $mark = "  [MATCH]" }
  $display = $val
  if (-not $display) { $display = "(not set)" }
  Write-Host ("  {0,2} {1,-40} = {2}{3}" -f $propId, $names[$propId], $display, $mark)
}

# Also check FxProperties registry directly (note: the key name is the FULL endpoint ID)
try {
  $fxRegPath = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\$DeviceId\FxProperties"
  Write-Host "`nFxProperties registry ($fxRegPath):"
  if (Test-Path $fxRegPath) {
    $props = Get-ItemProperty -Path $fxRegPath
    $found = $false
    foreach ($p in $props.PSObject.Properties) {
      if ($p.Name -like "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d}*") {
        $found = $true
        $mark = if ($p.Value -and $p.Value.ToString().ToUpper() -eq $clsid.ToUpper()) { "  [MATCH]" } else { "" }
        Write-Host "  $($p.Name) = $($p.Value)$mark"
      }
    }
    if (-not $found) { Write-Host "  (no FX property values found)" }
  } else {
    Write-Host "  (key not found)"
  }

  # Also show the short-GUID form some tools use (for debugging)
  $lastDot = $DeviceId.LastIndexOf('.')
  if ($lastDot -ge 0) {
    $shortGuid = $DeviceId.Substring($lastDot + 1)
    $altPath = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\$shortGuid\FxProperties"
    if (Test-Path $altPath) {
      Write-Host "  (alt key exists: $altPath)"
      $props2 = Get-ItemProperty -Path $altPath
      $found2 = $false
      foreach ($p in $props2.PSObject.Properties) {
        if ($p.Name -like "{d04e05a6-594b-4fb6-a80d-01af5eed7d1d}*") {
          $found2 = $true
          $mark = if ($p.Value -and $p.Value.ToString().ToUpper() -eq $clsid.ToUpper()) { "  [MATCH]" } else { "" }
          Write-Host "    $($p.Name) = $($p.Value)$mark"
        }
      }
      if (-not $found2) { Write-Host "    (no FX property values found)" }
    }
  }
} catch { Write-Warning "  Could not read FxProperties registry: $_" }

$log = "C:\ProgramData\Stepify\StepifyApo.log"
Write-Host "`nLog file:"
if (Test-Path $log) {
  Write-Host "  Exists: $log"
  Get-Content $log -Tail 20 | ForEach-Object { Write-Host "  $_" }
} else {
  Write-Host "  Not found: $log (APO has not been loaded by audio engine)"
}
