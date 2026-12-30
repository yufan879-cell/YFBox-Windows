<p align="center"><img src="resources/logo.png" width="84" height="84" alt="YF box"></p>

<h1 align="center">YF box · Windows</h1>

<p align="center">把微信文件、截图和文档拖到屏幕边缘，整理转换后再拖走。</p>

<p align="center">
  <a href="https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/YFBox-0.5.1-win-x64-portable.zip"><img src="docs/download-windows.svg" alt="下载 Windows x64 便携版 ZIP" width="268" height="50"></a>
  &nbsp;
  <a href="https://afdian.com/a/wszzhylcfyyy"><img src="docs/support-yf.svg" alt="打赏支持作者 · 爱发电" width="156" height="50"></a>
</p>

<p align="center"><strong>0.5.1 Beta</strong> · Windows 10 / 11 x64 · 37.9 MiB · 免安装 · 所有功能永久免费</p>
<p align="center"><a href="https://github.com/yufan879-cell/YFBox-Windows/releases/tag/v0.5.1-beta">发布说明和校验值</a> · <a href="docs/验收记录.md">测试报告</a> · <a href="docs/产品方案.md">格式支持</a> · <a href="https://github.com/yufan879-cell/YFBox">macOS 版</a> · <a href="LICENSE">MIT</a></p>

## 第一次使用

1. [下载 Windows 便携版 ZIP](https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/YFBox-0.5.1-win-x64-portable.zip)，右键选择「全部解压」，双击解压目录里的 `YFBox\YFBox.exe`。请保留同目录的其他文件。无需另外安装 Python 或 Qt。
2. **看屏幕右边中间的蓝色细条。** 单击展开，或把文件拖到蓝条上，松手后存入文件站。鼠标经过不会自动弹窗。找不到时可再双击一次 `YFBox.exe` 打开主窗口。
3. 试试拖入两张照片，点「转换」，选择「图片合成 A4 PDF」。可以先拖动调整顺序。完成后把结果拖到目标窗口，或点「另存副本」。

> 只用软件请点上面的蓝色下载按钮。GitHub 的 `Source code` 和第三方源码包供开发者使用。Beta 版尚未签名，请从本仓库下载并核对[校验值](https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/SHA256SUMS.txt)。

| 拖入两张图片 | 查找微信已下载文件 |
| :---: | :---: |
| ![暂存图片和顶部打赏入口](docs/panel-received.png) | ![通过文件名、类型和时间查找](docs/panel-wechat.png) |

点蓝条顶部的「文件站」即可查看全部文件。关闭主窗口通常只会收起，彻底退出请用托盘菜单或 `Ctrl+Q`。

![YF box 文件站，选中了两份合成的微信附件](docs/station.png)

## 常用场景

- **微信收文件**。可以拖放或粘贴已下载附件，也可以手动连接微信保存文件的目录。只收到卡片时请先在微信内下载。等待中的完整本地路径最多自动观察 60 秒。辅助下载为默认关闭的实验功能，实际效果取决于微信暴露的拖动与界面信息。没有测试真实登录会话或发送消息。
- **截图中转**。用微信或 `Win+Shift+S` 截图，粘贴后生成 PNG。可以裁剪、画笔标注、加文字、旋转、打马赛克或实心遮挡。另存新图后核对隐私区域。
- **图片、文档和媒体**。常见图片互转与合成 A4 PDF、试卷整理、合并与拆分 PDF、文字识别、办公文档转 PDF、音视频压缩与转码、压缩包和重复文件检查。详见[格式与边界](docs/产品方案.md)。
- **工作流**。9 个内置预设，支持自定义、导入导出 JSON 和运行前预览。涉及办公套件或可选组件的步骤会提示运行条件。
- **清缓存**。只扫描当前用户 C 盘指定范围。先看明细，勾选并确认后移入回收站。不会清空回收站，也不会自动清理微信和下载目录。

## 转换功能需要什么

