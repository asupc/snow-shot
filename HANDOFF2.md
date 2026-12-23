# Snow Shot 精简任务交接文档（第 2 版）

> 本文取代旧 `HANDOFF.md` 的进度部分（旧文件仍保留作历史参考）。当前进度从 **阶段二收尾** 开始，随后依次执行 **阶段三 → 阶段四 → 阶段五**。
> 所有精简改动均**尚未 git 提交**；HEAD `7d77925`（`chore(repo): publish Snow Shot sources`）是精简前的原始基线，可用 `git show HEAD:<path>` 对照原版生产代码。

## 1. 任务目标与保留产品面

继续精简 `D:\github\snow-shot`，只保留以下基础产品面，并彻底删除确认不用的功能、代码、测试、配置、翻译和打包残留：

- 截图、滚动截图
- 录屏（编码参数已收敛为固定策略，见旧 `HANDOFF.md` §2）
- 本地 OCR / QR
- 贴图及贴图管理
- Skin
- 导出任务
- 基础托盘、启动
- 固定自动更新策略

最终交付要求：

- `snow-all`、`snow_shot`、`snow_shot_mini` 构建通过
- 相关单元/集成测试定向通过
- 基础产品面端到端冒烟通过
- 翻译（无 `type="unfinished"`）、图标、格式、Lint 检查通过
- 删除所有临时文件

## 2. 严格禁止事项（必须逐条遵守）

- 所有交流、解释、提问、总结一律使用**中文**；代码标识符/技术术语保持英文。用户可见文案用英文 `tr()` 等并补全 4 语言 `.ts`（`zh_CN` 简体、`zh_TW` 繁体、`en_US` identity，不留 `type="unfinished"`）。
- 严禁 `git reset` / `git checkout`。
- 严禁无过滤运行 `ctest --preset ...` 全量测试；不要运行全量 `snow-tests`；只跑相关定向测试。
- 不要使用 `bash` 工具，统一使用 `powershell`。
- 不要通过 `Remove-Item` 批量删文件，优先使用 Python 或 `[System.IO.File]::Delete` / `[System.IO.Directory]::Delete`。
- **不要误删保留模块/编译选项**：
  - `snow-draw-engine/`、`snow_draw_qt/`
  - `snow-crates/crates/simd-paddle-ocr-rs/`
  - `snow_shot/rust/`
  - `pinned_history/*` schema
  - `historypagecommon.*`
  - `mouseoperations.h/.cpp`
  - 编译选项 `SNOW_SHOT_ENABLE_QR_RECOGNITION`
- 本次删的是**录屏 API 选择**，不是**截图 API 选择**（截图 `api_mode` 等仍在保留面）。
- `blocksApplicationUpdate` 与 `RuntimeActivityTracker` 不能整体删除（贴图、打印、诊断、截图仍在用）。
- 文件写入规则：
  - 用脚本写/重写前字节级检测 CRLF/LF 与 BOM 并原样保留；优先用 `Edit` 工具做局部修改。
  - 非平凡脚本写入临时文件（如 `scripts/tmp_*.py`）再执行，用完删除；含非 ASCII 的 `.ps1`/`.py` 必须保存为 UTF-8 带 BOM 并校验 BOM。
  - git 批量编辑后用 `git diff --stat` 与 `git diff --ignore-cr-at-eol --stat` 核对无换行噪音。

## 3. 开发环境与常用命令

### PowerShell 环境（构建前设置）

```powershell
$env:SNOW_QT_ROOT='C:\Qt'
$env:Qt6_DIR='C:\Qt\lib\cmake\Qt6'
$env:QTDIR='C:\Qt'
$env:CMAKE_PREFIX_PATH='C:\Qt'
$env:Path='C:\Program Files\Microsoft Visual Studio\18\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;C:\Program Files\LLVM\bin;C:\Qt\bin;' + $env:Path
$env:LIBCLANG_PATH='C:\Program Files\LLVM\bin'
```

