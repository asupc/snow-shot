#include "snow_shot/presentation/components/settingspagewidget.h"
#include "snow_shot/presentation/components/formfields.h"
#include "snow_shot/presentation/components/pathinput.h"
#include "snow_shot/presentation/components/toolbareditorsettingswidget.h"
#include "snow_shot/presentation/globalshortcutmanager.h"
#include "snow_shot/presentation/screenshottoolbarlayoutmodel.h"
#include "snow_shot/presentation/languagemanager.h"
#include "snow_shot/presentation/settings/settingsbackend.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/settings/settingsformfield.h"
#include "widgets/descriptions.h"
#include "widgets/modal.h"
#include "snow_shot/presentation/styles/thememanager.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/configurationarchive.h"
#include "widgets/scroll_area.h"
#include "widgets/color_picker.h"
#include "widgets/select.h"
#include "widgets/slider.h"
#include <QListView>
#include <QLineEdit>
#include "widgets/switch.h"
#include "widgets/button.h"
#include "antd_icons.h"
#include "widgets/checkbox.h"
#include "snow_shot/presentation/components/sectionheaderwidget.h"
#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/configurationstore.h"
#include "snow_shot/storage/settingsadapters.h"

#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFontDatabase>
#include <QFileDialog>
#include <QKeyEvent>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QVBoxLayout>
#include <QMap>
#include <QProxyStyle>
#include <QResizeEvent>
#include <QPixmap>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QtTest/QTest>
#include <QTranslator>

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace settings = snow_shot::presentation::settings;

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void drainEvents() {
    for (int i = 0; i < 4; ++i) {
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
}

class LayoutStabilityProbe final : public QObject {
  public:
    explicit LayoutStabilityProbe(adqt::widgets::AdScrollArea& scroll,
                                  QWidget* stableTrayControls = nullptr)
        : bar(scroll.verticalScrollBar()), content(scroll.contentWidget()),
          initialSize(content->size()), initialValue(scroll.verticalScrollBar()->value()),
          initialMaximum(scroll.verticalScrollBar()->maximum()),
          initialFocus(QApplication::focusWidget()) {
        content->installEventFilter(this);
        if (stableTrayControls != nullptr) {
            for (auto* widget : stableTrayControls->findChildren<QWidget*>()) {
                if (widget->objectName().startsWith(QStringLiteral("settings-tray-menu-option-")) ||
                    widget->objectName().startsWith(
                        QStringLiteral("settings-tray-menu-options-separator-"))) {
                    observedControls.insert(widget);
                    widget->installEventFilter(this);
                }
            }
        }
        QObject::connect(scroll.verticalScrollBar(), &QScrollBar::valueChanged, this,
                         [this](int value) { values.push_back(value); });
        QObject::connect(
            scroll.verticalScrollBar(), &QScrollBar::rangeChanged, this,
            [this](int minimum, int maximum) { ranges.push_back({minimum, maximum}); });
        QObject::connect(
            qApp, &QApplication::focusChanged, this, [this](QWidget*, QWidget* focused) {
                focusNames.push_back(focused ? focused->objectName() : QStringLiteral("<none>"));
                if (focused != nullptr && focused != initialFocus.data())
                    redirectedFocus = true;
            });
    }

    void verify(const QString& label, bool diagnosticOnly) const {
        std::cerr << label.toStdString() << ": initial=" << initialSize.width() << 'x'
                  << initialSize.height() << ", scroll=" << initialValue << '/' << initialMaximum
                  << ", resizes=" << sizes.size() << ", values=" << values.size()
                  << ", ranges=" << ranges.size() << ", focus=" << focusNames.size()
                  << ", controls=" << controlChanges.size() << '\n';
        for (const auto& size : sizes)
            std::cerr << "  resized to " << size.width() << 'x' << size.height() << '\n';
        for (int value : values)
            std::cerr << "  scroll value " << value << '\n';
        for (const auto& range : ranges)
            std::cerr << "  scroll range " << range.first << ':' << range.second << '\n';
        for (const auto& name : focusNames)
            std::cerr << "  focus " << name.toStdString() << '\n';
        for (const auto& change : controlChanges)
            std::cerr << "  control " << change.toStdString() << '\n';
        if (!diagnosticOnly) {
            require(sizes.isEmpty(), "same-height settings edits must not resize page content");
            require(values.isEmpty(), "same-height settings edits must not move the page");
            require(ranges.isEmpty(),
                    "same-height settings edits must not change the scroll range");
            require(focusNames.isEmpty() && QApplication::focusWidget() == initialFocus,
                    "editing a settings control must retain focus throughout the update");
            require(controlChanges.isEmpty(),
                    "checking a tray option must retain divider visibility and option geometry");
        }
    }

    void verifyFinalGeometry(const QString& label, bool diagnosticOnly,
                             bool allowFocusedReparenting = false) const {
        verify(label, true);
        if (diagnosticOnly)
            return;
        const QSize finalSize = content->size();
        const QPair<int, int> finalRange{bar->minimum(), bar->maximum()};
        const int finalValue = qBound(bar->minimum(), initialValue, bar->maximum());
        require(sizes.size() <= 1,
                "settings topology edits must publish the completed content size only once");
        for (const QSize& size : sizes)
            require(size == finalSize, "settings topology edits must not publish partial geometry");
        require(ranges.size() <= 1,
                "settings topology edits must publish the completed scroll range only once");
        for (const auto& range : ranges)
            require(range == finalRange, "settings topology edits must not publish partial ranges");
        require(values.size() <= 1 && bar->value() == finalValue,
                "settings topology edits may only clamp scrolling to the completed range");
        for (int value : values)
            require(value == finalValue,
                    "settings topology edits must not scroll through incomplete content");
        if (allowFocusedReparenting) {
            require(
                !redirectedFocus && QApplication::focusWidget() == initialFocus,
                "reparenting the focused tool must restore it without focusing another control");
        } else {
            require(focusNames.isEmpty() && QApplication::focusWidget() == initialFocus,
                    "settings topology edits must preserve the unaffected control's focus");
        }
    }

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == content && event->type() == QEvent::Resize)
            sizes.push_back(static_cast<QResizeEvent*>(event)->size());
        if (observedControls.contains(watched)) {
            QString change;
            switch (event->type()) {
            case QEvent::Move:
                change = QStringLiteral("move");
                break;
            case QEvent::Resize:
                change = QStringLiteral("resize");
                break;
            case QEvent::Hide:
                change = QStringLiteral("hide");
                break;
            case QEvent::Show:
                change = QStringLiteral("show");
                break;
            default:
                break;
            }
            if (!change.isEmpty())
                controlChanges.push_back(watched->objectName() + QLatin1Char(' ') + change);
        }
        return QObject::eventFilter(watched, event);
    }

  private:
    QScrollBar* bar;
    QWidget* content;
    QSize initialSize;
    int initialValue;
    int initialMaximum;
    QPointer<QWidget> initialFocus;
    QVector<QSize> sizes;
    QVector<int> values;
    QVector<QPair<int, int>> ranges;
    QStringList focusNames;
    QSet<QObject*> observedControls;
    QStringList controlChanges;
    bool redirectedFocus = false;
};

void materializeAllSections(SettingsPageWidget& page, const settings::SettingsRegistry& registry) {
    for (const auto& section : registry.catalog().page(page.pageId())->sections) {
        page.reveal({page.pageId(), section.id, {}});
        drainEvents();
    }
}

