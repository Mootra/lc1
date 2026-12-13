# 技术债务

以下条目尚未处理，调整方向供后续实现时评估。性能相关判断来自源码，尚未进行 benchmark。
待确认项保留在对应条目中，不阻塞其他工作；未定 gameplay 规则见 [Gameplay 待确认项](gameplay-questions.md)。

## 优先处理

- [ ] **按 definition 准备 animation metadata。** GameWorld 在装配角色时调用 resolve_character_motion；读取 motion profile 或外部 model 的 animation duration 会进入完整 model import，WorldPresentation 随后又为显示加载 model。同模型角色也未共享这一步解析结果。
  建议按 definition 准备并复用 animation metadata，再用于角色装配。攻击时序继续由 simulation 决定。后续用同模型多角色的加载次数和耗时验证收益。
  [角色约定](../character.md) · [角色装配](../../liblc1/src/game/world/game-world.cpp) · [motion profile 加载](../../liblc1/src/game/character/animation-motion.cpp) · [animation duration 解析](../../liblc1/src/game/character/model-config.cpp)
