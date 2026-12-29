<p align="center">
  <img src="doc/readme/cover.png" width="100%" alt="夜航 Nocturne · 所见所思，杂而成章。Windows 轻量笔记，无需登录。">
</p>

<p align="center">
  <a href="https://github.com/falling-feather/Nocturne/releases/download/v0.4.0/Nocturne-0.4.0-windows-x64.zip"><img src="doc/readme/download.png" width="211" alt="下载 Windows x64 版"></a>
  <a href="doc/guide.md"><img src="doc/readme/guide.png" width="168" alt="使用指南"></a>
  <a href="CHANGELOG.md"><img src="doc/readme/changelog.png" width="168" alt="更新日志"></a>
  <a href="https://github.com/falling-feather/Nocturne/issues"><img src="doc/readme/issues.png" width="168" alt="反馈问题"></a>
</p>

<p align="center">
  <a href="https://github.com/falling-feather/Nocturne/releases/tag/v0.4.0"><strong>v0.4.0 正式版</strong></a>　·　Windows x64　·　40.8 MiB　·　中文界面　·　<a href="README.en.md">English guide</a>
</p>

**夜航是一个把笔记保存在你电脑上的 Windows 记事本。** 写字、找笔记、整理便签都可以离线完成。

读书时想到一句话，按 <kbd>Ctrl</kbd> + <kbd>Alt</kbd> + <kbd>N</kbd>，在桌面便签里记下，关掉便签，继续读。等到晚上，打开「收舟入册」，把白天留下的几张便签排好顺序，一篇读书笔记就有了开头。

![夜航写作界面。左侧是笔记分组，中间是正在写的《月光下的航线》，右侧是待办。](doc/image/Nocturne-observatory-voyage.png)

## 第一次打开

1. [下载 Windows 版](https://github.com/falling-feather/Nocturne/releases/download/v0.4.0/Nocturne-0.4.0-windows-x64.zip)，**完整解压**，双击 `Nocturne.exe`。无需安装 Qt 或 Python。
2. 第一次使用时，选一个空文件夹存放笔记。建议把资料和程序分开放，日后更新更方便。
3. 按 <kbd>Ctrl</kbd> + <kbd>N</kbd>，写下标题，回车开始写正文。底部会显示保存状态。

> **从旧版升级？** 先在旧版备份并从托盘退出，再把新版解压到新文件夹。新版识别旧库后会在升级前另存一份备份。请保留这份备份，旧程序不能直接打开升级后的资料。[查看升级和恢复步骤](doc/guide.md#升级与恢复)

## 想接着写，却忘了写到哪儿

点左上角的月舟，或按 <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>H</kbd> 打开 **今夜**。右边是上次写到一半的笔记和没做完的事。左边是此刻的星空，外圈排着近三十天的月相，哪天记得多，光芒就长一些。

[![今夜主页。星盘旁边列出最近笔记和待办，右下角可以勾选打开时先到这里。](doc/image/Nocturne-home.png)](doc/image/Nocturne-home.png)

记得标题的几个字？按 <kbd>Ctrl</kbd> + <kbd>P</kbd> 打开 **航令**，输入关键词，回车跳过去。它也能找命令。试着输入「备份」，不必先猜功能放在哪个菜单里。

| [找笔记，也找命令](doc/image/Nocturne-palette.png) | [看一眼笔记之间的关系](doc/image/Nocturne-star-chart.png) |
| :--- | :--- |
| [![航令搜索结果](doc/image/Nocturne-palette.png)](doc/image/Nocturne-palette.png) | [![星图按分组聚合，连线表示手动关联](doc/image/Nocturne-star-chart.png)](doc/image/Nocturne-star-chart.png) |
| 只记得正文里的一句话，用 `Ctrl+K` 搜全文。 | 从目录底部打开「星图」。每一团星星是一个分组，可以按阶段筛选。 |

## 按自己的习惯写

点右上角 **外观**，或按 `Ctrl+,`。三套布局都能搭配夜航、雾港、月白、星海、赤灯五种配色。书写区宽度、目录、间距和工具栏分别记忆。试完不喜欢，按 `Esc` 就能回到原样。

| [夜航](doc/image/Nocturne-observatory-voyage.png) | [静读](doc/image/Nocturne-observatory-reading.png) | [工作台](doc/image/Nocturne-observatory-desk.png) |
| :--- | :--- | :--- |
| [![夜航布局](doc/image/Nocturne-observatory-voyage.png)](doc/image/Nocturne-observatory-voyage.png) | [![静读布局](doc/image/Nocturne-observatory-reading.png)](doc/image/Nocturne-observatory-reading.png) | [![工作台布局](doc/image/Nocturne-observatory-desk.png)](doc/image/Nocturne-observatory-desk.png) |
| 目录留在身边，格式栏放在下方。 | 收起两侧面板，让长文居中。 | 顶部常驻工具，目录更紧凑。 |

<details>
<summary><strong>常用快捷键</strong>　记便签、整理、专注和查找</summary>

| 想做的事 | 默认按键 |
| --- | --- |
| 在其他应用里呼出便签 | `Ctrl+Alt+N`，夜航需在后台运行 |
| 把多张便签收成一篇笔记 | `Ctrl+Shift+B` |
| 把选中的一句话加入待办 | `Ctrl+Shift+T` |
| 专注写作 / 返回 | `F11` / `Esc` |
| 本文查找 / 替换 | `Ctrl+F` / `Ctrl+H` |
| 打开标题大纲 | `Ctrl+Shift+O` |
| 导入文件 / 导出当前笔记 | `Ctrl+O` / `Ctrl+Shift+S` |

</details>

<details>
<summary><strong>除了记笔记，还能做什么？</strong>　阅读、录音、网页与 AI 资料库</summary>

- **写长文**　插入图片、表格和 LaTeX 公式。用标题大纲跳转，或打开[航迹](doc/image/Nocturne-history.png)对照旧稿。
- **读文档**　导入 Markdown、TXT、HTML 或 [PDF](doc/image/Nocturne-pdf-reader.png)。可以保存副本，也可以关联原件。关联编辑可能写回源文件。
- **录音转文字**　按 `Ctrl+Shift+M`，录音或导入音频，在本机转写中文，校对后再插进笔记。首次使用需单独下载语音组件。
- **收藏网页项目**　在[网页资料库](doc/image/Nocturne-web-gallery.png)查看本地页面、源码和素材，切换手机与平板宽度预览。网页和 PDF 预览使用系统 WebView2 运行时。
- **与 AI 协作**　可选用 MCP 将指定资料组接给支持该协议的客户端。正文修改以建议形式提交，由你审阅。普通记事无需配置 AI。

</details>

## 笔记保存在哪里？

在 **文件 → 资料目录与迁移** 查看实际位置。自动保存负责记下手头的修改，「航迹」用来回看旧稿，误删时可以从「恢复中心」找回单篇。想看备份和图片占了多少磁盘空间，打开 **文件 → 存储空间**。

夜航目前只提供 Windows 版，不提供云同步或资料加密。备份也保存在本地，关联的外部原件需要另行备份。建议定期把完整备份复制到另一块磁盘。

[使用指南](doc/guide.md)　·　[版本与校验文件](https://github.com/falling-feather/Nocturne/releases/tag/v0.4.0)　·　[从源码构建](doc/build.md)　·　[第三方许可](THIRD_PARTY_NOTICES.md)　·　[提交反馈](https://github.com/falling-feather/Nocturne/issues)
