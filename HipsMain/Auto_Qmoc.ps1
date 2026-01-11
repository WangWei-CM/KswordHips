$projectPath = "H:\Project\KswordHips\global-inject-demo-main\HipsMain\HipsMain.vcxproj" # 你的项目路径
$namespace = ""

[xml]$projXml = Get-Content $projectPath -Encoding utf8

# 正确遍历vcxproj中所有.h头文件（正确节点是ClInclude）
foreach ($item in $projXml.Project.ItemGroup.ClClInclude) {
    if ($item.Include -like "*.h") {
        # 核心修复1：创建节点时【只传节点名，不传命名空间】，不会生成xmlns属性
        $customBuild = $projXml.CreateElement("CustomBuild")
        
        $command = $projXml.CreateElement("Command")
        $command.InnerText = """$(QTDIR)\bin\moc.exe"" ""%(FullPath)"" -o "".\GeneratedFiles\moc_%(Filename).cpp"""
        $customBuild.AppendChild($command) | Out-Null
        
        $description = $projXml.CreateElement("Description")
        $description.InnerText = "MOC %(Identity)"
        $customBuild.AppendChild($description) | Out-Null
        
        $outputs = $projXml.CreateElement("Outputs")
        $outputs.InnerText = ".\GeneratedFiles\moc_%(Filename).cpp"
        $customBuild.AppendChild($outputs) | Out-Null

        # 新增：防重复添加 - 如果当前头文件已有CustomBuild，跳过，避免冗余节点
        if (-not $item.SelectSingleNode("./CustomBuild")) {
            # 核心修复2：将CustomBuild作为子节点，嵌套到对应的.h文件的ClInclude节点内
            $item.AppendChild($customBuild) | Out-Null
        }
    }
}

# 保存修改后的项目文件（指定编码，防止中文乱码/项目文件编码异常）
$projXml.Save($projectPath)
Write-Host "批量配置完成，请清理并重新生成项目。" -ForegroundColor Green