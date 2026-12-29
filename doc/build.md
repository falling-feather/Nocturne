# 从源码构建夜航

[返回首页](../README.md) · [使用指南](guide.md) · [实现与测试](01-开发者文档.md#12-测试与验证)

想直接使用夜航，可以[下载已编译的 Windows x64 包](https://github.com/falling-feather/Nocturne/releases/tag/v0.4.0)。以下步骤供修改代码和复现构建时使用。

## Windows x64 环境

使用 PowerShell 7、C++17、MSYS2 UCRT64 的 GCC、CMake 3.21+、Ninja 和 Qt 6.5+。需要 Qt Widgets、SQL、SQLite 驱动和 Network。打包另需 Python 3.11+、MSYS2 的 ldd、包数据库及相应许可文件。脚本默认 MSYS2 位于 `D:\msys64`，使用其他位置时先核对 [build.ps1](../build.ps1)、[分发脚本](../scripts/package.ps1)和[依赖清单脚本](../scripts/collect-runtime-notices.py)中的路径。

首次配置会获取固定版本的 [MicroTeX 与 TinyXML-2](../scripts/MathRuntime.cmake)、[WebView2 SDK](../scripts/WebPreviewRuntime.cmake) 和 [nlohmann/json](../scripts/McpRuntime.cmake)。校验值在相应 CMake 文件中。构建与运行使用同一套 UCRT64 工具链。

## 构建与回归

在仓库根目录打开 PowerShell 7，确保命令行能找到 `pwsh`。联接保护测试会用到它。

```powershell
.\build.ps1 -Configuration Release
```

脚本使用 `%LOCALAPPDATA%\NocturnePrototypeBuild\Release` 存放中间文件，避开 Windows 下部分编译工具的中文路径问题。测试使用隔离资料，CTest 给需要的子进程传入测试开关。不要在用户或系统环境中持久设置 `NOCTURNE_ALLOW_TEST_PROFILE`。

如需复查某个模块，可选择性运行已有测试。以下命令假设已执行过一次构建。

```powershell
$env:Path = "D:\msys64\ucrt64\bin;$env:Path"
$build = Join-Path $env:LOCALAPPDATA 'NocturnePrototypeBuild/Release'
ctest --test-dir $build -R 'persistence_smoke|appearance_workflow|home_workflow' --output-on-failure
```

测试清单见 [CMakeLists.txt](../CMakeLists.txt)。原生网页与 PDF 预览验证需要 Windows 上的 WebView2 运行时。语音模型在基础包之外。

## 生成独立分发目录

```powershell
.\build.ps1 -Configuration Release -Package
```

默认输出 `dist/artifacts/Nocturne-0.4.0-portable/`。打包会重建同名分发目录，个人数据和日常运行目录都应放在其他位置。版本号从 CMake 读取。程序、辅助进程、运行库、插件、离线使用说明与第三方许可需一同分发。

发布前另需检查供应商源码入口、ZIP 解压内容、无开发工具链环境启动和旧库升级。参见[分发说明](01-开发者文档.md#104-github-windows-公开包)与[第三方声明](../THIRD_PARTY_NOTICES.md)。
