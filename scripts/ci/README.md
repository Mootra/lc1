# 仓库文档与资源检查说明

[.github/workflows/repository-checks.yml](../../.github/workflows/repository-checks.yml)（检查名 `Documentation and assets`）在针对 `main` 的 PR、推送到 `main` 与手动 `workflow_dispatch` 时运行下面两项脚本，与构建/CTest 工作流相互独立。

## 1. 资产与提交检查（`check_repository.py`）

`python3 scripts/ci/check_repository.py` 只检查**已提交**历史（`HEAD` 与 `--base`），依赖 `git`、`git-lfs`、`python3` 及可访问的 `origin`（拉取新增或改动 LFS 对象时）：

- **增量（`--base <sha>`）**：拦截本次**新增或修改**的 `.orig` / `.rej` 文件；运行 `git diff --check <base> HEAD --` 排查空白错误与冲突标记；仅拉取并 `fsck` 本次变更涉及的 LFS 对象（含 `, * ? [ ] \` 或换行等特殊文件名时可能回退到无过滤全量抓取）。
- **全量与通用（`HEAD`）**：校验 LFS 指针格式、核对 `runtime/client/assets/` 下全部受跟踪文件均为 LFS 指针、核对所有 LFS 指针路径在 `HEAD` 的 `.gitattributes` 中匹配 `filter=lfs`。省略 `--base` 时会拉取并校验仓库全部 LFS 对象（手动 `workflow_dispatch` 或全零 `before` 时触发）。

```sh
python3 scripts/ci/check_repository.py --base "$(git merge-base HEAD origin/main)"   # 增量检查已提交改动
python3 scripts/ci/check_repository.py                                             # 全量审计 HEAD 全部 LFS 对象
```

请按你本地实际的远端名替换 `origin/main`，或直接把 `--base` 参数换为已确认的基线提交 SHA。

## 2. 文档、导航与命令检查（`check_docs.py`）

`python3 scripts/ci/check_docs.py` 检查**工作区中已跟踪**的 Markdown 文档（`git ls-files`），需要本地已安装 `lychee 0.24.2`（或同兼容版本）且位于 `PATH`：

- 对比 [BUILD.md](../../BUILD.md) 与 [BUILD.zh-cn.md](../../BUILD.zh-cn.md) 中 `sh`/`bat` 围栏内以 `conan`、`make`、`cmake`、`ctest` 开头的命令（忽略行末翻译注释和本地示例路径）。
- 对排除 `runtime/client/assets/**` 的全部受跟踪 `.md` 文件执行 `lychee --offline --include-fragments`，核对本地路径与标题锚点。
- 从 [文档导航](../../docs/README.md) 出发逐层跟踪本地 Markdown 链接，确保 `docs/` 下没有孤立未入链的页面。

## 常见处置与边界

- **`.orig` / `.rej` 或 `git diff --check` 失败**：删掉误提交的残留文件或清理行尾空白/冲突标记后重新提交。
- **LFS 指针或 `.gitattributes` 失败**：确认已执行 `git lfs install` 并核对 `.gitattributes`（见[资源版本管理](../../docs/resources.md#资源版本管理git-lfs)），在当前提交中按 LFS 重新跟踪并 `git add` 后提交，再将对应 LFS 对象 `git lfs push` 到你提交分支所用的远端。
- **链接、孤立页面或构建命令失败**：修正失效路径/锚点（历史归档引用旧源码可固定到对应历史提交链接），在 [文档导航](../../docs/README.md) 补齐入口，并保持中英文构建命令一致。
- **边界**：不验证外部 `http(s)://` 链接；不编译 C++ / Slang、不推断 CPU 测试所需的资产清单，也不运行游戏或 GPU 测试（构建矩阵见 [CI 文档](../../docs/ci.md)）。
