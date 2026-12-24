#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/screenshotshortcuthints.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_draw_qt/snow_canvas_runtime.h"
#include "snow_draw_qt/snow_canvas_widget.h"

#include "locale/locale.h"

#include <QApplication>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTranslator>

#include <array>
#include <cstdlib>
#include <iostream>

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void requireShortcutHintLabels(const QString& drawFromCenter, const QString& duplicateRegion) {
    ScreenshotShortcutHintContext context;
    context.captureMode = ScreenshotCaptureMode::Editing;
    context.activeTool = ScreenshotActiveTool::RectangleEraser;
    const auto eraser = screenshotShortcutHintRows(context);
    require(eraser.size() == 2 && eraser.last().label == drawFromCenter,
            "the rectangle eraser hint follows the current language");

    context.captureMode = ScreenshotCaptureMode::MovingSelection;
    context.activeTool = ScreenshotActiveTool::Move;
    context.multiRegionEditing = true;
    const auto regions = screenshotShortcutHintRows(context);
    require(!regions.isEmpty() && regions.last().label == duplicateRegion,
            "the multi-region duplicate hint follows the current language");
}

void selectSequenceNumber(SnowCanvasWidget& canvas) {
    canvas.resize(240, 180);
    canvas.show();
    QApplication::processEvents();
    const QPointF badge(120, 70);
    for (const auto tool : {SnowCanvasTool::SerialNumber, SnowCanvasTool::Select}) {
        require(canvas.setCanvasTool(tool), "activate sequence number creation or selection");
        QMouseEvent press(QEvent::MouseButtonPress, badge, canvas.mapToGlobal(badge),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, badge, canvas.mapToGlobal(badge),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&canvas, &press);
        QApplication::sendEvent(&canvas, &release);
    }
}

