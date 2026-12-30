# 轻启 TinyLaunch

一个 Windows 快速启动面板。双击任务栏空白处，就能打开常用软件、文件和文件夹。

[下载最新版 · Windows x64](https://github.com/zhongx-top/TinyLaunch/releases/latest)

<img src="docs/images/tinylaunch.png" alt="轻启深色启动面板，左侧为分类，右侧为常用应用" width="640">

## 开始使用

1. 双击 `TinyLaunch.exe`，选择安装盘或「仅便携运行」。
2. 把程序、文件或快捷方式拖进面板，也可以复制后按 `Ctrl + V` 粘贴。
3. 双击图标启动，按 `Esc` 收起面板。下次也可以按 `Ctrl + Alt + Q` 唤出。

## 整理面板

| 想做什么 | 怎么操作 |
| --- | --- |
| 新建分类 | 右键左侧空白处 |
| 调整顺序 | 拖动分类或图标 |
| 调整图标大小 | 按住 `Ctrl` 滚动鼠标滚轮 |
| 移除快捷图标 | 选中后按 `Delete`，源文件保留 |

**临时空间**映射的是真实文件夹。这里禁用 `Delete` 键，右键删除会影响原文件。

## 任务栏指标

从左到右依次显示 Codex 和 Antigravity 剩余额度、CPU 和内存占用、网速和 GPU 占用。图中为示例数据。

<img src="docs/images/metrics.png" alt="任务栏上的 AI 剩余额度、CPU、内存、网速和 GPU 占用" width="320">

## 设置面板

点击左下角的齿轮，可以开关任务栏指标、选择额度周期，或为每块屏幕单独设置静态壁纸、图片轮播或 GIF。

<img src="docs/images/settings.png" alt="轻启深色设置面板，包含桌面壁纸、自动更新、主题和任务栏显示选项" width="360">

轻启会自动检查更新，也可以在设置中点击「检查更新」。私有仓库需要 GitHub 读取权限。

<details>
<summary>从源码构建</summary>

安装 Visual Studio 的「使用 C++ 的桌面开发」工作负载，运行 `build.cmd` 生成 `dist\TinyLaunch.exe`。运行 `test.cmd` 执行测试。

</details>
