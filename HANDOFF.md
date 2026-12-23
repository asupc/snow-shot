# Snow Shot 精简任务交接文档

## 1. 任务目标

继续精简 `D:\github\snow-shot`，保留基础工具产品面：

- 截图
- 滚动截图
- 录屏
- 本地 OCR / QR
- 贴图及贴图管理
- Skin
- 导出任务
- 基础托盘、启动
- 固定自动更新策略

要求彻底删除确认不用的功能、代码、测试、配置和打包残留，并完成：

- 本机开发环境补齐
- `snow_shot` / `snow_shot_mini` 构建验证
- 相关单元/集成测试
- 基础产品面端到端冒烟
- 翻译、图标、格式、Lint 检查
- 删除所有临时文件

## 2. 当前状态

**任务未完成，未达到最终交付标准。**

### 已完成的生产精简

#### 录制导出策略

已收敛为固定策略，删除录屏编码、压缩、清晰度、帧率、码率、编码器、音频质量、独立音轨、录屏 API 选择等设置和自动化契约。

关键文件：

- `snow_shot/src/presentation/recording/recordingexportprofile.h`
- `snow_shot/src/presentation/recording/recordingexportprofile.cpp`
- `snow_shot/src/presentation/recording/screenrecordingcontroller.cpp`
- `snow_shot/include/snow_shot/presentation/recordingautomationoptions.h`
- `snow_shot/src/presentation/recording/screenrecordinggeometry.h`
- `snow_shot/src/presentation/recording/screenrecordinggeometry.cpp`

固定行为：

- 视频：24 fps，最大 1920x1080
- 动图：10 fps，最大 1280x720
- H.264
- 软件编码
- `VERYFAST`
- 质量 80
- 音频 160 kbps
- 混合音频
- `exportPreset = 0`
- 保留动图循环偏好

#### 已删除功能方向

已完成或部分完成：

- Translation / AI / 在线服务
- 拼图、拆图、批量编辑、压缩工具
- 全局鼠标操作和鼠标手势设置
- Radial menu / 浮动菜单系统
- 录屏编码、压缩、API 选择
- 系统调度、内存优化设置
- Screenshot history
- Screenshot delay
- 应用字体、字号、工具栏尺寸过度配置
- 自动更新策略收敛
- 应用启动和后台行为配置精简

## 3. 本轮已完成的工作

### Direct Capture 测试

已重写：

- `snow_shot/tests/direct_capture_native_tests.cpp`

删除：

- `CaptureHistoryMode`
- `historyMode`
- `fullHistory()`
- Desktop Session 历史路径
- 旧 API 模式矩阵

保留并覆盖：

- 当前仅显式原生目标捕获
- Monitor / FocusedWindow 目标选择
- 截图 API 后端映射
- 光标合成与独立 patch 保留
- PNG/WebP 透明度
- 失败传播与超时静默语义
- 准入回调顺序、资源释放、尺寸漂移拒绝

已重新构建并通过。

同时已修改：

- `snow_shot/tests/direct_capture_workflow_tests.cpp`
- `snow_shot/tests/direct_capture_native_smoke.cpp`

`direct_capture_workflow_tests` 已构建并运行通过。

`direct_capture_native_smoke` 已构建成功，但实际 `--run-native` 冒烟尚未完成。

### App Permissions 测试

已重写：

- `snow_shot/tests/app_permissions_tests.cpp`

删除：

- `SettingsGlobalMouseAction`
- `requestGlobalMousePermission`
- `openGlobalMousePermissionSettings`
- 旧全局鼠标权限和动作断言
- 旧 `Input Monitoring` 权限行/页面期望
- 旧全局鼠标设置页测试

适配当前 `BuiltInSettingsBackend` 构造参数：

```cpp
BuiltInSettingsBackend(shortcutManager, nullptr, &service)
```

已重新构建并通过。

### Recognition File Export 测试

已彻底重写：

- `snow_shot/tests/screenshot_recognition_file_export_tests.cpp`

删除：

- Markdown / HTML / Table / Workbook / LaTeX 导出测试
- `recognition_workbook_test_support`
- `MINIZIP::minizip-ng` 测试链接依赖

