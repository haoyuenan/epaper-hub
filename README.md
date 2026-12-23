# ePaper Hub

<p align="center"><img src="docs/assets/device-hero.svg" alt="ePaper Hub" width="680" /></p>

树莓派家庭网关整合天气、主机、米家与媒体数据。微雪 1.54、Xteink X4、iPhone 和 Web 看板共用设备接口，各自保留独立的交互方式。

[文档首页](docs/README.md) · [系统架构](docs/architecture.md) · [更新日志](CHANGELOG.md) · [MIT 许可](LICENSE)

| 产品 | 功能 | 上手 |
| --- | --- | --- |
| Xteink X4 | CrossPoint 阅读、家庭看板、月历、晨报、米家、词卡、相框和签名更新 | [功能中心](docs/products/xteink-x4/README.md) · [安装](docs/products/xteink-x4/installation.md) · [验收状态](docs/products/xteink-x4/validation.md) |
| 微雪 1.54 | 七种桌面模式、语音和 BLE 中转 | [产品指南](docs/products/waveshare-154/README.md) |
| 微雪 RP2350-ePaper-1.54 | 低功耗时钟、农历日历、书籍、USB 串口文件同步 | [固件说明](clients/waveshare-rp2350/README.md) |
| iPhone | 桥接、遥控、AI 与桌面小组件 | [应用指南](docs/products/ios/README.md) |
| 树莓派网关 | Go HTTP 服务、Python 集成、SQLite 和 React 管理页 | [部署](docs/operations/deployment.md) · [本机开发](gateway/README.md) |

## 固件版本

三款硬件（Xteink X4、微雪 1.54、微雪 RP2350-ePaper-1.54）共用[版本台账](firmware-versions.json)。通过[发布流程](docs/operations/firmware-release.md)为下一份固件分配唯一版本。设备只检查本机型的更新。

## 仓库结构 Repository Structure

```text
epaper-hub/
├── firmware-versions.json   # 固件版本分配记录
├── clients/
│   ├── waveshare-154/       # 微雪 ESP-IDF 固件
│   ├── waveshare-rp2350/    # 微雪 RP2350-ePaper-1.54 固件（Pico SDK）
│   ├── xteink-x4/           # CrossPoint 看板及构建脚本
│   └── ios/ePaperHubApp/    # SwiftUI 伴侣应用及小组件
├── gateway/                 # 树莓派 Docker 网关及其 Web 页面
├── contracts/               # 客户端与网关共享的接口约定
├── docs/                    # 架构、使用指南、硬件档案及设计记录
└── tools/                   # 版本分配、串口探测与字库生成工具
```
