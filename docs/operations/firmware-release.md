# 固件发布

## 两款固件共用一条版本序列

[台账](../../firmware-versions.json)按分配顺序追加。这里记录的是分配结果，实际发布状态请看目标网关的「固件与诊断」。历史 r1 到 r3 与微雪 v0.9.2 保留旧名。iOS、网关和上游 CrossPoint 的版本独立。

| 固件版本 | 机型 | OTA 序号 | 本地验证 |
| --- | --- | --- | --- |
| v0.9.5 | Xteink X4 | 4 | 已签名，在临时网关完成测试版转稳定版 |
| v0.9.6 | 微雪 1.54 | 使用固件版本 | 已验证镜像版本、上传与下载 |
| v0.9.7 | Xteink X4 | 5 | 树莓派两个渠道均已验签并回读镜像，v0.9.5 真机在线升级成功 |
| v0.9.8 | Xteink X4 | 6 | 看板改版，两个渠道均已验签并回读镜像，真机进度见[验收记录](../products/xteink-x4/validation.md) |
| v0.9.9 | Xteink X4 | 7 | 主机详情和看板配置，树莓派测试版及稳定版回读验签通过 |
| v0.9.10 | Xteink X4 | 8 | 主动推送及中文便签，两个渠道均已回读验签 |
| v0.9.11 | Xteink X4 | 9 | 功能中心、月历和晨报，两个渠道均已回读验签 |
| v0.9.12 | Xteink X4 | 10 | 米家、背单词和电子相框，两个渠道均已回读验签 |
| v0.9.13 | Xteink X4 | 11 | 离线作答、复习排程和学习进度，两个渠道均已回读验签 |
| v0.9.14 | Xteink X4 | 12 | 全屏相框、离线轮播和待机壁纸，两个渠道均已回读验签 |
| v0.9.15 | Xteink X4 | 13 | 唤醒进入功能中心、每日晨报置顶，两个渠道均已回读验签 |
| v0.9.17 | Xteink X4 | 14 | 可同步的自定义首页与续读快捷键，两个渠道均已回读验签 |
| v0.9.18 | Xteink X4 | 15 | 系统设置、独立 ID 与中文字体，两个渠道均已回读验签 |
| v0.9.19 | Xteink X4 | 16 | 无线书库，两个渠道均已回读验签 |
| v0.9.20 | Xteink X4 | 17 | 本机锁屏和独立配对，两个渠道均已回读验签 |

在仓库根目录运行 `python3 tools/firmware.py list` 查看已分配的版本。新镜像准备发布前，只为本次机型执行一次分配。例如下一次发 X4 就执行 `python3 tools/firmware.py reserve xteink-x4`，发微雪则执行 `python3 tools/firmware.py reserve waveshare-154`。表中的镜像已经分配，打包或重试无需再执行。建议由一份同步过的主工作区分配，先提交台账再从别处构建。锁文件只保护同一工作区。

- 一份新固件占用一个版本。另一机型跳过这个版本。取消发布也保留分配记录。测试版转稳定版使用原镜像和原版本。
- 网关从 X4 签名镜像中的标记或微雪应用描述符核对版本，在 `data/ota/versions/` 记录机型和 SHA-256。清除渠道仍保留记录。备份与迁移时保留整个 OTA 目录。
- X4 的 OTA 序号独立递增，用来兼容旧固件的签名与升级判断。界面优先显示固件版本。比较升级时只看本机型的渠道。

## Xteink X4

先按[客户端指南](../../clients/xteink-x4/README.md)构建，再在 Mac 上核对公钥并签名。以下示例使用 v0.9.20。

```sh
cmp clients/xteink-x4/ota-public-key.pem gateway/internal/hub/x4.pem
python3 clients/xteink-x4/package_release.py clients/xteink-x4/build/epaper-hub-x4-v0.9.20.bin \
  --signing-key backups/xteink-x4/ota-signing-key.pem \
  --output clients/xteink-x4/build/ota-v0.9.20
```

新网关管理页进入「固件与诊断 → Xteink X4」，选择渠道，上传同一目录的 latest.json 和哈希命名的 .bin。先验签与核对镜像，再归档清单，最后原子切换渠道。私钥只在开发机使用。

稳定版对应 latest，测试版对应 beta，两者共用版本号和信任公钥。同一镜像可以从测试版提升到稳定版。渠道用于选择分发路径，签名不绑定渠道。r1 和 r2 只认稳定版，2026-12-14 稳定版从 v0.9.19 更新至 v0.9.20（OTA 序号 17）。在线回退需用更高编号重新构建已知可用代码，紧急恢复见 [X4 恢复](../products/xteink-x4/recovery.md)。

旧网关仅支持手工发布。先将哈希命名的镜像复制到 data/ota/xteink-x4/ 并核对摘要，再在同一目录用临时文件原子替换 latest.json。两种方式均需从[设备接口](../../contracts/xteink-x4-ota.md)回读清单、镜像和 SHA-256，最后检查设备重启后的实际版本。

## 微雪 1.54

在微雪区域上传 ESP32-S3 的 epaper_hub_v1.bin，页面从应用镜像读取版本，可选填更新说明。旧镜像若未嵌入规范版本号，需要重新构建后才能在新网关发布。单槽上限 0x1F0000 字节。沿用 data/ota/firmware.bin 与 meta.json，清除微雪发布不会删除 X4 发布。详见[微雪指南](../../clients/waveshare-154/README.md)。

## 微雪 RP2350-ePaper-1.54

RP2350 固件同样从共享台账分配版本（机型 `waveshare-rp2350`，当前 v0.9.23），构建时由 `clients/waveshare-rp2350/CMakeLists.txt` 读取。该机型暂未接入网关 OTA 与自动更新检查，发布通过 USB `picotool` 手工刷写，见[固件说明](../../clients/waveshare-rp2350/README.md)。
