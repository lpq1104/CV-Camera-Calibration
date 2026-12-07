# B 的 Qt 模拟界面

这个演示使用仓库自带的模拟画布和结果。在右上角切换普通或鱼眼模型，从左侧选择三张检测成功的图片或一张失败图。中央可以单独开关检测角点和重投影点。右侧显示模拟误差、棋盘格信息和标定参数。失败图显示检测失败原因。

## Windows 构建

从仓库根目录运行，使用 MSVC 2022 x64、Qt 6.8.3 MSVC x64 和 OpenCV 4.10.0。把变量设为已安装的 Qt 根目录、OpenCV 的 CMake 配置目录和 OpenCV DLL 目录。

```powershell
$qtKit = 'C:\Qt\6.8.3\msvc2022_64'
$opencvConfig = (Resolve-Path '.local/opencv-4.10.0-install').Path
$opencvBin = (Resolve-Path '.local/opencv-4.10.0-install/x64/vc17/bin').Path

cmake -S src/ui -B build/ui -G 'Visual Studio 17 2022' -A x64 "-DCMAKE_PREFIX_PATH=$qtKit" "-DOpenCV_DIR=$opencvConfig"
cmake --build build/ui --config Release
$env:PATH = "$(Join-Path $qtKit 'bin');$opencvBin;$env:PATH"
.\build\ui\Release\camera_calibration_ui_demo.exe
```

`MainWindow` 接收一个 `ControllerContract`。独立演示由 `DemoMain.cpp` 提供模拟实现。根工程接入时可调用 `add_subdirectory(src/ui)` 并链接 `calibration_ui`，由 C 提供控制器和应用入口。
