<#
  Builds two MSIX packages of FluidoDJ:
    FluidoDJ-<v>-x64-store.msix  unsigned, to upload to Partner Center (the Store signs it)
    FluidoDJ-<v>-x64.msix        signed with a throw-away self-signed certificate, to sideload

  The certificate's public part (.cer) is written next to the package: Windows only
  installs the MSIX after that certificate is trusted ("Trusted People" store).
#>
param(
    # Folder with FluidoDJ.exe and the files that go with it (see release.yml).
    [Parameter(Mandatory)] [string] $AppDir,
    [Parameter(Mandatory)] [string] $Version,      # major.minor.patch
    [Parameter(Mandatory)] [string] $OutDir,
    [string] $Icon = "$PSScriptRoot\..\resources\icon\FluidoDJ.png",
    # Simpler drawing of the icon for the small logos (44 and 50 px).
    [string] $SmallIcon = "$PSScriptRoot\..\resources\icon\FluidoDJSmall.png",
    # Identity reserved for the app in Partner Center (Product identity, Store ID 9MWMQDD4XTHV,
    # reserved 2026-12-01).
    [string] $PackageName = '2036Mendoza.FluidoDJ',
    [string] $Publisher = 'CN=CEBE635E-D12C-469E-86DC-97E11F901971'
)

$ErrorActionPreference = 'Stop'
$msixVersion = "$Version.0"

$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64" -Directory |
       Where-Object { Test-Path "$($_.FullName)\makeappx.exe" } | Sort-Object Name -Descending | Select-Object -First 1
if (-not $sdk) { throw 'Windows SDK (makeappx.exe) not found' }
$makeappx = "$($sdk.FullName)\makeappx.exe"
$signtool = "$($sdk.FullName)\signtool.exe"

$work = Join-Path $(if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { $env:TEMP }) 'msix'
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item "$work\Assets" -ItemType Directory | Out-Null
New-Item $OutDir -ItemType Directory -Force | Out-Null
Copy-Item (Join-Path $AppDir '*') $work  # exe, DLLs, CLAP encoder, vocal models
foreach ($file in "EULA.md", "THIRD-PARTY-NOTICES.md") { Copy-Item "$PSScriptRoot\..\$file" "$work\$file" }

# Logos from the app icon: the simpler drawing for the small ones.
Add-Type -AssemblyName System.Drawing
$big = [System.Drawing.Image]::FromFile((Resolve-Path $Icon))
$small = [System.Drawing.Image]::FromFile((Resolve-Path $SmallIcon))
foreach ($logo in @{ 'Square44x44Logo' = 44; 'Square150x150Logo' = 150; 'StoreLogo' = 50 }.GetEnumerator()) {
    $size = $logo.Value
    $source = if ($size -le 64) { $small } else { $big }
    $bitmap = New-Object System.Drawing.Bitmap $size, $size
    $g = [System.Drawing.Graphics]::FromImage($bitmap)
    $g.InterpolationMode = 'HighQualityBicubic'
    $g.SmoothingMode = 'HighQuality'
    $g.DrawImage($source, 0, 0, $size, $size)
    $g.Dispose()
    $bitmap.Save("$work\Assets\$($logo.Key).png", [System.Drawing.Imaging.ImageFormat]::Png)
    $bitmap.Dispose()
}
$big.Dispose()
$small.Dispose()

@"
<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
         xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
         xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
         IgnorableNamespaces="uap rescap">
  <Identity Name="$PackageName" Publisher="$Publisher" Version="$msixVersion" ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>FluidoDJ</DisplayName>
    <PublisherDisplayName>Mendoza</PublisherDisplayName>
    <Logo>Assets\StoreLogo.png</Logo>
  </Properties>
  <Dependencies>
    <TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.17763.0" MaxVersionTested="10.0.26100.0" />
  </Dependencies>
  <Resources>
    <Resource Language="en-us" />
    <Resource Language="es" />
  </Resources>
  <Applications>
    <Application Id="FluidoDJ" Executable="FluidoDJ.exe" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName="FluidoDJ" Description="DJ mixing software with two decks"
                          BackgroundColor="transparent"
                          Square150x150Logo="Assets\Square150x150Logo.png"
                          Square44x44Logo="Assets\Square44x44Logo.png" />
    </Application>
  </Applications>
  <Capabilities>
    <Capability Name="internetClient" />
    <rescap:Capability Name="runFullTrust" />
  </Capabilities>
</Package>
"@ | Set-Content "$work\AppxManifest.xml" -Encoding utf8

$msix = Join-Path $OutDir "FluidoDJ-$Version-x64.msix"
& $makeappx pack /d $work /p $msix /o
if ($LASTEXITCODE -ne 0) { throw 'makeappx failed' }

# Unsigned copy for Partner Center: the Store signs the package itself.
$store = Join-Path $OutDir "FluidoDJ-$Version-x64-store.msix"
Copy-Item $msix $store -Force
Write-Host "Created $store"

# Self-signed code-signing certificate (subject must equal the manifest's Publisher).
$cert = New-SelfSignedCertificate -Type Custom -Subject $Publisher -KeyUsage DigitalSignature `
    -FriendlyName 'FluidoDJ MSIX' -CertStoreLocation 'Cert:\CurrentUser\My' -KeyExportPolicy Exportable `
    -NotAfter (Get-Date).AddYears(3) `
    -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
$password = ConvertTo-SecureString -String ([guid]::NewGuid().ToString()) -AsPlainText -Force
$pfx = Join-Path $work 'sign.pfx'
Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $password | Out-Null
Export-Certificate -Cert $cert -FilePath (Join-Path $OutDir 'FluidoDJ-signing-certificate.cer') | Out-Null

$plain = [System.Net.NetworkCredential]::new('', $password).Password
& $signtool sign /fd SHA256 /f $pfx /p $plain $msix
if ($LASTEXITCODE -ne 0) { throw 'signtool failed' }

Remove-Item $cert.PSPath
Remove-Item $pfx
Write-Host "Created $msix"
