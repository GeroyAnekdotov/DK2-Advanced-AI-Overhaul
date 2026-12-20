# Created and maintained by GeroyAnekdotov.
# Copyright (c) 2026 GeroyAnekdotov.

<#
.SYNOPSIS
AAO project guard: keeps the scripts of this project from writing into a protected sibling folder or through links.
.DESCRIPTION
Dot-source this file, then call Assert-AaoNextPath with the project root and with every directory or file the script
creates, changes or deletes. The call throws when a path is the protected folder (the sibling directory
Advanced_AI_Overhaul beside this project, which holds an earlier, read-only line of AAO), lies inside it, or reaches
its location through a junction or symbolic link (any reparse point on the way is refused, so no writable location can
be shared with that folder). It reads file system attributes only and writes nothing.

The location is derived from this file's position, not from a fixed drive letter, so the guard stays correct when the
folders are moved together to another drive or computer.
#>

# <parent of this project>\Advanced_AI_Overhaul; $PSScriptRoot is this file's directory (tools) even when dot-sourced.
$script:AaoFrozenProject = [IO.Path]::GetFullPath(
    (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'Advanced_AI_Overhaul')).TrimEnd('\', '/')

function Test-AaoFrozenPath([string] $Path) {
    $full = [IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
    $frozen = $script:AaoFrozenProject
    return $full.Equals($frozen, [StringComparison]::OrdinalIgnoreCase) -or
        $full.StartsWith($frozen + '\', [StringComparison]::OrdinalIgnoreCase)
}

function Assert-AaoNextPath([string[]] $Path) {
    foreach ($entry in $Path) {
        if (-not $entry) { continue }
        $full = [IO.Path]::GetFullPath($entry)
        if (Test-AaoFrozenPath $full) {
            throw "Refused: '$full' is inside the frozen 0.1.x project ($script:AaoFrozenProject), which is read-only."
        }
        # No part of a written path may be a junction or symbolic link: its target could be the protected folder.
        $current = $full.TrimEnd('\', '/')
        while ($current -and $current -ne [IO.Path]::GetPathRoot($current).TrimEnd('\', '/')) {
            if (Test-Path -LiteralPath $current) {
                $item = Get-Item -LiteralPath $current -Force
                if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                    throw "Refused: '$current' is a junction or link; AAO Next shares no writable location."
                }
            }
            $current = Split-Path -Parent $current
        }
    }
}
