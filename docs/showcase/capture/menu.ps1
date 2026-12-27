param([string]$Menu, [string]$Item = "", [switch]$List)
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
. (Join-Path $PSScriptRoot "findwin.ps1")
$A = [System.Windows.Automation.AutomationElement]; $T = [System.Windows.Automation.TreeScope]
$root = $A::FromHandle($TopHwnd)
$m = $root.FindAll($T::Descendants, [System.Windows.Automation.Condition]::TrueCondition) | ? { $_.Current.Name -eq $Menu -and $_.Current.ControlType.ProgrammaticName -eq "ControlType.MenuItem" } | select -First 1
$pat = $null
if ($m.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$pat)) { $pat.Expand() } else { $m.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke() }
Start-Sleep -Milliseconds 600
$items = $A::RootElement.FindAll($T::Descendants, (New-Object System.Windows.Automation.PropertyCondition($A::ControlTypeProperty, [System.Windows.Automation.ControlType]::MenuItem)))
if ($List) { $items | % { $_.Current.Name } ; exit }
$hit = $items | ? { $_.Current.Name -eq $Item } | select -First 1
if (-not $hit) { "not found: $Item"; exit 1 }
if ($hit.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$pat)) { $pat.Invoke(); "invoked $Item" } elseif ($hit.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$pat)) { $pat.Expand(); "expanded $Item" }