void toolbarTopologyKeepsPageStable(const QString& fieldId,
                                    settings::SettingsRuntimeSession& session,
                                    snow_shot::storage::ScreenshotToolbarLayoutKind kind,
                                    SettingsPageWidget& page, QWidget& row,
                                    adqt::widgets::AdScrollArea& scroll, bool diagnosticOnly) {
    namespace layout = snow_shot::presentation::toolbar_layout;
    const auto original = session.toolbarLayout(kind);
    int targetPosition = -1;
    for (int index = 0; index < original.positions.size(); ++index) {
        const auto& position = original.positions.at(index);
        if (!position.isEmpty() && !layout::requiresOwnPosition(position.constLast(), kind) &&
            (targetPosition < 0 ||
             position.size() > original.positions.at(targetPosition).size())) {
            targetPosition = index;
        }
    }
    require(targetPosition >= 0, "toolbar topology fixture has a stackable position");
    int sourcePosition = -1;
    for (int index = static_cast<int>(original.positions.size()) - 1; index >= 0; --index) {
        const auto& position = original.positions.at(index);
        if (index != targetPosition && !position.isEmpty() &&
            !layout::requiresOwnPosition(position.constLast(), kind)) {
            sourcePosition = index;
            break;
        }
    }
    require(sourcePosition >= 0, "toolbar topology fixture has a tool to move");
    QString focusId;
    for (int index = 0; index < original.positions.size(); ++index) {
        if (index != targetPosition && index != sourcePosition) {
            focusId = original.positions.at(index).constLast();
            break;
        }
    }
    require(!focusId.isEmpty(), "toolbar topology fixture has an unaffected tool");
    adqt::widgets::AdButton* focusedButton = nullptr;
    for (auto* button : row.findChildren<adqt::widgets::AdButton*>()) {
        if (button->property("screenshotToolbarItemId").toString() == focusId) {
            focusedButton = button;
            break;
        }
    }
    require(focusedButton != nullptr && focusedButton->isVisible(),
            "toolbar topology fixture finds its unaffected tool");
    scroll.ensureWidgetVisible(focusedButton);
    focusedButton->setFocus(Qt::MouseFocusReason);
    drainEvents();
    require(QApplication::focusWidget() == focusedButton,
            "toolbar topology fixture focuses its unaffected tool");
    const QString movedId = original.positions.at(sourcePosition).constLast();
    bool focusedToolMoves = false;
    const auto apply = [&](const snow_shot::storage::ScreenshotToolbarLayout& candidate,
                           const QString& action) {
        LayoutStabilityProbe probe(scroll);
        require(session.applyToolbarLayout(kind, candidate), "apply toolbar topology edit");
        drainEvents();
        require(session.toolbarLayout(kind) == candidate, "toolbar topology edit persists");
        require(focusedButton->isVisible() && page.isAncestorOf(focusedButton),
                "toolbar topology edits retain the same visible tool");
        probe.verifyFinalGeometry(fieldId + QLatin1Char(' ') + action, diagnosticOnly,
                                  focusedToolMoves);
    };
    const auto stacked =
        layout::stackItemInPosition(original, kind, movedId, targetPosition,
                                    static_cast<int>(original.positions.at(targetPosition).size()));
    require(stacked != original, "toolbar topology fixture increases the largest stack");
    apply(stacked, QStringLiteral("stack"));
    const auto unstacked = layout::moveItemToPosition(stacked, kind, movedId,
                                                      static_cast<int>(stacked.positions.size()));
    apply(unstacked, QStringLiteral("unstack"));
    const auto hidden = layout::moveItemToHidden(unstacked, kind, movedId,
                                                 static_cast<int>(unstacked.hidden.size()));
    apply(hidden, QStringLiteral("hide"));
    const auto shown = layout::moveItemToPosition(hidden, kind, movedId,
                                                  static_cast<int>(hidden.positions.size()));
    apply(shown, QStringLiteral("show"));
    require(session.applyToolbarLayout(kind, original), "restore toolbar topology fixture");
    drainEvents();
    adqt::widgets::AdButton* movedButton = nullptr;
    for (auto* button : row.findChildren<adqt::widgets::AdButton*>()) {
        if (button->property("screenshotToolbarItemId").toString() == movedId) {
            movedButton = button;
            break;
        }
    }
    require(movedButton != nullptr && movedButton->isVisible(),
            "focused source fixture finds the tool to move");
    focusedButton = movedButton;
    scroll.ensureWidgetVisible(focusedButton);
    focusedButton->setFocus(Qt::MouseFocusReason);
    drainEvents();
    require(QApplication::focusWidget() == focusedButton,
            "focused source fixture focuses the tool being moved");
    focusedToolMoves = true;
    apply(stacked, QStringLiteral("focused source stack"));
    apply(unstacked, QStringLiteral("focused source unstack"));
    apply(hidden, QStringLiteral("focused source hide"));
    apply(shown, QStringLiteral("focused source show"));
    require(session.applyToolbarLayout(kind, original), "restore focused source topology fixture");
    drainEvents();
}

void toolbarReorderingKeepsPageStable(const settings::SettingsRegistry& registry,
                                      settings::SettingsRuntimeSession& session,
                                      bool diagnosticOnly) {
    using Kind = snow_shot::storage::ScreenshotToolbarLayoutKind;
    struct Fixture {
        Kind kind;
        const char* fieldId;
    };
    for (const auto& fixture :
         {Fixture{Kind::DrawingTools, "interface.toolbar.drawing-toolbar-editor"},
          Fixture{Kind::ActionTools, "interface.screenshot.screenshot-toolbar-editor"},
          Fixture{Kind::RecordingActionTools,
                  "interface.screen-recording.recording-toolbar-editor"}}) {
        const QString fieldId = QString::fromLatin1(fixture.fieldId);
        const auto* descriptor = registry.field(fieldId);
        require(descriptor != nullptr, "toolbar stability field is registered");
        SettingsPageWidget page(registry, descriptor->pageId, session);
        page.resize(880, 360);
        page.show();
        materializeAllSections(page, registry);
        page.reveal({page.pageId(), descriptor->sectionId, fieldId});
        drainEvents();
        auto* row = page.findChild<QWidget*>(
            settings::generatedObjectName(QStringLiteral("settings-item"), fieldId));
        auto* scroll = page.findChild<adqt::widgets::AdScrollArea*>();
        require(row != nullptr && scroll != nullptr, "toolbar stability fixture is materialized");
        adqt::widgets::AdButton* focusedButton = nullptr;
        for (auto* button : row->findChildren<adqt::widgets::AdButton*>()) {
            if (button->isVisible() && button->property("screenshotToolbarItemId").isValid()) {
                focusedButton = button;
                break;
            }
        }
        require(focusedButton != nullptr, "toolbar stability fixture has a visible tool");
        scroll->ensureWidgetVisible(focusedButton);
        focusedButton->setFocus(Qt::MouseFocusReason);
        drainEvents();
        require(QApplication::focusWidget() == focusedButton,
                "toolbar stability fixture focuses its tool");
        const auto original = session.toolbarLayout(fixture.kind);
        auto reordered = original;
        require(reordered.positions.size() > 1, "toolbar stability fixture has two positions");
        reordered.positions.swapItemsAt(0, 1);
        {
            LayoutStabilityProbe probe(*scroll);
            require(session.applyToolbarLayout(fixture.kind, reordered),
                    "reorder toolbar positions");
            drainEvents();
            require(session.toolbarLayout(fixture.kind) == reordered,
                    "toolbar position edit persists the reordered layout");
            probe.verify(fieldId, diagnosticOnly);
        }
        require(session.applyToolbarLayout(fixture.kind, original), "restore toolbar positions");
        drainEvents();
        toolbarTopologyKeepsPageStable(fieldId, session, fixture.kind, page, *row, *scroll,
                                       diagnosticOnly);
    }
}

