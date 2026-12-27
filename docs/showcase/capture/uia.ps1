param([int]$MinX = 0, [string]$Name, [string]$Type = "", [switch]$List, [int]$Index = 0)
. (Join-Path $PSScriptRoot "findwin.ps1")
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$root = [System.Windows.Automation.AutomationElement]::FromHandle($TopHwnd)
$all = $root.FindAll([System.Windows.Automation.TreeScope]::Descendants, [System.Windows.Automation.Condition]::TrueCondition)
if ($List) { foreach ($e in $all) { $c = $e.Current; if ($c.Name) { "{0}|{1}|{2}" -f $c.ControlType.ProgrammaticName, $c.Name, $c.BoundingRectangle } }; exit }
$hits = @($all | ? { $_.Current.Name -eq $Name -and $_.Current.BoundingRectangle.X -ge $MinX -and ($Type -eq "" -or $_.Current.ControlType.ProgrammaticName -like "*$Type*") })
if ($hits.Count -eq 0) { "not found: $Name"; exit 1 }
$e = $hits[$Index]
$pat = $null
if ($e.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$pat)) { $pat.Invoke(); "invoked $Name" }
elseif ($e.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$pat)) { $pat.Select(); "selected $Name" }
elseif ($e.TryGetCurrentPattern([System.Windows.Automation.TogglePattern]::Pattern, [ref]$pat)) { $pat.Toggle(); "toggled $Name" }
else { "no pattern on $Name ($($hits.Count) hits)" }
