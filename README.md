![YF box logo](resources/logo.png)

# YF box · Windows
![Windows x64](https://img.shields.io/badge/Windows-x64-blue) ![Version](https://img.shields.io/badge/version-0.5.0--beta-orange) [![MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)

YF box for Windows is a local file station for collecting, organizing and processing files. This 0.5.0 Beta targets Windows x64; WeChat-assisted downloading is experimental and disabled by default.

Windows x64 文件中转站，0.5.0 Beta。所有功能永久免费，转换在本机完成。

**把分散在微信、资源管理器和剪贴板里的资料收在一起，排好顺序，处理完再拖走。** 默认启动只显示屏幕右边的一条蓝色接收条。单击或拖入时展开，普通鼠标经过不会弹出窗口。

[使用和验收](docs/交接验收.md) · [支持的格式](docs/产品方案.md) · [测试结果](docs/验收记录.md) · [构建说明](docs/Windows构建.md) · [开发说明](docs/开发说明.md) · [组件与许可](docs/依赖组件.md)

![YF box 文件站，选中了两份合成的微信附件](docs/station.png)

## 从这里开始

1. 完整解压 `YFBox-0.5.0-win-x64-portable.zip` 到可写的本地目录，双击 `YFBox\YFBox.exe`。请保留 DLL、插件、助手和 `portable.flag`。本地验收版尚未签名。
2. 把一份文档或两张照片拖到蓝条上。移出可以取消。松手后核对文件名和数量。也可以在系统托盘打开文件站，按 `Ctrl+V` 粘贴截图。
3. 选中几项后点击「转换」。可拖动输入列表改变顺序。任务完成后结果回到文件站，原件保留。
4. 拖到聊天输入框、资源管理器或邮件窗口。也可选择「复制文件」「复制图片」或「另存副本」。重要资料请保存到自己的文件夹。
5. 右键蓝条可调整停靠边、宽度、长度、透明度和全屏行为。再次启动程序可以找回主窗口。关闭主窗口后一般保留托盘，使用托盘「退出」彻底结束。

| 接收文件 | 浏览已下载的微信文件 |
| --- | --- |
| ![微信附件暂存](docs/panel-received.png) | ![通过文件名、类型和时间查找](docs/panel-wechat.png) |

## 常用场景

- **微信收文件**。可以拖放或粘贴已下载附件，也可以手动连接微信保存文件的目录。只收到卡片时请先在微信内下载。等待中的完整本地路径最多自动观察 60 秒。辅助下载为默认关闭的实验功能，实际效果取决于微信暴露的拖动与界面信息。没有测试真实登录会话或发送消息。
- **截图中转**。用微信或 `Win+Shift+S` 截图，粘贴后生成 PNG。可以裁剪、画笔标注、加文字、旋转、打马赛克或实心遮挡。另存新图后核对隐私区域。
- **图片、文档和媒体**。常见图片互转与合成 A4 PDF、试卷整理、合并与拆分 PDF、文字识别、办公文档转 PDF、音视频压缩与转码、压缩包和重复文件检查。详见[格式与边界](docs/产品方案.md)。
- **工作流**。9 个内置预设，支持自定义、导入导出 JSON 和运行前预览。所有操作都可以直接使用。
- **清缓存**。只扫描当前用户 C 盘指定范围。先看明细，勾选并确认后移入回收站。不会清空回收站，也不会自动清理微信和下载目录。

![转换页可调整处理顺序](docs/convert.png)

## 选哪一包

| 版本 | 内容 |
| --- | --- |
| 完整便携版 `win-x64-portable.zip` | 建议先用。包含轻量核心和离线 Components，扩展工具按需启动。 |
| 轻量版 `win-x64-lite.zip` | 文件站、截图、常见图片与文本、ZIP、系统 OCR、办公引擎接口和缓存管理。 |
| 可选扩展包 `win-x64-components.zip` | 可给同版本轻量版补齐扩展。退出程序，解压后把 `Components` 放到 `YFBox.exe` 旁，再启动并在「组件」中校验。完整版无需再装。 |

两个版本均未捆绑办公套件。DOCX、XLSX、PPTX 使用适用的本机 Microsoft Office 或 LibreOffice。旧版和开放格式需要 LibreOffice，可从「组件」选择受信任安装中的 `program\soffice.com` 或 `soffice.exe`。Windows OCR 需要相应语言包。ZIP 和 OCR 助手依赖系统 .NET Framework。

## 存储与隐私

- 程序旁有 `portable.flag` 时，暂存区保存在同目录 `YFBoxData\shelf-v1`。缺少标志时可用 `--portable`，否则使用当前用户的本地应用数据目录。数据未加密。工作电脑或共享电脑请留意目录权限。
- 固定磁盘普通文件默认引用原件。移动或修改后需重新添加。微信附件、临时文件、下载文件和截图保留独立副本。进入「历史」不会清空副本。到期清理默认关闭。
- 不读取聊天数据库，未连接微信目录时不遍历聊天文件。自动收图、辅助下载、开机自启都需要主动开启。自动收图会接收其他程序复制的纯图片，请按需要使用。
- 公开分享请使用原始 ZIP。不要转发用过的 `YFBoxData`、个人收款码、配置、测试中间目录或带真实路径的日志。办公引擎路径按电脑用户保存在 `%LOCALAPPDATA%\YFBox\engines.ini`。

## 构建与支持

本项目从原 Windows 源码继续开发。Windows 端使用 C++17、Qt 6 Widgets、CMake、Win32 和本地助手。产品交互、工作流与图标参考同一作者的 [YF box macOS 版](https://github.com/yufan879-cell/YFBox)。详细步骤见 [Windows 构建](docs/Windows构建.md)。

支持作者完全自愿。可使用应用中的微信、支付宝打赏入口，或主动打开 [YF Lab 的爱发电主页](https://afdian.com/a/wszzhylcfyyy)。源码与默认验收包均不带个人收款码，添加方式见[交接说明](HANDOFF.md)。没有支付验证、付费解锁或广告。

YF Lab 自有代码见 [MIT 许可证](LICENSE)。第三方库和工具分别适用其原许可，见 [NOTICE](licenses/NOTICE.txt)。此版本供本地验收，尚未在 GitHub 公开发布。

## 测试与已知限制

本地验收使用 Windows 11 x64 26H2、单屏 150% 缩放。完整便携版 ZIP 为 82.81 MiB，轻量版为 15.03 MiB；测量随环境变化，不能代表其他机器。详见 [验收记录](docs/验收记录.md)。

真实微信聊天拖入和回传、辅助下载按钮、不同微信版本、多屏混合 DPI、其他干净设备、真实付款码扫码及真实用户缓存清理仍需人工验收。主程序尚未签名。

## 反馈与后续

项目仍处于 Beta，具体变化以 [版本记录](docs/版本记录.md) 为准。发布后可通过 Issues 提交版本、系统环境及复现步骤；请勿附带私人聊天记录或敏感文件。

## 下载说明

当前 GitHub Release 草稿不附二进制；上文各包仅为本地验收产物，第三方许可核验前不提供下载。