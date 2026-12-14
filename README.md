# AudioSwitch

**一个快捷键，换掉 Windows 的默认扬声器或麦克风。**

Windows 11 里换个输出设备要点三次：点音量 → 展开 → 选设备。AudioSwitch 把这件事变成一次按键：每个设备一个专属热键，外加一个循环切换键和一张屏幕提示。

纯 Win32 / C++，单个约 600 KB 的静态 exe，不装运行时、不要管理员权限、没有后台服务。

![设置窗口](docs/screenshot-settings.png)

---

## 功能

- **每个设备一个热键** —— 5 个播放设备就是 5 个键，按哪个切哪个
- **循环键** —— 按顺序在勾选过的设备间轮换，没插的设备自动跳过
- **屏幕提示** —— 切换后在屏幕顶部弹一张卡片，全屏游戏和演示模式下自动不弹
- **录音设备同样支持** —— 麦克风单独一套键
- **设置窗口** —— 点键帽直接录新键，冲突实时红字说明是谁占用，并给一个空闲的替代键
- **托盘**：左键打开设置，右键出菜单（设备列表、静音、开机自启、退出）
- **配置是纯文本**，可以手改、可以版本管理
- 开机自启、单实例、便携模式（`portable.txt`）、DPI 缩放

| 切换时的提示 | 麦克风静音 |
|---|---|
| ![OSD](docs/screenshot-osd.png) | ![麦克风](docs/screenshot-mic.png) |

---

## 下载与使用