### 构建目标 / `snow-all`

```powershell
cmake --build --preset build-windows-msvc-debug --target <target> --parallel 4
cmake --build --preset build-windows-msvc-debug --target snow-all --parallel 4 *> .tmp-snow-all-build3.log
```

### 运行 Qt offscreen 测试

```powershell
$env:QT_LOGGING_RULES='*.warning=false'
$env:QT_PLUGIN_PATH='C:\Qt\plugins'
$env:Path='C:\Qt\bin;D:\github\snow-shot\build\windows-msvc-debug\snow_shot\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_shot\test-bin\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_draw_qt\Debug;D:\github\snow-shot\build\windows-msvc-debug\snow_image\Debug;' + $env:Path
& .\build\windows-msvc-debug\snow_shot\test-bin\Debug\<exe名>.exe -platform offscreen
# 部分测试 exe 在 build\windows-msvc-debug\snow_shot\Debug\ 下（如 snow-shot-mini-branding-tests.exe）
# 定向 CTest：ctest --preset test-windows-msvc-debug -R <regex>
```

### 工具坑提醒

- **MSBuild 驻留节点锁文件**：`MSBuild.exe` 后台节点会以内存映射方式锁住源文件（如 `screenshottoolpalette.cpp`），导致 PowerShell `Set-Content`/`WriteAllText` 报 `请求的操作无法在使用用户映射区域打开的文件上执行`。处理：优先用 `Edit` 工具改文件；确需整文件写入前先 `Get-Process MSBuild -ErrorAction SilentlyContinue | Stop-Process -Force`（**切勿对文件路径执行 Remove-Item**）。
- **错误统计脚本**：按全局规则写入 `scripts/tmp_count_errors.py` 执行，统计 `.tmp-snow-all-build3.log` 中 `(...): (fatal )?error ...` 与 `error LNK...`，用完删除该 py 文件。

## 4. 精简后的关键 API 现状（写测试前先核对，勿照抄旧 API）

- `storage::HistoryViewMode` → `PinnedWindowViewMode`。
- `ScreenshotToolbarLayoutKind` 仅剩 `PinnedActionTools / DrawingTools / ActionTools / RecordingActionTools`（无 `FloatingTools`）；`ScreenshotToolbarLayout.positions` 是 `QVector<QStringList>`，`hidden` 是 `QStringList`。
- `GlobalShortcutAction` 现存（无 `ScreenshotDelay/ScreenshotTranslation/OpenCaptureHistory/RadialMenu/Stitch/Split/Edit/CompressSelectedImages/TranslateSelectedText/ToggleGlobalMouse` 等）：
  `Screenshot, ScreenshotPinToScreen, ScreenshotOcr, ScreenshotCopy, ScreenshotFullScreen, ScreenshotFocusedWindow, ScreenRecord, ScreenRecordCopy, OpenScreenRecordingFolder, OpenSettings, PinClipboardContent, PinSelectedFiles, RestoreLastClosedWindows, ToggleGlobalShortcuts, ToggleDisableOnFocusedFullscreenWindow, OpenPinToScreenManagement, GlobalCanvas, SwitchWindowGroup, ScreenshotSave, ScreenshotQuickSave, HideShowAllWindows, ScreenshotOcrCopy, ToggleWindowUnderCursorAlwaysOnTop, ScreenshotScrolling, ScreenshotPinWindowToScreen`。
