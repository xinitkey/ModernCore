# Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent $PSScriptRoot
$bitmap = [System.Drawing.Bitmap]::new((Join-Path $root 'assets\sky\dragon.png'))
try {
    if ($bitmap.Width -ne 1536 -or $bitmap.Height -ne 1024) {
        throw 'The dragon rig requires a 1536 x 1024 texture.'
    }
    # Premultiply before filtering so transparent texels cannot create dark outlines.
    $rect = [System.Drawing.Rectangle]::new(0, 0, $bitmap.Width, $bitmap.Height)
    $bits = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly,
        [System.Drawing.Imaging.PixelFormat]::Format32bppPArgb)
    try {
        if ($bits.Stride -ne 4 * $bitmap.Width) { throw 'Unexpected dragon texture pitch.' }
        $pixels = [byte[]]::new($bits.Stride * $bitmap.Height)
        [System.Runtime.InteropServices.Marshal]::Copy($bits.Scan0, $pixels, 0, $pixels.Length)
        [System.IO.File]::WriteAllBytes((Join-Path $root 'build\dragon.bgra'), $pixels)
    } finally {
        $bitmap.UnlockBits($bits)
    }
} finally {
    $bitmap.Dispose()
}
