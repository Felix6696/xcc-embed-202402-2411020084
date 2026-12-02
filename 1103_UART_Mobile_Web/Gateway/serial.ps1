param([Parameter(Mandatory=$true)][string]$PortName)
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
$serial = [System.IO.Ports.SerialPort]::new($PortName, 115200, 'None', 8, 'One')
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.ReadTimeout = 100
$serial.WriteTimeout = 500
$buf = [byte[]]::new(512)
$reader = $null
try {
  $serial.Open()
  $serial.DiscardInBuffer()
  [Console]::WriteLine('READY')
  $reader = [System.IO.StreamReader]::new([Console]::OpenStandardInput(), [System.Text.Encoding]::ASCII)
  $pending = $reader.ReadLineAsync()
  $check = [System.Diagnostics.Stopwatch]::StartNew()
  $nextCheck = 1000
  while ($true) {
    if ($pending.IsCompleted) {
      $line = $pending.GetAwaiter().GetResult()
      if ($null -eq $line) { break }
      if ($line -cmatch '^TIME,[0-9a-f]{16},20[0-9]{2}-[0-9]{2}-[0-9]{2},[0-9]{2}:[0-9]{2}:[0-9]{2},[1-7]$') {
        $serial.Write("`n${line}`n")
      } else { throw 'Invalid gateway command.' }
      $pending = $reader.ReadLineAsync()
    }
    $count = [Math]::Min($serial.BytesToRead, $buf.Length)
    if ($count -gt 0) {
      $got = $serial.Read($buf, 0, $count)
      if ($got -gt 0) { [Console]::WriteLine('DATA ' + [Convert]::ToBase64String($buf, 0, $got)) }
    } else { Start-Sleep -Milliseconds 15 }
    if ($check.ElapsedMilliseconds -ge $nextCheck) {
      if ($PortName -notin [System.IO.Ports.SerialPort]::GetPortNames()) { throw "$PortName was removed" }
      $nextCheck = $check.ElapsedMilliseconds + 1000
    }
  }
} catch {
  [Console]::Error.WriteLine($_.Exception.Message)
  exit 1
} finally {
  $serial.Dispose()
  if ($null -ne $reader) { $reader.Dispose() }
}