- `GlobalShortcutManager` 无 `focusedFullscreenMouseSuppressionChanged`（有 `focusedFullscreenSuppressionChanged`）；`ShortcutSettings` 无 `stitch/split/edit/compressSelectedImages`。
- 云同步已彻底删除：`ConfigurationStore` 无 `setCloudSyncState`（用 `setValues`）；无 `cloudsyncconfiguration.h` / `cloudSettingShortcutChangesValid`。
- `SettingsSectionReset`（`settingscatalog.h`）现含：`ScreenshotSettings, ScreenshotCapture, ScreenshotCaptureBehavior, ScreenshotCaptureCompatibility, ScreenRecordingOutput, ScreenRecordingAnimation, ScreenRecordingActionToolbar` 等。已删：`ScreenRecordingApiMode, ScreenRecordingCaptureToolbar, HistoryCompressionLevel` 及 `SettingsSectionReset::ScreenRecording / HistoryPolicy`。
- `ScreenshotToolPalette::Tool` 剩含 `Ocr / Qr / ScrollingScreenshot / AutoFilter` 等；无 `TextTranslation / Table / Document / Latex / Markdown / Html`；Options 无 `showTextTranslationTool / showTableTool / showImageConversionTools`。`Options.enableStyleToolbar` 默认 `true`；filter type 变化会发一次 `visibleContentChanged`（与 HEAD 一致）。
- 图标 manifest `snow_shot/resources/icons.manifest.json` 现有 **234** 个 entries（原 239）。系统音频图标生产用 `outlined_icons::Sound()`（antd `"sound"`）与 `RecordingSpeakerOff`；麦克风 `RecordingMicrophone` / `RecordingMicrophoneOff`。
- MCP 已彻底删除：无 `SettingsCustomRenderer::McpStatus`、`src/app/mcp`、`edition::mcpName`。
- `ScreenshotDelay` 相关 `ShortcutKeyRow` 的 `adjustableDelay / delaySeconds / delaySetter / delaySecondsChanged` 已删；`ShortcutKeyRowConfig::ValidationScope` 无 `WindowsContextMenu`（右键菜单功能已删，仅剩 `menuaccesskey.h`）。
- 改 `SettingsSectionReset` 枚举顺序会导致大量文件重编译。
- `ScreenshotShortcutHintsWidget::refreshVisibility` 在提示区域与选区重叠时会隐藏提示（`screenshotShortcutHintAreaIsObscured`）；`minimalMode` 下 `hintMode=Hidden`。

## 5. 已修复的生产回归（重要经验）

精简过程中误删了一批**仍属保留产品面**的生产代码，测试改到运行期才暴露。处理原则：

- **保留功能被误删** → 对照 `git show HEAD:<file>` 恢复生产实现，不改测试去迁就错误行为。
- **已删功能对应的测试** → 直接删测试函数 / 子模式 / CTest 注册，不恢复兼容 API。

本轮已修复并验证的生产回归：

1. `snow_shot/src/storage/settingsadapters.cpp`：`ShortcutSettings::toggleWindowUnderCursorAlwaysOnTop` / setter 恢复原实现（Windows 读写 `global_shortcuts/toggle_window_under_cursor_always_on_top`，非 Windows 返回空/false）。schema 第 761 行有该 key。
2. `snow_shot/include/snow_shot/presentation/settings/settingscatalog.h`：在 `ScreenshotCaptureBehavior` 前恢复枚举 `ScreenshotCapture,`。
3. `snow_shot/src/presentation/settings/settingsbackend.cpp`：
   - `resetSectionWithResults` 补回 `case SettingsSectionReset::ScreenshotCapture:`（重置 `screenshot/api_mode`、`window_element_api`、`restore_original_screen_colors`、`capture_cursor`、`capture_ui_in_scrolling_screenshot` 到 schema 默认并 `resetValues`）。
   - `ScreenshotAutoRecognizeQrCode` 的 `switchValue`/`applySwitchValue` 恢复 `#if SNOW_SHOT_ENABLE_QR_RECOGNITION` 下读写 `storage::ScreenshotSettings().autoRecognizeQrCode()` / `setAutoRecognizeQrCode(value)`（`#else` false）。
