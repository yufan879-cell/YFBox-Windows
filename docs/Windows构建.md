# Windows x64 构建与复测

## 实测配置

2026-12-30 在 Windows 11 x64 26H2、构建号 26300.10251 完成本地编译。主屏实际缩放 150%。使用 Qt 6.11.3 MinGW x64、MinGW-w64 GCC 13.1.0、CMake 4.3.2、Ninja 1.13.2、PowerShell 7.6.9。测试工具使用 Python 3.13.5。组件包有独立的 CPython 3.13.17，和构建用 Python 分开。

- Qt 套件需有 Widgets、Gui、Core、Concurrent、Windows 平台插件、Qt Image Formats、简体中文翻译、`windeployqt.exe`、`qmake.exe`。请使用同一个套件的头文件、库、插件和部署工具。
- CMake 和 CTest 至少 3.26。需要 64 位 PowerShell 与 Windows 桌面环境。CMake 工程最低 Qt 6.8，打包脚本允许 6.8 到 6.11。实际验证组合见上文。
- `tools/build-tasks.ps1` 使用本机 64 位 .NET Framework 编译器、Windows Runtime 元数据和系统程序集编译 `engine/LocalTasks.cs`。需要完整的 Windows .NET Framework 4.x 环境，建议 4.8 及以上，检查 `Framework64\v4.0.30319\csc.exe` 和 `System32\WinMetadata`。
- 编译不要求安装办公套件。实测转换需可信的 Microsoft Office 或 LibreOffice。可在程序中连接其他盘符下的官方 LibreOffice。
- 建议使用普通权限。所有命令从解压后的源码根目录执行。命令示例使用 PowerShell 7。示例盘符是可替换的本机工具目录。源码包不包含第三方 SDK、开发缓存、个人设置或私有收款码。

## 1. 生成轻量便携包

将 CMake、CTest、Ninja 放入当前终端的 PATH。Qt 与编译器根目录分别应包含 `bin\qmake.exe` 与 `bin\g++.exe`。

```powershell
$qt = 'F:\Dev\Qt\6.11.3\mingw_64'
$mingw = 'F:\Dev\Qt\Tools\mingw1310_64'
Get-Command cmake.exe, ctest.exe, ninja.exe
& .\tools\build-win.ps1 -QtRoot $qt -MinGWRoot $mingw
```

脚本在 `build-win` 下创建全新的编号目录，配置 Release，编译主程序、3 个助手及测试，执行 14 组 CTest。全部通过后复制 Qt 库、插件、运行库、简中翻译、使用说明、许可证和便携标志。最后生成轻量版 ZIP、对应的 SHA-256 和 `test-results.xml`。不下载软件，不发布文件。

从脚本打印的 `Output` 路径取本次目录。下列命令里的示例编号需要换成本次编号。

```powershell
$job = Join-Path (Get-Location) 'build-win\本次编号'
$bin = Join-Path $job 'obj'
$lite = Join-Path $job 'YFBox-0.5.1-win-x64-lite.zip'
& (Join-Path $job 'YFBox\YFBox.exe') --main
```

MSVC 2022 可从 Developer PowerShell 使用相匹配的 Qt x64 套件并省略 `-MinGWRoot`。该分支需要相应运行库，本交付没有用 MSVC 复测。便携版组装清单只接受本次验证过的 MinGW 轻量包结构。

## 2. 组装 0.5.1 便携包

依照[依赖说明](依赖组件.md)准备六个基础档案。需要 Python 3.11 及以上。脚本不会自动下载。选择尚不存在的组件输出目录。

```powershell
$python = (Get-Command python.exe).Source
$components = Join-Path $job 'Components'
$release = Join-Path $job 'release'
& $python .\tools\components.py 'F:\Dev\yfbox-archives' $components --standard
& $python .\tools\package_portable.py $lite $components $release
```

组装程序核对轻量 ZIP 的校验值、28 个核心文件、基础组件清单与 328 个文件，逐个读回成品。公开 ZIP 包含 357 个文件，含组件清单本身。默认拒绝加入私人收款码、用户数据或未列入清单的文件。开发测试可使用另外两个档案并省略 `--standard`，会生成名称含 `local` 的本地测试包。

另将 Qt Base、Qt Image Formats、Qt Translations 6.11.3 与 7-Zip 26.06 的四个原始源码档案放在同一目录，文件名和校验值见 [package_dependencies.py](../tools/package_dependencies.py)。生成独立的对应源码附件。

```powershell
& $python .\tools\package_dependencies.py 'F:\Dev\yfbox-sources' $release
```

## 3. 复测

