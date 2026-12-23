# 贡献指南

参与 `lc1` 开发或文档协作前，请先查阅 [README](README.zh-cn.md)、[构建指南](BUILD.zh-cn.md)、[文档导航](docs/README.md)、[编码与工作约定（AGENTS.md）](AGENTS.md) 与 [CI 说明](docs/ci.md#分支与-pr)。

## 提交 Issue

错别字、局部文档修正或边界清晰的小改动可直接提 PR。需要讨论缺陷、性能问题、玩法设想或较大工程调整时，可使用 `.github/ISSUE_TEMPLATE/` 下的表单，或直接新建空白 Issue：

- **写清复现与事实**：提供提交哈希、运行环境、复现步骤以及预期/实际差异，把实测现象和原因推测分开描述。
- **性能问题固定条件**：尽量写明硬件、驱动、构建类型（通常为 Release）、分辨率、画质 preset 与对照组提交，不要混比实玩可见窗口与隐藏/离屏基准。

## 提交 PR

- **分支与标题**：遵循 GitHub Flow，从最新 `main` 创建短期分支（详见 [分支与 PR](docs/ci.md#分支与-pr)）。PR 标题尽量简洁明确，推荐使用英文常规前缀（如 `fix:`、`feat:`、`perf:`、`docs:`、`ci:`）。
- **正文与验证**：按 [PR 模板](.github/pull_request_template.md) 说明改动取舍、实测结果与未覆盖范围；新增或更新资产时注明来源与许可。本地检查通过不代表远端 CI 或实机通过，未运行 GPU 或游戏测试请如实说明。

## 文档同步

- 遵循 [文档维护方式](docs/README.md#维护方式)，每项约定在一篇主文档中维护，其他位置链接过去；区分现行实现、设计草案与 `docs/history/` 历史记录。
- 中英文成对文档（如 `README.md` / `README.zh-cn.md`、`BUILD.md` / `BUILD.zh-cn.md`）尽量同步更新。