4. `snow_shot/src/presentation/selector/screenshotselectorcoordinator.cpp`：恢复非 macOS 监听 `screenshot/window_element_api` 的 `valueChanged` lambda（releaseCache + refresh，与 HEAD 一致）。
5. 前轮已修复（仍属本次未提交工作区）：`screenshotToolbarOptions()` 恢复 `options.showQrTool = true;`；`screenshottoolbarlayoutmodel.h` 的 `normalizedLayout` 参数错位修复。

后续遇到测试运行期失败，**先用 `git show HEAD:<file>` 对比被测生产函数**，确认不是同类误删后再判断是改测试还是改生产。

## 6. 本轮已修改并通过验证的测试

| 测试文件 | 目标名 / 验证结果 | 主要改动 |
| --- | --- | --- |
| `generated_icon_pack_tests.cpp` | `snow-shot-generated-icon-pack-tests` EXIT=0 | 删 5 个已删图标测试；`entryCount` 断言 239 → **234** |
| `global_shortcut_manager_tests.cpp` | `snow-shot-global-shortcut-manager-tests` EXIT=0 | `ALL_ACTIONS` 换为现存 action；`nativeInputSuppressionFollowsFocus` 用 `focusedFullscreenSuppressionChanged`；`setCloudSyncState` 改 `setValues`、删云校验断言；`hiddenFloatingTools` 用 `ActionTools` 去掉 Delay/翻译；删 `selectedImagesShortcutsRegisterAndPersist`。CMake 该目标链接改为 `snow_shot_storage Qt6::Widgets`，WIN32 追加 `dwmapi user32`（原 `snow_shot_global_mouse` 已删） |
| `window_element_api_tests.cpp` | 默认及 `--smart-selection-only`、`--toolbar-layout-only`、`--guide-settings-only`、`--shortcut-exit-confirmation-settings-only`、`--auto-qr-settings-only`、`--selector-lifecycle-only` 全部 EXIT=0 | 删 `recordingApiModePersistsAndResets` 与 `--recording-api-only`（CMake 中 `snow-shot-recording-api-settings-tests` 注册也已删）；reset 改用 `ScreenshotCapture` / `ScreenshotSettings` |
| `mini_branding_tests.cpp` | `snow-shot-mini-branding-tests` EXIT=0 | 删 MCP renderer/翻译断言块 |
| `screenshot_toolbar_main_panel_tests.cpp` | `snow-shot-toolbar-main-panel-tests` ALL=0 | 去掉 TextTranslation/Table/Markdown/Html/Latex 与对应 Options；音频图标断言去掉严格 bounds/轮廓一致（保留 `onImage != offImage` 且 off 非空）；`filterValuesDoNotRelayoutTheStableControlSet` 改为 type 变化 `visibleContentChanges == 1`、重复提交不重复刷新，清零后再验 strength 不 relayout |
| `screenshot_selection_presentation_tests.cpp` | `snow-shot-selection-presentation-tests` EXIT=0 | restrictedTools 改 `{Ocr, Qr}`；`minimalModeHidesMaskAndHintsForOneCapture` 选区移到右上角（`QRectF(canvasBounds.topRight() - QPointF(260, -180), QSizeF(24, 24))`）避开提示遮挡 |
| `screenshot_selection_wheel_tests.cpp` | `snow-shot-selection-wheel-tests` EXIT=0 | 识别工具列表改 `{Tool::Ocr, Tool::Qr}` |
| `shortcut_key_row_tests.cpp` | 默认与 `--recording-area-only` 均 EXIT=0 | 删 `adjustableDelayUsesWheelAndClampsRange`、`contextMenuRecorderAcceptsOnlyOneLogicalCharacter` 及调用 |
| `screenshot_export_dialog_workflow_tests.cpp` | 部分通过（详见 §7 现场） | 删 `HistoryCompressionLevel/HistoryPolicy` 断言，改验 `ScreenshotCompressionLevel`（默认 `"medium"`，当前 `"high"`，非法 `"invalid"` 拒绝保持 `"high"`）；删 `runImageCompressionTests` 声明与 `--image-compression` 分支 |

