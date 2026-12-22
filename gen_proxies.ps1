param([string]$OutDir = "C:\Users\Stany\Gemini\ds4bt2usb")

function Generate-Proxy([string]$DllBase, [switch]$IncludeOrdinalOnly) {
    $sysPath = Join-Path "C:\Windows\System32" "$DllBase.dll"
    $fs = [System.IO.File]::OpenRead($sysPath)
    $br = New-Object System.IO.BinaryReader($fs)
    try {
        $fs.Position = 0x3C; $pe = $br.ReadInt32()
        $fs.Position = $pe + 4 + 2; $nsec = $br.ReadUInt16()
        $fs.Position = $pe + 20; $optsz = $br.ReadUInt16()
        $opt = $pe + 24; $fs.Position = $opt + 112
        $expRva = $br.ReadUInt32()
        $secs = @(); $fs.Position = $opt + $optsz
        for ($i = 0; $i -lt $nsec; $i++) {
            $null = $br.ReadBytes(8); $vs = $br.ReadUInt32(); $va = $br.ReadUInt32()
            $rs = $br.ReadUInt32(); $rp = $br.ReadUInt32(); $null = $br.ReadBytes(16)
            $secs += [pscustomobject]@{ VA = $va; VS = $vs; RP = $rp; RS = $rs }
        }
        function R2O([uint32]$r) {
            foreach ($sc in $secs) {
                if ($r -ge $sc.VA -and $r -lt ($sc.VA + [Math]::Max($sc.VS, $sc.RS))) {
                    return [int64]($r - $sc.VA + $sc.RP)
                }
            }
            return -1
        }
        function RS([int64]$o) {
            $fs.Position = $o
            $l = New-Object System.Collections.Generic.List[byte]
            while (($b = $br.ReadByte()) -ne 0) { $l.Add($b) }
            return [Text.Encoding]::ASCII.GetString($l.ToArray())
        }

        $o = R2O $expRva
        $fs.Position = $o + 16
        $ordBase = $br.ReadUInt32()
        $nFuncs = $br.ReadUInt32()
        $nNames = $br.ReadUInt32()
        $addrFuncs = $br.ReadUInt32()
        $addrNames = $br.ReadUInt32()
        $addrNameOrds = $br.ReadUInt32()

        $byOrd = @{}
        $no = R2O $addrNames; $oo = R2O $addrNameOrds
        for ($i = 0; $i -lt $nNames; $i++) {
            $fs.Position = $no + $i * 4; $fr = $br.ReadUInt32()
            $fs.Position = $oo + $i * 2; $oi = $br.ReadUInt16()
            $byOrd[$ordBase + $oi] = RS (R2O $fr)
        }

        $entries = @()
        for ($k = 0; $k -lt $nFuncs; $k++) {
            $ord = $ordBase + $k
            $fs.Position = (R2O $addrFuncs) + $k * 4; $fnRva = $br.ReadUInt32()
            if ($fnRva -eq 0) { continue }
            if ($byOrd.ContainsKey($ord)) {
                $nm = $byOrd[$ord]
                if ($nm -eq "DllMain") { continue }
                $entries += [pscustomobject]@{ Ord = $ord; Name = $nm; IsOrdOnly = $false; Sym = $nm }
            } elseif ($IncludeOrdinalOnly) {
                $entries += [pscustomobject]@{ Ord = $ord; Name = "Ordinal_$ord"; IsOrdOnly = $true; Sym = "ord_$ord" }
            }
        }
    } finally {
        $br.Close(); $fs.Close()
    }

    $proxyDir = Join-Path $OutDir "proxies"
    if (-not (Test-Path $proxyDir)) { New-Item -ItemType Directory -Path $proxyDir | Out-Null }

    $def = New-Object System.Collections.Generic.List[string]
    $def.Add("LIBRARY $DllBase")
    $def.Add("EXPORTS")
    foreach ($e in $entries) {
        if ($e.IsOrdOnly) {
            $def.Add("    $($e.Name) = stub_${DllBase}_$($e.Sym) @$($e.Ord) NONAME")
        } else {
            $def.Add("    $($e.Name) = stub_${DllBase}_$($e.Sym) @$($e.Ord)")
        }
    }
    [System.IO.File]::WriteAllLines((Join-Path $proxyDir "$DllBase.def"), $def, [Text.Encoding]::ASCII)

    $asm = New-Object System.Collections.Generic.List[string]
    $asm.Add(".text")
    foreach ($e in $entries) {
        $asm.Add(".globl stub_${DllBase}_$($e.Sym)")
        $asm.Add("stub_${DllBase}_$($e.Sym):")
        $asm.Add("    jmp *p_${DllBase}_$($e.Sym)(%rip)")
    }
    [System.IO.File]::WriteAllLines((Join-Path $proxyDir "${DllBase}_stubs.S"), $asm, [Text.Encoding]::ASCII)

    $c = New-Object System.Collections.Generic.List[string]
    $c.Add('#include "../ds4_proxy.h"')
    $c.Add("")
    foreach ($e in $entries) {
        $c.Add("FARPROC p_${DllBase}_$($e.Sym) = NULL;")
    }
    $c.Add("")
    $c.Add("static INIT_ONCE g_${DllBase}_once = INIT_ONCE_STATIC_INIT;")
    $c.Add("static HMODULE g_real_${DllBase} = NULL;")
    $c.Add("")
    $c.Add("static BOOL CALLBACK init_real_${DllBase}(PINIT_ONCE once, PVOID param, PVOID *ctx) {")
    $c.Add("    (void)once; (void)param; (void)ctx;")
    $c.Add("    WCHAR sysdir[MAX_PATH];")
    $c.Add("    UINT len = GetSystemDirectoryW(sysdir, MAX_PATH);")
    $c.Add("    if (len == 0 || len + 32 >= MAX_PATH) return FALSE;")
    $c.Add("    lstrcatW(sysdir, L`"\\$DllBase.dll`");")
    $c.Add("    g_real_${DllBase} = LoadLibraryW(sysdir);")
    $c.Add("    if (!g_real_${DllBase}) return FALSE;")
    foreach ($e in $entries) {
        if ($e.IsOrdOnly) {
            $c.Add("    p_${DllBase}_$($e.Sym) = GetProcAddress(g_real_${DllBase}, (LPCSTR)(uintptr_t)$($e.Ord));")
        } else {
            $c.Add("    p_${DllBase}_$($e.Sym) = GetProcAddress(g_real_${DllBase}, `"$($e.Name)`");")
        }
    }
    $c.Add("    return TRUE;")
    $c.Add("}")
    $c.Add("")
    $c.Add("void ds4_proxy_ensure_loaded(void) {")
    $c.Add("    InitOnceExecuteOnce(&g_${DllBase}_once, init_real_${DllBase}, NULL, NULL);")
    $c.Add("}")
    [System.IO.File]::WriteAllLines((Join-Path $proxyDir "${DllBase}_proxy.c"), $c, [Text.Encoding]::ASCII)

    Write-Host "Generated $DllBase proxy ($($entries.Count) exports)"
}

Generate-Proxy "winmm"
Generate-Proxy "version"
Generate-Proxy "dinput8"
Generate-Proxy "dsound"
Generate-Proxy "winhttp"
Generate-Proxy "xinput1_3" -IncludeOrdinalOnly
Generate-Proxy "xinput1_4" -IncludeOrdinalOnly
