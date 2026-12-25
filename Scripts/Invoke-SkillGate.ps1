<#
.SYNOPSIS
    PreToolUse hook: interrupts the first edit per session to a file type that has a skill, and the
    first run of a measuring script, unless that skill was already loaded. As a PostToolUse hook on
    Claude Code's Skill tool it records the load.

.DESCRIPTION
    A skill's description is matched against the task, not the file being edited or the script being
    run. This hook fires on the action itself: the first matching edit or run in a session is denied
    with "load skill X, then retry"; the retry and every later one pass.

    It interrupts; it does not prove a load. The marker records the denial, so a retry without
    loading the skill also passes. A load signal is used only to pre-create the marker: Claude
    Code's Skill tool runs this script as a PostToolUse hook, so a call after the load is never
    denied. Codex loads a skill by reading its file, which raises no event, so it keeps the one
    denial; a missed signal falls back to the same, never to blocking every call.

    Fails open: a missing session id, unparseable input, an unwritable marker or any error allows
    the call. The marker is created with CreateNew, so concurrent calls yield one denial.

    Reads the hook JSON on stdin from either host:
      Claude Code  Edit/Write          tool_input.file_path
      Claude Code  Bash/PowerShell     tool_input.command
      Claude Code  Skill (PostToolUse) tool_input.skill, "<plugin>:<skill>" for a plugin skill
      Codex        apply_patch         tool_input.command (every "*** ... File:" line)

    Only running a measuring script counts. Naming one in a search or a git command must pass
    without spending the session's one denial, and so must its -? help and -SelfTest.

    Not covered: edits made through a shell; a measuring script started through a variable, a
    job, cmd or another script; any command in Codex, whose hooks have no `if` filter, so the gate would add
    a pwsh start to every shell call.

    $SkillFileSets is the single list of file patterns. The Claude config repeats each one as an
    Edit(...) and a Write(...) `if` rule, and -SelfTest fails when the two drift apart.
    $SkillScriptSets lists the measuring scripts; the config holds one broad `*.ps1` rule per shell.

.PARAMETER SelfTest
    Run the decision and command-reading cases, the script-list check, the concurrent-marker case
    and the hook-config checks, then exit.

.HOW TO INVOKE
    Registered in .claude/settings.json and .codex/hooks.json; not run by hand.
    pwsh -File Scripts/Invoke-SkillGate.ps1 -SelfTest
#>