以上测试中加的临时 DBG 打印均已删除；`image_form_scroll_test_support.h` 也已恢复为干净原版（无 `<QLayout>`、无 `activate()`、无 `fprintf`）。

## 7. 当前调试现场：`screenshot_export_dialog_workflow_tests.cpp`

- 目标 `snow-shot-export-dialog-workflow-tests`（`snow_shot/CMakeLists.txt:5593` 起）由**两个源文件**编译：
  - `tests/screenshot_export_dialog_workflow_tests.cpp`
  - `tests/screenshot_save_result_tests.cpp`（`--save-result-only` 实际调用其中的 `runScreenshotSaveResultTests()`）
- **已通过子模式（EXIT=0）**：`--pdf`、`--canvas`、`--time-variables`、`--filename-warning`、`--wheel-zoom`、`--zoom-hint`、`--optimized-pipeline`、`--placement`、`--editable-pin-settings`。
- **未通过子模式（EXIT=1）**：

1. `--save-result-only`
   - 失败文本：`result actions stay in their natural order on one row when they fit`
   - 位置：`snow_shot/tests/screenshot_save_result_tests.cpp:350` 的 `require(...)`。
   - 下一步：查看该行附近断言的按钮列表/可见性/布局行位置，确认是否有精简删除的按钮或布局参数变化导致换行。

2. `--shortcuts`
   - 入口：`screenshot_export_dialog_workflow_tests.cpp:4039` 起，依次调用 `shortcutPopupInteraction(owner, temp)`（约 1641 行附近，含 `savePathMenu` 断言段）、`shortcutsAndCancellation(owner, temp)`、`shortcutWrappingAndLanguageChange(owner, temp)`。
   - 现象：stdout 先打印两行 `savePathMenu`（打印来源需在该函数或生产 popup 代码中查），随后 EXIT=1，**未打印具体 require 失败文案**（需查看对应 require 调用是直接 `exit(1)`/`return` 还是消息被吞）。建议给各步骤加一次性定位打印或用 `-platform offscreen` 单跑定位到具体断言行后移除打印。

3. `--remember-format`
   - 失败在 `requireImageFormSpacing`（`snow_shot/tests/image_form_scroll_test_support.h`）第一条断言：
     `"the first settings row must stay at the top when the panel has spare height"`（即 `first->y() == form->contentsRect().top()`）。
   - 最后一次诊断数据（`--remember-format -platform offscreen`）：
     - `first->y() = 15`，`form->contentsRect().top() = 0`；`form->layout()->activate()` 无效（非 layout cache stale）。
     - `layoutClass=QVBoxLayout`、`widgetMargins=8,0,20,0`（左 8、上 0、右 20、下 0）、`layoutMargins=0,0,0,0`、`layoutGeo=8,0 328x523`、`layoutAlign=0`。
     - `formSize=356x523`，`sizeHint=1333x493`，`minimumSizeHint=252x493`，`layout totalSizeHint=1333x493`，`layout totalMinimumSize=252x493`；scroll 高 540、viewport 高 540。
     - item 几何：`item0 y=15 h=118`、`item1 y=148 h=86`、`item2 y=234 h=86`、`item3 y=320 h=88`、`item4 y=408 h=115`、`item5`（隐藏的 compression）`vis=0`、`item6`（error）`y=523 h=0`。
     - 解读：QVBoxLayout 顶部间距（约 30px 多余高度被分配出顶部 15px 空白）。`imageexporteditor.cpp`、`screenshotsaveasfiledialog.cpp`、`imageformscrollstyle.h`、`ant_design_qt` 的 `form.cpp` 相对 HEAD 均无 diff。提示区遮挡逻辑（见 §4）与布局排除相关，也可对比 `git show HEAD:` 检查测试场景里被精简改动的配置初值（例如 compression/remember format 显隐状态导致的高度差）。未定位根因。

## 8. 剩余测试清单（阶段二收尾）

