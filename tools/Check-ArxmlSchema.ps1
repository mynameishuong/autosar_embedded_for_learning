param(
    [Parameter(Mandatory = $true)]
    [string]$SchemaDirectory
)

$ErrorActionPreference = 'Stop'
$schemaPath = (Resolve-Path -LiteralPath $SchemaDirectory).Path
$configPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'config'
$models = @(Get-ChildItem -LiteralPath $configPath -Filter '*.arxml' -File)
if ($models.Count -eq 0) {
    throw "No ARXML files in $configPath"
}

$settings = [System.Xml.XmlReaderSettings]::new()
$settings.ValidationType = [System.Xml.ValidationType]::Schema
$settings.XmlResolver = $null
$settings.Schemas.XmlResolver = $null
[void]$settings.Schemas.Add('http://www.w3.org/XML/1998/namespace', (Join-Path $schemaPath 'xml.xsd'))
[void]$settings.Schemas.Add('http://autosar.org/schema/r4.0', (Join-Path $schemaPath 'AUTOSAR_00051.xsd'))
$settings.Schemas.Compile()

foreach ($model in $models) {
    $reader = [System.Xml.XmlReader]::Create($model.FullName, $settings)
    try {
        [void]$reader.MoveToContent()
        if ($reader.LocalName -ne 'AUTOSAR' -or $reader.NamespaceURI -ne 'http://autosar.org/schema/r4.0') {
            throw "$($model.Name) must use the AUTOSAR R4 XML namespace."
        }
        while ($reader.Read()) {}
    }
    finally {
        $reader.Dispose()
    }
    Write-Output "$($model.Name) passed AUTOSAR_00051.xsd validation."
}
