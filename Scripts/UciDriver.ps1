<#
.SYNOPSIS
    Shared fixed-depth UCI driver, dot-sourced by Run-Bench.ps1,
    Compare-SearchEquivalence.ps1 and Compare-SearchProfile.ps1 so they cannot drift in
    how they request a search, decide it completed, and shut an engine down.

.NOTES
    No param() block: this is a library, not a script. Dot-source it as
    `. (Join-Path $PSScriptRoot 'UciDriver.ps1')`, the way build.ps1 and
    Get-BuildArtifact.ps1 take BuildFreshness.ps1.

    Test-UciDriver.ps1 -SelfTest covers this file, driving it against FakeUciEngine.ps1
    rather than a real engine. Validate-PrePR.ps1 runs that self-test when this file
    changes; the link is its $SelfTestCoverers entry, since a dot-sourced library has no
    param() block of its own to hang a -SelfTest switch on. Adding one is not the fix:
    Run-Bench.ps1 dot-sources this file above its own self-test block, so a $SelfTest
    parameter here would overwrite the caller's and silently turn `Run-Bench.ps1
    -SelfTest` into a no-op.
#>

Set-StrictMode -Version Latest

function Test-UciFixedDepthComplete {
    <#
        True when a transcript completed the requested depth with a best move. An early
        bestmove -- a search stopped, aborted or ended short -- is not a measurement.
    #>
    param(
        [Parameter(Mandatory)][AllowEmptyString()][string]$Output,
        [Parameter(Mandatory)][int]$SearchDepth
    )

    $lines = @($Output -split "`r?`n" | ForEach-Object { $_.Trim() })
    $reachedDepth = @($lines | Where-Object { $_ -match "^info depth $SearchDepth\b" }).Count -gt 0
    $hasBestMove  = @($lines | Where-Object { $_ -match '^bestmove \S+' }).Count -gt 0
    return $reachedDepth -and $hasBestMove
}

function ConvertFrom-UciOptionList {
    <#
        Name=Value strings into the setoption requests they make, in the order given. An entry may
        hold several, comma-separated: 'pwsh -File' binds '-UciOption A=1,B=2' as one string, and
        no tuning value contains a comma. Throws on
        an entry without '=', an empty name or value, Threads (the caller's own parameter), or a
        name given twice: a typo must not quietly measure the default arm. Wrap the call in @().
    #>
    param([AllowEmptyCollection()][string[]]$Option = @())

    $parsed = [System.Collections.Generic.List[object]]::new()
    $optionNames = [System.Collections.Generic.HashSet[string]]::new([System.StringComparer]::OrdinalIgnoreCase)
    # $null is no entry: an empty list that went through a pipeline arrives as $null.
    foreach ($entry in @($Option | Where-Object { $null -ne $_ } | ForEach-Object { $_ -split ',' })) {
        if ($entry -notmatch '^\s*([^=\s][^=]*?)\s*=\s*(\S.*?)\s*$') {
            throw "UCI option '$entry' is not Name=Value."
        }
        $optionName = $Matches[1]
        $optionValue = $Matches[2]
        if ($optionName -ieq 'Threads') { throw "UCI option 'Threads' is set by -Threads, not -UciOption." }
        if (-not $optionNames.Add($optionName)) { throw "UCI option '$optionName' is given twice." }
        $parsed.Add([pscustomobject]@{ Name = $optionName; Value = $optionValue })
    }
    return $parsed.ToArray()
}

function Format-UciOptionList {
    # One line for a run header: 'Name=Value Name=Value', or '(default)'.
    param([AllowEmptyCollection()][object[]]$Option = @())

    if ($Option.Count -eq 0) { return '(default)' }
    return (@($Option | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ' ')
}

function Invoke-UciFixedDepthSearch {
    <#
        One fixed-depth search in a fresh engine process, so no transposition-table state
        carries over between positions. Returns the raw transcript, and throws unless the
        engine completed -SearchDepth with a best move; interpreting it is the caller's job.

        Stdin stays open until the engine has answered, and stdout is read line-by-line
        while stderr drains asynchronously. That avoids both the queued-quit race --
        batching `quit` behind `go` loses the pending-stop race -- and pipe back-pressure
        deadlocks.
    #>
    param(
        [Parameter(Mandatory)][string]$ExePath,
        [Parameter(Mandatory)][string]$WorkDir,
        # Everything after 'position ': 'startpos' or 'fen <fen>', either with 'moves ...'.
        [Parameter(Mandatory)][string]$Position,
        [Parameter(Mandatory)][ValidateRange(1, 1000)][int]$SearchDepth,
        [Parameter(Mandatory)][ValidateRange(1, 1024)][int]$Threads,
        # Names the search in every failure message.
        [Parameter(Mandatory)][string]$Description,
        # Wall clock for the whole exchange, search and shutdown together. Only the
        # self-test lowers it, so that a timeout case costs seconds rather than ten minutes.
        [ValidateRange(1, 3600000)][int]$TimeoutMs = 600000,
        # The engine's command line. Empty is how a GUI launches it (Test-StandaloneExe.ps1).
        [AllowEmptyString()][string]$Arguments = 'uci',
        # Name=Value tuning options (ConvertFrom-UciOptionList), sent after Threads and before
        # position. Each must come back as the engine's 'info string <Name> <Value>' acceptance
        # echo, or the search is refused: a rejected or unknown option would otherwise measure the
        # default arm. Only search-tuning options echo, so Hash or MultiPV cannot be passed here.
        [AllowEmptyCollection()][string[]]$UciOption = @()
    )

    $requestedOptions = @(ConvertFrom-UciOptionList -Option $UciOption)
    $commands = @(
        'uci'
        'isready'
        # The engine loads tables from a syzygy folder beside its exe unasked, which would change the
        # result unnoticed. An empty value would mean that folder too; older builds ignore the option.
        'setoption name SyzygyPath value none'
        "setoption name Threads value $Threads"
        $requestedOptions | ForEach-Object { "setoption name $($_.Name) value $($_.Value)" }
        "position $Position"
        "go depth $SearchDepth"
    )
    $timeoutLabel = "$([math]::Round($TimeoutMs / 1000, 2))s"

    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName               = $ExePath
    $psi.Arguments              = $Arguments
    $psi.WorkingDirectory       = $WorkDir
    $psi.RedirectStandardInput  = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError  = $true
    $psi.UseShellExecute        = $false

    $proc = [System.Diagnostics.Process]::Start($psi)
    $stderrTask = $proc.StandardError.ReadToEndAsync()
    $out = [System.Text.StringBuilder]::new()
    $timer = [System.Diagnostics.Stopwatch]::StartNew()

    function Get-UciFailureMessage {
        param([Parameter(Mandatory)][string]$Reason)

        if (-not $proc.HasExited) {
            $proc.Kill()
            $proc.WaitForExit()
        }
        # Waits for end of stream, not for the process: any child still holding the
        # engine's stderr handle keeps this blocked. A real engine has none.
        $stderr = $stderrTask.GetAwaiter().GetResult()
        return "$Reason`nEngine stderr:`n$stderr`nEngine output:`n$out"
    }

    try {
        foreach ($command in $commands) {
            $proc.StandardInput.WriteLine($command)
        }
        $proc.StandardInput.Flush()

        $gotBestMove = $false
        while (-not $gotBestMove) {
            $remaining = $TimeoutMs - [int]$timer.ElapsedMilliseconds
            if ($remaining -le 0) {
                throw (Get-UciFailureMessage "Engine did not finish within $timeoutLabel (depth $SearchDepth): $Description")
            }

            $lineTask = $proc.StandardOutput.ReadLineAsync()
            if (-not $lineTask.Wait($remaining)) {
                throw (Get-UciFailureMessage "Engine did not finish within $timeoutLabel (depth $SearchDepth): $Description")
            }
            $line = $lineTask.GetAwaiter().GetResult()
            if ($null -eq $line) { break }
            [void]$out.AppendLine($line)
            if ($line -match '^bestmove \S+') { $gotBestMove = $true }
        }

        if (-not $gotBestMove) {
            throw (Get-UciFailureMessage "Engine exited before bestmove (depth $SearchDepth): $Description")
        }

        $proc.StandardInput.WriteLine('quit')
        $proc.StandardInput.Flush()
        $proc.StandardInput.Close()

        $remaining = $TimeoutMs - [int]$timer.ElapsedMilliseconds
        if ($remaining -le 0 -or -not $proc.WaitForExit($remaining)) {
            throw (Get-UciFailureMessage "Engine did not exit within $timeoutLabel after bestmove (depth $SearchDepth): $Description")
        }

        [void]$out.Append($proc.StandardOutput.ReadToEnd())
        if ($proc.ExitCode -ne 0) {
            throw (Get-UciFailureMessage "Engine exited with code $($proc.ExitCode) (depth $SearchDepth): $Description")
        }
        $transcript = $out.ToString()
        if (-not (Test-UciFixedDepthComplete -Output $transcript -SearchDepth $SearchDepth)) {
            throw (Get-UciFailureMessage "Fixed-depth search did not complete depth $($SearchDepth): $Description")
        }
        $echoed = @($transcript -split "`r?`n" | ForEach-Object { $_.Trim() })
        foreach ($requested in $requestedOptions) {
            if ($echoed -cnotcontains "info string $($requested.Name) $($requested.Value)") {
                throw (Get-UciFailureMessage ("Engine did not accept UCI option $($requested.Name)=$($requested.Value)" +
                    " (no 'info string $($requested.Name) $($requested.Value)' echo): $Description"))
            }
        }
        return $transcript
    }
    finally {
        if (-not $proc.HasExited) {
            $proc.Kill()
            $proc.WaitForExit()
        }
        $proc.Dispose()
    }
}
