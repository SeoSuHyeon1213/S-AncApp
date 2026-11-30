<#
  작업본 지문(Get-WorkTreeFingerprint): 검사 로그와 검수 diff가 같은 소스 내용에서 나왔는지 묶는 값.
  HEAD 커밋 + 추적 파일의 HEAD 대비 diff + 미추적 파일(무시 규칙 적용, mailbox/ 제외)의 경로와 SHA-256 을 합쳐 SHA-256 을 낸다.
  mailbox/ 는 요청·검수 기록이 쓰이는 곳이라 제외한다. 그 밖의 파일(문서 포함)이 바뀌면 지문도 바뀐다.
  사용: . tools\harness\fingerprint.ps1; Get-WorkTreeFingerprint -Root D:\AncApp
#>
function Get-WorkTreeFingerprint([string]$Root) {
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $sb = New-Object System.Text.StringBuilder
    [void]$sb.AppendLine('HEAD ' + (& git -C $Root rev-parse HEAD))
    (& git -C $Root -c core.quotepath=false -c core.safecrlf=false diff HEAD --no-ext-diff --no-color -- . ':(exclude)mailbox') |
        ForEach-Object { [void]$sb.AppendLine($_) }
    $untracked = @(& git -C $Root -c core.quotepath=false ls-files --others --exclude-standard) | Where-Object { $_ -notmatch '^mailbox/' } | Sort-Object
    foreach ($u in $untracked) {
        $full = Join-Path $Root $u
        if (Test-Path -LiteralPath $full -PathType Leaf) { [void]$sb.AppendLine("U $u " + (Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash) }
    }
    $bytes = (New-Object System.Text.UTF8Encoding $false).GetBytes($sb.ToString())
    -join ($sha.ComputeHash($bytes) | ForEach-Object { $_.ToString('X2') })
}