void requireSequenceNumberToolTips(const SnowCanvasWidget& canvas,
                                   const std::array<QString, 3>& expected) {
    QApplication::processEvents();
    const std::array names{QStringLiteral("snowSerialNumberToolbarDecreaseButton"),
                           QStringLiteral("snowSerialNumberToolbarIncreaseButton"),
                           QStringLiteral("snowSerialNumberToolbarCreateTextButton")};
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto* button = canvas.findChild<QToolButton*>(names[i]);
        require(button && button->isVisible(), "the selected sequence number shows all actions");
        require(button->toolTip() == expected[i], "sequence number tooltip follows the language");
        require(button->accessibleName() == expected[i],
                "sequence number accessible name matches its translated tooltip");
    }
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SnowShotTests"));
    QCoreApplication::setApplicationName(QStringLiteral("language_manager_tests"));

    QTemporaryDir storageDirectory;
    require(storageDirectory.isValid(), "temporary storage directory should be available");
    static_cast<void>(snow_shot::storage::ApplicationStorage::instance().initialize(
        {storageDirectory.path(), storageDirectory.path(), 8000}));
    snow_shot::storage::InterfaceSettings settings;
    settings.setLanguage(QStringLiteral("en"));

    auto& manager = snow_shot::presentation::LanguageManager::instance();
    manager.initialize();

    const auto catalogs = manager.availableLanguages();
    require(catalogs.size() == 4, "all four embedded catalogs should be discovered");
    require(catalogs.at(0).localeName == QStringLiteral("en_US"),
            "the source catalog should sort first");
    require(catalogs.at(1).localeName == QStringLiteral("ru_RU") &&
                catalogs.at(2).localeName == QStringLiteral("zh_CN") &&
                catalogs.at(3).localeName == QStringLiteral("zh_TW"),
            "remaining catalogs should sort by canonical locale name");
    require(catalogs.at(0).nativeName == QStringLiteral("English"),
            "English should expose its catalog native name");
    require(catalogs.at(1).nativeName == QString::fromUtf8("Русский"),
            "Russian should expose its catalog native name");
    require(catalogs.at(2).nativeName == QString::fromUtf8("简体中文"),
            "Simplified Chinese should expose its catalog native name");
    require(catalogs.at(3).nativeName == QString::fromUtf8("繁體中文"),
            "Traditional Chinese should expose its catalog native name");
    require(manager.languagePreference() == QStringLiteral("en_US"),
            "English should use the canonical en_US preference");
    require(settings.language() == QStringLiteral("en_US"),
            "the canonical language preference should persist");
    require(manager.currentLocale().name() == QStringLiteral("en_US"),
            "the English catalog should be active after canonicalizing the locale");
    require(adqt::locale::LocaleManager::instance().locale().name() == QStringLiteral("en_US"),
            "Ant Design Qt should follow the English application locale");
    QTranslator sourceCatalog;
    require(sourceCatalog.load(QStringLiteral(":/i18n/snow_shot_en_US.qm")),
            "the compact source-language catalog must remain loadable");
    require(sourceCatalog.translate("CanvasStatusReadout", "Locked").isEmpty() &&
                QCoreApplication::translate("CanvasStatusReadout", "Locked") ==
                    QStringLiteral("Locked"),
            "identity messages must use English fallback instead of occupying the catalog");
    require(sourceCatalog.translate("LanguageCatalog", "Language name") ==
                QStringLiteral("English"),
            "source-language catalog compaction must retain language-name metadata");

    SnowCanvasRuntime canvasRuntime;
    SnowCanvasWidget canvas{canvasRuntime};
    selectSequenceNumber(canvas);
    const std::array englishToolTips{QStringLiteral("Decrease sequence number"),
                                     QStringLiteral("Increase sequence number"),
                                     QStringLiteral("Create text")};
    requireSequenceNumberToolTips(canvas, englishToolTips);

    require(manager.setLanguage(QStringLiteral("zh_CN")), "Simplified Chinese should load");
    requireShortcutHintLabels(QStringLiteral("从中心绘制"), QStringLiteral("复制最近添加的区域"));
    requireSequenceNumberToolTips(canvas, {QStringLiteral("减小序号"), QStringLiteral("增大序号"),
                                           QStringLiteral("创建文本")});
    require(QCoreApplication::translate("SettingsCatalog",
                                        "Keep selection width and height consistent") ==
                QString::fromUtf8("保持选区宽高一致"),
            "Simplified Chinese should describe the square selection shortcut");
    require(QCoreApplication::translate("CanvasStatusReadout", "Scale: %1%") ==
                    QString::fromUtf8("缩放：%1%") &&
                QCoreApplication::translate("CanvasStatusReadout", "Locked") ==
                    QString::fromUtf8("已锁定") &&
                QCoreApplication::translate("CanvasStatusReadout", "Rendering preview") ==
                    QString::fromUtf8("正在渲染预览"),
            "Simplified Chinese must load the shared canvas hint context");
    require(manager.languagePreference() == QStringLiteral("zh_CN") &&
                manager.currentLocale().name() == QStringLiteral("zh_CN"),
            "the selected locale should become active immediately");
    require(adqt::locale::LocaleManager::instance().locale().name() == QStringLiteral("zh_CN"),
            "Ant Design Qt should follow Simplified Chinese");
    require(settings.language() == QStringLiteral("zh_CN"),
            "a selected locale should persist immediately");

    require(manager.setLanguage(QStringLiteral("zh_TW")), "Traditional Chinese should load");
    requireShortcutHintLabels(QStringLiteral("從中心繪製"), QStringLiteral("複製最近新增的區域"));
    requireSequenceNumberToolTips(canvas, {QStringLiteral("減小序號"), QStringLiteral("增大序號"),
                                           QStringLiteral("建立文字")});
    require(QCoreApplication::translate("SettingsCatalog",
                                        "Keep selection width and height consistent") ==
                QString::fromUtf8("保持選取範圍長寬一致"),
            "Traditional Chinese should describe the square selection shortcut");
    require(QCoreApplication::translate("CanvasStatusReadout", "Scale: %1%") ==
                    QString::fromUtf8("縮放：%1%") &&
                QCoreApplication::translate("CanvasStatusReadout", "Locked") ==
                    QString::fromUtf8("已鎖定") &&
                QCoreApplication::translate("CanvasStatusReadout", "Rendering preview") ==
                    QString::fromUtf8("正在算繪預覽"),
            "Traditional Chinese must load the shared canvas hint context");

    require(manager.setLanguage(QStringLiteral("ru")), "Russian should load by its language tag");
    requireShortcutHintLabels(QStringLiteral("Рисовать от центра"),
                              QStringLiteral("Дублировать последнюю область"));
    requireSequenceNumberToolTips(canvas, {QStringLiteral("Уменьшить номер"),
                                           QStringLiteral("Увеличить номер"),
                                           QStringLiteral("Создать текст")});
    require(manager.languagePreference() == QStringLiteral("ru_RU") &&
                manager.currentLocale().name() == QStringLiteral("ru_RU") &&
                settings.language() == QStringLiteral("ru_RU"),
            "Russian should become active and persist as ru_RU");
    require(QCoreApplication::translate("SettingsCatalog",
                                        "Keep selection width and height consistent") ==
                QString::fromUtf8("Сохранять ширину и высоту выделения одинаковыми"),
            "Russian should describe the square selection shortcut");
    require(QCoreApplication::translate("QFileDialog", "File &name:") ==
                QString::fromUtf8("&Имя файла:"),
            "the embedded Russian catalog must include Qt's file dialog translations");
    require(adqt::locale::LocaleManager::instance().locale().name() == QStringLiteral("ru_RU") &&
                QCoreApplication::translate("adqt::widgets::AdPagination", "Previous page") ==
                    QString::fromUtf8("Предыдущая страница"),
            "shared controls should follow the Russian application locale");

    require(manager.setLanguage(QStringLiteral("en_US")) &&
                QCoreApplication::translate("CanvasStatusReadout", "Locked") ==
                    QStringLiteral("Locked") &&
                QCoreApplication::translate("adqt::widgets::AdPagination", "Previous page") ==
                    QStringLiteral("Previous page"),
            "switching back to compact English must remove previous localized translations");
    requireShortcutHintLabels(QStringLiteral("Draw from center"),
                              QStringLiteral("Duplicate latest region"));
    requireSequenceNumberToolTips(canvas, englishToolTips);

    require(manager.setLanguage(QStringLiteral("system")),
            "Follow system should be a persistent preference");
    require(manager.languagePreference() == QStringLiteral("system"),
            "Follow system should remain the stored preference");
    require(settings.language() == QStringLiteral("system"),
            "Follow system should persist as system");
    require(manager.currentLocale().language() != QLocale::AnyLanguage,
            "Follow system should resolve to a valid bundled locale");

    const QString preferenceBeforeFailure = manager.languagePreference();
    const QString settingBeforeFailure = settings.language();
    require(!manager.setLanguage(QStringLiteral("fr_FR")),
            "an unavailable locale should fail transactionally");
    require(manager.languagePreference() == preferenceBeforeFailure,
            "a failed language change should preserve the active preference");
    require(adqt::locale::LocaleManager::instance().locale().name() ==
                manager.currentLocale().name(),
            "a failed language change should preserve the Ant Design locale");
    require(settings.language() == settingBeforeFailure,
            "a failed language change should preserve persisted settings");

    snow_shot::storage::ApplicationStorage::instance().shutdown();
    return 0;
}
