# 注意：此插件存在严重缺陷，于HOS17.0.1系统加载后会开机报错！请勿加载！
# SwitchAnimSpeed（NS 相册动画倍速切换小程序）

这是一个基于 `libnx` 开发的 Nintendo Switch 自制软件（`.nro`），可以直接在主机相册里实时调节当前生效主题（`ResidentMenu.szs`）的 HOS 主菜单动画速率，并提供一键热重启（`Reboot to Payload`）免注入生效。

## 核心特性
* **7 档预设倍速**：`0.50x` / `0.75x` / `1.00x (原速)` / `1.25x` / `1.50x` / `2.00x` / `3.00x`。
* **自动备份防损**：首次调节时自动把原 `ResidentMenu.szs` 备份为 `ResidentMenu.szs.orig.bak`，后续反复切换倍速始终从原备份重新计算，绝不累积浮点误差。
* **保留状态动画与曲线手感**：自动跳过 `FrameSize <= 1` 的静态开关动画（如 `RdtBase_SystemAppletPos.bflan`），对动态 `.bflan` 同步缩放 `FrameSize`、关键帧 `Frame` 以及埃尔米特样条切线斜率 `Slope`。
* **一键热重启**：按 `+` 键调用 `spsmShutdown(true)`，配合大气层 `/atmosphere/reboot_payload.bin` 免注入直接重启生效。

---

## 编译生成 `.nro` 的两种方式

### 方式一：GitHub Actions 零配置云编译（推荐，无需本地装环境）
1. 在 GitHub 新建一个仓库，把本目录全部文件（含 `.github/workflows/build.yml`）上传/推送上去。
2. 打开仓库顶部的 **Actions** 页面，等待约 1 分钟自动编译完成。
3. 在编译成功的任务底部 **Artifacts** 处下载 `SwitchAnimSpeed-nro`，解压即得 `SwitchAnimSpeed.nro`。

### 方式二：本地 devkitPro 编译
1. 安装 [devkitPro](https://devkitpro.org/wiki/Getting_Started) 并勾选 `Switch Development`（`devkitA64` + `libnx`）。
2. 在 MSYS2 / devkitPro 终端中进入本目录执行：
   ```bash
   make
   ```
3. 根目录即会生成 `SwitchAnimSpeed.nro`。

---

## 主机使用说明
1. 将编译好的 `SwitchAnimSpeed.nro` 放到内存卡 `/switch/SwitchAnimSpeed/SwitchAnimSpeed.nro`。
2. 确保已通过 `NXThemesInstaller` 安装过至少一套主界面主题（内存卡存在 `/atmosphere/contents/0100000000001000/romfs/lyt/ResidentMenu.szs`）。
3. 打开 NS 相册启动 **SwitchAnimSpeed**：
   * `↑ / ↓`：选择倍速档位
   * `A`：立即应用到 `ResidentMenu.szs`
   * `X`：一键恢复 `1.00x` 原始速度
   * `+`：一键热重启（`Reboot to Payload`）使新动画速度立即生效
   * `B / -`：退出程序