当前测试覆盖：

- Text / QR 单一 `.txt` 文件导出
- UTF-8 内容保存
- 路径归一化
- 覆盖确认、允许覆盖、取消
- 目录创建失败与发布失败
- 同名 quick save 后缀递增
- 非法文件名和空目录

已重新构建并通过。

### CMake 链接修复

已修改 `snow_shot/CMakeLists.txt`：

- `snow_shot_pinned_decoration` 增加 `snow_shot_selection_raster` 依赖
- `snow-shot-window-group-switcher-tests` 收敛源文件列表并链接：
  - `snow_shot_settings`
  - `snow_draw_qt`
  - `ant_design_qt`
  - `Qt6::Widgets`
- 删除 Direct Capture native 测试的 Desktop Session alias 符号
- 删除 Recognition File Export 测试不再需要的 minizip 链接
- 删除 macOS `snow-shot-scrolling-qos-*` CTest 注册

影响目标：

- `snow-shot-pinned-shadow-renderer-tests`：已构建成功
- `snow-shot-window-group-switcher-tests`：已构建成功

尚未重新运行这两个测试。

### 已修改但尚未重新构建验证

以下文件已经修改，但需要下一轮优先构建：

- `snow_shot/tests/theme_primary_color_tests.cpp`
  - 删除 `setAppFontFamily` / `appFontFamily` / 自定义应用字体测试
- `snow_shot/tests/sidebar_widget_tests.cpp`
  - 删除 `ExtendedFeaturesSettings` 和翻译页动态开关
- `snow_shot/tests/main_content_header_tests.cpp`
  - 删除 Screenshot Delay 搜索断言和翻译页启用逻辑
- `snow_shot/tests/file_pin_settings_tests.cpp`
  - 删除 `TraySettings::menuOptions` / `setMenuOptions` 测试
- `snow_shot/tests/scrolling_image_replay_tests.cpp`
  - 删除 `applicationqos.h`、macOS Scrolling QoS 测试和 `--qos-only` 分支

## 4. 已验证通过

最近成功构建或运行：

- `snow-shot-direct-capture-native-tests`：构建 + 运行通过
- `snow-shot-direct-capture-workflow-tests`：构建 + 运行通过
- `snow-shot-direct-capture-native-smoke`：构建成功，实际运行待完成
- `snow-shot-app-permissions-tests`：构建 + 运行通过
- `snow-shot-recognition-file-export-tests`：构建 + 运行通过
- `snow-shot-pinned-shadow-renderer-tests`：构建成功，运行待补插件环境
- `snow-shot-window-group-switcher-tests`：构建成功，运行待补插件环境

之前已通过：

- `snow-shot-capture-workflow-tests`
- `snow-shot-storage-directory-change-tests`
- `snow-shot-storage-status-widget-tests`
- `snow-shot-storage-usage-tracker-tests`
- `snow-shot-selection-quick-set-tests`
- `snow-shot-screen-recording-interaction-settings-tests`
- 大部分 `ScreenRecordingController` 子模式测试
- `snow_shot` 主程序构建

## 5. 当前构建状态

最近一次 `snow-all` 完整失败统计约 **986** 个错误，日志文件为：

```text
.tmp-snow-all-build2.log
```

该统计发生在以下修复之前：

- App Permissions 测试修复
- Recognition File Export 测试修复
- Theme / Sidebar / Main Content Header / File Pin / Scrolling Image Replay 的少量修改

因此当前错误数应低于 986，但尚未重新统计。

剩余错误几乎全部来自旧测试代码、旧头文件 include、旧 CMake 测试目标或不再存在的公开 API，尚未发现新的生产 `snow_shot` 编译错误。

## 6. 当前主要剩余失败测试

### 高优先级

- `snow_shot/tests/pin_to_screen_shortcut_settings_tests.cpp`
- `snow_shot/tests/mini_edition_tests.cpp`
- `snow_shot/tests/pinned_window_management_page_tests.cpp`
- `snow_shot/tests/screenshot_ocr_layout_tests.cpp`
- `snow_shot/tests/screenshot_original_image_preview_tests.cpp`
- `snow_shot/tests/screenshot_floating_toolbar_drag_tests.cpp`
- `snow_shot/tests/update_adapter_tests.cpp`

