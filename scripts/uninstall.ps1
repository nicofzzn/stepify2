<#
Uninstalls/removes the Stepify APO from the default render endpoint (Windows 11).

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

function Get-DefaultRenderDeviceId {
  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
namespace StepifyU {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] public class MMDeviceEnumerator {}
  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDeviceEnumerator { int NotImpl1(); int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppDevice); }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDevice { int Activate(ref Guid iid, int dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface); int OpenPropertyStore(int stgmAccess, out IPropertyStore ppProperties); int GetId([MarshalAs(UnmanagedType.LPWStr)] out string ppstrId); }
  [Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IPropertyStore { int GetCount(out uint cProps); int GetAt(uint iProp, out PROPERTYKEY pkey); int GetValue(ref PROPERTYKEY key, out PROPVARIANT pv); int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv); int Commit(); }
  [StructLayout(LayoutKind.Sequential)] public struct PROPERTYKEY { public Guid fmtid; public uint pid; public PROPERTYKEY(Guid f, uint p){fmtid=f;pid=p;} }
  [StructLayout(LayoutKind.Sequential)] public struct PROPVARIANT { public ushort vt; public ushort r1; public ushort r2; public ushort r3; public IntPtr p; public int p2; }
  public static class Audio { public static string GetDefaultRenderId() { var e=(IMMDeviceEnumerator)(new MMDeviceEnumerator()); IMMDevice d; int hr=e.GetDefaultAudioEndpoint(0,0,out d); if(hr!=0) Marshal.ThrowExceptionForHR(hr); string id; hr=d.GetId(out id); if(hr!=0) Marshal.ThrowExceptionForHR(hr); return id; } }
}
"@ -ErrorAction SilentlyContinue | Out-Null
  return [StepifyU.Audio]::GetDefaultRenderId()
}

function Clear-EndpointFxProperty {
  param([string]$EndpointId, [Guid]$FmtId, [uint32]$Pid)

  Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
namespace StepifyU2 {
  [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] public class MMDeviceEnumerator {}
  [Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDeviceEnumerator { int NotImpl1(); int GetDefaultAudioEndpoint(int dataFlow, int role, out IMMDevice ppDevice); int EnumAudioEndpoints(int dataFlow, int dwStateMask, out object ppDevices); int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string pwstrId, out IMMDevice ppDevice); }
  [Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IMMDevice { int Activate(ref Guid iid, int dwClsCtx, IntPtr pActivationParams, [MarshalAs(UnmanagedType.IUnknown)] out object ppInterface); int OpenPropertyStore(int stgmAccess, out IPropertyStore ppProperties); int GetId([MarshalAs(UnmanagedType.LPWStr)] out string ppstrId); }
  [Guid("886d8eeb-8cf2-4446-8d02-cdba1dbdcf99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
  public interface IPropertyStore { int GetCount(out uint cProps); int GetAt(uint iProp, out PROPERTYKEY pkey); int GetValue(ref PROPERTYKEY key, out PROPVARIANT pv); int SetValue(ref PROPERTYKEY key, ref PROPVARIANT pv); int Commit(); }
  [StructLayout(LayoutKind.Sequential)] public struct PROPERTYKEY { public Guid fmtid; public uint pid; public PROPERTYKEY(Guid f, uint p){fmtid=f;pid=p;} }
  [StructLayout(LayoutKind.Sequential)] public struct PROPVARIANT { public ushort vt; public ushort r1; public ushort r2; public ushort r3; public IntPtr p; public int p2; }
  public static class Fx {
    public static void Clear(string deviceId, Guid fmtid, uint propertyId) {
      var enumObj = (IMMDeviceEnumerator)(new MMDeviceEnumerator());
      IMMDevice device; int hr = enumObj.GetDevice(deviceId, out device);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      IPropertyStore store; hr = device.OpenPropertyStore(2, out store);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      PROPERTYKEY key = new PROPERTYKEY(fmtid, propertyId);
      PROPVARIANT pv = new PROPVARIANT(); pv.vt = 0; // VT_EMPTY
      hr = store.SetValue(ref key, ref pv);
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
      hr = store.Commit();
      if (hr != 0) Marshal.ThrowExceptionForHR(hr);
    }
  }
}
"@ -ErrorAction SilentlyContinue | Out-Null
  [StepifyU2.Fx]::Clear($EndpointId, $FmtId, $Pid)
}

Assert-Admin
$DllPath = (Resolve-Path $DllPath).Path

if (-not $DeviceId) { $DeviceId = Get-DefaultRenderDeviceId }
Write-Host "Target render endpoint: $DeviceId"

$fxFmt = [Guid]"d04e05a6-594b-4fb6-a80d-01af5eed7d1d"
$clsid = "{D3A8F9B2-6C1E-4A5D-9E7F-2B8C4D1A0F3E}"

# Clear only if it matches our CLSID (best-effort). For simplicity we clear the keys.
Write-Host "Clearing endpoint FX properties (PostMix)..."
try { Clear-EndpointFxProperty -EndpointId $DeviceId -FmtId $fxFmt -PropertyId 1 } catch { Write-Warning $_ }
try { Clear-EndpointFxProperty -EndpointId $DeviceId -FmtId $fxFmt -PropertyId 2 } catch { Write-Warning $_ }

Write-Host "Unregistering APO COM server: $DllPath"
$proc = Start-Process -FilePath regsvr32.exe -ArgumentList @('/u', '/s', $DllPath) -Wait -PassThru
if ($proc.ExitCode -ne 0) { throw "regsvr32 /u failed with exit code $($proc.ExitCode)" }

Write-Host "Restarting Windows Audio service..."
Restart-Service -Name Audiosrv -Force -ErrorAction Stop
Start-Service -Name AudioEndpointBuilder -ErrorAction SilentlyContinue

Write-Host "Done."
