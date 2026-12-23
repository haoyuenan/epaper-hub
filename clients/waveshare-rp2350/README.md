# 微雪 RP2350-ePaper-1.54 固件（重建源码）

适用于 **Waveshare RP2350-ePaper-1.54**，使用 **Pico SDK 2.1.1**。

> 说明：这份源码最初是从板子里原有的 `ePaper Hub RP2350` 固件二进制反推、重建出来的 C 工程，
> 不是丢失的原始工程。主流程、串口命令、显示模式、SHTC3 温湿度补偿、电池锁存等行为按原固件还原，
> 之后在此基础上做了可靠性、低功耗和工程化加固。原始镜像备份在仓库根目录的
> `backups/rp2350_epaper/`（被 gitignore）。

## 功能

- 串口命令：`status`、`version`、`uptime`、`df`、`card`、`set YYYY-MM-DD HH:MM:SS`、
  `mode clock/books/trend/device/settings/calendar`、`next`、`open`、`back`、`refresh`、
  `sleep [sec]`、`alarm HH:MM|off`、`beep`、`twinkle`、`ls`、`cat`、`rm`、`mkdir`、`send`、`recv`
- 时钟天气：PCF85063 RTC、SHTC3 温湿度（含板级发热补偿）、USB 12/24 小时制、1/3/5/15/30/60 分钟刷新
- 农历/日历/日程：时钟页顶部农历行；月历页支持翻月、日程圆点和最近日程提示（`/schedule.txt`）
- 趋势图：读取 `/logs/env.csv` 最近最多 96 条温湿度记录
- 书籍：`/books/<目录>/meta.json` + `content.txt`，书架、翻页和 `rp2350.pos` 进度记录（>64 KB 的书会在末页提示内容已截断）
- 设备信息、设置、PWR 按键短按/长按/双击
- 闹钟：存 SD 卡 `0:/alarm.txt`，到点显示 ALARM 页、LED 闪烁并播放提示音

## 硬件配置

- MCU：RP2350A，16 MB Flash；USB CDC 控制台
- 电池锁存：`GPIO28`（`BAT_Control`）启动即拉高
- 按键：`GPIO24`（PWR，低电平有效，上拉）；LED：`GPIO25`
- 电池电压：`GPIO29` / ADC3（200K/200K 分压）
- e-Paper SPI1：CS=9，SCK=10，MOSI=11，DC=12，电源使能=13，RST=14，BUSY=15
- I2C1：SDA=6，SCL=7；PCF85063(0x51)、SHTC3(0x70)、ES8311(0x18)
- TF/SD SPI0：CLK=18，MOSI=19，MISO=20，CS=23（FatFs，长文件名 UTF-8）
- 音频：MCLK=GPIO3、BCLK=GPIO4、LRCK=GPIO5、DOUT=GPIO1、PA=GPIO0

## 温湿度补偿

SHTC3 原始换算：`temp = raw_t * 1750 / 65536 - 450`（0.1℃），`hum = raw_h * 1000 / 65536`（0.1%）。

板子运行时 RP2350 和充电电路会发热。温度按供电状态做经验热补偿：USB 供电 -4.5℃、电池供电 -3.1℃；
物理换算前湿度分别做 USB ×0.97、电池 ×1.03 的板级微调。凡是 USB 数据连接或检测到充电，都按 USB 热状态处理。

SHTC3 输出的是传感器温度 `T_s` 下的相对湿度，而板外环境温度 `T_a = T_s - ΔT`。湿度补偿保持水汽分压不变，
用 Magnus 饱和水汽压公式做温度换算：

```text
RH_amb = RH_sensor × e_sat(T_s) / e_sat(T_a)
e_sat(T) = 6.112 × exp(17.62 × T / (243.12 + T))  [hPa]
```

结果限制在 0–100%。温度显示为日期同字号（字体索引 2），格式如 `16.3℃ 52.4%`。

## 构建

先加载编译环境：

```powershell
. E:\Programs\pico-env\env.ps1
```

或者双击 `E:\Programs\pico-env\pico-cmd.cmd`。

```powershell
cd clients\waveshare-rp2350
mkdir build
cd build
cmake -G Ninja ..
ninja
```

- 固件版本从仓库根目录的 `firmware-versions.json` 读取（`tools/firmware.py current waveshare-rp2350`），
  不再写死在源码里；分配新版本用 `python tools/firmware.py reserve waveshare-rp2350`。