[CmdletBinding()]
param(
    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path $PSScriptRoot -Parent
$markerRoot = Join-Path ([IO.Path]::GetTempPath()) 'stratchess-skill-gate'

# Claude permission-rule patterns, used verbatim as the config's `if` rules. They resolve against
# the session's working directory, hence the `**/` prefixes: a session started in a subdirectory
# or another worktree still matches.
$script:SkillFileSets = [ordered]@{
    'write-powershell'   = @('**/*.ps1')
    'writing-for-agents' = @('**/CLAUDE.md', '**/AGENTS.md', '**/.claude/skills/**', '**/.agents/skills/**',
                             '**/.claude/agents/**', '**/.codex/agents/**')
}

# Scripts whose run needs the skill: those that time something or play games.
$script:SkillScriptSets = [ordered]@{
    'measure-strength' = @('Compare-Bench', 'Compare-BenchLinux', 'Compare-WallClock', 'Measure-CpuProfile',
                           'Measure-UciLatency', 'Run-Bench', 'Run-EloMatch', 'Run-UciEloCalibration',
                           'Start-StrengthLab')
}
$script:ShellRules = @('Bash(*.ps1*)', 'PowerShell(*.ps1*)')

function ConvertTo-PathRegex {
    param([Parameter(Mandatory)][string]$Pattern)

    $rx = [regex]::Escape($Pattern)
    $rx = $rx.Replace('\*\*/', '(?:.*/)?').Replace('/\*\*', '/.*').Replace('\*', '[^/]*')
    return "^$rx$"
}

function Get-Field {
    param($Object, [Parameter(Mandatory)][string]$Name)

    if ($null -eq $Object) { return $null }
    $prop = $Object.PSObject.Properties[$Name]
    if ($prop) { return $prop.Value }
    return $null
}

function Get-EditedPath {
    param([Parameter(Mandatory)]$ToolInput)

    $found = @()
    $value = Get-Field $ToolInput 'file_path'
    if ($value -is [string] -and $value) { $found += $value }
    $patch = Get-Field $ToolInput 'command'
    if ($patch -is [string]) {
        $rx = '(?m)^\*\*\* (?:Update File|Add File|Delete File|Move to): (.+?)\s*$'
        foreach ($m in [regex]::Matches($patch, $rx)) { $found += $m.Groups[1].Value }
    }
    return $found
}

# Index of the parenthesis closing the one before $Start, or the text's end.
function Find-ClosingParen {
    param([Parameter(Mandatory)][string]$Source, [Parameter(Mandatory)][int]$Start)

    $depth = 1
    for ($i = $Start; $i -lt $Source.Length; $i++) {
        if ($Source[$i] -eq '(') { $depth++ }
        elseif ($Source[$i] -eq ')') { $depth--; if ($depth -eq 0) { return $i } }
    }
    return $Source.Length
}

# Each simple command in a Bash text as one array of words, quotes removed. Comments and heredoc
# bodies are skipped; the commands inside $(...) follow as commands of their own.
function Get-BashCommand {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Source)

    $lf = [char]10
    $commands = [System.Collections.Generic.List[string[]]]::new()
    $words = [System.Collections.Generic.List[string]]::new()
    $word = [System.Text.StringBuilder]::new()
    $nested = [System.Collections.Generic.List[string]]::new()
    $heredocs = [System.Collections.Generic.Queue[string]]::new()
    $endWord = { if ($word.Length -gt 0) { $words.Add($word.ToString()); $null = $word.Clear() } }
    $endCommand = { & $endWord; if ($words.Count -gt 0) { $commands.Add($words.ToArray()); $words.Clear() } }

    $text = $Source.Replace("`r`n", "`n")
    for ($i = 0; $i -lt $text.Length; $i++) {
        $c = $text[$i]
        $next = if ($i + 1 -lt $text.Length) { $text[$i + 1] } else { [char]0 }
        if ($c -eq '\') {
            if ($next -ne $lf) { $null = $word.Append($next) }
            $i++
        }
        elseif ($c -eq "'") {
            $close = $text.IndexOf("'", $i + 1)
            if ($close -lt 0) { $close = $text.Length }
            $null = $word.Append($text, $i + 1, $close - $i - 1)
            $i = $close
        }
        elseif ($c -eq '"') {
            for ($i++; $i -lt $text.Length -and $text[$i] -ne '"'; $i++) {
                if ($text[$i] -eq '\' -and $i + 1 -lt $text.Length -and $text[$i + 1] -in '"', '\', '$') { $i++ }
                elseif ($text[$i] -eq '$' -and $i + 1 -lt $text.Length -and $text[$i + 1] -eq '(') {
                    $close = Find-ClosingParen -Source $text -Start ($i + 2)
                    $nested.Add($text.Substring($i + 2, $close - $i - 2))
                    $i = $close
                    continue
                }
                $null = $word.Append($text[$i])
            }
        }
        elseif ($c -in '$', '<', '>' -and $next -eq '(') {
            $close = Find-ClosingParen -Source $text -Start ($i + 2)
            $nested.Add($text.Substring($i + 2, $close - $i - 2))
            $null = $word.Append($c)
            $i = $close
        }
        elseif ($c -eq '(' -and $word.Length -gt 0 -and $word[$word.Length - 1] -eq '=') {
            # An array assignment holds data, not commands.
            $i = Find-ClosingParen -Source $text -Start ($i + 1)
        }
        elseif ($c -eq '#' -and $word.Length -eq 0) {
            while ($i + 1 -lt $text.Length -and $text[$i + 1] -ne $lf) { $i++ }
        }
        elseif ($c -eq '<' -and $next -eq '<') {
            $tag = [regex]::new('\G<<(?!<)-?[ \t]*(["'']?)([^\s"'';|&<>()]+)\1').Match($text, $i)
            if ($tag.Success) { $heredocs.Enqueue($tag.Groups[2].Value); $i += $tag.Length - 1 }
            else { $i += 2 }
        }
        elseif ($c -eq '>') {
            & $endWord
            $null = $word.Append($c)
            if ($next -eq '&') { $i++ }
        }
        elseif ($c -eq $lf) {
            & $endCommand
            while ($heredocs.Count -gt 0) {
                $body = [regex]::new('(?m)^\t*' + [regex]::Escape($heredocs.Dequeue()) + '$').Match($text, $i + 1)
                $i = if ($body.Success) { $body.Index + $body.Length } else { $text.Length }
            }
        }
        elseif ([char]::IsWhiteSpace($c)) { & $endWord }
        elseif ($c -in ';', '|', '&', '(', ')', [char]96) { & $endCommand }
        else { $null = $word.Append($c) }
    }
    & $endCommand
    foreach ($command in $commands) { , $command }
    foreach ($inner in $nested) { Get-BashCommand -Source $inner }
}

# The same for a PowerShell text, from PowerShell's own parser.
function Get-PowerShellCommand {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Source)

    $ast = [System.Management.Automation.Language.Parser]::ParseInput($Source, [ref]$null, [ref]$null)
    foreach ($call in $ast.FindAll({ param($node) $node -is [System.Management.Automation.Language.CommandAst] }, $true)) {
        $callWords = @(foreach ($element in $call.CommandElements) {
                if ($element -is [System.Management.Automation.Language.CommandParameterAst]) {
                    "-$($element.ParameterName)"
                    if ($element.Argument) { $element.Argument.Extent.Text }
                }
                elseif ($element.PSObject.Properties['Value']) { [string]$element.Value }
                elseif ($element -is [System.Management.Automation.Language.ArrayLiteralAst] -or
                    $element -is [System.Management.Automation.Language.ArrayExpressionAst]) {
                    $element.FindAll({ param($node) $node -is [System.Management.Automation.Language.StringConstantExpressionAst] }, $true) |
                        ForEach-Object Value
                }
                elseif ($element -is [System.Management.Automation.Language.ParenExpressionAst]) {
                    # (Join-Path $root 'Scripts\X.ps1') stands for the script its last string names.
                    $strings = @($element.FindAll({ param($node) $node.PSObject.Properties['Value'] -and $node.Value -is [string] }, $true))
                    if ($strings.Count -gt 0) { $strings[-1].Value } else { $element.Extent.Text }
                }
                else { $element.Extent.Text }
            })
        , [string[]]$callWords
    }
}

