# SmartBar 板级外设测试

本目录用于首版硬件逐项点测，不依赖尚未完成的显示和协议业务。

## 测试固件

在 `software/` 下执行：

```bash
pio run -e genericCH582F-test-ds1307 -t upload
pio run -e genericCH582F-test-w25q64 -t upload
pio run -e genericCH582F-test-aht30 -t upload
pio run -e genericCH582F-test-ws2812 -t upload
pio run -e genericCH582F-test-buzzer -t upload
pio run -e genericCH582F-test-lcd -t upload
```

烧录后使用 USB 数据线连接板载 USB 口。Windows/Linux/macOS 会枚举出一个 USB
CDC 虚拟串口；在串口助手中以 115200 8-N-1 打开即可查看测试日志。

```bash
pio device monitor
```

测试固件的日志默认通过 USB CDC 输出，不再需要 UART 转 USB 模块。`board_test_init()`
初始化 USB 后，测试循环会调用 `usb_cdc_poll()` 保持枚举和收发处理。

启动后固件会等待最多 8 秒；串口软件打开 USB CDC 或按一次 BOOT（PB22）
并松开后，会立即开始测试。测试结束后仍可再次按 BOOT 重新运行，无需重新烧录。

## 点测项

- DS1307：I2C 地址 ACK、秒寄存器 CH 位、日期寄存器、最后一个 RAM 字节往返。
- W25Q64：JEDEC ID、状态寄存器，最后一个 4KiB 扇区的 256 字节模式写入/校验，并恢复原数据。
- AHT30：地址 ACK、初始化、状态位、一次有效温湿度读取和 CRC。
- WS2812：PA10/TMR1+DMA 固定时序刷新，依次显示红、绿、蓝、白、彩虹和熄灭。
- 蜂鸣器：PA11/TMR2 以 2700Hz、最大 30% 危险占空比限制进行短提示音测试。
- NV3007 LCD：PA4 RST、PB4 RS、PA12 CS、PA13 SCK、PA14 MOSI、PB7 背光；
  硬件复位后执行初始化序列，并依次显示红绿蓝白、彩条和熄灭画面。

测试工程使用 CH582F 的 32MHz 外置晶振作为 HSE，并由 PLL 切换到 60MHz 系统主频。