1. 从 [Releases](https://github.com/kai693/AudioSwitch/releases/latest) 下载 `AudioSwitch-1.0.7.zip`，解压到任意目录
2. 双击 `AudioSwitch.exe` —— 它在托盘里运行（Windows 11 默认把新图标收进右下角的 `^`，拖出来即可常驻）
3. 直接按下面的键试试

建议放在 `%LOCALAPPDATA%\Programs\AudioSwitch\`，和常见的小工具一样，不需要管理员权限。

### 默认快捷键

| 键 | 作用 |
|---|---|
| `Ctrl+Alt+1` … `Ctrl+Alt+9` | 切到第 1…9 个播放设备 |
| `Ctrl+Alt+Shift+1` … `9` | 切到第 1…9 个录音设备 |
| `Ctrl+Alt+Shift+O` | 循环切换播放设备 |
| `Ctrl+Alt+Shift+I` | 循环切换录音设备 |
| `Ctrl+Alt+M` | 麦克风静音 / 取消静音 |
| `Ctrl+Alt+D` | 扬声器静音 / 取消静音 |

第一次运行时按键是按当时插着的设备自动生成的，之后都在配置文件和设置窗口里改。

### 托盘与设置

- **左键**点托盘图标 → 打开设置窗口
- **右键**点托盘图标 → 菜单：设备列表与当前默认、静音、屏幕提示开关、编辑配置、开机自启、退出

设置窗口里：点设备右边的键帽 → 变成「按下…」→ 直接按新组合键（`Esc` 取消、`Backspace` 清除）；右侧勾选框决定它是否参与循环切换。

![录制新热键](docs/screenshot-settings-capture.png)

### 关闭窗口时

右上角的 × 或窗口里的「关闭」按这个设置走：**每次询问**（默认）/ **隐藏到托盘** / **退出应用**。选「每次询问」时会弹下面的对话框，可以勾「记住我的选择」——

![关闭提示](docs/screenshot-close-prompt.png)

---

## 配置文件

位置：`%APPDATA%\AudioSwitch\bindings.txt`（UTF-8，记事本可直接改）。菜单里的 **编辑快捷键配置…** 打开的永远是当前真正在用的那份。

```ini
# 格式：快捷键 = 目标
Ctrl+Alt+1 = 扬声器 (MOONDROP Dawn Pro)     # 写设备名 = 按一下切到这个设备
Ctrl+Alt+2 = Q27G2S (NVIDIA High Definition Audio)
Ctrl+Alt+M = 麦克风静音                      # 关键字：麦克风静音 / 扬声器静音 / 循环输出 / 循环录音
Ctrl+Alt+Shift+O = 循环输出

[循环输出]
扬声器 (MOONDROP Dawn Pro)
Q27G2S (NVIDIA High Definition Audio)
```

- 设备名不用写全：写 `Dawn Pro` 也能匹配（完整名 → 括号里的部分 → 包含关系）
- 没插的设备留在配置里就行，按到它时提示「未连接」，插回来立刻能用
- 设备按 Windows 的 endpoint id 匹配，改名不影响
- 改完保存，菜单里点 **重新加载配置**（不用重启）

设置项（屏幕提示那几个开关、关闭行为）存在 `HKCU\Software\AudioSwitch`，所以拨开关不会改写你的快捷键文件。

---

## 为什么能改默认设备

Windows 没有公开的「设置默认音频端点」API。AudioSwitch 用的是系统自己（控制面板）在用的未公开接口 `IPolicyConfig::SetDefaultEndpoint`，一次把 Console / Multimedia / Communications 三个角色都设上，所以 Discord、游戏和系统提示音会一起跟随。

这部分实现取自 krisgfx 的开源项目 [BatteryHub](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor)（GPL-3.0），它已经在真机上跑了很久，连 GCC 在 `-Os` 下把虚调用优化掉导致崩溃的坑都有注释挡着。

---

## 常见问题

**某个键按了没反应？** 多半被别的程序占了。启动时会提示，设置窗口里也会实时标红并说明是谁 —— Windows 不提供「这个热键注册在哪个进程」的查询接口（[Stack Overflow 上确认过](https://stackoverflow.com/questions/829007/find-out-what-process-registered-a-global-hotkey-windows-api)），所以判断依据是：这个组合是不是 Windows 自带的键（直接点名功能），以及那类覆盖层工具（NVIDIA / Xbox Game Bar / PowerToys / AMD / Discord / Steam / Teams / Zoom）是不是正在跑。

**全屏游戏里会有提示吗？** 默认不会。独占全屏下 Windows 根本不合成普通窗口，画了也看不见，还可能让游戏掉一帧；无边框全屏也一样默认不画。想让它显示，设置窗口里勾「游戏全屏时」。

**切换后个别程序没跟着变？** 这些程序把设备「钉死」在自己的设置里了（游戏独占模式、OBS、部分 DAW）。AudioSwitch 改的是 Windows 默认设备。

**蓝牙耳麦音质变差？** 用它的麦克风时 Windows 会掉到 HFP 模式，这是蓝牙协议的限制。

**托盘图标找不到？** 点任务栏的 `^`；Windows 11 会把新图标收进去，拖出来即可常驻。

---

## 构建

需要 [MinGW-w64](https://www.mingw-w64.org/)（本机在 `D:\AI\Tools\mingw64`，改 `build-local.cmd` 里的路径即可）：

```bat
build-local.cmd        :: 生成 build\AudioSwitch.exe（静态链接，单文件）
build-dev.cmd          :: 开发版，实例互不干扰，可以和正式版同时跑
build-spike.cmd        :: 命令行小工具，用来单测音频切换
```

图标由 `tools/make-icon.py` 生成（需要 Python + Pillow），已经提交了生成好的 `res/app.ico`，一般不用重跑。

`spike/` 里是排查用的控制台工具：`spike.exe list` 列出所有端点、`spike.exe set 3` 直接把第 3 个设成默认。

---

## 目录结构

```
src/main.cpp            托盘图标、全局热键、菜单、动作分发
src/settings_window.cpp 设置窗口（自绘）
src/config.cpp          bindings.txt 的读写与解析
src/osd.cpp             屏幕顶部的提示卡片
src/conflicts.cpp       冲突归因：Windows 自带键 / 覆盖层工具 / 建议替代键
src/fullscreen.cpp      全屏检测
src/audio_mute.cpp      Core Audio：列设备、设默认、静音、监听
src/hotkey_model.h      按键解析与循环顺序算法
res/                    图标与资源
tools/                  图标生成、设置窗口模型、截图脚本
spike/                  排障用的小工具
docs/                   设计稿、计划、截图
```

---

## 已知限制

- 设置窗口没有滚动条：设备超过十来个会顶到屏幕边缘
- 独占全屏游戏里不显示提示（有意为之）
- exe 没有代码签名，第一次运行 SmartScreen 可能提示「更多信息 → 仍要运行」

---

## 许可

[GPL-3.0](LICENSE)。音频层（`src/audio_mute.*`）与热键模型（`src/hotkey_model.h`）取自 krisgfx 的 [BatteryHub](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor)（GPL-3.0），文件头部保留了出处说明。