void settingsRowsHaveOnlySectionSpacing(const settings::SettingsRegistry& registry,
                                        settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("general-appearance"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    const auto metric =
        snow_shot::presentation::styles::ThemeManager::instance().themeColorScheme().metricAlias;
    const auto verifyRows = [&] {
        QWidget* previousFrame = nullptr;
        for (const QString& id :
             {QStringLiteral("interface.theme"), QStringLiteral("interface.theme-primary-color")}) {
            auto* row = page.findChild<QWidget*>(
                settings::generatedObjectName(QStringLiteral("settings-item"), id));
            require(row != nullptr, "general settings row exists");
            auto* frame = row->parentWidget();
            require(frame != nullptr && frame->objectName() == QStringLiteral("settingsRowFrame"),
                    "settings rows sit inside section plate row frames");
            auto* field =
                row->findChild<snow_shot::presentation::components::form_fields::FormField*>();
            require(field != nullptr, "general settings row uses the shared field");
            QLabel* title = nullptr;
            QLabel* description = nullptr;
            for (auto* label : row->findChildren<QLabel*>()) {
                if (label->text() == field->metadata().label.translated())
                    title = label;
                if (label->text() == field->metadata().description.translated())
                    description = label;
            }
            require(title != nullptr && description != nullptr,
                    "general settings row presents its title and description");
            const int copyHeight = title->heightForWidth(title->width()) + metric.marginXXS +
                                   description->heightForWidth(description->width());
            require(
                row->height() == qMax(copyHeight, field->controlWidget()->height()),
                "settings rows fit their wrapped copy and control without a form bottom margin");
            if (previousFrame != nullptr) {
                require(frame->mapTo(&page, QPoint(0, 0)).y() -
                                    previousFrame->mapTo(&page, QPoint(0, 0)).y() -
                                    previousFrame->height() ==
                                0,
                        "rows inside a settings plate are separated by hairlines without gaps");
            }
            previousFrame = frame;
        }
    };
    verifyRows();
    for (int width : {640, 1040, 880}) {
        page.resize(width, 760);
        drainEvents();
        verifyRows();
    }
    auto& languageManager = snow_shot::presentation::LanguageManager::instance();
    for (const QString& language :
         {QStringLiteral("zh_CN"), QStringLiteral("zh_TW"), QStringLiteral("en_US")}) {
        require(languageManager.setLanguage(language), "change the settings row language");
        drainEvents();
        page.reveal({page.pageId(), {}, {}});
        drainEvents();
        verifyRows();
    }
}

class CountingStyle final : public QProxyStyle {
  public:
    int polishes = 0;
    void polish(QWidget* widget) override {
        ++polishes;
        QProxyStyle::polish(widget);
    }
};

class TestTranslator final : public QTranslator {
  public:
    bool isEmpty() const override {
        return false;
    }
    QString translate(const char* context, const char* source, const char*, int) const override {
        return qstrcmp(context, "SettingsCatalog") == 0
                   ? QStringLiteral("Translated: ") + QString::fromUtf8(source)
                   : QString();
    }
};

void variableDescriptionLinks(const settings::SettingsRegistry& registry,
                              settings::SettingsRuntimeSession& session) {
    using adqt::widgets::AdDescriptions;
    auto& language = snow_shot::presentation::LanguageManager::instance();
    QWidget owner;
    auto* layout = new QVBoxLayout(&owner);
    owner.resize(880, 760);
    const QStringList ids{QStringLiteral("screenshot-output.image-save-directory"),
                          QStringLiteral("screen-recording-output.video-save-directory"),
                          QStringLiteral("screenshot-output.manual-filename-format"),
                          QStringLiteral("screenshot-output.auto-filename-format"),
                          QStringLiteral("screen-recording-output.video-filename-format")};
    QVector<settings::SettingsFormField*> fields;
    for (const QString& id : ids) {
        const auto* descriptor = registry.field(id);
        require(descriptor != nullptr, "variable-capable settings must be registered");
        snow_shot::presentation::components::form_fields::Options options;
        options.parent = &owner;
        options.presentation =
            snow_shot::presentation::components::form_fields::Presentation::SettingsRow;
        auto* field = settings::SettingsFormField::create(*descriptor, session, options);
        require(field != nullptr && field->controller()->metadata().descriptionAction.isValid(),
                "all five supported settings must provide a description action");
        fields.push_back(field);
        layout->addWidget(field->viewWidget());
    }
    owner.show();
    drainEvents();
    QTemporaryDir browseDirectory;
    const QString pathTemplate = browseDirectory.filePath(QStringLiteral("{AN}/{WN}/{'resolved'}"));
    const QString resolved = browseDirectory.filePath(QStringLiteral("Unknown/Unknown/resolved"));
    require(browseDirectory.isValid() && QDir().mkpath(resolved), "browse fixture must exist");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    for (auto* field : {fields.at(0), fields.at(1)}) {
        auto* path = qobject_cast<DirectoryPathInput*>(field->editor());
        require(path != nullptr, "image and recording directories must expose path editors");
        path->setText(pathTemplate);
        bool inspectedPicker = false;
        QTimer::singleShot(0, &owner, [&] {
            for (auto* widget : QApplication::topLevelWidgets()) {
                if (auto* dialog = qobject_cast<QFileDialog*>(widget)) {
                    require(dialog->directory().absolutePath() == resolved,
                            "directory picker resolves window variables without recording context");
                    inspectedPicker = true;
                    dialog->reject();
                }
            }
        });
        path->browseButton()->click();
        require(inspectedPicker && path->text() == pathTemplate,
                "canceling the directory picker must preserve the stored template");
    }
    for (auto* field : fields) {
        auto* description =
            field->viewWidget()->findChild<QLabel*>(QStringLiteral("formFieldDescription"));
        require(description && description->wordWrap() &&
                    description->text().endsWith(QStringLiteral("Variable description</a>")) &&
                    description->textInteractionFlags().testFlag(Qt::LinksAccessibleByKeyboard) &&
                    !field->editor()->accessibleDescription().contains(QStringLiteral("<a")),
                "help must follow the description and remain accessible without exposing markup");
        description->setFocus(Qt::TabFocusReason);
        QTest::keyClick(description, Qt::Key_Return);
        drainEvents();
        auto* modal = field->viewWidget()->findChild<adqt::widgets::AdModal*>(
            QStringLiteral("settingsVariableDescriptionModal"));
        require(modal && modal->isOpen() && modal->centered() &&
                    modal->standardButtons() == adqt::widgets::AdModal::StandardButton::Ok &&
                    modal->contentWidget(),
                "keyboard activation must open a centered help modal with one button");
        const bool directory = qobject_cast<DirectoryPathInput*>(field->editor()) != nullptr;
        const auto groups = modal->contentWidget()->findChildren<AdDescriptions*>();
        require(groups.size() == (directory ? 2 : 1),
                "only directory templates include the system folders group");
        auto* scroll = qobject_cast<adqt::widgets::AdScrollArea*>(modal->contentWidget());
        require(
            scroll && scroll->viewport()->height() == scroll->contentWidget()->height(),
            "help must fit the reference without scrolling or excess space at the default size");
        const auto entries = [](AdDescriptions* group) {
            QMap<QString, QString> result;
            for (int i = 0; i < group->count(); ++i) {
                const auto item = group->itemAt(i);
                result.insert(item.label, item.content);
            }
            return result;
        };
        require(entries(groups.first()) ==
                    QMap<QString, QString>{
                        {QStringLiteral("{YYYY-MM-DD}"), QStringLiteral("Date and time")},
                        {QStringLiteral("{AN}"), QStringLiteral("Application name")},
                        {QStringLiteral("{WN}"), QStringLiteral("Window name")},
                        {QStringLiteral("{SCREEN}"),
                         QStringLiteral("Source display (Display-1, Display-2, or Multi)")}},
                "each capture variable must be paired with its meaning");
        if (directory) {
            auto* folders = groups.last();
            require(entries(folders) ==
                            QMap<QString, QString>{
                                {QStringLiteral("{HOME}"), QStringLiteral("Home")},
                                {QStringLiteral("{DESKTOP}"), QStringLiteral("Desktop")},
                                {QStringLiteral("{PICTURES}"), QStringLiteral("Pictures")},
                                {QStringLiteral("{DOCUMENTS}"), QStringLiteral("Documents")},
                                {QStringLiteral("{VIDEOS}"), QStringLiteral("Videos")},
                                {QStringLiteral("{DOWNLOADS}"), QStringLiteral("Downloads")}} &&
                        folders->extra() == QStringLiteral("Path prefix only") &&
                        folders->effectiveColumn() == 2,
                    "the system folders group must identify all six path prefixes");
            modal->setPreferredWidth(400);
            drainEvents();
            require(folders->effectiveColumn() == 1,
                    "system folders must reflow to one column in a narrow dialog");
            modal->setPreferredWidth(520);
            drainEvents();
            const QSize originalSize = owner.size();
            owner.resize(owner.width(), 316);
            drainEvents();
            auto* bar = scroll->verticalScrollBar();
            bar->setValue(bar->maximum());
            require(bar->value() > 0 &&
                        scroll->viewport()->rect().contains(
                            folders->mapTo(scroll->viewport(), folders->rect().bottomLeft())) &&
                        owner.rect().contains(modal->acceptButton()->mapTo(
                            &owner, modal->acceptButton()->rect().bottomRight())),
                    "a short window must scroll to the last folder and keep OK in view");
            owner.resize(originalSize);
            drainEvents();
        }
        require(language.setLanguage(field == fields.constFirst() ? QStringLiteral("zh_CN")
                                                                  : QStringLiteral("zh_TW")),
                "switch open help to Chinese");
        drainEvents();
        const auto translated = modal->contentWidget()->findChildren<AdDescriptions*>();
        const QString title =
            QCoreApplication::translate("SettingsVariableHelp", "Variable description");
        const QString dateAndTime =
            QCoreApplication::translate("SettingsVariableHelp", "Date and time");
        require(
            title != QStringLiteral("Variable description") && modal->windowTitle() == title &&
                description->text().contains(title) && translated.size() == groups.size() &&
                dateAndTime != QStringLiteral("Date and time") &&
                entries(translated.first()).value(QStringLiteral("{YYYY-MM-DD}")) == dateAndTime,
            "open help must translate its title, link and meanings while keeping literal tokens");
        const QString snapshot = qEnvironmentVariable("SNOW_VARIABLE_HELP_SNAPSHOT");
        if (field == fields.constFirst() && !snapshot.isEmpty()) {
            auto* panel = owner.findChild<QWidget*>(QStringLiteral("ad-modal-panel"));
            require(panel && panel->grab().save(snapshot), "help modal snapshot must save");
        }
        require(language.setLanguage(QStringLiteral("en_US")), "restore the settings language");
        drainEvents();
        modal->acceptButton()->click();
        drainEvents();
        require(!field->viewWidget()->findChild<adqt::widgets::AdModal*>(
                    QStringLiteral("settingsVariableDescriptionModal")),
                "accepting help must release the modal");
    }
    auto* first = fields.constFirst();
    auto* firstDescription =
        first->viewWidget()->findChild<QLabel*>(QStringLiteral("formFieldDescription"));
    firstDescription->setFocus(Qt::TabFocusReason);
    QTest::keyClick(firstDescription, Qt::Key_Return);
    drainEvents();
    auto* modal = first->viewWidget()->findChild<adqt::widgets::AdModal*>(
        QStringLiteral("settingsVariableDescriptionModal"));
    require(modal && modal->isOpen(), "help must reopen after dismissal");
    owner.activateWindow();
    require(QTest::qWaitForWindowActive(&owner),
            "help owner must be active for keyboard shortcuts");
    modal->acceptButton()->setFocus(Qt::TabFocusReason);
    drainEvents();
    require(modal->acceptButton()->hasFocus(), "help accept button must receive keyboard focus");
    QTest::keyClick(modal->acceptButton(), Qt::Key_Escape);
    drainEvents();
    require(!first->viewWidget()->findChild<adqt::widgets::AdModal*>(
                QStringLiteral("settingsVariableDescriptionModal")),
            "Escape must dismiss help");
    firstDescription->setFocus(Qt::TabFocusReason);
    QTest::keyClick(firstDescription, Qt::Key_Return);
    drainEvents();
    modal = first->viewWidget()->findChild<adqt::widgets::AdModal*>(
        QStringLiteral("settingsVariableDescriptionModal"));
    require(modal && modal->isOpen(), "help must reopen after Escape");
    modal->closeButton()->click();
    drainEvents();
    require(!first->viewWidget()->findChild<adqt::widgets::AdModal*>(
                QStringLiteral("settingsVariableDescriptionModal")),
            "close button must dismiss help");
    owner.resize(560, 760);
    drainEvents();
    for (auto* field : fields) {
        auto* description =
            field->viewWidget()->findChild<QLabel*>(QStringLiteral("formFieldDescription"));
        require(description->height() >= description->heightForWidth(description->width()),
                "wrapped descriptions must receive their required height");
    }
}

void deferredStateAndKeyboard(const settings::SettingsRegistry& registry,
                              settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.resize(880, 360);
    page.show();
    drainEvents();
    const QString fieldId = QStringLiteral("drawing.sync-tool-colors");
    const auto* field = registry.field(fieldId);
    require(field != nullptr, "deferred drawing field is registered");
    const bool original = session.state(fieldId).draftValue.toBool();
    require(session.submitDraft(fieldId, !original), "update a deferred field");
    drainEvents();
    TestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    drainEvents();
    auto* shell = page.findChild<QWidget*>(
        QStringLiteral("settings-section-list-screenshots-drawing-settings"));
    require(shell != nullptr && shell->focusPolicy() == Qt::TabFocus,
            "deferred section participates in keyboard traversal");
    shell->setFocus(Qt::TabFocusReason);
    drainEvents();
    auto* toggle = page.findChild<adqt::widgets::AdSwitch*>(
        settings::generatedObjectName(QStringLiteral("settings-control"), fieldId));
    require(toggle != nullptr && toggle->isChecked() == !original,
            "materialization reads the latest session state");
    require(toggle->accessibleName() == field->definition->title.translated() &&
                toggle->accessibleName().startsWith(QStringLiteral("Translated: ")),
            "deferred controls use the current language");
    require(shell->isAncestorOf(QApplication::focusWidget()),
            "tabbing into a shell transfers focus to a real control");
    QCoreApplication::removeTranslator(&translator);
    drainEvents();
    require(toggle->accessibleName() == field->definition->title.translated(),
            "loaded controls still retranslate after a language change");
    require(session.submitDraft(fieldId, original), "restore the deferred value");
}

void scrollingLoadsSections(const settings::SettingsRegistry& registry,
                            settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("files-history"), session);
    page.resize(880, 420);
    page.show();
    drainEvents();
    auto* scroll = page.findChild<adqt::widgets::AdScrollArea*>();
    auto* bar = scroll->verticalScrollBar();
    bar->setValue(bar->maximum());
    drainEvents();
    const auto* definition = registry.catalog().page(page.pageId());
    require(definition != nullptr && !definition->sections.isEmpty() &&
                !definition->sections.constLast().items.isEmpty(),
            "the settings page has a final section with items");
    const QString lastItemId = definition->sections.constLast().items.constLast().id;
    auto* lastItem = page.findChild<QWidget*>(
        settings::generatedObjectName(QStringLiteral("settings-item"), lastItemId));
    require(lastItem != nullptr,
            "scrolling to the bottom loads the last section without navigation");
    require(bar->value() == bar->maximum(),
            "jumping to the bottom must stay at the bottom after deferred layout");
    page.resize(880, 1000);
    drainEvents();
    require(bar->value() <= bar->maximum(), "resize preserves a valid scroll position");
}