- 板型默认 `waveshare_rp2350_epaper_154`，可显式传入 `-DPICO_BOARD=...` 覆盖。
- 低层调试命令（`fbstat`、`aon`、`alarmtest`）默认关闭，需要时在 CMake 加 `-DEPHUB_DEBUG_CONSOLE=ON`。

产物：

- `build/epaper_hub_rp2350.uf2`（可拖入 RP2350 BOOTSEL 盘）
- `build/epaper_hub_rp2350.bin`

### 刷机

USB 连接板子后先备份，再刷入：

```powershell
picotool load build/epaper_hub_rp2350.bin -t bin -o 0x10000000 -f -v
```

### 主机侧测试

纯逻辑模块（农历/公历、UI 字形宽度/居中裁切/UTF-8 解码）有主机侧单元测试，需要本机 C 编译器
（Linux/macOS 的 `cc`/`gcc`/`clang`，或 Windows 开发者命令行 / `pico-env` 里的 MSVC `cl`）：

```powershell
python clients/waveshare-rp2350/tests/run_host_tests.py
```

## 目录结构

```text
clients/waveshare-rp2350/
├── CMakeLists.txt
├── README.md
├── pico_sdk_import.cmake
├── board/waveshare_rp2350_epaper_154.h
├── examples/schedule.txt
├── src/
│   ├── main.c          # 主循环、模式调度、按键、电源状态机、串口命令、设备/设置/闹钟渲染
│   ├── settings.c/.h   # 设置持久化（SD 原子写 + POWMAN scratch + 代次校验/旧版迁移）
│   ├── alarm.c/.h      # 闹钟配置、SD 保存、响铃判定窗口与“已响”标记
│   ├── media.c/.h      # SD 挂载与书籍读取/分页（唯一 SD 内容视图）
│   ├── info_modes.c/.h # 日历/日程/趋势页绘制
│   ├── lunar.c/.h      # 公历换算与农历（1900–2100 表，越界保护）
│   ├── ui.c/.h         # 200x200 帧缓冲文字/图形绘制（超宽自动裁切）
│   ├── ui_font_data.c/.h # ASCII + 485 个 Unicode 字形点阵
│   ├── bsp_epd.c/.h    # SSD1681 1.54 寸墨水屏驱动
│   ├── i2c_bus.c/.h    # 共享 I2C1 初始化与 9 脉冲总线恢复
│   ├── rtc.c/.h        # PCF85063 驱动（写后回读校验）
│   ├── shtc3.c/.h      # SHTC3 驱动与补偿
│   ├── sd_spi.c/.h     # SD 卡 SPI 块设备
│   ├── diskio.c        # FatFs 磁盘接口
│   ├── battery.c/.h    # 电池电压/电量曲线/充电检测提示
│   ├── logbook.c/.h    # env.csv 追加与 5 分钟节拍判定
│   ├── file_sync.c/.h  # USB 串口文件同步
│   └── audio.c/.h、es8311.c/.h、audio_pio.pio  # 提示音与 ES8311 编解码器
├── tests/              # 主机侧单元测试（test_lunar.c、test_ui.c、run_host_tests.py）
└── third_party/fatfs/  # FatFs（MIT / FatFs license）
```

## 行为说明

### 电源与低电保护

- 电池供电电压 ≤ 3.30V 时显示 `LOW BAT` / `Charge battery` 画面，关闭屏幕并释放 `GPIO28` 电池锁存脚自动断电。
- 若释放锁存后板子仍由外部供电（例如只供电不枚举的充电头），固件会监测 USB 枚举、电池电压回升或 PWR 按键，
  恢复锁存并继续运行，同时标记“检测到充电”，避免反复进入低电关机。
- 电量按单节锂电分段曲线换算；低电关机使用 3 次采样中位数，避免刷新电流造成的瞬时压降误触发。
- 低于 10% 时时钟页显示 `LOW` 并降低刷新频率到 15 分钟。
- 深睡期间只有 RTC/AON 定时器和 PWR 按键能唤醒：**电池深睡时插 USB 数据线不会立刻唤醒设备**，
  需要按一下 PWR 键；这是当前硬件的限制（USB VBUS 未接入可用 GPIO）。