复测环境另需 psutil、pywin32、Pillow 和 PyMuPDF。生成新的办公样例另需 openpyxl 和 python-pptx。安装这些库时请使用独立开发虚拟环境。不要将开发依赖装进便携包的 Runtime。

```powershell
$env:Path = "$qt\bin;$mingw\bin;$env:Path"
$env:QT_PLUGIN_PATH = Join-Path $qt 'plugins'
$env:QT_QPA_PLATFORM_PLUGIN_PATH = Join-Path $qt 'plugins\platforms'
& ctest.exe --test-dir $bin -C Release --output-on-failure
& .\tools\check-desktop.ps1 -Bin $bin -OutputDirectory "$job\desktop" -NativeScale 1.5
& "$bin\live_test.exe" --drop "$job\first-drop.png"
$zip = Join-Path $release 'YFBox-0.5.1-win-x64-portable.zip'
& $python .\tools\verify_portable.py $zip "$job\measure" --idle 60 --rounds 3 --tray --contention
```

`-NativeScale` 应按当前显示器设置填写，例如 125% 用 1.25。桌面脚本只对自己启动的临时窗口执行测试。剪贴板集成测试先创建独立的窗口站与桌面，隔离失败就停止。请勿改为在日常剪贴板上强行运行。`verify_portable.py` 需要 ZIP 旁的 `.sha256`（自行组装时自动生成，下载发行版可取 `SHA256SUMS.txt` 的首行另存为同名 `.zip.sha256`），会多次解压到新目录，最好预留至少 2 GiB 空间。

测试进阶转换时，将同版 `Components` 放到测试程序旁。默认不联网。下面的 `--fetch-media` 是开发者主动执行的一次实际下载测试，会访问上游，校验后在测试程序旁创建 `ExtraComponents`。已有可选组件时请移除该参数。若构建目录已具备组件，请跳过复制。`ffprobe.exe` 来自与 FFmpeg 相同的受信任压缩包，只用于开发侧回读。测试中的视频是合成测试图，音频为静音。办公引擎每次只启动一组。

```powershell
Copy-Item -LiteralPath $components -Destination "$bin\Components" -Recurse
$lo = 'F:\Dev\LibreOffice\program\soffice.com'
$probe = 'F:\Dev\ffprobe.exe'
& "$bin\studio_test.exe" (Resolve-Path -LiteralPath .\samples).Path "$job\shots" --fetch-media
& $python .\tools\test-components.py $bin --probe $probe --ocr --logs "$job\components.json"
& "$bin\ExtraComponents\Media\ffmpeg.exe" -v error -f lavfi -i 'testsrc2=size=324x242:rate=12:duration=2' -threads 2 -c:v libx264 -an -n "$job\test.mp4"
$env:QT_QPA_PLATFORM = 'windows:fontengine=freetype'
& "$bin\pipeline_test.exe" .\samples --extended --office $lo --video "$job\test.mp4" --results "$job\flows"
& $python .\tools\test_documents.py "$bin\office_test.exe" $lo "$job\compatibility"
```

在「组件」中选择 LibreOffice，或使用已自动发现的安装。也可以将可信 LibreOffice 复制到测试程序旁的 `Tools\LibreOffice`，用于隔离验证。办公界面测试会对真实引擎执行自动选择、指定引擎、损坏输入和重复转换，需在测试账户正常使用这些应用的前提下运行。

```powershell
foreach ($mode in 'auto','libre','partial','repeat') {
    & $python .\tools\measure_office.py "$bin\office_ui_test.exe" .\samples $mode "$job\$mode"
    if ($LASTEXITCODE) { throw "Office test failed $mode" }
}
$forward = "$job\measure\merge-1\YFBox\YFBoxData\shelf-v1\files\图片合并.pdf"
$reverse = "$job\measure\merge-2\YFBox\YFBoxData\shelf-v1\files\图片合并.pdf"
& $python .\tools\inspect_pdfs.py "$job\readback" --office "$job\auto" --office "$job\libre" --forward $forward --reverse $reverse
```

测试辅助程序应使用绝对样例路径，若当前目录有变化，将 `.\samples` 换成 `(Resolve-Path -LiteralPath .\samples).Path`。历史样例原始字节用于兼容性校验，生成新样例另选空目录，避免覆盖。

## 4. 源码包

```powershell
& $python .\tools\package_source.py "$job\source"
Get-FileHash -LiteralPath "$job\source\YFBox-0.5.1-source.zip" -Algorithm SHA256
```

仅从 `tools/source-files.txt` 明确列出的普通文件读取。新增源码、测试或素材后先审查，再更新清单。测试和打包选择新目录，不要拷入构建缓存、个人收款码、真实暂存和办公套件。第三方库、工具和授权说明见 [依赖组件](依赖组件.md)。