void deferredSections(const settings::SettingsRegistry& registry,
                      settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    const QString drawing = QStringLiteral("interface.toolbar.drawing-toolbar-editor");
    const QString snapshot = qEnvironmentVariable("SNOW_SETTINGS_SNAPSHOT");
    if (!snapshot.isEmpty()) {
        require(page.grab().save(snapshot), "save settings layout snapshot");
    }
    const QString drawingObject =
        settings::generatedObjectName(QStringLiteral("settings-item"), drawing);
    require(page.findChild<QWidget*>(drawingObject) == nullptr,
            "offscreen toolbar editor should not be constructed at first display");
    const auto initialCount = page.findChildren<QWidget*>().size();
    for (auto* picker : page.findChildren<adqt::widgets::AdColorPicker*>()) {
        require(picker->findChild<QWidget*>(QStringLiteral("ad-color-picker-picker-panel")) ==
                    nullptr,
                "first display must not build unopened color popup editors");
    }
    page.reveal({page.pageId(), QStringLiteral("drawing"), drawing});
    drainEvents();
    QWidget* editor = page.findChild<QWidget*>(drawingObject);
    require(editor != nullptr && editor->isVisible(), "search navigation materializes its target");
    bool hasToolbar = false;
    for (QWidget* child : editor->findChildren<QWidget*>()) {
        hasToolbar = hasToolbar || dynamic_cast<ToolbarEditorSettingsWidget*>(child) != nullptr;
    }
    require(hasToolbar, "search navigation creates the actual toolbar editor, not just its shell");
    auto* scroll = page.findChild<adqt::widgets::AdScrollArea*>();
    require(scroll != nullptr && scroll->viewport()->rect().intersects(QRect(
                                     editor->mapTo(scroll->viewport(), QPoint()), editor->size())),
            "a newly materialized search target must be in the viewport");
    const auto* definition = registry.catalog().page(page.pageId());
    for (const auto& section : definition->sections) {
        page.reveal({page.pageId(), section.id, {}});
        drainEvents();
    }
    require(page.findChildren<QWidget*>().size() > initialCount,
            "visiting deferred sections creates additional controls");
    for (const auto& field : registry.fields()) {
        if (field.pageId == page.pageId()) {
            require(page.findChild<QWidget*>(settings::generatedObjectName(
                        QStringLiteral("settings-item"), field.id)) != nullptr,
                    "every interface setting remains reachable");
        }
    }
    const auto fullCount = page.findChildren<QWidget*>().size();
    page.reveal({page.pageId(), QStringLiteral("drawing"), drawing});
    drainEvents();
    require(page.findChild<QWidget*>(drawingObject) == editor &&
                page.findChildren<QWidget*>().size() == fullCount + 1,
            "revisiting a section must reuse its controls");
    page.reveal({page.pageId(), {}, {}});
    drainEvents();
    require(scroll->verticalScrollBar()->value() == 0, "page navigation still reveals the top");
}

bool hasSelectableOption(const QAbstractItemModel* model) {
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->flags(model->index(row, 0)).testFlag(Qt::ItemIsSelectable)) {
            return true;
        }
    }
    return false;
}

void cursorScenarioSelection(const settings::SettingsRegistry& registry,
                             settings::SettingsRuntimeSession& session) {
    namespace storage = snow_shot::storage;
    const QString id = QStringLiteral("screenshot.capture-cursor");
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.reveal({page.pageId(), QStringLiteral("screenshot-capture"), id});
    auto* select = page.findChild<adqt::widgets::AdSelect*>(
        settings::generatedObjectName(QStringLiteral("settings-control"), id));
    require(select && select->currentValues().isEmpty() &&
                select->placeholder() == QStringLiteral("Select scenarios"),
            "cursor default must show an empty scenario dropdown");
    const auto options = select->options();
    const QStringList labels{QStringLiteral("Normal screenshot"), QStringLiteral("Current monitor"),
                             QStringLiteral("Focused window")};
    const QStringList ids{QStringLiteral("normal_screenshot"), QStringLiteral("current_monitor"),
                          QStringLiteral("focused_window")};
    const storage::ScreenshotType types[]{storage::ScreenshotType::Normal,
                                          storage::ScreenshotType::CurrentMonitor,
                                          storage::ScreenshotType::FocusedWindow};
    require(options.size() == 3, "cursor menu must have three options");
    for (int mask = 0; mask < 8; ++mask) {
        QVariantList selected;
        for (int i = 0; i < 3; ++i) {
            require(options[i].value == ids[i] && options[i].label == labels[i],
                    "cursor scenarios must match screenshot modes in order");
            if (mask & (1 << i))
                selected.append(ids[i]);
        }
        select->setCurrentValues(selected);
        drainEvents();
        require(storage::ApplicationStorage::instance().configuration().value(QStringLiteral(
                    "screenshot/capture_cursor")) == QJsonArray::fromVariantList(selected),
                "cursor scenario choices must persist independently");
        for (int i = 0; i < 3; ++i)
            require(storage::ScreenshotSettings().showCursor(types[i]) == bool(mask & (1 << i)),
                    "each screenshot type must use its own default");
    }
    require(session.reset(settings::SettingsSectionReset::ScreenshotCaptureBehavior),
            "reset cursor preferences");
    drainEvents();
    require(select->currentValues().isEmpty() &&
                storage::ScreenshotSettings().cursorScenarios().isEmpty(),
            "capture content reset must clear all cursor defaults");
}

