# Run in an x86 MSVC developer shell. No game installation is required.
Set-StrictMode -Version 2.0
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$output = Join-Path ([IO.Path]::GetTempPath()) ("studio-merge-" + [guid]::NewGuid().ToString('N'))
New-Item -Path $output -ItemType Directory | Out-Null

Push-Location -LiteralPath $root
try {
    foreach ($client in 'hl', 'dmc', 'ricochet') {
        $prefix = if ($client -eq 'hl') { '' } else { "$client/" }
        $defines = @(switch ($client) {
            'hl'       { '/DHL_DLL', '/DCLIENT_WEAPONS' }
            'dmc'      { '/DDMC_BUILD' }
            'ricochet' { '/Iricochet' }
        })
        $includes = @("/I$($prefix)cl_dll", "/I$($prefix)dlls", "/I$($prefix)pm_shared",
                      '/Icommon', '/Ipublic', '/Iengine', '/Iutils/vgui/include', '/Igame_shared', '/Iexternal')
        $sources = @('tests/studio_bone_merge_test.cpp', "$($prefix)cl_dll/StudioModelRenderer.cpp",
                     "$($prefix)cl_dll/studio_util.cpp")
        $exe = Join-Path $output "$client.exe"
        $link = @('/link', '/OPT:REF', '/INCREMENTAL:NO')
        if ($client -ne 'dmc') { $link += '/DELAYLOAD:vgui.dll' }

        Write-Host "Testing $client"
        # The original SDK's console callbacks take char * for format strings.
        & cl.exe /nologo /std:c++20 /Zc:strictStrings- /O2 /MT /EHsc /Gy /DWIN32 /D_WINDOWS /DCLIENT_DLL /DNDEBUG @defines @includes @sources "/Fo$output\" "/Fe$exe" utils/vgui/lib/win32_vc16/vgui.lib delayimp.lib @link
        if ($LASTEXITCODE -ne 0) { throw "Failed to build the $client merge test." }
        & $exe
        if ($LASTEXITCODE -ne 0) { throw "$client merge test failed with exit code $LASTEXITCODE." }
    }
}
finally {
    Pop-Location
    $path = (Resolve-Path -LiteralPath $output).Path
    if ($path -eq $output -and (Split-Path -Leaf $path) -match '^studio-merge-[a-f0-9]{32}$') {
        Remove-Item -LiteralPath $path -Recurse -Force
    }
}
