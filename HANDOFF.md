# YF box Windows 交接

**0.5.1 Beta · Windows x64 · 2026-12-30（北京时间）**

YF box Windows 从随手匣 DropKit 的 Windows 工程演进而来。普通用户请[直接下载 Windows x64 便携版](https://github.com/yufan879-cell/YFBox-Windows/releases/download/v0.5.1-beta/YFBox-0.5.1-win-x64-portable.zip)。GitHub 自动生成的 Source code 供开发者使用。

## 先验证最常用的操作

完整解压后直接运行 `YFBox.exe`。右侧蓝条可点击、拖动和接收文件，托盘可以打开文件站。普通鼠标经过不会弹出窗口。来回移动鼠标取消一次，再用 `samples` 中的两张试卷合成 PDF，核对页序后另存。关闭窗口通常只会收起。完全退出请用托盘「退出」或主窗口 `Ctrl+Q`。

[手工验收和故障处理](docs/交接验收.md) 说明了微信、截图、多屏和低内存测试。已执行的检查和未覆盖范围见 [验收记录](docs/验收记录.md)。实际软件界面见 [README](README.md)。

## 工程入口

| 路径 | 内容 |
| --- | --- |
| `src/main.cpp`、`src/window.cpp`、`src/studio.cpp` | 便携启动、单实例、文件站和页面导航 |
| `src/edge.cpp`、`src/station.cpp` | 贴边接收、延迟建窗、附件队列和剪贴板 |
| `src/transfer.cpp`、`src/streams.cpp`、`src/inbox.cpp`、`src/browser.cpp` | 文件路径、虚拟附件、微信目录及文件就绪判断 |
| `src/chatassist.cpp`、`src/chatbutton.cpp` | 可选单附件辅助下载与独立助手 |
| `src/shelf.cpp`、`src/winfiles.cpp`、`src/recycle.cpp` | 文件身份、索引、原件保护和回收站 |
| `src/catalog.cpp`、`src/pipeline.cpp`、`src/flows.cpp`、`src/job.cpp` | 转换目录、任务调度、工作流和临时副本保留 |
| `src/convert.cpp`、`src/document.cpp`、`src/winoffice.cpp`、`src/msworker.cpp` | 常用图像、Office 文件检查、签名验证和办公进程 |
| `engine` | Windows ZIP/OCR 助手、独立扩展处理脚本和 Qt 资源清单 |
| `tests`、`tools`、`samples` | 原生测试、打包与测量工具、合成样例 |

工程以 [CMake](CMakeLists.txt) 为构建入口。先看 [Windows 构建](docs/Windows构建.md) 和 [实现说明](docs/开发说明.md)。`YFBox.pro` 仅保留早期 qmake 工程参考，不负责部署助手与完整发行包。脚本会使用全新构建目录，不要把开发环境中的已使用程序目录压缩当成发布包。

## 自愿打赏与收款码

接收条展开后，顶部的爱心按钮直接打开打赏窗口。文件站左下角和系统托盘也能进入。默认只展示[作者的爱发电入口](https://afdian.com/a/wszzhylcfyyy)。

1. 在最终使用的程序目录旁新建 `support` 子目录，即 `YFBox.exe` 和 `support` 同级。
2. 放入本人核对过的 `support\wechat.png` 和 `support\alipay.png`。两张图可以单独使用。每张不超过 2 MiB，宽高各 96–2048 像素。
3. 重新打开「打赏」，逐张核对显示与实际收款人。程序没有付款回调或付费解锁。默认 ZIP 不带个人码，界面提供作者的爱发电入口。
4. 本地轻量版构建可使用 `private-support` 和 `-IncludeSupport`。默认源码和便携包不附带个人图片。不要把私人收款码提交至源码仓库。

## 交接边界

- 仅在 Windows 本机完成验收。未操作真实聊天，未代发消息，未验证真实微信的下载按钮。不得把模拟窗口、标准拖放或签名检测写成真实聊天收发通过。
- C 盘清理测试使用隔离样本。未清理作者的真实缓存。实际清理始终先确认并尝试移入回收站。
- 办公套件需另装，路径由目标用户的系统配置决定。图片、PDF、7z 组件随包提供。音视频和 HEIC 由用户主动确认下载一次，安装后可离线使用。Office、OCR 和解码器受本机组件与文件内容影响。
- 主程序未签名。已在本机隔离运行环境中验收。其他干净设备、目标微信版本和多屏混合缩放仍需实测。依赖的声明及源码见[组件与许可](docs/依赖组件.md)。
