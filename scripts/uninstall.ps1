<#
Uninstalls/removes the Stepify APO from the default (or specified) render endpoint (Windows 11).

Usage (elevated PowerShell):
  .\scripts\uninstall.ps1 -DllPath .\build\bin\Release\StepifyApo.dll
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
  }

  public static class AudioUtil {
    private const int STGM_READWRITE = 2;

    [DllImport("ole32.dll")]
    private static extern int PropVariantClear(ref PROPVARIANT pvar);

    public static string GetDefaultRenderId() {
      var enumerator = (IMMDeviceEnumerator)(new MMDeviceEnumeratorCom());
      IMMDevice device;
      int hr = enumerator.GetDefaultAudioEndpoint(0, 0, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      string id;
      hr = device.GetId(out id);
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
if (-not $DeviceId) { $DeviceId = [StepifyAudio.AudioUtil]::GetDefaultRenderId() }
Write-Host "Target render endpoint: $DeviceId"

$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
Write-Host "Clearing endpoint FX properties (PostMix)..."
try { [StepifyAudio.AudioUtil]::ClearProperty($DeviceId, $fxFmt, 1) } catch { Write-Warning $_ }
try { [StepifyAudio.AudioUtil]::ClearProperty($DeviceId, $fxFmt, 2) } catch { Write-Warning $_ }

Write-Host "Unregistering APO COM server: $DllPath"
$proc = Start-Process -FilePath regsvr32.exe -ArgumentList @('/u', '/s', "`"$DllPath`"") -Wait -PassThru
if ($proc.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($proc.ExitCode)" }

Write-Host "Restarting Windows Audio service..."
Restart-Service -Name Audiosrv -Force -ErrorAction Stop
Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue

Write-Host "Done."
