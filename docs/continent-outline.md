# 现世大陆轮廓接入

## 现世地貌

默认游戏现在使用 `Continent::make_present()`：海陆轮廓来自
`runtime/client/assets/unused/textures/continent-present.png` 对应的 `docs/map/continent-present.svg`。
主大陆、南部海湾和东侧群岛已经成为地形数据，陆地可以行走，海面阻挡步行。

导出器按现世 SVG 的地貌色块和山脉描边分区。中部为平原，西部为荒原，东部有大片森林，北部为冻原和山脉。北方林带用针叶林，东侧群岛单独标记。
地貌层取自 `gen_continent.py` 的 `layer_washes`。修改这些色值或 filter 时同步更新导出器。
势力边界不参与分区。地形高度、河床和隧道由 [地图参数](map/README.md) 控制，SVG 中的河湖图例不直接生成水体。
城池仍为实际尺寸的体块建筑，进入城池不切换视角或比例。

## 坐标与采样

| 项目 | 当前值 |
|---|---|
| SVG 画布 | 2400×1600，左上角为原点 |
| PNG 尺寸 | 7500×5000；仅作为布局素材，不决定世界尺寸 |
| 世界范围 | 36 000 × 24 000 米，保持 3:2 |
| 地形格 | 2250 × 1500，每格 16 米 |
| 世界原点 | X = −18752、Z = −15744 米 |
| 方向 | 图右为 +X，图下为 +Z，北为 −Z |
| 换算 | X = −18752 + SVG 横坐标 × 15，Z = −15744 + SVG 纵坐标 × 15 |

长风城南门仍在 (0,0)。世界原点对齐 16 m 格线，南门接近原图的 (1250,1050)。
长风城含外围农田为 320 × 384 米，南田村为 128 × 116 米。扩大地图时保留了城门、磨坊、古道、村屋和隧道的局部尺寸。
远方聚落按新海岸和山系重新定位，居民起点和作息点随所属聚落平移。

离线导出器读取 SVG 的 `landshape`，只接受项目使用的闭合绝对 M/L/Z 多边形。
按格子中心采样后，把每行连续同区域的陆地记录为“行号、起始列、结束列（不含）、RegionId”，
没有记录的格子为海域。33 个原始轮廓均有陆地格，共 1,513,363 个陆地格、7,941 段，陆地面积约 387.42 km²。
岸线精度为 16 米，细小岬角可能断开为独立格子；显示与碰撞共用这份采样结果。

## 从城门走到海岸

```text
长风城 (0,0) ──城南大道，宽8米── 南田村 (0,112)
                                      │
                                南湾小径，宽4米
                                      │
                                南湾海岸 (−16,1632)
```

运行 `make run`，玩家出生于 (0,32)，保留城门外的材质展示区。
游戏内三个地点名称分别显示为 `Longwind City`、`Southfield Village`、`South Bay Coast`，
界面和日志使用英文；本文保留中文说明。
沿道路向南穿过村庄，经丘陵抵达海湾。从海岸入口沿 X=−16 继续向南，角色中心在 Z≈1663.7 米处停住，
这包含角色半宽 0.3 米。群岛已经生成，可以用解锁镜头观察；当前没有渡海方式。
WASD、Shift、滚轮、Y、空格和 M 的操作保持原有行为。

原来的五类地形、六类地点小样例仍由 `make_prototype()` 提供给回归测试。
两张地图通过 `liblc1/src/game/continent/layout.cpp` 共用城池和村庄的建筑布局。
现世图另有按各地地貌布置的聚落与港口，位置及居民作息见[地图参数](map/README.md)。

## 生成与检查

```bash
python3 docs/map/export_continent.py
python3 docs/map/export_continent.py --check
python3 docs/map/export_continent.py --preview build/linux-x86_64/Debug/artifacts/continent-outline.svg
```

导出器仅依赖 Python 标准库，输出为已提交的
`runtime/server/maps/present-land.yaml`，包含源 SVG 的 SHA256 和格数 `size: [columns, rows]`。
普通构建和运行直接使用该数据，不需要 Python、SVG 解析库或原图文件。
修改 SVG 轮廓后应重新导出，`--check` 可以发现源图或导出结果过期。
预览图用白线叠加原始海岸，用黄色标记出生点，便于核对方向和地点尺度。

## 性能与验证

基础区块网格为 141 × 94，最东列和最南行裁到实际边界。显示只为观察点附近保留单独区块，
远处分层合并，详见[地形区块](continent.md#地形区块)。

地形碰撞缓存每格是否阻挡，并只检查身体及移动扫掠范围附近的格子。
候选范围多包含一圈邻格，避免世界坐标换算的浮点舍入漏掉贴边碰撞。
建筑碰撞候选由 `Continent::collision_candidates` 提供，见[角色物理](physics.md)。

`world_map` 测试检查地点查询和原型路网。`continent` 检查代表性区域、古道双向通行、地形覆盖与不同 LOD 的接缝。随机对照测试
把阻挡格子展开为完整建筑碰撞体，与局部格子查询比较身体重叠和长距离滑动结果。

```bash
cmake --build --preset linux-x86_64-debug -j 8
ctest --test-dir build/linux-x86_64/Debug --output-on-failure
```