void shutterSoundSelection(const settings::SettingsRegistry& registry,
                           settings::SettingsRuntimeSession& session) {
    const QString id = QStringLiteral("screenshot.shutter-sound-notification");
    const QString key = QStringLiteral("screenshot/shutter_sound_notification");
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.reveal({QStringLiteral("screenshots"), QStringLiteral("screenshot-settings"), id});
    auto* select = page.findChild<adqt::widgets::AdSelect*>(
        settings::generatedObjectName(QStringLiteral("settings-control"), id));
    const QString exportId = QStringLiteral("screenshot.play-shutter-sound-on-export");
    const QString exportKey = QStringLiteral("screenshot/play_shutter_sound_on_export");
    auto* exportToggle = page.findChild<adqt::widgets::AdSwitch*>(
        settings::generatedObjectName(QStringLiteral("settings-control"), exportId));
    require(exportToggle && !exportToggle->isChecked(), "export shutter sound defaults off");
    const QString direct = QStringLiteral("direct_capture");
    const QString normal = QStringLiteral("normal_screenshot");
    require(select && select->currentValues() == QVariantList{direct},
            "only focused-window and current-display capture should default to audible");
    const auto options = select->options();
    require(options.size() == 2 && options[0].value == direct &&
                options[0].label == QStringLiteral("Focused window and current display") &&
                options[1].value == normal &&
                options[1].label == QStringLiteral("Normal screenshot"),
            "the shutter sound menu must offer the two capture targets in order");
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    const auto selectAndCheck = [&](const QVariantList& targets) {
        select->setCurrentValues(targets);
        drainEvents();
        require(select->currentValues() == targets && !session.state(id).busy &&
                    storage.configuration().value(key) == QJsonArray::fromVariantList(targets),
                "the shutter sound editor must persist exactly the selected capture targets");
    };
    selectAndCheck({direct, normal});
    selectAndCheck({normal});
    selectAndCheck({});
    exportToggle->click();
    drainEvents();
    require(exportToggle->isChecked() && storage.configuration().value(exportKey) == true &&
                storage.flushNow().success,
            "the export sound toggle persists independently of the enabled scenarios");
    const snow_shot::storage::ConfigurationStore reloaded(
        QDir(storage.configurationDirectory()).filePath(QStringLiteral("config.json")), true,
        false);
    require(reloaded.value(key) == QJsonArray{} && reloaded.value(exportKey) == true,
            "the scenario selection and export toggle must survive reload");
    selectAndCheck({normal});
    require(session.reset(settings::SettingsSectionReset::ScreenshotCapture) &&
                select->currentValues() == QVariantList{normal} && exportToggle->isChecked(),
            "resetting capture compatibility preserves the shutter sound settings");
    require(session.reset(settings::SettingsSectionReset::ScreenshotSettings),
            "reset screenshot interaction preferences");
    drainEvents();
    require(select->currentValues() == QVariantList{direct} && !exportToggle->isChecked(),
            "resetting screenshot interaction restores the default shutter sound settings");
}

void multiSettingsSelectsSearch(const settings::SettingsRegistry& registry,
                                settings::SettingsRuntimeSession& session) {
    int count = 0;
    for (const auto& field : registry.fields()) {
        if (field.kind != settings::SettingsFieldKind::MultiSelect) {
            continue;
        }
        SettingsPageWidget page(registry, field.pageId, session);
        page.resize(880, 760);
        page.show();
        page.reveal({field.pageId, field.sectionId, field.id});
        drainEvents();
        auto* select = page.findChild<adqt::widgets::AdSelect*>(
            settings::generatedObjectName(QStringLiteral("settings-control"), field.id));
        ++count;
        require(select != nullptr && select->mode() == adqt::widgets::AdSelect::Mode::Multiple &&
                    select->searchEnabled(),
                "every settings multi-select supports input filtering");
        const auto selected = select->currentValues();
        if (field.id == QStringLiteral("screenshot.shutter-sound-notification")) {
            select->setCurrentValues({});
            require(select->currentValues().isEmpty() &&
                        select->placeholder() == QStringLiteral("Select scenarios"),
                    "empty shutter sound selection displays its scenario placeholder");
            auto& languages = snow_shot::presentation::LanguageManager::instance();
            const QMap<QString, QString> placeholders{
                {QStringLiteral("zh_CN"), QStringLiteral("选择场景")},
                {QStringLiteral("zh_TW"), QStringLiteral("選擇場景")},
            };
            for (auto it = placeholders.cbegin(); it != placeholders.cend(); ++it) {
                require(languages.setLanguage(it.key()), "load the scenario placeholder language");
                drainEvents();
                require(select->placeholder() == it.value() && select->currentValues().isEmpty(),
                        "language changes update the placeholder while preserving empty selection");
            }
            require(languages.setLanguage(QStringLiteral("en_US")),
                    "restore English scenario placeholder");
            drainEvents();
            require(select->placeholder() == QStringLiteral("Select scenarios"),
                    "restoring English updates the existing placeholder");
            select->setCurrentValues(selected);
        }
        select->setSearchText(QStringLiteral("no-matching-setting-option-1937"));
        require(!hasSelectableOption(select->view()->model()) &&
                    select->currentValues() == selected,
                "multi-select filtering cannot alter the selection");
        select->setSearchText(QString());
        require(hasSelectableOption(select->view()->model()),
                "clearing search restores multi-select options");
    }
    require(count > 0, "exercise the shared multi-select settings control");
}

void reorganizedSettingsPreserveIndependentState(const settings::SettingsRegistry& registry,
                                                 settings::SettingsRuntimeSession& session) {
    SettingsPageWidget general(registry, QStringLiteral("general"), session);
    general.resize(880, 760);
    general.show();
    drainEvents();
    auto* language = general.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("settings-control-interface-language"));
    require(language != nullptr, "General exposes the application language selector");
    language->setCurrentValue(QStringLiteral("zh_TW"));
    drainEvents();
    require(session.selectValue(settings::SettingsSelectBinding::Language).toString() ==
                QStringLiteral("zh_TW"),
            "General language edits persist");
    require(session.reset(settings::SettingsSectionReset::GeneralSettings) &&
                session.selectValue(settings::SettingsSelectBinding::Language).toString() ==
                    QStringLiteral("zh_TW"),
            "resetting appearance preserves the language chosen in General");
    require(
        session.applySelectValue(settings::SettingsSelectBinding::Theme, QStringLiteral("dark")) &&
            session.reset(settings::SettingsSectionReset::Language) &&
            session.selectValue(settings::SettingsSelectBinding::Theme).toString() ==
                QStringLiteral("dark") &&
            session.selectValue(settings::SettingsSelectBinding::Language).toString() ==
                snow_shot::storage::ConfigurationSchema::defaultValue(
                    QStringLiteral("interface/language"))
                    .toString(),
        "resetting language preserves appearance and restores the language default");
    require(session.applySelectValue(settings::SettingsSelectBinding::Language,
                                     QStringLiteral("en_US")) &&
                session.reset(settings::SettingsSectionReset::GeneralSettings),
            "restore language and appearance for subsequent checks");
}