# The base name of the .ps1 a command runs, or nothing. A -? or -SelfTest call does not count.
function Get-CommandScript {
    param([Parameter(Mandatory)][AllowEmptyCollection()][AllowEmptyString()][string[]]$Words)

    # Shell keywords, prefix commands with their options, and assignments come before the program.
    $at = 0
    while ($at -lt $Words.Count -and
        $Words[$at] -match '^(?:then|do|else|if|while|until|!|\{|time|timeout|nohup|nice|env|exec|stdbuf|winpty|\w+=.*|-.*|\d+[smh]?)$') { $at++ }
    if ($at -ge $Words.Count) { return }
    $program = ($Words[$at] -split '[\\/]')[-1] -replace '\.exe$', ''
    $rest = @($Words | Select-Object -Skip ($at + 1))

    if ($program -match '^([\w-]+)\.ps1$') {
        $script = $Matches[1]
        if (@($rest | Where-Object { $_ -match '^-(?:\?|SelfTest)(?::|$)' }).Count -eq 0) { $script }
    }
    elseif ($program -in 'bash', 'sh') {
        for ($i = 0; $i -lt $rest.Count - 1; $i++) {
            if ($rest[$i] -cmatch '^-\w*c$') { Get-RunScript -CommandLine $rest[$i + 1] -Shell 'Bash'; return }
        }
    }
    elseif ($program -in 'Start-Process', 'saps', 'start') {
        $shellAt = @($rest | Where-Object { $_ -match '(?:^|[\\/])(?:pwsh|powershell)(?:\.exe)?$' })
        if ($shellAt.Count -eq 0) { return }
        # The started shell's words follow -ArgumentList, or the shell itself when that is left out.
        $from = 0
        while ($from -lt $rest.Count -and $rest[$from] -notin '-ArgumentList', '-Args') { $from++ }
        if ($from -eq $rest.Count) { $from = [array]::IndexOf($rest, $shellAt[0]) }
        # One string can hold every argument, with its own quotes around a path.
        $started = @(foreach ($argument in @($rest | Select-Object -Skip ($from + 1))) {
                if ($argument -like '-* *') { [regex]::Matches($argument, '"[^"]*"|[^\s"]+') | ForEach-Object { $_.Value.Trim('"') } }
                else { $argument.Trim('"') }
            })
        Get-CommandScript -Words (@('pwsh') + $started)
    }
    elseif ($program -in 'pwsh', 'powershell') {
        for ($i = 0; $i -lt $rest.Count; $i++) {
            if ($rest[$i] -in '-Command', '-c') {
                Get-RunScript -CommandLine (@($rest | Select-Object -Skip ($i + 1)) -join ' ') -Shell 'PowerShell'
                return
            }
            if ($rest[$i] -in '-ExecutionPolicy', '-ep', '-ex', '-exec', '-WorkingDirectory', '-wd', '-WindowStyle', '-w',
                '-OutputFormat', '-o', '-InputFormat', '-ConfigurationName', '-SettingsFile') { $i++; continue }
            if ($rest[$i] -like '-*') { continue }
            # The value of -File, or a bare path: only a script can run from here.
            if ($rest[$i] -like '*.ps1') { Get-CommandScript -Words @($rest | Select-Object -Skip $i) }
            return
        }
    }
}

# The base names of the .ps1 scripts a shell command runs.
function Get-RunScript {
    param(
        [Parameter(Mandatory)][AllowEmptyString()][string]$CommandLine,
        [Parameter(Mandatory)][ValidateSet('Bash', 'PowerShell')][string]$Shell
    )

    $found = @(if ($Shell -eq 'Bash') { Get-BashCommand -Source $CommandLine } else { Get-PowerShellCommand -Source $CommandLine })
    foreach ($words in $found) { Get-CommandScript -Words $words }
}

