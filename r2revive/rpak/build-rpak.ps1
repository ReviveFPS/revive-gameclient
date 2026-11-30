# Builds r2revive_gameplay.rpak (Revive's kit icons as a UI image atlas) into the R2Revive.Gameplay mod.
#
#   powershell -ExecutionPolicy Bypass -File r2revive\rpak\build-rpak.ps1
#
# Icons: built by KitIcon.cs (FromArt) from our artwork in r2revive\rpak\icons\ in the stock kit icon style: the
# stock tile plate, our figure pale with a halo, our accents in the stock salmon, 128x128. The tile's shape and frame
# come from the game's loadout button, so the artwork's own plate and edge are dropped.
#
# Needs (in %LOCALAPPDATA%\Programs, see r2revive\README.md "Kit icons"):
#   rsx\rsx_nogui.exe      r-ex/rsx 2.4.1: extracts the stock menu atlas once (for the button mask copied in step 2)
#   texconv\texconv.exe    microsoft/DirectXTex: PNG to DDS
#   repak\RePak.exe        r-ex/RePak 1.4.0: builds the rpak
# and Titanfall 2 at its default EA path (or -GameDir).
#
# The stock atlas is written to <workspace>\gamefiles\extracted\rsx\menu.png (gitignored: EA's art stays out of
# the repos). Intermediate files go to r2revive\rpak\build (gitignored). Only the finished rpak is committed.

param(
    [string]$GameDir = 'C:\Program Files\EA Games\Titanfall2',
    [string]$Tools = (Join-Path $env:LOCALAPPDATA 'Programs')
)

$ErrorActionPreference = 'Stop'

$here = $PSScriptRoot
$r2revive = Split-Path $here -Parent                       # R2Revive\r2revive
$workspace = Split-Path (Split-Path $r2revive -Parent) -Parent
$build = Join-Path $here 'build'
$assets = Join-Path $build 'assets'
$modPaks = Join-Path $r2revive 'mods\R2Revive.Gameplay\paks' # at the mod root, beside mod.json: Northstar reads <mod>\paks
$pakName = 'r2revive_gameplay'

$rsx = Join-Path $Tools 'rsx\rsx_nogui.exe'
$texconv = Join-Path $Tools 'texconv\texconv.exe'
$repak = Join-Path $Tools 'repak\RePak.exe'
foreach ($tool in $rsx, $texconv, $repak) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "Missing tool: $tool (see r2revive\README.md, Kit icons)" }
}

# 1. The stock menu atlas (once).
$menuAtlas = Join-Path $workspace 'gamefiles\extracted\rsx\menu.png'
if (-not (Test-Path -LiteralPath $menuAtlas)) {
    $paks = Join-Path $GameDir 'r2\paks\Win64'
    $export = Join-Path $build 'rsx-export'
    Write-Host "Extracting the stock menu atlas from $paks ..."
    New-Item -ItemType Directory -Force $build | Out-Null
    Push-Location $build # RSX writes rsx_cache_db.bin into the current folder
    try {
        & $rsx -nogui -nocachedb -export --exporttypes uimg --exportdir $export (Join-Path $paks 'ui(11).rpak') | Out-Null
    } finally { Pop-Location }
    $exported = Join-Path $export 'ui_image_atlas\menu.png'
    if (-not (Test-Path -LiteralPath $exported)) { throw "RSX did not export $exported" }
    New-Item -ItemType Directory -Force (Split-Path $menuAtlas -Parent) | Out-Null
    Copy-Item -LiteralPath $exported -Destination $menuAtlas
}

# 2. Lay out the atlas, 160x128:
#    - the Pilot Hunter icon at (0,0), its right edge column repeated twice so sampling at that edge does not blend in
#      the empty pixels beside it;
#    - at (131,1) a copy of the stock menu atlas's 27x27 cell for rui/borders/menu_border_button (the white tile mask
#      the loadout buttons draw every icon with; its 25x25 image sits in that cell). The loadout button's icon element
#      samples both images from one atlas, so an icon on our atlas needs this copy on our atlas too. Northstar.dll
#      (primedev/r2revive/uimgpairs.cpp) pairs our icon with it through its name, rui/r2revive/pair/<stock path>.
#      The cell's place comes from the stock atlas's UV block (image 0: u0 0.09295654, v0 0.9928337 of 8192x4256 =
#      texel centres 761.5, 4225.5, spanning 26 texels).
New-Item -ItemType Directory -Force (Join-Path $assets 'rui') | Out-Null
Add-Type -TypeDefinition (Get-Content -Raw (Join-Path $here 'KitIcon.cs')) -ReferencedAssemblies System.Drawing
Add-Type -AssemblyName System.Drawing