### 其余待处理

- `mini_branding_tests.cpp`
- `mini_settings_reset_tests.cpp`
- `mini_recognition_tests.cpp`
- `pinned_window_repository_tests.cpp`
- `screenshot_toolbar_main_panel_tests.cpp`
- `generated_icon_pack_tests.cpp`
- `window_element_api_tests.cpp`
- `screenshot_selection_presentation_tests.cpp`
- `screenshot_selection_wheel_tests.cpp`
- `shortcut_key_row_tests.cpp`
- `screenshot_export_dialog_workflow_tests.cpp`
- `screenshot_toolbar_remembered_tool_tests.cpp`
- `macos_update_tests.cpp`
- `screenshot_shortcut_hints_tests.cpp`
- `screenshot_ocr_background_tests.cpp`
- `screenshot_ocr_text_color_tests.cpp`
- `global_shortcut_manager_tests.cpp`
- `local_shortcut_reset_tests.cpp`
- `screenshot_selection_toolbar_hover_tests.cpp`
- `bracket_annotation_integration_tests.cpp`
- `screenshot_tool_palette_tests.cpp`
- `settings_page_loading_tests.cpp`
- `scrolling_capture_settings_tests.cpp`
- `screenshot_recognition_window_tests.cpp`
- `screenshot_pinned_window_tests.cpp`
- `screenshot_print_service_tests.cpp`

### 近期已修复、需重新确认的目标

- `theme_primary_color_tests.cpp`
- `sidebar_widget_tests.cpp`
- `main_content_header_tests.cpp`
- `file_pin_settings_tests.cpp`
- `scrolling_image_replay_tests.cpp`

## 7. 重点未完成项：`screenshot_tool_palette_tests.cpp`

文件约 24,700 行，包含大量已删除功能测试：

- Translation / TextTranslation
- Table / TableRecognition
- Markdown / HTML / LaTeX
- ImageConversion / ImageEditing
- Cloud Upload
- 旧工具栏尺寸和旧设置字段

该文件当前仍引用：

- `snow_shot/translation/translationlanguagecatalog.h`
- `cloud_upload_test_support.h`
- `ScreenshotToolPalette::Tool::TextTranslation`
- `Tool::Table`
- `Tool::Latex`
- `Tool::Markdown`
- `Tool::Html`
- `options.showTextTranslationTool`
- `options.showTableTool`
- `options.showImageConversionTools`
- `setTextTranslationServices`
- 大量旧 translation / cloud upload 信号和 API

建议不要逐段修补，直接重写为一个面向当前产品面的精简测试，并保留已有外部测试函数调用：

```cpp
runScreenshotStyleBindingTests();
runSyncToolColorTests();
runScreenshotTextAlignmentTests();
runAngleStyleBindingTests();
runBracketStyleBindingTests();
runScreenshotSequenceNumberRestartTests();
runScreenshotStylePersistenceFailureTest();
runWatermarkPersistenceTests();
runScreenshotQuickTextAnnotationToolbarTests();
```

建议新测试覆盖：

- 当前 drawing tools 的创建和激活
- OCR / QR / scrolling screenshot / recording / save / copy / pin 工具存在
- 已删除的 Translation / Table / Markdown / HTML / LaTeX / Cloud Upload 不再存在
- 当前 OCR 文本工具栏状态
- 当前 recording toolbar 状态
- 当前 style binding 与外部已有 style 测试
- 语言切换后当前工具栏动态文案仍可重翻译

同时精简 `snow_shot/CMakeLists.txt` 中旧的：

```text
snow-shot-screenshot-tool-palette-tests --xxx-only
```

CTest 注册项，只保留当前产品相关测试。

## 8. 必须保留的内容

不要删除：

