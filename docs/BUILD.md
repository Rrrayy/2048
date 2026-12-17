# 构建指南

使用 C++20、CMake 3.25+、Ninja、Qt 6。设置 CMAKE_PREFIX_PATH 指向 Qt 的 mingw_64 目录。

~~~powershell
$env:CMAKE_PREFIX_PATH = "C:/Qt/6.8.3/mingw_64"
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --output-on-failure
cmake --preset desktop-release
cmake --build --preset desktop-release
ctest --preset desktop-release --output-on-failure
~~~

core 构建不查找 Qt。桌面构建需要 Widgets、Concurrent 和 Test。无桌面环境运行测试时设置 QT_QPA_PLATFORM=offscreen。