void fullscreenDisablingSettings(const settings::SettingsRegistry& registry,
                                 settings::SettingsRuntimeSession& session) {
    SettingsPageWidget shortcuts(registry, QStringLiteral("global-hotkeys"), session);
    shortcuts.resize(880, 760);
    shortcuts.show();
    shortcuts.reveal({QStringLiteral("global-hotkeys"), QStringLiteral("global-hotkeys"),
                      QStringLiteral("global-hotkeys.disable-on-focused-fullscreen-window")});
    drainEvents();
    require(shortcuts.findChild<adqt::widgets::AdSwitch*>(QStringLiteral(
                "settings-control-global-hotkeys-disable-on-focused-fullscreen-window")) != nullptr,
            "Global Hotkeys materializes the relocated full-screen switch");
    auto* filter = shortcuts.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("settings-control-global-hotkeys-window-filter-type"));
    require(filter && filter->isEnabled() &&
                filter->currentValue() == QStringLiteral("game_windows") &&
                session.selectValue(settings::SettingsSelectBinding::FullscreenWindowFilter) ==
                    QStringLiteral("game_windows"),
            "the game filter selector materializes and remains editable while suppression is off");
    const auto& configuration = snow_shot::storage::ApplicationStorage::instance().configuration();
    const auto screenshotShortcut =
        configuration.value(QStringLiteral("global_shortcuts/screenshot"));
    require(session.applySwitchValue(
                settings::SettingsSwitchBinding::DisableShortcutsOnFocusedFullscreen, true) &&
                session.applySelectValue(settings::SettingsSelectBinding::FullscreenWindowFilter,
                                         QStringLiteral("all_windows")) &&
                session.reset(settings::SettingsSectionReset::GlobalShortcuts) &&
                configuration.value(QStringLiteral("global_shortcuts/fullscreen_window_filter")) ==
                    QJsonValue(QStringLiteral("game_windows")) &&
                configuration.value(
                    QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window")) ==
                    snow_shot::storage::ConfigurationSchema::defaultValue(
                        QStringLiteral("global_shortcuts/disable_on_focused_fullscreen_window")) &&
                configuration.value(QStringLiteral("global_shortcuts/screenshot")) ==
                    screenshotShortcut,
            "full-screen reset preserves global shortcut bindings");
    drainEvents();
    require(filter->currentValue() == QStringLiteral("game_windows") && filter->isEnabled(),
            "reset refreshes the selected game filter while leaving it editable");
    auto& filterLanguage = snow_shot::presentation::LanguageManager::instance();
    for (const QString& locale :
         {QStringLiteral("en_US"), QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
        require(filterLanguage.setLanguage(locale), "switch fullscreen filter settings language");
        drainEvents();
        const auto options = filter->options();
        const QString title = QCoreApplication::translate("SettingsCatalog", "Window filter type");
        bool hasTitle = false;
        for (const auto* label : shortcuts.findChildren<QLabel*>())
            hasTitle = hasTitle || label->text() == title;
        require(
            hasTitle && options.size() == 2 &&
                options.at(0).label ==
                    QCoreApplication::translate("SettingsCatalog", "All windows") &&
                options.at(1).label ==
                    QCoreApplication::translate("SettingsCatalog", "Game windows") &&
                filter->currentValue() == QStringLiteral("game_windows"),
            "language changes retranslate filter titles and options without changing its value");
    }
    require(filterLanguage.setLanguage(QStringLiteral("en_US")),
            "restore English fullscreen filter settings");
    drainEvents();
}

void unchangedPresentation(const settings::SettingsRegistry& registry,
                           settings::SettingsRuntimeSession& session) {
    CountingStyle style;
    SettingsPageWidget page(registry, QStringLiteral("general-appearance"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    auto* select = page.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("settings-control-interface-theme"));
    require(select != nullptr, "theme selector exists");
    select->setStyle(&style);
    drainEvents();
    style.polishes = 0;
    auto* model = select->model();
    page.retranslateUi();
    drainEvents();
    require(style.polishes == 0, "unchanged field state must not repolish its control");
    require(select->model() == model, "identical options must retain the selector model");
}

void skinControlsCommitAndRetranslate(const settings::SettingsRegistry& registry,
                                      settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("general-appearance"), session);
    page.resize(880, 520);
    page.show();
    page.reveal({page.pageId(), QStringLiteral("skin"), QStringLiteral("interface.skin.path")});
    drainEvents();
    auto* path =
        page.findChild<FilePathInput*>(QStringLiteral("settings-control-interface-skin-path"));
    auto* mode = page.findChild<adqt::widgets::AdSelect*>(
        QStringLiteral("settings-control-interface-skin-display-mode"));
    require(path != nullptr && mode != nullptr && path->isEnabled() && mode->isEnabled() &&
                path->allowClear() && path->browseButtonText() == QStringLiteral("Browse"),
            "revealing Skin must create an editable path with browse/clear and a display mode");
    path->setText(QStringLiteral("  /skins/settings-preview.webp  "));
    require(QMetaObject::invokeMethod(path, "editingFinished", Qt::DirectConnection),
            "commit the skin path through the settings widget");
    mode->setCurrentValue(QStringLiteral("contain"));
    drainEvents();
    require(session.filePathValue(settings::SettingsFilePathBinding::SkinPath) ==
                    QStringLiteral("/skins/settings-preview.webp") &&
                path->text() == QStringLiteral("/skins/settings-preview.webp") &&
                session.selectValue(settings::SettingsSelectBinding::SkinDisplayMode).toString() ==
                    QStringLiteral("contain"),
            "path editing must normalize the skin path and commit with mode selection");
    for (const auto& id : {QStringLiteral("toolbar-path"), QStringLiteral("tray-menu-path")}) {
        auto* surfacePath =
            page.findChild<FilePathInput*>(QStringLiteral("settings-control-interface-skin-") + id);
        const auto binding = id == QStringLiteral("toolbar-path")
                                 ? settings::SettingsFilePathBinding::ToolbarSkinPath
                                 : settings::SettingsFilePathBinding::TrayMenuSkinPath;
        const QString value = QStringLiteral("/skins/") + id + QStringLiteral(".png");
        require(surfacePath != nullptr && surfacePath->isEnabled() && surfacePath->allowClear(),
                "Skin must expose independent editable toolbar and tray image paths");
        surfacePath->setText(QStringLiteral("  ") + value + QStringLiteral("  "));
        require(QMetaObject::invokeMethod(surfacePath, "editingFinished", Qt::DirectConnection),
                "commit each surface image path through its settings widget");
        drainEvents();
        require(
            session.filePathValue(binding) == value && surfacePath->text() == value &&
                session.filePathValue(settings::SettingsFilePathBinding::SkinPath) ==
                    QStringLiteral("/skins/settings-preview.webp"),
            "toolbar and tray path editing must trim whitespace without replacing the main skin");
    }
    for (const auto& id : {QStringLiteral("position"), QStringLiteral("toolbar-position"),
                           QStringLiteral("tray-menu-position")}) {
        auto* position = page.findChild<adqt::widgets::AdSelect*>(
            QStringLiteral("settings-control-interface-skin-") + id);
        const auto binding = id == QStringLiteral("position")
                                 ? settings::SettingsSelectBinding::SkinPosition
                             : id == QStringLiteral("toolbar-position")
                                 ? settings::SettingsSelectBinding::ToolbarSkinPosition
                                 : settings::SettingsSelectBinding::TrayMenuSkinPosition;
        require(position != nullptr && position->isEnabled() && position->model()->rowCount() == 9,
                "each skin position selector must display nine editable alignment choices");
        position->setCurrentValue(QStringLiteral("bottom_right"));
        drainEvents();
        require(session.selectValue(binding).toString() == QStringLiteral("bottom_right"),
                "each surface position must commit through its own settings selector");
    }
    for (const auto& id : {QStringLiteral("opacity"), QStringLiteral("blur-level"),
                           QStringLiteral("mask-opacity")}) {
        auto* slider = page.findChild<adqt::widgets::AdSlider*>(
            QStringLiteral("settings-control-interface-skin-") + id);
        require(slider != nullptr && slider->isEnabled(),
                "Skin must expose three editable sliders");
        slider->setValue(37);
        require(QMetaObject::invokeMethod(slider, "editingFinished", Qt::DirectConnection),
                "complete the skin slider adjustment");
    }
    drainEvents();
    require(session.sliderValue(settings::SettingsSliderBinding::SkinOpacity) == 37 &&
                session.sliderValue(settings::SettingsSliderBinding::SkinBlurLevel) == 37 &&
                session.sliderValue(settings::SettingsSliderBinding::SkinMaskOpacity) == 37,
            "skin slider values must commit through the runtime session");
    TestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    drainEvents();
    require(
        path->lineEdit()->accessibleName() ==
                QStringLiteral("Translated: Main interface skin path") &&
            mode->accessibleName() == QStringLiteral("Translated: Skin display mode") &&
            path->browseButtonText() == QStringLiteral("Translated: Browse") &&
            path->lineEdit()->accessibleDescription().startsWith(QStringLiteral("Translated: ")),
        "skin controls and descriptions must retranslate after LanguageChange");
    QCoreApplication::removeTranslator(&translator);
    drainEvents();
    require(path->lineEdit()->accessibleName() == QStringLiteral("Main interface skin path") &&
                session.reset(settings::SettingsSectionReset::Skin),
            "skin controls must restore English and the independent Skin defaults");
}
void inputSettingsPanelsNavigate(const settings::SettingsRegistry& registry,
                                 settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("shortcuts-mouse"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    auto* panel = page.findChild<QWidget*>(QStringLiteral("settings-related-shortcuts-mouse"));
    require(panel && panel->isVisible(), "input settings page shows related settings");
    settings::SettingsLocation destination;
    QObject::connect(&page, &SettingsPageWidget::commandRequested, &page,
                     [&](const settings::SettingsCommand& command) {
                         require(command.kind == settings::SettingsCommandKind::Navigate,
                                 "input settings links issue navigation commands");
                         destination = command.location;
                     });
    auto* link = panel->findChild<adqt::widgets::AdButton*>(
        QStringLiteral("settings-link-shortcuts-mouse-global-hotkeys"));
    require(link && link->isVisible() && !link->text().isEmpty(),
            "the panel links to the global shortcuts page");
    link->click();
    require(destination == settings::SettingsLocation{QStringLiteral("global-hotkeys"), {}, {}},
            "the input settings link opens the global shortcuts page");
}

void relatedSettingsLayoutAndKeyboard(const settings::SettingsRegistry& registry,
                                      settings::SettingsRuntimeSession& session) {
    using snow_shot::presentation::styles::ThemeMode;
    auto& theme = snow_shot::presentation::styles::ThemeManager::instance();
    const auto originalMode = theme.themeMode();
    auto& language = snow_shot::presentation::LanguageManager::instance();
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    auto* panel = page.findChild<QWidget*>(QStringLiteral("settings-related-screenshots"));
    auto* heading = page.findChild<QLabel*>(QStringLiteral("settingsRelatedHeading"));
    require(panel != nullptr && heading != nullptr, "related settings have a named panel");
    const auto* definition = registry.catalog().page(page.pageId());
    QList<adqt::widgets::AdButton*> links;
    for (const auto& link : definition->relatedLinks) {
        auto* button = panel->findChild<adqt::widgets::AdButton*>(
            settings::generatedObjectName(QStringLiteral("settings-link"),
                                          page.pageId() + QLatin1Char('-') + link.location.pageId +
                                              QLatin1Char('-') + link.location.sectionId));
        require(button != nullptr, "every related destination is present");
        links.push_back(button);
    }
    for (const auto mode : {ThemeMode::Light, ThemeMode::Dark}) {
        theme.setThemeMode(mode);
        for (const QString& locale :
             {QStringLiteral("en_US"), QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
            require(language.setLanguage(locale), "translate the related settings panel");
            for (const int width : {440, 880}) {
                page.resize(width, 760);
                page.reveal({page.pageId(), {}, {}});
                drainEvents();
                require(panel->accessibleName() == heading->text(),
                        "the panel's accessible name follows its translated heading");
                const QRect headingRect(heading->mapTo(panel, QPoint()), heading->size());
                const auto metric = theme.themeColorScheme().metricAlias;
                QRect previous;
                for (int index = 0; index < links.size(); ++index) {
                    const auto* button = links.at(index);
                    const QRect buttonRect(button->mapTo(panel, QPoint()), button->size());
                    require(panel->rect().contains(buttonRect) &&
                                buttonRect.top() > headingRect.bottom() &&
                                !previous.intersects(buttonRect),
                            "translated links wrap below the heading without clipping or overlap");
                    require(button->accessibleName() ==
                                definition->relatedLinks.at(index).title.translated(),
                            "each navigation button retains its translated accessible name");
                    QFont font = button->font();
                    font.setPixelSize(metric.fontSize);
                    const QFontMetrics metrics(font);
                    // Glyph bearings can add a pixel or two beyond the text advance.
                    require(qAbs(buttonRect.width() -
                                 metrics.horizontalAdvance(button->accessibleName())) <= 2 &&
                                buttonRect.height() == metrics.height(),
                            "related buttons size to their text without built-in padding");
                    if (previous.isNull() || previous.top() != buttonRect.top()) {
                        require(buttonRect.left() == headingRect.left(),
                                "each row of related buttons aligns with the heading");
                    } else {
                        require(buttonRect.left() - previous.right() - 1 ==
                                    metric.paddingContentHorizontal,
                                "related buttons have half their former text spacing");
                    }
                    previous = buttonRect;
                }
                const QString snapshots = qEnvironmentVariable("SNOW_RELATED_SETTINGS_SNAPSHOTS");
                if (!snapshots.isEmpty()) {
                    require(QDir().mkpath(snapshots),
                            "create the related settings snapshot folder");
                    const QString name = QStringLiteral("related-%1-%2-%3.png")
                                             .arg(mode == ThemeMode::Dark ? u"dark" : u"light")
                                             .arg(locale)
                                             .arg(width);
                    require(page.grab().save(QDir(snapshots).filePath(name)),
                            "save the related settings preview");
                }
            }
        }
    }
    settings::SettingsLocation destination;
    QObject::connect(&page, &SettingsPageWidget::commandRequested, &page,
                     [&](const settings::SettingsCommand& command) {
                         require(command.kind == settings::SettingsCommandKind::Navigate,
                                 "related buttons issue navigation commands");
                         destination = command.location;
                     });
    links.first()->setFocus(Qt::TabFocusReason);
    for (int index = 0; index < links.size(); ++index) {
        auto* button = links.at(index);
        require(QApplication::focusWidget() == button,
                "related links follow their visual order when tabbing");
        QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
        QKeyEvent release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
        QApplication::sendEvent(button, &press);
        QApplication::sendEvent(button, &release);
        require(destination == definition->relatedLinks.at(index).location,
                "keyboard activation preserves the exact related destination");
        QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
        QApplication::sendEvent(button, &tab);
    }
    theme.setThemeMode(originalMode);
    require(language.setLanguage(QStringLiteral("en_US")), "restore English after panel checks");
    drainEvents();
}

void screenshotActionToolbarSettings(const settings::SettingsRegistry& registry,
                                     settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("screenshots"), session);
    page.resize(880, 760);
    page.show();
    const QString sectionId = QStringLiteral("screenshot-action-toolbar");
    const QString editorId = QStringLiteral("interface.screenshot.screenshot-toolbar-editor");
    page.reveal({page.pageId(), sectionId, editorId});
    drainEvents();
    auto* editor = page.findChild<QWidget*>(
        settings::generatedObjectName(QStringLiteral("settings-item"), editorId));
    require(editor != nullptr && editor->isVisible(),
            "screenshot toolbar navigation reveals its editor in Action Toolbar");
    auto* header = page.findChild<SectionHeaderWidget*>(settings::generatedObjectName(
        QStringLiteral("settings-section"), QStringLiteral("%1-%2").arg(page.pageId(), sectionId)));
    require(header != nullptr, "screenshot action toolbar has a separate category header");
    auto& language = snow_shot::presentation::LanguageManager::instance();
    for (const QString& locale :
         {QStringLiteral("en_US"), QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
        require(language.setLanguage(locale), "switch screenshot toolbar settings language");
        drainEvents();
        const QString title = locale == u"en_US"   ? QStringLiteral("Action toolbar")
                              : locale == u"zh_CN" ? QString::fromUtf8("操作工具栏")
                                                   : QString::fromUtf8("操作工具列");
        bool hasTitle = false;
        for (auto* label : header->findChildren<QLabel*>())
            hasTitle = hasTitle || label->text() == title;
        require(hasTitle, "screenshot Action Toolbar retranslates in every supported language");
    }
    require(language.setLanguage(QStringLiteral("en_US")), "restore English screenshot settings");
    drainEvents();
}

void recordingActionToolbarSettings(const settings::SettingsRegistry& registry,
                                    settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("screen-recording"), session);
    page.resize(880, 360);
    page.show();
    drainEvents();
    const QString sectionId = QStringLiteral("screen-recording-action-toolbar");
    const QString editorId = QStringLiteral("interface.screen-recording.recording-toolbar-editor");
    page.reveal({page.pageId(), sectionId, editorId});
    drainEvents();
    auto* editor = page.findChild<QWidget*>(
        settings::generatedObjectName(QStringLiteral("settings-item"), editorId));
    require(editor != nullptr && editor->isVisible() &&
                editor->findChild<QWidget*>(QStringLiteral("settings-recording-toolbar-surface")) !=
                    nullptr,
            "recording Action Toolbar navigation materializes and reveals the editor");
    auto* header = page.findChild<SectionHeaderWidget*>(settings::generatedObjectName(
        QStringLiteral("settings-section"), QStringLiteral("%1-%2").arg(page.pageId(), sectionId)));
    require(header != nullptr, "recording action toolbar has a separate category header");
    auto& language = snow_shot::presentation::LanguageManager::instance();
    for (const QString& locale :
         {QStringLiteral("en_US"), QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
        require(language.setLanguage(locale), "switch recording toolbar settings language");
        drainEvents();
        const QString title = locale == u"en_US"   ? QStringLiteral("Action toolbar")
                              : locale == u"zh_CN" ? QString::fromUtf8("操作工具栏")
                                                   : QString::fromUtf8("操作工具列");
        bool hasTitle = false;
        for (auto* label : header->findChildren<QLabel*>())
            hasTitle = hasTitle || label->text() == title;
        require(hasTitle, "recording Action Toolbar retranslates in every supported language");
    }
    require(language.setLanguage(QStringLiteral("en_US")), "restore English recording settings");
    drainEvents();
}

void featureLinksAdvancedControlsAndResets(const settings::SettingsRegistry& registry,
                                           settings::SettingsRuntimeSession& session) {
    SettingsPageWidget page(registry, QStringLiteral("screen-recording"), session);
    page.resize(880, 760);
    page.show();
    drainEvents();
    settings::SettingsLocation destination;
    QObject::connect(
        &page, &SettingsPageWidget::commandRequested, &page,
        [&](const settings::SettingsCommand& command) { destination = command.location; });
    auto* link = page.findChild<adqt::widgets::AdButton*>(
        QStringLiteral("settings-link-screen-recording-files-history-screen-recording-output"));
    require(link != nullptr, "recording preferences link to the shared output settings");
    TestTranslator translator;
    QCoreApplication::installTranslator(&translator);
    drainEvents();
    require(link->text() == QStringLiteral("Translated: Video export") &&
                link->accessibleName() == QStringLiteral("Translated: Video export"),
            "related links retranslate accessibly");
    link->click();
    require(destination == settings::SettingsLocation{QStringLiteral("files-history"),
                                                      QStringLiteral("screen-recording-output"),
                                                      {}},
            "related links navigate to the canonical section without duplicating controls");
    QCoreApplication::removeTranslator(&translator);
    drainEvents();

    auto& configuration = snow_shot::storage::ApplicationStorage::instance().configuration();
    const QString video = QStringLiteral("screen_recording/video_filename_format");
    const QString animation = QStringLiteral("screen_recording/loop_animated_images");
    const QJsonValue animationDefault =
        snow_shot::storage::ConfigurationSchema::defaultValue(animation);
    require(configuration.setValues({{video, QStringLiteral("CustomVideo_{YYYY}")},
                                     {animation, !animationDefault.toBool()}}),
            "prepare distinct recording preferences");
    require(session.reset(settings::SettingsSectionReset::ScreenRecordingAnimation) &&
                configuration.value(animation) == animationDefault &&
                configuration.value(video).toString() == QStringLiteral("CustomVideo_{YYYY}"),
            "animation reset preserves recording output preferences");
    require(configuration.setValue(video,
                                   snow_shot::storage::ConfigurationSchema::defaultValue(video)) &&
                session.reset(settings::SettingsSectionReset::ScreenRecordingOutput) &&
                configuration.value(video) ==
                    snow_shot::storage::ConfigurationSchema::defaultValue(video),
            "output reset restores its own default");
#ifndef Q_OS_MACOS
    const QString cursor = QStringLiteral("screenshot/capture_cursor");
    const QJsonArray scenarios{QStringLiteral("current_monitor")};
    const QString captureApi = QStringLiteral("screenshot/api_mode");
    const QString alternateApi =
        snow_shot::storage::ConfigurationSchema::defaultValue(captureApi).toString() == u"gdi"
            ? QStringLiteral("dxgi")
            : QStringLiteral("gdi");
    require(configuration.setValues({{cursor, scenarios}, {captureApi, alternateApi}}) &&
                session.reset(settings::SettingsSectionReset::ScreenshotCaptureBehavior) &&
                configuration.value(cursor) == QJsonArray{} &&
                configuration.value(captureApi).toString() == alternateApi,
            "ordinary capture reset leaves the compatibility backend unchanged");
    require(configuration.setValue(cursor, scenarios) &&
                session.reset(settings::SettingsSectionReset::ScreenshotCaptureCompatibility) &&
                configuration.value(cursor) == scenarios &&
                configuration.value(captureApi) ==
                    snow_shot::storage::ConfigurationSchema::defaultValue(captureApi),
            "advanced capture reset preserves cursor visibility");
#endif
}

void catalogResetsPreserveOtherSections(settings::SettingsRuntimeSession& session) {
    using Reset = settings::SettingsSectionReset;
    using Schema = snow_shot::storage::ConfigurationSchema;
    auto& configuration = snow_shot::storage::ApplicationStorage::instance().configuration();
    const QVector<QPair<Reset, QString>> cases{
        {Reset::ScreenshotOutput, QStringLiteral("screenshot/image_quality")},
        {Reset::Tray, QStringLiteral("tray/enabled")},
        {Reset::ScreenRecordingAnimation, QStringLiteral("screen_recording/loop_animated_images")},
        {Reset::ScreenRecordingOutput, QStringLiteral("screen_recording/video_filename_format")},
    };
    const QMap<QString, QJsonValue> customized{
        {cases[0].second, 37},
        {cases[1].second, !Schema::defaultValue(cases[1].second).toBool()},
        {cases[2].second, !Schema::defaultValue(cases[2].second).toBool()},
        {cases[3].second, QStringLiteral("CustomVideo_{YYYY}")},
    };
    for (const auto& [reset, key] : cases) {
        require(configuration.setValues(customized), "customize independent settings sections");
        require(configuration.value(key) != Schema::defaultValue(key),
                "reset fixture must start with a nondefault setting");
        require(session.reset(reset), "catalog-backed section reset must succeed");
        for (const auto& [otherReset, otherKey] : cases)
            require(configuration.value(otherKey) == (otherReset == reset
                                                          ? Schema::defaultValue(otherKey)
                                                          : customized.value(otherKey)),
                    "a section reset restores its defaults and preserves neighboring sections");
    }
}

void unavailableLanguageImport(settings::BuiltInSettingsBackend& backend,
                               const QString& archivePath) {
    namespace storage = snow_shot::storage;
    auto& configuration = storage::ApplicationStorage::instance().configuration();
    const QString languageKey = QStringLiteral("interface/language");
    const QString delayKey = QStringLiteral("screenshot/compression_level");
    const auto previous = configuration.snapshot();
    auto values = previous;
    values.insert(languageKey, QStringLiteral("fr_FR"));
    values.insert(delayKey, QStringLiteral("high"));
    require(storage::ConfigurationArchive::write(
                archivePath, values, storage::ConfigurationStore::currentSchemaVersion())
                .isEmpty(),
            "write an archive requesting an unavailable language");

    bool finished = false;
    bool succeeded = false;
    bool languageImported = false;
    QString error;
    const auto result = QObject::connect(
        &backend, &settings::SettingsBackend::actionFinished, &backend,
        [&](settings::SettingsActionBinding binding, bool success, const QString& message) {
            if (binding == settings::SettingsActionBinding::ImportConfiguration) {
                finished = true;
                succeeded = success;
                error = message;
            }
        });
    const auto committed = QObject::connect(
        &configuration, &storage::ConfigurationStore::valuesCommitted, &backend,
        [&](storage::ConfigurationWriteOrigin origin, const auto&, const auto& changes) {
            if (origin == storage::ConfigurationWriteOrigin::Import &&
                changes.contains(languageKey))
                languageImported = true;
        });
    require(
        backend.triggerAction(settings::SettingsActionBinding::ImportConfiguration, archivePath),
        "open the archive through the settings backend");
    drainEvents();
    QObject::disconnect(result);
    QObject::disconnect(committed);
    require(finished && !succeeded && error.contains(QStringLiteral("fr_FR")) &&
                !languageImported &&
                configuration.value(languageKey) == previous.value(languageKey) &&
                snow_shot::presentation::LanguageManager::instance().languagePreference() ==
                    previous.value(languageKey).toString(),
            "reject the unavailable language and keep the stored and active preference");
    require(configuration.value(delayKey).toString() == QStringLiteral("high") &&
                configuration.setValue(delayKey, previous.value(delayKey)),
            "the import still applies an unrelated preference");
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
#ifdef Q_OS_WIN
    const QDir fonts(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts"));
    require(QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("segoeui.ttf"))) >= 0 &&
                QFontDatabase::addApplicationFont(fonts.filePath(QStringLiteral("msyh.ttc"))) >= 0,
            "load Windows UI fonts for offscreen layout checks");
#endif
    QTemporaryDir temporary;
    auto& storage = snow_shot::storage::ApplicationStorage::instance();
    require(temporary.isValid() &&
                storage.initialize({temporary.path(), temporary.path(), 60000}).success,
            "initialize isolated storage");
    auto& languageManager = snow_shot::presentation::LanguageManager::instance();
    languageManager.initialize();
    require(languageManager.setLanguage(QStringLiteral("en_US")),
            "use English settings labels for deterministic filtering checks");
    snow_shot::presentation::styles::ThemeManager::instance().initialize(application);
    snow_shot::presentation::GlobalShortcutManager shortcuts;
    settings::BuiltInSettingsBackend backend(shortcuts);
    const auto registry = settings::buildBuiltInSettingsRegistry();
    settings::SettingsRuntimeSession session(registry, backend);
    if (application.arguments().contains(QStringLiteral("--cursor-scenarios-only"))) {
        cursorScenarioSelection(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--shutter-sound-only"))) {
        shutterSoundSelection(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--variable-help-only"))) {
        variableDescriptionLinks(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--catalog-resets-only"))) {
        catalogResetsPreserveOtherSections(session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--layout-stability-only"))) {
        const bool diagnosticOnly =
            application.arguments().contains(QStringLiteral("--layout-stability-diagnostic"));
        toolbarReorderingKeepsPageStable(registry, session, diagnosticOnly);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--action-toolbar-settings-only"))) {
        screenshotActionToolbarSettings(registry, session);
        recordingActionToolbarSettings(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--navigation-only"))) {
        inputSettingsPanelsNavigate(registry, session);
        relatedSettingsLayoutAndKeyboard(registry, session);
        reorganizedSettingsPreserveIndependentState(registry, session);
        featureLinksAdvancedControlsAndResets(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--fullscreen-settings-only"))) {
        fullscreenDisablingSettings(registry, session);
        storage.shutdown();
        return 0;
    }
    if (application.arguments().contains(QStringLiteral("--selects-only"))) {
        multiSettingsSelectsSearch(registry, session);
        storage.shutdown();
        return 0;
    }
    unavailableLanguageImport(backend,
                              QDir(temporary.path()).filePath(QStringLiteral("language.zip")));
    deferredSections(registry, session);
    settingsRowsHaveOnlySectionSpacing(registry, session);
    deferredStateAndKeyboard(registry, session);
    scrollingLoadsSections(registry, session);
    unchangedPresentation(registry, session);
    skinControlsCommitAndRetranslate(registry, session);
    storage.shutdown();
    return 0;
}
