# LifetimeGuard 首次发布清单

本页记录 0.6.x 的历史流程。1.0.0 使用[开发与发行说明](DEVELOPMENT_zh.md)的构建和发行步骤。

## 1. 本次范围

本目录只准备本地发行，不创建 GitHub 仓库、不推送、不替用户发布 Release，也不安装游戏插件。自有代码采用 MIT，作者 Laz，第三方许可单独保留。

- `LifetimeGuard_v0.6.0.zip`：公开分享安装包。
- `LifetimeGuard_v0.6.0_Beta.zip`：内部调试安装包，DLL 相同，附详细说明，不必公开发布。
- `LifetimeGuard_v0.6.0_Source.zip`：一份完整带注释源码，可构建公开与内部两个安装包。

包名和显示名称不再添加功能宣传文字。源码包不等于安装包，不能当成 Mod 直接安装。

## 2. 用户修改 README 后

以维护工程根目录 `README.md` 为唯一公开说明来源，安装包与 GitHub 根 README 使用相同字节内容。内部说明单独维护在 `docs/INTERNAL_README_zh.md`，不会被简化版覆盖。

仅修改说明文件无需重做原生功能测试，但必须重新生成导出树和三个包，核对最终清单。使用维护工程的 `scripts/release.py` 流程保留原有验证门槛；不能只改压缩包导致 GitHub 与安装包不一致。

## 3. 从公开源码复现已验收版本

解压 Source 包，在其中 `LifetimeGuard` 根目录执行。需要 Windows x64、Python 3.11+ 和固定的 llvm-mingw `20260616-ucrt-x86_64`（Clang 22.1.8）。生产构建不需要游戏文件或 DirectStorage SDK。

从同一份带注释源码构建正式生产版本：

```powershell
python -B scripts/build.py --toolchain "C:/Tools/llvm-mingw/bin" --variant formal --out out/rebuild
python -B scripts/package.py --build out/rebuild
```

带注释源码使用相同命令，把 `--variant formal` 改为 `--variant beta`。输出在 `dist/`，同时生成公开和内部安装包。

`package.py` 仅接受匹配 `docs/release-verification.json` 的发行版本、DLL 哈希、自有源码清单和固定依赖；修改实现后不能沿用旧证明。它不需要维护者私有保存的 0.5.4 文件，也不会伪造一次新的基线验收。开发新版本须重新执行 `DEVELOPMENT_zh.md` 的完整验证流程。

## 4. 上传前核对

1. 确认公开 README 的功能、使用方式、兼容范围和更新日志；当前更新日志仅写“0.6.0：公开发布”。
2. 确认许可证署名、第三方通知、源码和安装包 SHA-256；两种安装包的 DLL 必须一致。
3. 使用 `exports/main` 的文件作为公开源码，不能提交 `out/`、`dist/`、本机路径配置、会话日志、游戏文件或测试 DLL。注释维护分支来自 `exports/MHWS-Beta`。
4. 从最终源码 ZIP 在新目录重建并打包，确认 DLL 和安装 ZIP 均与准备分享的产物一致。
5. 用户指定仓库并同意上传后再执行 Git 操作；创建 Release 时附公开安装包和哈希。不得把内部测试历史描述成新的实机兼容保证。

维护工程会生成 `dist/manifest.json` 作为三份发行产物清单；源码内的 `docs/release-verification.json` 保存功能等价和离线验收证明。两者用途不同，不把 ZIP 自身哈希塞回 ZIP 导致循环校验。