- `snow-draw-engine/`
- `snow_draw_qt/`
- `snow-crates/crates/simd-paddle-ocr-rs/`
- `snow_shot/rust/`
- `pinned_history/*` schema
- `historypagecommon.*`
- 编译选项 `SNOW_SHOT_ENABLE_QR_RECOGNITION`
- `mouseoperations.h/.cpp`

特别注意：

- 本次删除的是**录屏 API 选择**，不是截图 API 选择。
- `blocksApplicationUpdate` 仍被截图控制器、贴图窗口等使用，只删除录屏控制器相关调用。
- `RuntimeActivityTracker` 仍被打印、诊断、贴图、截图等使用，不能整体删除。
- `mouseoperations.h/.cpp` 必须保留。

## 9. 开发环境与命令

### PowerShell 环境

```powershell
$env:SNOW_QT_ROOT='C:\Qt'
$env:Qt6_DIR='C:\Qt\lib\cmake\Qt6'
$env:QTDIR='C:\Qt'
$env:CMAKE_PREFIX_PATH='C:\Qt'
$env:Path='C:\Program Files\Microsoft Visual Studio\18\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;C:\Program Files\LLVM\bin;C:\Qt\bin;' + $env:Path
$env:LIBCLANG_PATH='C:\Program Files\LLVM\bin'
```

### 构建单个目标

```powershell
cmake --build --preset build-windows-msvc-debug --target <target> --parallel 4
```

### 构建 `snow-all`

```powershell
cmake --build --preset build-windows-msvc-debug --target snow-all --parallel 4 *> .tmp-snow-all-build.log
```

### 运行 Qt 测试

```powershell
$env:QT_LOGGING_RULES='*.warning=false'
$env:QT_PLUGIN_PATH='C:\Qt\plugins'
$env:Path='C:\Qt\bin;D:\github\snow-shot\build\windows-msvc-debug\snow_shot\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_shot\test-bin\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_draw_qt\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_image\Debug;' + $env:Path
```

例如：

```powershell
& .\build\windows-msvc-debug\snow_shot\test-bin\Debug\snow-shot-app-permissions-tests.exe -platform offscreen
```

### 构建日志错误统计

```powershell
@'
import pathlib, re, collections
t = pathlib.Path('.tmp-snow-all-build.log').read_text(encoding='utf-8', errors='ignore')
c = collections.Counter()
for line in t.splitlines():
    m = re.search(r'([^\\/:]+\.(?:cpp|h|hpp))\([^)]*\): (?:fatal )?error [A-Z]+\d+|([A-Za-z0-9_.\-]+) : (?:fatal )?error LNK\d+', line)
    if m:
        c[m.group(1) or m.group(2)] += 1
for k, v in c.most_common():
    print(v, k)
print('TOTAL', sum(c.values()))
'@ | python -
```

## 10. 后续推进顺序

### 第一阶段：恢复低错误数

1. 先构建并运行最近已修改但未验证的目标：

```powershell
cmake --build --preset build-windows-msvc-debug --target `
  snow-shot-theme-primary-color-tests `
  snow-shot-sidebar-widget-tests `
  snow-shot-main-content-header-tests `
  snow-shot-file-pin-settings-tests `
  snow-shot-scrolling-image-replay-tests `
  --parallel 4
```

2. 重新运行 `snow-all`，生成新日志并更新错误计数。

### 第二阶段：修复剩余高优先级测试

建议顺序：

1. `pin_to_screen_shortcut_settings_tests.cpp`
2. `mini_edition_tests.cpp`
3. `pinned_window_management_page_tests.cpp`
4. `pinned_window_repository_tests.cpp`
5. `update_adapter_tests.cpp`
6. `screenshot_ocr_layout_tests.cpp`
7. `screenshot_original_image_preview_tests.cpp`
8. `screenshot_floating_toolbar_drag_tests.cpp`

原则：

- 若功能已彻底删除：删除测试函数、测试源或对应 CTest target。
- 若功能仍保留但接口变化：重写为当前 API 的最小确定性测试，不要恢复已删除的兼容 API。
- 不要为了测试通过而重新引入已删除功能。

### 第三阶段：重写工具栏测试

处理 `screenshot_tool_palette_tests.cpp`：

