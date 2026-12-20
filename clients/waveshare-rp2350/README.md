# 微雪 RP2350-ePaper-1.54 固件（重建源码）

适用于 **Waveshare RP2350-ePaper-1.54**，使用 **Pico SDK 2.1.1**。

> 说明：这份源码是从板子里原有的 `ePaper Hub RP2350` 固件二进制反推、重建出来的 C 工程，
> 不是丢失的原始工程。主流程、串口命令、显示模式、SHTC3 温湿度补偿、电池锁存等行为按原固件还原；
> SD 卡书籍/词库/相框部分根据固件的字符串和文件约定重新实现，属于尽力兼容版本。

## 功能

- 串口命令：`status`、`card`、`set YYYY-MM-DD HH:MM:SS`、`mode clock/books/vocab/photos/settings/device`、`next`、`open`、`back`、`refresh`
- 时钟天气：PCF85063 RTC、SHTC3 温湿度（含板级发热补偿）、USB 12/24 小时制、1/3/5 分钟刷新
- 书籍：`/books/<目录>/meta.json` + `content.txt`，支持书架、翻页和 `rp2350.pos` 进度记录
- 背单词：`/vocab/deck.json`（`words` 数组：`word/phonetic/meaning/example`）+ `/vocab/mastered.txt`
- 相框：`/photos/order.txt` 或目录扫描 `.epimg`（200×200 1-bit，5000 字节）
- 设备信息、设置、PWR 按键短按/长按/双击

## 硬件配置

- MCU：RP2350A，16 MB Flash；USB CDC 控制台
- 电池锁存：`GPIO28`（`BAT_Control`）启动即拉高
- 按键：`GPIO24`（PWR，低电平有效，上拉）
- e-Paper SPI1：CS=9，SCK=10，MOSI=11，DC=12，电源使能=13，RST=14，BUSY=15
- I2C1：SDA=6，SCL=7；PCF85063(0x51)、SHTC3(0x70)
- TF/SD SPI0：CLK=18，MOSI=19，MISO=20，CS=23（FatFs）

## 温湿度补偿

SHTC3 原始换算：`temp = raw_t * 1750 / 65536 - 450`（0.1℃），`hum = raw_h * 1000 / 65536`（0.1%）。

板子运行时 RP2350 和充电电路会发热。温度按供电状态做经验热补偿：USB 供电 -4.5℃，电池供电 -3.1℃；物理换算前湿度分别做 USB ×0.97、电池 ×1.03 的板级微调。

SHTC3 输出的是传感器温度 `T_s` 下的相对湿度，而不是板外环境温度 `T_a = T_s - ΔT` 下的相对湿度。湿度补偿不再使用固定乘数，而是保持水汽分压不变，用 Magnus 饱和水汽压公式做温度换算：

```text
RH_amb = RH_sensor × e_sat(T_s) / e_sat(T_a)
e_sat(T) = 6.112 × exp(17.62 × T / (243.12 + T))  [hPa]
```

这样 USB/电池自热不同、环境温度变化时会自动修正，且显示温度 T_a 与显示湿度 RH_amb 在物理上一致；结果限制在 0–100%。

温度显示为日期同字号（字体索引 2），格式如 `16.3℃ 52.4%`。`℃` 使用固件自带中文字库里的 U+2103 字形。

## 构建

先加载编译环境：

```powershell
. E:\Programs\pico-env\env.ps1
```

或者双击 `E:\Programs\pico-env\pico-cmd.cmd`。

```powershell
cd E:\OpenProjects\epaper-hub\clients\waveshare-rp2350
mkdir build
cd build
cmake -G Ninja -DPICO_BOARD=waveshare_rp2350_epaper_154 ..
ninja
```

产物：

- `build/epaper_hub_rp2350.uf2`（可拖入 RP2350 BOOTSEL 盘）
- `build/epaper_hub_rp2350.bin`

### 刷机

USB 连接板子后可以先备份，再刷入：

```powershell
picotool load build/epaper_hub_rp2350.bin -t bin -o 0x10000000 -f -v
```

## 目录结构