> 注意：基线 228 个编译错误来自**旧的** `snow-all` 日志快照（`.tmp-snow-all-build.log`）。修完上述文件后尚未重跑全量 `snow-all`，可能有之前编译失败掩盖的新目标错误，或已修好的测试运行时子模式失败。
> 建议先跑定向剩余文件，再刷一次 `snow-all`（日志写 `.tmp-snow-all-build3.log`）确认真实剩余错误数。

旧 228 清单扣除本轮已处理项后，剩余待处理文件（括号内为旧快照编译错误数，仅作线索，需以实际编译输出为准）：

- `screenshot_toolbar_remembered_tool_tests.cpp`（9）
- `screenshot_shortcut_hints_tests.cpp`（6）— 注意 §4 提示遮挡规则
- `screenshot_ocr_background_tests.cpp`（5）
- `local_shortcut_reset_tests.cpp`（4，含 cloud 引用，直接删云断言）
- `mini_recognition_tests.cpp`（3）
- `screenshot_selection_toolbar_hover_tests.cpp`（3）
- `settings_page_loading_tests.cpp`（2，含 cloud 引用）
- `scrolling_capture_settings_tests.cpp`（2）
- `screenshot_print_service_tests.cpp`（2）
- `screenshot_pinned_window_tests.cpp`（2）
- `mini_settings_reset_tests.cpp`（2）
- `screenshot_recognition_window_tests.cpp`（2）
- `screenshot_ocr_text_color_tests.cpp`（1）
- `bracket_annotation_integration_tests.cpp`（1）
- `screenshot_tool_palette_tests.cpp`（2 个编译错只是表面，文件整体留**阶段三**重写）
- 当前正在处理的 `screenshot_export_dialog_workflow_tests.cpp` 剩余 3 个运行失败子模式（见 §7）。其对应 CTest 名前缀如 `snow-shot-save-result-*-tests`、`snow-shot-export-dialog-workflow-tests` 注册的子测试，修好后可用 `ctest --preset test-windows-msvc-debug -R "export-dialog|save-result"` 定向跑。

顺带核实旧 `HANDOFF.md` 标记但一直未见明确验证记录的项目：

- 已改未重验：`theme_primary_color_tests`、`sidebar_widget_tests`、`main_content_header_tests`、`file_pin_settings_tests`、`scrolling_image_replay_tests`（对应 target 如 `snow-shot-theme-primary-color-tests`、`snow-shot-sidebar-widget-tests`、`snow-shot-main-content-header-tests`、`snow-shot-file-pin-settings-tests`、`snow-shot-scrolling-image-replay-tests`，先核对 CMake 实际 target 名）。
- 已构建未跑：`snow-shot-pinned-shadow-renderer-tests`、`snow-shot-window-group-switcher-tests`。
- `direct-capture-native-smoke` 的 `--run-native` 原生冒烟。

## 9. 阶段三：重写 `screenshot_tool_palette_tests.cpp`

- 文件约 24,700 行，引用大量已删 API：`translationlanguagecatalog.h`、`cloud_upload_test_support.h`、`Tool::TextTranslation/Table/Latex/Markdown/Html`、`showTextTranslationTool/showTableTool/showImageConversionTools`、`setTextTranslationServices` 等。**不要逐段修补，直接重写精简版。**
- 必须保留并调用的外部 runner（定义在其他测试 `.cpp`，随同一 target 链接）：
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
  （重写前先在 CMake 该 target 的源文件列表中确认这些 `.cpp` 都被编译、符号签名一致。）
- 建议覆盖：当前 drawing / OCR / QR / 滚动截图 / 录屏 / save / copy / pin 工具存在且可激活；已删 `TextTranslation/Table/Markdown/Html/Latex/Cloud Upload` 不存在；当前 OCR 文本工具栏与录屏工具栏状态；style binding 外部 runner；语言切换（`LanguageChange`）后工具栏文案 retranslate。
- 同步精简 `snow_shot/CMakeLists.txt` 中约 70 处 `snow-shot-screenshot-tool-palette-tests --xxx-only` 的 `add_test` 注册，只保留新测试支持的参数（或单一注册）。