- 电池深睡使用 RP2350 Pstate 深度睡眠（关闭 switched core、XIP cache 和 SRAM），唤醒后从 boot ROM 重启。

### 设置持久化与状态保存

- 设置页可修改：时钟 12/24 小时制、刷新间隔（1/3/5/15/30/60 分钟）、温度单位、日历周起始日、局刷开关、农历开关。
- 设置保存到 SD 卡 `0:/settings.txt`（`gen=` 代次 + 各设置项），采用临时文件 + 改名原子写入；
  同时镜像到 POWMAN 常开 scratch 寄存器 0/1。开机优先采用代次较新的那份，代次相同则以 SD 文件为准
  （方便用 USB 文件同步手工修改）。旧版固件在 scratch 4/5 里的设置会在首次启动时自动迁移。
- 页面模式（`UI state`）保存在 scratch 2，闹钟“今天已响”标记保存在 scratch 3；不使用 4–7（bootcode 保留区）。
- 设置写入失败（卡在但写失败）会显示 `Save failed`；无卡时表示仅 scratch 生效，仍显示 `Saved`。
- 刷新失败不会睡满整个刷新周期，而是按 30s/60s/120s…（不超过刷新间隔）退避重试。

### 闹钟

- `alarm HH:MM` / `alarm off`，保存到 `0:/alarm.txt`。
- 到点显示 ALARM 页面、LED 闪烁并通过 ES8311 播放提示音；短按 PWR 或串口 `next/open/back` 停止。
- 定时唤醒可能因 LPOSC 漂移或刷屏耗时落在目标时间之后，因此响铃判定使用 5 分钟窗口而不是精确分钟，
  并且“已响”标记持久化到 scratch，避免深睡唤醒后同一闹钟重复响。
- 连续响铃 60 秒后自动停止，避免电池模式下持续耗电；停止后关闭功放和 PIO 时钟。
- 闹钟配置在 SD 卡上，拔卡后不会加载（`status` 不显示 `Alarm`）。

### SD 日志与趋势

- 每约 5 分钟向 `0:/logs/env.csv` 追加一行：`time,temp_c,hum_rh,battery_v,usb`。
- 节拍按 RTC 时间和文件最后一行的实际时间戳判定，不依赖会随深睡重启清零的 RAM 计时器；
  刷新间隔为 1/3/5 分钟时约每 5–6 分钟记一条，RTC 未校时时不写日志。
- 趋势页读取文件末尾最多 96 条记录绘制温湿度曲线。

### USB 串口文件同步

- `ls [path]`、`cat <path>`、`mkdir <path>`、`rm <path>`、`recv <path> <size>`、`send <path>`
- 配套脚本：`tools/rp2350_sync.py`（需要 `pip install pyserial`）
- 文件名按 UTF-8 存储与显示（FatFs LFN Unicode UTF-8），支持中文目录/书名。

### 局刷与屏幕电源管理

- 时钟刷新、页面翻页等常规更新使用 SSD1681 局刷；每 12 次局刷或切换模式、闹钟响铃、执行 `refresh` 时自动全刷清除残影。
- 睡眠前先向屏幕发送深度休眠命令并关闭 3.3V 电源；唤醒后的首次刷新自动重新上电并全刷。
- 提示音使用完毕后关闭 PA 和 PIO 状态机，下次发声再按需启动。

### 看门狗与错误恢复

- 5 秒硬件看门狗；主循环、屏幕忙等待、SD 块读写、音频输出和长文件传输均定期喂狗。
- 看门狗复位后可在 `status` 中看到 `Recovery: watchdog reset detected`。
- I2C 使用带超时的读写，失败时执行 9 脉冲 + STOP 总线恢复并重试一次；ES8311 同样使用带超时 I2C。
- SD 读写失败后自动卸载并重新挂载卡；无卡时 CMD0 快速失败，避免每次深睡唤醒都长时间重试。
- 屏幕刷新超时后断电，下次按退避间隔重试。

## 已知限制

- 原始固件二进制来自反推重建，没有原厂行为回归基线；除主机单元测试外，硬件相关改动需要真机验收。
- 没有接入网关 OTA：更新通过 USB `picotool` 手工刷写。
- 电池供电深睡中插入 USB 不会自动唤醒（需按 PWR）。
- 趋势页仅显示最近 96 条日志；书籍单本上限 64 KB（超出会提示截断）。