# Pilot Hunter from icons\pilot_hunter_art.png (1165x1163): the crosshair ring fitted to Titan Hunter's, and the
# helmet (the white shape at art pixel 480,260) scaled to 80% towards the neck (550,365) so the pilot reads less
# cartoonish (user's choice, 2026-11-30).
$iconPng = Join-Path $build 'pilot_hunter.png'
[KitIcon]::FromArt($menuAtlas, (Join-Path $here 'icons\pilot_hunter_art.png'), $iconPng, $true, 480, 260, 550, 365, 0.80)

$atlasW = 160
$atlasH = 128
$maskX = 131
$maskY = 1
$png = Join-Path $assets 'rui\r2revive_kits.png'
$icon = [System.Drawing.Bitmap]::FromFile($iconPng)
$menu = [System.Drawing.Bitmap]::FromFile($menuAtlas)
$atlas = New-Object System.Drawing.Bitmap $atlasW, $atlasH, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
try {
    if ($icon.Width -ne 128 -or $icon.Height -ne 128) { throw "$iconPng must be 128x128 (is $($icon.Width)x$($icon.Height))" }
    for ($y = 0; $y -lt 128; $y++) {
        for ($x = 0; $x -lt 128; $x++) { $atlas.SetPixel($x, $y, $icon.GetPixel($x, $y)) }
        $edge = $icon.GetPixel(127, $y)
        $atlas.SetPixel(128, $y, $edge)
        $atlas.SetPixel(129, $y, $edge)
    }
    for ($y = 0; $y -lt 27; $y++) {
        for ($x = 0; $x -lt 27; $x++) { $atlas.SetPixel($maskX + $x, $maskY + $y, $menu.GetPixel(761 + $x, 4225 + $y)) }
    }
    $atlas.Save($png, [System.Drawing.Imaging.ImageFormat]::Png)
} finally {
    $icon.Dispose(); $menu.Dispose(); $atlas.Dispose()
}

# 3. PNG to DDS: BC7 sRGB, like the stock UI atlases (engine texture format 13 in the menu atlas's header), one mip
#    (UI atlases are drawn near their size and cannot stream). -srgb marks input and output as sRGB so texconv does
#    not convert the colours; -bc x is BC7's most exhaustive search (a few ring pixels next to the blue plate still
#    shift a little). An uncompressed RGBA atlas (format 32) loaded and was found by name but drew nothing.
& $texconv -nologo -y -f BC7_UNORM_SRGB -srgb -m 1 -bc x -o (Join-Path $assets 'rui') $png | Out-Null
if ($LASTEXITCODE -ne 0) { throw "texconv failed ($LASTEXITCODE)" }

# 4. RePak map: one UI image atlas (its texture comes from assets\rui\r2revive_kits.dds).
#    Image paths are what script asks for, e.g. $"rui/r2revive/kits/pilot_hunter".
$map = [ordered]@{
    version = 7
    name = $pakName
    assetsDir = 'assets'
    outputDir = 'out'
    keepDevOnly = $true
    files = @(
        [ordered]@{
            _type = 'uimg'
            _path = 'rui/atlas/r2revive_kits'
            atlas = 'rui/r2revive_kits'
            # The mask's rectangle runs between texel centres like the stock one (start +0.5, size cell - 1).
            # Pair copies come FIRST: the engine draws a border image as a 9-slice frame from a per-image record that
            # an atlas keeps for its first N images (the stock atlases put their borders first). RePak cannot write
            # those records, so Northstar.dll gives our atlas the stock mask's record at runtime, for image 0.
            images = @(
                [ordered]@{ path = 'rui/r2revive/pair/rui/borders/menu_border_button'; width = 26; height = 26; posX = $maskX + 0.5; posY = $maskY + 0.5 }
                [ordered]@{ path = 'rui/r2revive/kits/pilot_hunter'; width = 128; height = 128; posX = 0; posY = 0 }
            )
        }
    )
}
$mapFile = Join-Path $build "$pakName.json"
[System.IO.File]::WriteAllText($mapFile, ($map | ConvertTo-Json -Depth 6), (New-Object System.Text.UTF8Encoding $false))

