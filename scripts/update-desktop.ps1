#requires -Version 7.0
param(
    [Parameter(Mandatory=$true)][string]$PackageDirectory,
    [string]$ApplicationDirectory='',
    [ValidateRange(5,600)][int]$WaitSeconds=120,
    [string]$LocationSettings=''
)
$ErrorActionPreference='Stop'
$repoRoot=Split-Path -Parent $PSScriptRoot
if(-not $ApplicationDirectory){$ApplicationDirectory=Join-Path $repoRoot 'dist/Nocturne-desktop'}
$daily=(Get-Item -LiteralPath $ApplicationDirectory).FullName
$package=(Get-Item -LiteralPath $PackageDirectory).FullName
$exe=Join-Path $daily 'Nocturne.exe'
$client=Join-Path $package 'Nocturne.exe'
if($daily -eq $package -or -not(Test-Path -LiteralPath $exe) -or -not(Test-Path -LiteralPath $client)){
    throw '请选择已安装的夜航目录和独立、完整的新分发包。'
}
$lockPath=Join-Path ([IO.Path]::GetDirectoryName($daily)) ((Split-Path -Leaf $daily)+'.update.lock')
$updateLock=[IO.FileStream]::new($lockPath,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None,4096,[IO.FileOptions]::DeleteOnClose)
try {
if($LocationSettings -and $env:NOCTURNE_ALLOW_TEST_PROFILE -ne '1'){throw '隔离配置仅供显式启用的自动化测试使用。'}
[string[]]$extra=@()
if($LocationSettings){$extra=@('--test-profile','--location-settings',$LocationSettings)}
foreach($name in 'qt.conf','Qt6Core.dll','Qt6Network.dll','platforms/qwindows.dll'){
    if(-not(Test-Path -LiteralPath (Join-Path $package $name))){throw "分发包不完整：$name"}
}
$files=@(Get-ChildItem -LiteralPath $package -File -Recurse)
$hashes=@{}
foreach($file in $files){
    if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw '分发包不能包含链接。'}
    $hashes[[IO.Path]::GetRelativePath($package,$file.FullName)]=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
}
function Invoke-Client([string[]]$Arguments){
    $start=[Diagnostics.ProcessStartInfo]::new($client)
    $start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
    # DesktopControl emits UTF-8 JSON even when a hidden PowerShell host uses the system code page.
    $start.StandardOutputEncoding=[Text.UTF8Encoding]::new($false,$true)
    foreach($argument in ($Arguments+$extra)){$start.ArgumentList.Add($argument)}
    $process=[Diagnostics.Process]::Start($start)
    $output=$process.StandardOutput.ReadToEndAsync();$diagnostic=$process.StandardError.ReadToEndAsync()
    if(-not $process.WaitForExit(600000)){throw '后台辅助程序未在时限内完成；未强杀进程，未继续替换。'}
    $text=$output.GetAwaiter().GetResult()
    try{$value=$text|ConvertFrom-Json}catch{throw ('后台接口结果无效：'+$diagnostic.GetAwaiter().GetResult())}
    return $value
}
function Get-DailyGui {
    @(Get-CimInstance Win32_Process -Filter "Name='Nocturne.exe'" | Where-Object {
        $_.ExecutablePath -eq $exe -and $_.CommandLine -notmatch '(?:^|\s)--(?:mcp|control|backup-data|migrate-data|relocate-data-to|benchmark-[\w-]+)(?:\s|$)'
    })
}
function Copy-Verified([string]$Source,[string]$Destination,[string]$Expected){
    $parent=[IO.Path]::GetDirectoryName($Destination)
    if(-not(Test-Path -LiteralPath $parent)){New-Item -ItemType Directory -Path $parent|Out-Null}
    if(-not(Test-Path -LiteralPath $Destination) -or (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -ne $Expected){
        Copy-Item -LiteralPath $Source -Destination $Destination
    }
    if((Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash -ne $Expected){throw '程序文件校验失败。'}
}
$status=Invoke-Client @('--control','status')
if($status.ok){
    if([IO.Path]::GetFullPath($status.executable) -ne $exe){throw '后台接口对应其他应用路径，未操作。'}
    $gui=@(Get-DailyGui)
    if($gui.Count -ne 1 -or $gui[0].ProcessId -ne $status.pid){throw '后台接口与真实桌面进程不一致，未操作。'}
    $oldProcess=Get-Process -Id $status.pid
    $deadline=(Get-Date).AddSeconds($WaitSeconds)
    do{
        $saved=Invoke-Client @('--control','quit-for-update')
        if($saved.ok){break}
        if(-not $saved.retryable -or (Get-Date) -ge $deadline){throw ('未能安全保存退出：'+$saved.reason)}
        Start-Sleep -Milliseconds 500
    }while($true)
    if(-not $oldProcess.WaitForExit($WaitSeconds*1000)){throw '夜航尚未完成正常退出，未替换程序。'}
}elseif($status.code -ne 'not_running'){
    throw ('未能检查后台接口：'+$status.reason)
}elseif(@(Get-DailyGui).Count){
    throw '正在运行的旧版尚无后台接口；首次启用需正常退出旧版。未操作窗口或强杀进程。'
}
if(@(Get-DailyGui).Count){throw '桌面应用再次启动，未替换程序。'}
$archive=$null;$swapped=$false
try{
    $backup=Invoke-Client @('--backup-data')
    if(-not $backup.ok){throw ('资料备份失败：'+$backup.reason)}
    if($status.ok -and [IO.Path]::GetFullPath($backup.dataDirectory) -ne [IO.Path]::GetFullPath($status.dataDirectory)){
        throw '资料配置发生变化，未继续更新。'
    }
    $archiveParent=Join-Path ([IO.Path]::GetDirectoryName($daily)) '_archive'
    if(-not(Test-Path -LiteralPath $archiveParent)){New-Item -ItemType Directory -Path $archiveParent|Out-Null}
    $archive=Join-Path $archiveParent ('Nocturne-before-update-'+(Get-Date -Format 'yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N').Substring(0,8))
    New-Item -ItemType Directory -Path $archive|Out-Null
    foreach($file in Get-ChildItem -LiteralPath $daily -File -Recurse){
        if($file.Attributes -band [IO.FileAttributes]::ReparsePoint){throw '应用目录包含链接，未继续更新。'}
        if($file.FullName -eq $exe){continue}
        $relative=[IO.Path]::GetRelativePath($daily,$file.FullName)
        if($file.Extension -in '.exe','.cmd'){$relative+='.disabled'}
        $target=Join-Path $archive $relative
        Copy-Verified $file.FullName $target (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    }
    if(@(Get-DailyGui).Count){throw '桌面应用在备份后重新启动，未替换程序。'}
    Move-Item -LiteralPath $exe -Destination (Join-Path $archive 'Nocturne.exe.disabled')
    $swapped=$true
    foreach($file in $files){
        $relative=[IO.Path]::GetRelativePath($package,$file.FullName)
        Copy-Verified $file.FullName (Join-Path $daily $relative) $hashes[$relative]
    }
    $receipt=[pscustomobject]@{protocol=1;updated=$true;application=$exe;backup=$backup.backup;archive=$archive;
        files=$files.Count;sha256=$hashes['Nocturne.exe'];updatedAt=(Get-Date).ToString('o')}
    $receipt|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $archive 'update-receipt.json') -Encoding utf8
}catch{
    $failure=$_
    if($swapped -and -not(@(Get-DailyGui).Count)){
        if(Test-Path -LiteralPath $exe){Move-Item -LiteralPath $exe -Destination (Join-Path $archive 'failed-new.exe.disabled')}
        foreach($file in Get-ChildItem -LiteralPath $archive -File -Recurse){
            if($file.Name -in 'failed-new.exe.disabled','update-receipt.json'){continue}
            $relative=[IO.Path]::GetRelativePath($archive,$file.FullName)
            if($relative -match '\.(exe|cmd)\.disabled$'){$relative=$relative.Substring(0,$relative.Length-9)}
            Copy-Verified $file.FullName (Join-Path $daily $relative) (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        }
    }
    if($updateLock){$updateLock.Dispose();$updateLock=$null}
    if((Test-Path -LiteralPath $exe) -and -not(@(Get-DailyGui).Count)){
        $start=[Diagnostics.ProcessStartInfo]::new($exe);$start.UseShellExecute=$true
        $start.WorkingDirectory=$daily;$start.WindowStyle=[Diagnostics.ProcessWindowStyle]::Minimized
        foreach($argument in $extra){$start.ArgumentList.Add($argument)}
        $start.ArgumentList.Add('--background')
        [Diagnostics.Process]::Start($start)|Out-Null
    }
    throw $failure
}
$updateLock.Dispose();$updateLock=$null
if(@(Get-DailyGui).Count){
    $active=Invoke-Client @('--control','status')
    if(-not $active.ok){throw '文件已更新，但旧进程在更新期间重新启动；未强杀或启动额外窗口。'}
    $receipt|ConvertTo-Json -Compress
    return
}
$restart=[Diagnostics.ProcessStartInfo]::new($exe)
$restart.WorkingDirectory=$daily;$restart.UseShellExecute=$true;$restart.WindowStyle=[Diagnostics.ProcessWindowStyle]::Minimized
foreach($argument in $extra){$restart.ArgumentList.Add($argument)}
$restart.ArgumentList.Add('--background')
$child=[Diagnostics.Process]::Start($restart)
if($child.WaitForExit(3000)){throw '程序已更新，但启动后退出；请检查资料状态，旧程序和备份已保留。'}
$receipt|ConvertTo-Json -Compress
} finally {if($updateLock){$updateLock.Dispose()}}
