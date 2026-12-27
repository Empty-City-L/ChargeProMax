$log = 'C:\Users\foam\Desktop\ChargeProMax_V1.2\dist\v71_120m_http.log'
"=== http load test $(Get-Date -Format o) ===" | Out-File -FilePath $log -Encoding utf8
for ($i=1; $i -le 12; $i++) {
  $t = Get-Date -Format 'HH:mm:ss'
  try {
    $s = Invoke-WebRequest -Uri 'http://192.168.10.129/api/status' -TimeoutSec 8 -UseBasicParsing
    "[$t] status $($s.StatusCode) len=$($s.Content.Length)" | Out-File -FilePath $log -Append -Encoding utf8
  } catch { "[$t] status ERR $($_.Exception.Message)" | Out-File -FilePath $log -Append -Encoding utf8 }
  try {
    $w = Invoke-WebRequest -Uri 'http://192.168.10.129/api/wifiscan' -TimeoutSec 8 -UseBasicParsing
    "[$t] scan $($w.StatusCode) $($w.Content)" | Out-File -FilePath $log -Append -Encoding utf8
  } catch { "[$t] scan ERR $($_.Exception.Message)" | Out-File -FilePath $log -Append -Encoding utf8 }
  Start-Sleep -Seconds 4
  try {
    $wr = Invoke-WebRequest -Uri 'http://192.168.10.129/api/wifiscan/result' -TimeoutSec 8 -UseBasicParsing
    $txt = $wr.Content; if ($txt.Length -gt 160) { $txt = $txt.Substring(0,160) }
    "[$t] result $($wr.StatusCode) $txt" | Out-File -FilePath $log -Append -Encoding utf8
  } catch { "[$t] result ERR $($_.Exception.Message)" | Out-File -FilePath $log -Append -Encoding utf8 }
  try {
    $wx = Invoke-WebRequest -Uri 'http://192.168.10.129/api/weather' -TimeoutSec 8 -UseBasicParsing
    "[$t] weather $($wx.StatusCode) $($wx.Content)" | Out-File -FilePath $log -Append -Encoding utf8
  } catch { "[$t] weather ERR $($_.Exception.Message)" | Out-File -FilePath $log -Append -Encoding utf8 }
  Start-Sleep -Seconds 16
}
"=== done $(Get-Date -Format o) ===" | Out-File -FilePath $log -Append -Encoding utf8