# Repo-relative with forward slashes, or $null for a path outside the repository.
function Get-RepoRelativePath {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$Base,
        [Parameter(Mandatory)][string]$Root
    )

    $full = [IO.Path]::GetFullPath($Path, $Base)
    $rel = [IO.Path]::GetRelativePath($Root, $full)
    if ($rel -eq '.' -or $rel.StartsWith('..') -or [IO.Path]::IsPathRooted($rel)) { return $null }
    return $rel.Replace('\', '/')
}

# True only for the call that creates the marker: CreateNew is atomic create-if-absent.
function New-GateMarker {
    param(
        [Parameter(Mandatory)][string]$Directory,
        [Parameter(Mandatory)][string]$Session,
        [Parameter(Mandatory)][string]$Skill
    )

    $safeSession = $Session -replace '[^A-Za-z0-9_-]', '_'
    try {
        $null = [IO.Directory]::CreateDirectory($Directory)
        [IO.File]::Open((Join-Path $Directory "$safeSession.$Skill"), [IO.FileMode]::CreateNew).Dispose()
        return $true
    }
    catch {
        return $false
    }
}

# The hook's stdout: deny JSON, or '' to allow. Every failure allows.
function Get-GateOutput {
    param(
        [AllowEmptyString()][string]$Json,
        [Parameter(Mandatory)][string]$Root,
        [Parameter(Mandatory)][string]$MarkerDir
    )

    try {
        $hook = $Json | ConvertFrom-Json
        $session = Get-Field $hook 'session_id'
        $toolInput = Get-Field $hook 'tool_input'
        if (-not ($session -is [string] -and $session) -or $null -eq $toolInput) { return '' }
        # A loaded skill disarms its gate. Plugin skills arrive as "<plugin>:<skill>".
        if ((Get-Field $hook 'tool_name') -eq 'Skill') {
            $loaded = Get-Field $toolInput 'skill'
            if ($loaded -is [string] -and $loaded) {
                $loaded = ($loaded -split ':')[-1]
                if ($script:SkillFileSets.Contains($loaded) -or $script:SkillScriptSets.Contains($loaded)) {
                    $null = New-GateMarker -Directory $MarkerDir -Session $session -Skill $loaded
                }
            }
            return ''
        }
        $hits = [ordered]@{}
        $toolName = Get-Field $hook 'tool_name'
        if ($toolName -in 'Bash', 'PowerShell') {
            $commandLine = Get-Field $toolInput 'command'
            if (-not ($commandLine -is [string])) { return '' }
            foreach ($ran in @(Get-RunScript -CommandLine $commandLine -Shell $toolName)) {
                foreach ($skill in $script:SkillScriptSets.Keys) {
                    if (-not $hits.Contains($skill) -and $script:SkillScriptSets[$skill] -contains $ran) {
                        $hits[$skill] = "running $ran.ps1"
                    }
                }
            }
        }
        else {
            $cwd = Get-Field $hook 'cwd'
            if (-not ($cwd -is [string] -and $cwd)) { $cwd = $Root }
            foreach ($edited in @(Get-EditedPath $toolInput)) {
                $rel = Get-RepoRelativePath -Path $edited -Base $cwd -Root $Root
                if (-not $rel) { continue }
                foreach ($skill in $script:SkillFileSets.Keys) {
                    if ($hits.Contains($skill)) { continue }
                    foreach ($pattern in $script:SkillFileSets[$skill]) {
                        if ($rel -match (ConvertTo-PathRegex $pattern)) { $hits[$skill] = "editing $rel"; break }
                    }
                }
            }
        }

        $due = @(foreach ($skill in $hits.Keys) {
                if (New-GateMarker -Directory $MarkerDir -Session $session -Skill $skill) { $skill }
            })
        if ($due.Count -eq 0) { return '' }

        $asks = @(foreach ($skill in $due) { 'load skill `{0}` before {1}' -f $skill, $hits[$skill] })
        $reason = 'Skill gate: ' + ($asks -join '; ') +
            ', then retry. The gate fires once per skill per session.'
        $decision = @{
            hookSpecificOutput = @{
                hookEventName            = 'PreToolUse'
                permissionDecision       = 'deny'
                permissionDecisionReason = $reason
            }
        }
        return ($decision | ConvertTo-Json -Compress -Depth 3)
    }
    catch {
        return ''
    }
}

