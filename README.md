# 栖时天气钟｜动态壁纸、生日礼盒与歌词播放器

栖时天气钟（Qishi Weather Clock）是为微雪 **ESP32-S3-Touch-AMOLED-2.16** 制作的桌面固件，基于 maxiumlee 的 [ESP32-S3-LVGL-Clock](https://github.com/maxiumlee/ESP32-S3-LVGL-Clock/tree/299ab2e63ea85f3463edc8fd8fd75142573c50fa) 二次开发。

- **动态天气待机**。壁纸在屏幕上方循环播放，底部显示时间、天气图标和温度。短按 PWR 进入低功耗睡眠，再按 KEY 可在动态天气、三套表盘和相册之间循环。
- **日历与生日礼盒**。日历显示最近事件倒计时，支持阳历、农历和闰月生日。礼盒可离线打开，展示蛋糕、祝福和花束。
- **声屿播放器**。支持 TF 卡上的 MP3、WAV 和同名 UTF-8 LRC，包含逐行歌词、词级时间戳和三套配色。
- **桌面工具**。每日一言、闹钟、水平仪、电子木鱼、小智语音、相册和视频播放。
- **手机网页后台**。通过设备热点配置 Wi‑Fi、日历、待机亮度和天气，也可管理相册并上传音乐、歌词、视频和动态壁纸。

![三套指针表盘](docs/images/01-clock-themes.png)

![生日礼盒开场、蛋糕、祝福和花束](docs/images/11-birthday-gift.png)

[完整操作手册](docs/使用说明.md)

## 从源码构建

需要 Arduino IDE 2.x 或 Arduino CLI、Espressif Arduino ESP32 **3.3.10**。使用 USB 数据线连接目标板。Arduino IDE 中打开 `arduino/08_LVGL_Clock/08_LVGL_Clock.ino`，编译时使用仓库的 `arduino/libraries`，可按以下命令指定。

```powershell
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=custom,PSRAM=opi,CDCOnBoot=cdc" --libraries arduino/libraries --build-path build arduino/08_LVGL_Clock
```

在 Arduino IDE 中对应选择 ESP32S3 Dev Module、16 MB Flash、OPI PSRAM 和 USB CDC On Boot。项目包含 `partitions.csv`。使用 Arduino IDE 时可直接选择串口并上传；使用独立烧录工具时，完整合并镜像写入 `0x0`，仅程序镜像写入 `0x10000` 适用于已安装同一分区方案的设备。

源码可在天气凭据为空时构建。开机后从网页后台填入自己的 API Host、Key 和位置。也可复制 `clock_weather_config.example.h` 为被 Git 忽略的 `clock_weather_config.h` 进行本地配置。首次使用小智需要联网并按设备提示绑定。

代码检查使用 Node.js。

```powershell
node --test tests/*.test.cjs
```

## TF 卡

将 FAT32 卡上的素材按下列目录存放。

| 类型 | 示例路径 |
| --- | --- |
| 动态天气 | `/wallpaper/clear/clear_02.jwp` |
| 同名竖屏壁纸 | `/wallpaper/clear/rotated/clear_02.jwp` |
| 音乐与歌词 | `/music/song.mp3` 和 `/music/song.lrc` |
| 视频与音轨 | `/video/clip.mjpeg` 和可选的 `/video/clip.wav` |

动态天气 JWP 从 [原作者壁纸目录](https://github.com/maxiumlee/ESP32-S3-LVGL-Clock/tree/main/tfcard/wallpaper) 获取。项目提供 [壁纸转换源码](tools/wallpaper_builder) 和 [视频转换源码](tools/windows_converter)。电子木鱼的开源版内置原创图案和合成音，并保留 TF 卡自定义接口。

## 许可证

本项目代码以 [Apache License 2.0](LICENSE) 发布。原工程及第三方组件各自的许可与限制见 [NOTICE.md](NOTICE.md)，其中 ESP Audio Codec 和 ESP_NEW_JPEG 为仅供 Espressif 产品使用的预编译依赖。