## 10. 阶段四：生产代码与打包残留清理

- `snow_shot/CMakeLists.txt` 中 `snow_shot_translation` 残留。
- `cmake/SnowShotMiniBuildContract.cmake` 中 `snow_shot_translation`、`snow_shot_cloud_settings_sync`、`snow_shot_administrator`。
- `cmake/SnowShotReleaseOptimization.cmake` 中 `snow_shot_administrator`。
- `cmake/SnowShotMini.cmake` 中 qrc translation 过滤残留。
- 脚本与清单：
  - `scripts/package-snow-shot.ps1`
  - `scripts/snow-shot-msix.ps1`
  - `scripts/test-snow-shot-msix.ps1`
  - `scripts/test-snow-shot-package-dependencies.ps1`
  - `scripts/test-snow-shot-mini-release.ps1`
  - `scripts/test-macos-build-support.py`
  - `snow_shot/packaging/msix/AppxManifest.xml.in`
  - `snow_shot/tests/mini_build_contract_tests.py`
- OCR 打包旧五模型资产残留（OCR 已切本地现有方案，对照生产实际使用的模型核对）：
  - `snow_shot/packaging/snow-shot-ocr-asset-manifest*.json`
  - `cmake/StageSnowShotOcrAssets.cmake`
  - `snow_shot/packaging/ocr-models.md`
  - `snow_shot/THIRD_PARTY_NOTICES.md`（及根 THIRD_PARTY_NOTICES 如有）
- `screenrecordingsettingsdialog.cpp` 中旧 `screen-recording-interaction` 过滤残留。

## 11. 阶段五：最终验证与清理

1. `snow-all`、`snow_shot`、`snow_shot_mini` 构建全部通过。
2. 只跑定向 CTest（`ctest --preset test-windows-msvc-debug -R <regex>`），**禁止**无过滤全量。
3. 翻译更新与校验：
   ```powershell
   cmake --build --preset build-windows-msvc-debug --target snow_shot_update_translations
   rg -n 'type="unfinished"' snow_shot/i18n
   ```
   所有 catalog（含 `snow_shot_<feature>_{en_US,zh_CN,zh_TW,ru}.ts` 与 `ant_design_qt` 各 catalog）补齐翻译、排序无 source location，不留 `unfinished`。
4. 图标校验：
   ```powershell
   python snow_shot/tools/build_icon_manifest.py --check
   python ant_design_qt/tools/generate_icon_pack.py snow_shot/resources/icons.manifest.json `
     --header snow_shot/include/snow_shot/presentation/components/icons/snowshoticons.h `
     --source snow_shot/src/presentation/components/icons/snowshoticons.cpp --check
   ```
5. 格式与 Lint：
   ```powershell
   scripts/check-cpp-format.ps1 -Fix
   scripts/check-rust.ps1 -Fix
   cargo clippy -p snow-shot-updater -- -D warnings
   ```
6. 基础产品面端到端冒烟：启动应用、基础截图、滚动截图、录屏、本地 OCR/QR、贴图/贴图管理、固定自动更新策略（可用 `scripts/run-snow-shot.ps1`；若用 `scripts/test-basic-product-surface.py` 辅助验证，验证完一并删除）。
7. 清理所有临时文件（用 Python 或 `[System.IO.File]::Delete`）：
   - 根目录所有 `.tmp-*`（当前已清掉零散 `.txt`/对比 `.cpp`，剩余约 90 个 `.tmp-*.log` 历史日志，含 `.tmp-snow-all-build.log` / `.tmp-snow-all-build2.log`）。
   - `scripts/test-basic-product-surface.py`（未跟踪的临时脚本）。
   - `scripts/tmp_*.py` 等本次新建的临时脚本。