- 删除大量旧 translation/table/document/cloud 测试
- 重写当前 palette 精简测试
- 保留并调用外部已有 style/test runner
- 精简 CMake 中旧的 palette 子测试注册

### 第四阶段：生产代码和构建残留清理

重点检查：

- `snow_shot/CMakeLists.txt` 中 `snow_shot_translation` 残留
- `cmake/SnowShotMiniBuildContract.cmake` 中：
  - `snow_shot_translation`
  - `snow_shot_cloud_settings_sync`
  - `snow_shot_administrator`
- `cmake/SnowShotReleaseOptimization.cmake` 中 `snow_shot_administrator`
- `cmake/SnowShotMini.cmake` 中 qrc translation 过滤残留
- `scripts/package-snow-shot.ps1`
- `scripts/snow-shot-msix.ps1`
- `scripts/test-snow-shot-msix.ps1`
- `scripts/test-snow-shot-package-dependencies.ps1`
- `scripts/test-snow-shot-mini-release.ps1`
- `scripts/test-macos-build-support.py`
- `snow_shot/packaging/msix/AppxManifest.xml.in`
- `snow_shot/tests/mini_build_contract_tests.py`
- OCR 打包资产旧五模型逻辑：
  - `snow_shot/packaging/snow-shot-ocr-asset-manifest*.json`
  - `cmake/StageSnowShotOcrAssets.cmake`
  - `snow_shot/packaging/ocr-models.md`
  - `snow_shot/THIRD_PARTY_NOTICES.md`
- `screenrecordingsettingsdialog.cpp` 中旧的 `screen-recording-interaction` 过滤残留

### 第五阶段：最终验证

1. `snow-all` 构建通过
2. `snow_shot`、`snow_shot_mini` 构建通过
3. 只跑相关定向 CTest，避免无过滤全量 CTest
4. 翻译更新：

```powershell
cmake --build --preset build-windows-msvc-debug --target snow_shot_update_translations
rg -n 'type="unfinished"' snow_shot/i18n
```

5. 图标校验：

```powershell
python snow_shot/tools/build_icon_manifest.py --check
python ant_design_qt/tools/generate_icon_pack.py snow_shot/resources/icons.manifest.json `
  --header snow_shot/include/snow_shot/presentation/components/icons/snowshoticons.h `
  --source snow_shot/src/presentation/components/icons/snowshoticons.cpp --check
```

6. 格式和 Lint：

```powershell
scripts/check-cpp-format.ps1 -Fix
scripts/check-rust.ps1 -Fix
cargo clippy -p snow-shot-updater -- -D warnings
```

7. 端到端冒烟：
   - 启动应用
   - 基础截图
   - 滚动截图
   - 录屏
   - 本地 OCR/QR
   - 贴图/贴图管理
   - 固定自动更新策略

8. 清理所有：

```text
.tmp-*
scripts/test-basic-product-surface.py
```

## 11. 严格禁止事项

- 严禁 `git reset` / `git checkout`
- 严禁无过滤运行 `ctest --preset ...` 全量测试
- 不要运行全量 `snow-tests`
- 不要使用 `bash` 工具，统一使用 `powershell`
- 不要通过 `Remove-Item` 批量删文件，优先使用 Python 或 `[System.IO.File]::Delete` / `[System.IO.Directory]::Delete`
- 不要在最终翻译目录中留下 `type="unfinished"`
- 不要误删保留模块，尤其 `snow-draw-engine/`、`snow_draw_qt/`、`simd-paddle-ocr-rs/`、`snow_shot/rust/`、`historypagecommon.*`、`mouseoperations.*`

## 12. 临时日志和文件

工作区当前存在大量 `.tmp-*` 文件，最终必须全部删除。常见包括：

- `.tmp-snow-all-build.log`
- `.tmp-snow-all-build2.log`
- `.tmp-recording-*.log`
- `.tmp-direct-capture-*.log`
- `.tmp-storage-*.log`
- `.tmp-two-build.log`
- `.tmp-tray-*.log`
- `.tmp-quick-build.log`
- `.tmp-vcpkg.log`

下一步从“第一阶段：恢复低错误数”开始即可。
