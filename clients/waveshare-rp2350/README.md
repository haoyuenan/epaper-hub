# 微雪 RP2350-ePaper-1.54 固件（重建源码）

适用于 **Waveshare RP2350-ePaper-1.54**，使用 **Pico SDK 2.1.1**。

> 说明：这份源码是从板子里原有的 `ePaper Hub RP2350` 固件二进制反推、重建出来的 C 工程，
> 不是丢失的原始工程。主流程、串口命令、显示模式、SHTC3 温湿度补偿、电池锁存等行为按原固件还原；
> SD 卡书籍/词库/相框部分根据固件的字符串和文件约定重新实现，属于尽力兼容版本。

## 功能

- 串口命令：`status`、`card`、`set YYYY-MM-DD HH:MM:SS`、`mode clock/books/trend/device/settings/calendar`、`next`、`open`、`back`、`refresh`
- 时钟天气：PCF85063 RTC、SHTC3 温湿度（含板级发热补偿）、USB 12/24 小时制、1/3/5 分钟刷新
- 书籍：`/books/<目录>/meta.json` + `content.txt`，支持书架、翻页和 `rp2350.pos` 进度记录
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
  - 电池供电电压 ≤ 3.30V 时显示低电关机画面、关闭屏幕，并释放 GPIO28 电池锁存脚自动断电；检测到 USB 供电时自动恢复
  - 电池电压取 9 次 ADC 采样，去掉最大/最小值后取中间 7 次平均，避免瞬态毛刺误触发低电保护
- **定时休眠/唤醒**
  - 电池供电进入休眠时使用 RP2350 Pstate 深度休眠（关闭 switched core、XIP cache 和 SRAM，休眠前释放 USB，POWMAN 定时器切到 LPOSC），由 AON timer 或 PWR 按键唤醒；唤醒后芯片从 boot ROM 重启
  - 串口 `sleep [sec]` 可手动进入深度休眠并定时唤醒（默认 5 秒）
  - USB 供电时保持全速响应串口
  - 电池深睡唤醒后保留当前页面（POWMAN scratch 记录 mode）；由 PWR 键唤醒时视为一次短按，唤醒后的首帧直接切到下一页，交互后保持唤醒 5 秒再休眠
  - 设置依赖 SD 卡 `settings.txt` 与 POWMAN scratch 恢复；闹钟依赖 SD 卡 `alarm.txt`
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
  - `twinkle` 命令播放《小星星》旋律（C4–A4 方波音序，约 14 秒）
- **局刷与屏幕电源管理**
  - 时钟刷新、页面翻页等常规更新使用 SSD1681 局刷；每 12 次局刷或切换模式、闹钟响铃、执行 `refresh` 时自动做一次全刷清除残影
  - 睡眠前先向屏幕发送深度休眠命令并关闭 3.3V 电源（`bsp_epd_shutdown()`）；唤醒后的首次刷新自动重新上电并全刷
- **设置持久化**
  - 设置页可修改：时钟 12/24 小时制、刷新间隔（1/3/5/15/30/60 分钟）、温度单位（C/F）、日历周起始日（Sun/Mon）、局刷开关、农历显示开关
  - 以上设置保存到 SD 卡 `0:/settings.txt`（`clock12`、`refresh_min`、`temp_f`、`week_mon`、`partial`、`lunar`），并同步镜像到 POWMAN 常开 scratch 寄存器；开机优先从 SD 卡加载，未插卡时从 scratch 恢复，因此电池模式下每次深睡唤醒后刷新间隔等设置不会丢
  - 刷新间隔设为 15/30/60 分钟可显著降低电池耗电，但时钟页的分钟显示会相应变慢
- **设备页与命令补充**
  - 设备页显示固件版本、运行时间、SD 剩余/总容量、RTC、电池、温湿度、显示状态以及当前模式和刷新间隔
  - 串口新增 `version`、`uptime`、`df` 命令；`status` 同步输出固件版本、运行时间、SD 容量和设置保存状态
- **看门狗与错误恢复**
  - 5 秒硬件看门狗；主循环、屏幕忙等待、SD 块读写、音频输出和长文件传输均定期喂狗
  - 看门狗复位后可在 `status` 中看到 `Recovery: watchdog reset detected`
  - I2C 改用带超时的读写，失败时执行总线 9 脉冲恢复并重试一次；SD 读写失败后自动卸载并重新挂载卡；屏幕刷新超时后断电，下次重试从头初始化

> 说明：音频输出引脚按官方图配置（MCLK=GPIO3、BCLK=GPIO4、LRCK=GPIO5、DOUT=GPIO1、PA=GPIO0）。



## 日历 / 农历 / 日程 / 趋势图（新增）

### 时钟页

- 顶部日期增加星期：`2026-12-20 Sun`
- 时间上方新增农历一行（始终显示中文农历）：例如 `农历 十一月十二`，闰月带 `闰` 前缀
- 日历页面底部如果 SD 卡有 `/schedule.txt` 且存在未来日程，会显示最近一条：`D-12 Christmas`
- 日历页长按进入月份浏览：短按下月、长按上月、双击返回当前月；有日程的日期下方显示小圆点

日程文件格式（`/schedule.txt`，一行一条）：

```text
2026-12-25 Christmas
2027-01-01 New Year
12-25 Christmas
```

`YYYY-MM-DD 标题` 为一次性日程，`MM-DD 标题` 为每年重复日程；`#` 开头为注释。标题显示宽度超过 180px 时自动截断。

### 新模式

串口 `mode` 命令新增：

- `mode calendar`：当前月份日历，高亮今天
- `mode trend`：读取 `/logs/env.csv`，显示最近最多 96 条温度/湿度趋势曲线

PWR 短按会按 `clock -> calendar -> books -> trend -> device -> settings -> clock` 循环，第一次短按直接进入日历页。