| 功能 | 使用条件 |
| --- | --- |
| 文件中转、截图标注、常用图片转换、长图拼接、试卷增强、PDF 合并拆分、ZIP、7z、RAR 解压 | 便携版已包含相应工具 |
| 视频转码、音频提取、HEIC / HEIF 照片 | 在「组件」中点「下载组件」，确认后从上游获取约 41 MiB。下载一次，后续可离线使用 |
| DOCX、XLSX、PPTX 转 PDF | 本机相应的 Microsoft Office 应用，或在「组件」中选择 LibreOffice |
| 旧版和开放格式转 PDF | 本机 LibreOffice |
| 图片和扫描件文字识别 | 系统已安装相应的 Windows OCR 语言包 |

转换在本机完成。ZIP 和 OCR 助手用到系统 .NET Framework。办公套件不在便携版内。详见[依赖与许可](docs/依赖组件.md)和[常见问题](docs/交接验收.md)。

![转换页可调整处理顺序](docs/convert.png)

## 支持作者

如果 YF box 帮你省了时间，可以点展开小窗顶部或文件站左下角的「打赏」，也可以直接[去爱发电支持 YF Lab](https://afdian.com/a/wszzhylcfyyy)。打赏完全自愿，所有功能永久免费。没有广告、付费解锁或支付验证。

<p align="center"><a href="https://afdian.com/a/wszzhylcfyyy"><img src="docs/donate.png" width="308" alt="请作者喝杯咖啡 · 前往爱发电"></a></p>

软件保留微信与支付宝收款码的本地支持。公开包使用爱发电，未内置个人收款码。配置方法见[交接说明](HANDOFF.md)。

## 存储与隐私

- 程序旁有 `portable.flag` 时，暂存区保存在同目录 `YFBoxData\shelf-v1`。缺少标志时可用 `--portable`，否则使用当前用户的本地应用数据目录。数据未加密。工作电脑或共享电脑请留意目录权限。
- 固定磁盘普通文件默认引用原件。移动或修改后需重新添加。微信附件、临时文件、下载文件和截图保留独立副本。进入「历史」不会清空副本。到期清理默认关闭。
- 不读取聊天数据库，未连接微信目录时不遍历聊天文件。自动收图、辅助下载、开机自启都需要主动开启。自动收图会接收其他程序复制的纯图片，请按需要使用。
- 公开分享请使用原始 ZIP。不要转发用过的 `YFBoxData`、个人收款码、配置、测试中间目录或带真实路径的日志。办公引擎路径按电脑用户保存在 `%LOCALAPPDATA%\YFBox\engines.ini`。

## 测试与反馈

已在 Windows 11 x64 上验证编译、解压启动、文件拖放、截图、图片和办公文档转换等流程。实测体积、内存和测试边界见[验收记录](docs/验收记录.md)。微信登录会话的真实拖放与回传、混合 DPI 多屏、其他干净设备及真实付款未验证。

如遇问题，请在 [Issues](https://github.com/yufan879-cell/YFBox-Windows/issues) 提供软件版本、系统环境及复现步骤。无需附上私人聊天、账号或原始隐私文件。

## 参与开发

Windows 版从随手匣 DropKit 工程演进而来，使用 C++17、Qt 6 Widgets、CMake、Win32 和本地助手。交互、工作流及图标参考同一作者的 [YF box macOS 版](https://github.com/yufan879-cell/YFBox)。

[Windows 构建](docs/Windows构建.md) · [开发说明](docs/开发说明.md) · [版本记录](docs/版本记录.md) · [第三方声明](licenses/NOTICE.txt) · [对应依赖源码](https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/YFBox-0.5.1-third-party-sources.zip)

YF Lab 的自有代码与图标采用 [MIT 许可](LICENSE)。第三方库和工具保留各自许可。

**English** · [Download YF box for Windows x64](https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/YFBox-0.5.1-win-x64-portable.zip). Extract the entire ZIP and run `YFBox.exe`. Click the blue strip on the right edge of the screen to get started. All features are free.