# ---------------------------------------------------------------------------
# Self-test
# ---------------------------------------------------------------------------
if ($SelfTest) {
    $failed = 0
    $testDir = Join-Path ([IO.Path]::GetTempPath()) "skill-gate-selftest-$([guid]::NewGuid())"
    $ps1Abs = Join-Path $repoRoot 'Scripts\Run-Tests.ps1'
    $outside = Join-Path ([IO.Path]::GetTempPath()) 'elsewhere\tool.ps1'

    function New-HookJson {
        param([string]$Session, [string]$Tool, [hashtable]$ToolInput)
        $hookEvent = if ($Tool -eq 'Skill') { 'PostToolUse' } else { 'PreToolUse' }
        $hook = [ordered]@{ hook_event_name = $hookEvent; cwd = $repoRoot; tool_name = $Tool; tool_input = $ToolInput }
        if ($Session) { $hook.session_id = $Session }
        return ($hook | ConvertTo-Json -Depth 5)
    }

    $patchOne = "*** Begin Patch`n*** Update File: Docs/Workflow.md`n@@`n-a`n+b`n*** Add File: Scripts/New-Thing.ps1`n+x`n*** End Patch"
    $patchTwo = "*** Begin Patch`n*** Update File: CLAUDE.md`n@@`n-a`n+b`n*** Update File: Scripts/Run-Tests.ps1`n@@`n-a`n+b`n*** End Patch"

    $cases = @(
        @{ Name = 'Claude Edit, absolute .ps1 -> write-powershell';  Json = (New-HookJson 's1' 'Edit' @{ file_path = $ps1Abs });                                 Expect = @('write-powershell') }
        @{ Name = 'FALSIFY: same session again -> allowed';          Json = (New-HookJson 's1' 'Edit' @{ file_path = $ps1Abs });                                 Expect = @() }
        @{ Name = 'Claude Write, new .ps1 -> write-powershell';      Json = (New-HookJson 's12' 'Write' @{ file_path = 'Scripts/New-Thing.ps1'; content = 'x' });  Expect = @('write-powershell') }
        @{ Name = 'Claude Write, new SKILL.md -> writing-for-agents'; Json = (New-HookJson 's2' 'Write' @{ file_path = '.claude/skills/new/SKILL.md'; content = 'x' }); Expect = @('writing-for-agents') }
        @{ Name = 'skill reference file -> writing-for-agents';      Json = (New-HookJson 's3' 'Edit' @{ file_path = '.claude/skills/write-powershell/reference/traps.md' }); Expect = @('writing-for-agents') }
        @{ Name = 'nested CLAUDE.md -> writing-for-agents';          Json = (New-HookJson 's4' 'Edit' @{ file_path = 'StratEngine/CLAUDE.md' });                 Expect = @('writing-for-agents') }
        @{ Name = 'Docs/agents is not .claude/agents -> allowed';    Json = (New-HookJson 's5' 'Edit' @{ file_path = 'Docs/agents/simplify.md' });               Expect = @() }
        @{ Name = 'plain doc -> allowed';                            Json = (New-HookJson 's6' 'Edit' @{ file_path = 'Docs/Workflow.md' });                      Expect = @() }
        @{ Name = 'Codex patch, one of two files -> write-powershell'; Json = (New-HookJson 's7' 'apply_patch' @{ command = $patchOne });                        Expect = @('write-powershell') }
        @{ Name = 'Codex patch, two skills at once';                 Json = (New-HookJson 's8' 'apply_patch' @{ command = $patchTwo });                          Expect = @('write-powershell', 'writing-for-agents') }
        @{ Name = 'path outside the repo -> allowed';                Json = (New-HookJson 's10' 'Edit' @{ file_path = $outside });                               Expect = @() }
        @{ Name = 'no session id -> allowed';                        Json = (New-HookJson '' 'Edit' @{ file_path = $ps1Abs });                                   Expect = @() }
        @{ Name = 'malformed JSON -> allowed';                       Json = '{not json';                                                                          Expect = @() }
        @{ Name = 'unwritable marker dir -> allowed';                Json = (New-HookJson 's11' 'Edit' @{ file_path = $ps1Abs }); MarkerDir = $ps1Abs;             Expect = @() }
        @{ Name = 'Skill load write-powershell -> allowed';          Json = (New-HookJson 's13' 'Skill' @{ skill = 'write-powershell' });                        Expect = @() }
        @{ Name = 'FALSIFY: .ps1 edit after the load -> allowed';    Json = (New-HookJson 's13' 'Edit' @{ file_path = $ps1Abs });                                 Expect = @() }
        @{ Name = 'plugin-prefixed load -> allowed';                 Json = (New-HookJson 's14' 'Skill' @{ skill = 'some-plugin:writing-for-agents' });          Expect = @() }
        @{ Name = 'CLAUDE.md edit after the plugin load -> allowed'; Json = (New-HookJson 's14' 'Edit' @{ file_path = 'CLAUDE.md' });                            Expect = @() }
        @{ Name = 'unrelated skill load -> gate stays armed';        Json = (New-HookJson 's15' 'Skill' @{ skill = 'tdd' });                                     Expect = @() }
        @{ Name = '.ps1 edit after unrelated load -> write-powershell'; Json = (New-HookJson 's15' 'Edit' @{ file_path = $ps1Abs });                             Expect = @('write-powershell') }
        @{ Name = 'Bash pwsh -File run -> measure-strength';         Json = (New-HookJson 's16' 'Bash' @{ command = 'pwsh -ExecutionPolicy Bypass -File C:/repo/Scripts/Run-Bench.ps1 -Rounds 3' }); Expect = @('measure-strength') }
        @{ Name = 'FALSIFY: the retry -> allowed';                   Json = (New-HookJson 's16' 'Bash' @{ command = 'pwsh -File C:/repo/Scripts/Run-Bench.ps1' }); Expect = @() }
        @{ Name = 'PowerShell run -> measure-strength';              Json = (New-HookJson 's17' 'PowerShell' @{ command = '$r = & .\Scripts\Run-EloMatch.ps1 -Sprt Gain' }); Expect = @('measure-strength') }
        @{ Name = 'a search for the name -> allowed';                Json = (New-HookJson 's18' 'Bash' @{ command = 'grep -nE "Run-Bench.ps1|Run-EloMatch.ps1" Docs/Workflow.md' }); Expect = @() }
        @{ Name = 'FALSIFY: the search left the gate armed';         Json = (New-HookJson 's18' 'Bash' @{ command = 'pwsh -File Scripts/Run-Bench.ps1' }); Expect = @('measure-strength') }
        @{ Name = 'Skill load measure-strength -> allowed';          Json = (New-HookJson 's19' 'Skill' @{ skill = 'measure-strength' }); Expect = @() }
        @{ Name = 'FALSIFY: a run after the load -> allowed';        Json = (New-HookJson 's19' 'Bash' @{ command = 'pwsh -File Scripts/Run-Bench.ps1' }); Expect = @() }
        @{ Name = 'shell call without a command -> allowed';         Json = (New-HookJson 's20' 'Bash' @{ description = 'x' }); Expect = @() }
    )

    foreach ($c in $cases) {
        $dir = if ($c.ContainsKey('MarkerDir')) { $c.MarkerDir } else { $testDir }
        $out = Get-GateOutput -Json $c.Json -Root $repoRoot -MarkerDir $dir
        $got = @()
        if ($out) {
            $reason = ($out | ConvertFrom-Json).hookSpecificOutput.permissionDecisionReason
            $got = @([regex]::Matches($reason, '`([a-z-]+)`') | ForEach-Object { $_.Groups[1].Value })
        }
        if ((@($got | Sort-Object) -join ',') -eq (@($c.Expect | Sort-Object) -join ',')) {
            Write-Host "  PASS  $($c.Name)"
        }
        else {
            Write-Host "  FAIL  $($c.Name): denied [$($got -join ', ')], expected [$($c.Expect -join ', ')]"
            $failed++
        }
    }

    $bench = 'Scripts/Run-Bench.ps1'
    $runCases = @(
        @{ Name = 'Bash: quoted path with a space';   Line = 'pwsh -NoProfile -File "C:/my repo/Scripts/Run-Bench.ps1" -Rounds 3'; Expect = 'Run-Bench' }
        @{ Name = 'Bash: options, no -File';          Line = "pwsh -NoProfile -ExecutionPolicy Bypass $bench"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: full pwsh path';             Line = ('"C:/Program Files/PowerShell/7/pwsh.exe" -File ' + $bench); Expect = 'Run-Bench' }
        @{ Name = 'Bash: path from $(...)';           Line = 'pwsh -File "$(git rev-parse --show-toplevel)/Scripts/Run-Bench.ps1"'; Expect = 'Run-Bench' }
        @{ Name = 'Bash: -Command string';            Line = 'pwsh -Command "& ./Scripts/Run-Bench.ps1 -Rounds 1"'; Expect = 'Run-Bench' }
        @{ Name = 'Bash: -Command, unquoted';         Line = "pwsh -Command ./$bench"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: bash -lc';                   Line = "bash -lc 'pwsh -File $bench'"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: after a build';              Line = "./build.ps1 main && pwsh -File $bench"; Expect = 'build,Run-Bench' }
        @{ Name = 'Bash: behind timeout';             Line = "timeout -k 5 900 pwsh -File $bench 2>&1 | tail -5"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: in a loop';                  Line = "for i in 1 2; do pwsh -File $bench; done"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: line continuation';          Line = "pwsh -File \`n  $bench"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: after an apostrophe comment'; Line = "# don't forget`npwsh -File $bench`necho 'done'"; Expect = 'Run-Bench' }
        @{ Name = 'Bash: after a heredoc';            Line = "cat > x <<'EOF'`ntext`nEOF`npwsh -File $bench"; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: bare path';            Line = '.\Scripts\Run-Bench.ps1'; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: call operator, assigned'; Line = '$out=& "C:\my repo\Scripts\Run-Bench.ps1" -Rounds 3'; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: Start-Process list';   Line = "Start-Process pwsh -ArgumentList '-NoProfile','-File','$bench' -NoNewWindow"; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: Start-Process string'; Line = "Start-Process -FilePath pwsh -ArgumentList '-File $bench -Rounds 3'"; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: Start-Process, options first'; Line = ('Start-Process -FilePath "pwsh.exe" -WindowStyle Hidden -RedirectStandardOutput o.txt -ArgumentList "-NoProfile","-File","' + $bench + '"'); Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: Start-Process, inner quotes'; Line = "Start-Process pwsh -ArgumentList '-File `"C:\my repo\Scripts\Run-Bench.ps1`"'"; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: call through Join-Path'; Line = '& (Join-Path $repo ''Scripts\Run-Bench.ps1'') -Rounds 3'; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: -File through Join-Path'; Line = 'pwsh -exec bypass -File (Join-Path $PWD "Scripts/Run-Bench.ps1")'; Expect = 'Run-Bench' }
        @{ Name = 'Bash: redirect without a space';   Line = "pwsh -File $bench>out.txt 2>&1"; Expect = 'Run-Bench' }
        @{ Name = 'PowerShell: comment naming -?';    Line = "pwsh -File $bench # see -?"; Expect = 'Run-Bench' }
        @{ Name = 'FALSIFY Bash: grep -c, not -Command'; Line = 'grep -c "Run-Bench.ps1" Docs/Workflow.md'; Expect = '' }
        @{ Name = 'FALSIFY Bash: escaped alternation'; Line = 'grep -E Run-Bench.ps1\|Run-EloMatch.ps1 x'; Expect = '' }
        @{ Name = 'FALSIFY Bash: assignment';         Line = ('X=' + $bench + '; ls $X'); Expect = '' }
        @{ Name = 'FALSIFY Bash: git add, brace list'; Line = 'git add Scripts/{Run-Bench.ps1,Run-EloMatch.ps1}'; Expect = '' }
        @{ Name = 'FALSIFY Bash: commit message';     Line = 'git commit -m "Fix; Run-Bench.ps1 rounds"'; Expect = '' }
        @{ Name = 'FALSIFY Bash: heredoc body';       Line = "cat > x.md <<'EOF'`npwsh -File $bench`nEOF"; Expect = '' }
        @{ Name = 'FALSIFY Bash: heredoc in $(...)';  Line = ('git commit -m "$(cat <<''EOF''' + "`nRun-Bench.ps1 don't`nEOF`n)" + '"'); Expect = '' }
        @{ Name = 'FALSIFY Bash: comment';            Line = "# pwsh -File $bench`nls"; Expect = '' }
        @{ Name = 'FALSIFY Bash: process substitution'; Line = "diff <(git show HEAD:$bench) $bench"; Expect = '' }
        @{ Name = 'FALSIFY Bash: array of names';     Line = "files=($bench Scripts/Run-EloMatch.ps1); ls"; Expect = '' }
        @{ Name = 'FALSIFY Bash: command -v';         Line = "command -v $bench"; Expect = '' }
        @{ Name = 'FALSIFY Bash: self-test, redirected'; Line = "pwsh -File $bench -SelfTest>o.txt"; Expect = '' }
        @{ Name = 'FALSIFY PowerShell: Test-Path';    Line = 'Test-Path (Join-Path $PWD "Scripts/Run-Bench.ps1")'; Expect = '' }
        @{ Name = 'FALSIFY Bash: test -f';            Line = "test -f $bench"; Expect = '' }
        @{ Name = 'FALSIFY Bash: quoted help switch'; Line = "pwsh -File $bench '-?'"; Expect = '' }
        @{ Name = 'FALSIFY Bash: self-test';          Line = 'pwsh -File Scripts/Compare-Bench.ps1 -SelfTest'; Expect = '' }
        @{ Name = 'FALSIFY Bash: argument to another'; Line = "pwsh -File Scripts/Test-ScriptTraps.ps1 -Path $bench"; Expect = 'Test-ScriptTraps' }
        @{ Name = 'FALSIFY PowerShell: path as data'; Line = ('$p = "' + $bench + '"; $all = @("' + $bench + '")'); Expect = '' }
        @{ Name = 'FALSIFY PowerShell: method argument'; Line = "[IO.File]::ReadAllText('$bench')"; Expect = '' }
        @{ Name = 'FALSIFY PowerShell: piped string'; Line = "'$bench' | Get-Item"; Expect = '' }
        @{ Name = 'FALSIFY PowerShell: here-string';  Line = "git commit -m @'`nDon't`nRun-Bench.ps1 rounds`n'@"; Expect = '' }
        @{ Name = 'FALSIFY PowerShell: help';         Line = ".\$bench -?"; Expect = '' }
    )
    foreach ($c in $runCases) {
        $got = @(Get-RunScript -CommandLine $c.Line -Shell (@('Bash', 'PowerShell')[[int]($c.Name -match 'PowerShell:')])) -join ','
        if ($got -eq $c.Expect) { Write-Host "  PASS  run: $($c.Name)" }
        else { Write-Host "  FAIL  run: $($c.Name): got [$got], expected [$($c.Expect)]"; $failed++ }
    }

    # Every listed script exists, and every script that announces quiet windows is listed.
    $gated = @($script:SkillScriptSets.Values | ForEach-Object { $_ })
    $gone = @($gated | Where-Object { -not (Test-Path -LiteralPath (Join-Path $PSScriptRoot "$_.ps1")) })
    $quietUsers = @(Get-ChildItem -LiteralPath $PSScriptRoot -Filter '*.ps1' |
            Where-Object { Select-String -LiteralPath $_.FullName -Pattern '^\. \(Join-Path \$PSScriptRoot ''QuietWindow\.ps1''\)' -Quiet } |
            ForEach-Object BaseName)
    $ungated = @($quietUsers | Where-Object { $gated -notcontains $_ })
    if ($quietUsers.Count -gt 0 -and $gone.Count -eq 0 -and $ungated.Count -eq 0) {
        Write-Host "  PASS  measuring scripts: $($gated.Count) exist, all $($quietUsers.Count) quiet-window scripts gated"
    }
    else {
        Write-Host "  FAIL  measuring scripts: missing [$($gone -join ', ')], ungated [$($ungated -join ', ')], quiet-window users $($quietUsers.Count)"
        $failed++
    }

    # Concurrent matching edits in one session: exactly one call may create the marker.
    $markerDef = ${function:New-GateMarker}.ToString()
    $created = @(1..8 | ForEach-Object -ThrottleLimit 8 -Parallel {
            ${function:New-GateMarker} = $using:markerDef
            New-GateMarker -Directory $using:testDir -Session 'parallel' -Skill 'write-powershell'
        } | Where-Object { $_ })
    if ($created.Count -eq 1) { Write-Host '  PASS  8 concurrent markers -> one denial' }
    else { Write-Host "  FAIL  8 concurrent markers -> $($created.Count) denials, expected 1"; $failed++ }

    # The Claude config must carry an Edit and a Write rule for every pattern, the shell rules, and
    # no other.
    $claude = Get-Content -LiteralPath (Join-Path $repoRoot '.claude/settings.json') -Raw | ConvertFrom-Json
    $rules = @(foreach ($group in @($claude.hooks.PreToolUse)) {
            foreach ($h in @($group.hooks)) {
                if ((@($h.args) -join ' ') -like '*Invoke-SkillGate.ps1*') { $h.if }
            }
        })
    $wanted = @(foreach ($pattern in @($script:SkillFileSets.Values | ForEach-Object { $_ })) {
            "Edit($pattern)"; "Write($pattern)"
        }) + $script:ShellRules
    $missing = @($wanted | Where-Object { $rules -notcontains $_ })
    $extra = @($rules | Where-Object { $wanted -notcontains $_ })
    if ($missing.Count -eq 0 -and $extra.Count -eq 0) {
        Write-Host "  PASS  .claude/settings.json covers all $($wanted.Count) rules"
    }
    else {
        Write-Host "  FAIL  .claude/settings.json: missing [$($missing -join ', ')], extra [$($extra -join ', ')]"
        $failed++
    }

    $loadHooked = @(foreach ($group in @($claude.hooks.PostToolUse)) {
            if ($group.matcher -eq 'Skill') {
                @($group.hooks) | Where-Object { (@($_.args) -join ' ') -like '*Invoke-SkillGate.ps1*' }
            }
        })
    if ($loadHooked.Count -eq 1) { Write-Host '  PASS  .claude/settings.json runs the gate after Skill' }
    else { Write-Host "  FAIL  .claude/settings.json: $($loadHooked.Count) gate hooks after Skill, expected 1"; $failed++ }
    $codex = Get-Content -LiteralPath (Join-Path $repoRoot '.codex/hooks.json') -Raw | ConvertFrom-Json
    $codexHooked = @(foreach ($group in @($codex.hooks.PreToolUse)) {
            if ($group.matcher -eq 'apply_patch') {
                @($group.hooks) | Where-Object { $_.command -like '*Invoke-SkillGate.ps1*' }
            }
        })
    if ($codexHooked.Count -eq 1) { Write-Host '  PASS  .codex/hooks.json runs the gate on apply_patch' }
    else { Write-Host "  FAIL  .codex/hooks.json: $($codexHooked.Count) gate hooks on apply_patch, expected 1"; $failed++ }

    Remove-Item -LiteralPath $testDir -Recurse -Force -ErrorAction SilentlyContinue
    if ($failed) { Write-Host "Invoke-SkillGate self-test: $failed FAILED"; exit 1 }
    Write-Host 'Invoke-SkillGate self-test: all passed'
    exit 0
}

# ---------------------------------------------------------------------------
# Hook
# ---------------------------------------------------------------------------
try {
    $reader = [IO.StreamReader]::new([Console]::OpenStandardInput(), [Text.UTF8Encoding]::new($false))
    $out = Get-GateOutput -Json $reader.ReadToEnd() -Root $repoRoot -MarkerDir $markerRoot
    if ($out) { [Console]::Out.Write($out) }
}
catch {
    # Fail open: a broken gate must never stop a call.
}
exit 0