```text
clients/waveshare-rp2350/
├── CMakeLists.txt
├── README.md
├── pico_sdk_import.cmake
├── board/waveshare_rp2350_epaper_154.h
├── src/
│   ├── main.c          # 主循环、模式、串口、按键、设置
│   ├── media.c/.h      # 书籍/词库/相框的 SD 内容处理
│   ├── ui.c/.h         # 200x200 帧缓冲文字/图形绘制
│   ├── ui_font_data.c/.h # 从原固件提取的 ASCII + 464 个 Unicode 字形
│   ├── bsp_epd.c/.h    # SSD1681 1.54 寸墨水屏驱动
│   ├── rtc.c/.h        # PCF85063 驱动
│   ├── shtc3.c/.h      # SHTC3 温湿度驱动与补偿
│   ├── sd_spi.c/.h     # SD 卡 SPI 块设备
│   └── diskio.c        # FatFs 磁盘接口
└── third_party/fatfs/  # FatFs（MIT / FatFs license，随 Pico SDK TinyUSB 分发）
```

## 备注

- 原固件二进制备份保留在仓库根目录的 `backups/rp2350_epaper/`（该目录被 gitignore）。
- 重建源码未在未授权情况下覆盖板子当前固件；确认需要更新时再执行 `picotool load`。

## 新增功能（重建版扩展）

- **电池电量与低电保护**
  - ADC 读取 GPIO29 电池电压，时钟页和 `status` 显示电量百分比、电压、USB/电池状态
  - 低于 5% 时屏幕上显示 `LOW BAT`，并降低刷新频率到 15 分钟
- **定时休眠/唤醒**
  - 电池供电时主循环使用 RP2350 AON timer + `__wfi()` 低功耗等待，按刷新周期唤醒；PWR 键边沿可随时唤醒
  - USB 供电时保持全速响应串口
- **闹钟**
  - 串口命令：`alarm HH:MM`、`alarm off`
  - 闹钟保存到 SD 卡 `0:/alarm.txt`，到点显示 ALARM 页面、LED 闪烁并通过 ES8311 播放提示音
  - 按 PWR 键或串口发送 `next/open/back` 可停止闹钟
- **SD 温湿度/电量日志**
  - 每 5 分钟自动追加到 `0:/logs/env.csv`
  - 列：`time,temp_c,hum_rh,battery_v,usb`
- **USB 串口文件同步**
  - `ls [path]`：列目录
  - `cat <path>`：查看文本文件
  - `mkdir <path>` / `rm <path>`：建目录/删除
  - `recv <path> <size>`：电脑 -> 开发板（打印 `READY size` 后发送原始字节）
  - `send <path>`：开发板 -> 电脑（打印 `FILE size` 后输出原始字节）
  - 配套脚本：`tools/rp2350_sync.py`（需要 `pip install pyserial`）
- **提示音**
  - `beep` 命令测试 ES8311 + PIO 喇叭输出

> 说明：低功耗目前使用 AON timer + WFI 轻量休眠；如果后续需要更长续航，可以继续升级到 RP2350 dormant 模式。音频输出引脚按官方图配置（MCLK=GPIO3、BCLK=GPIO4、LRCK=GPIO5、DOUT=GPIO1、PA=GPIO0）。



## 日历 / 农历 / 日程 / 趋势图（新增）

### 时钟页

- 顶部日期增加星期：`2026-12-20 Sun`
- 时间上方新增农历一行（始终显示中文农历）：例如 `农历 十一月十二`，闰月带 `闰` 前缀
- 日历页面底部如果 SD 卡有 `/schedule.txt` 且存在未来日程，会显示最近一条：`D-12 Christmas`

日程文件格式（`/schedule.txt`，一行一条）：

```text
2026-12-25 Christmas
2027-01-01 New Year
```

日期后跟空格和标题；标题显示宽度超过 180px 时自动截断。

### 新模式

串口 `mode` 命令新增：

- `mode calendar`：当前月份日历，高亮今天
- `mode trend`：读取 `/logs/env.csv`，显示最近最多 96 条温度/湿度趋势曲线

PWR 短按会按 `clock -> calendar -> books -> vocab -> photos -> settings -> device -> trend -> clock` 循环，第一次短按直接进入日历页。