# 5. Build and copy into the mod (RePak wants its output folder to exist).
New-Item -ItemType Directory -Force (Join-Path $build 'out') | Out-Null
Push-Location $build
try {
    & $repak $mapFile
    if ($LASTEXITCODE -ne 0) { throw "RePak failed ($LASTEXITCODE)" }
} finally { Pop-Location }

$built = Join-Path $build "out\$pakName.rpak"
if (-not (Test-Path -LiteralPath $built)) { throw "RePak did not write $built" }

# 6. Texture array size 0, as in the stock UI atlases. RePak writes the DDS's array size (1); stock atlas textures carry
#    0 at that header byte (texture header: guid, name, u16 width, height, depth, format, u32 data size, u8
#    compression, optional streamed mips, array size). The pak is uncompressed (compressLevel 0), so the header is
#    found by its bytes: width, height, depth 0, format 13 (BC7 sRGB), data size (1 byte per pixel in BC7),
#    compression 0, 0 streamed, array size 1.
$pak = [System.IO.File]::ReadAllBytes($built)
$dataSize = $atlasW * $atlasH
[byte[]]$header = ($atlasW -band 0xFF), ($atlasW -shr 8), ($atlasH -band 0xFF), ($atlasH -shr 8), 0x00, 0x00, 0x0D, 0x00,
    ($dataSize -band 0xFF), (($dataSize -shr 8) -band 0xFF), (($dataSize -shr 16) -band 0xFF), ($dataSize -shr 24), 0x00, 0x00, 0x01
$found = @()
for ($i = 0; $i -le $pak.Length - $header.Length; $i++) {
    $match = $true
    for ($j = 0; $j -lt $header.Length; $j++) {
        if ($pak[$i + $j] -ne $header[$j]) { $match = $false; break }
    }
    if ($match) { $found += $i }
}
if ($found.Count -ne 1) { throw "Expected one texture header to patch in $built, found $($found.Count)" }
$pak[$found[0] + $header.Length - 1] = 0

# 7. Image records: 8 bytes each (u32 key, u16 flags, u16 name offset), right after the images' sizes (u16 width,
#    height each). RePak 1.4.0 writes the name offset into the flags field and leaves the offset 0; the engine takes
#    that field as the image's draw flags (engine 0xfb960, byte +4; stock kit icons and borders have 0). Move it.
$images = $map.files[0].images
[byte[]]$sizes = foreach ($image in $images) { $image.width -band 0xFF; $image.width -shr 8; $image.height -band 0xFF; $image.height -shr 8 }
$found = @()
for ($i = 0; $i -le $pak.Length - $sizes.Length; $i++) {
    $match = $true
    for ($j = 0; $j -lt $sizes.Length; $j++) {
        if ($pak[$i + $j] -ne $sizes[$j]) { $match = $false; break }
    }
    if ($match) { $found += $i }
}
if ($found.Count -ne 1) { throw "Expected one image size block in $built, found $($found.Count)" }
for ($n = 0; $n -lt $images.Count; $n++) {
    $r = $found[0] + $sizes.Length + 8 * $n
    if ($pak[$r + 6] -ne 0 -or $pak[$r + 7] -ne 0) { throw "Image record $n in $built already has a name offset (a fixed RePak?): check before patching" }
    $pak[$r + 6] = $pak[$r + 4]; $pak[$r + 7] = $pak[$r + 5]
    $pak[$r + 4] = 0; $pak[$r + 5] = 0
}
[System.IO.File]::WriteAllBytes($built, $pak)
New-Item -ItemType Directory -Force $modPaks | Out-Null
Copy-Item -LiteralPath $built -Destination (Join-Path $modPaks "$pakName.rpak") -Force
Write-Host "Wrote $(Join-Path $modPaks "$pakName.rpak") ($((Get-Item $built).Length) bytes)"
