#include "snow_shot/presentation/components/storagestatussettingswidget.h"
#include "snow_shot/presentation/components/windowconfirmation.h"
#include "snow_shot/presentation/components/formfields.h"

#include "snow_shot/presentation/components/pathinput.h"
#include "snow_shot/presentation/components/settingspageutils.h"
#include "snow_shot/presentation/settings/settingsruntimesession.h"
#include "snow_shot/presentation/styles/thememanager.h"

#include "antd_icons.h"
#include "widgets/alert.h"
#include "widgets/button.h"
#include "widgets/descriptions.h"
#include "widgets/form.h"
#include "widgets/modal.h"
#include "widgets/input.h"
#include "widgets/switch.h"
#include "widgets/spin.h"
#include "widgets/message.h"
#include <QFileDialog>
#include <QDir>
#include <QPushButton>
#include <QToolButton>
#include <QTimer>

#include <QEvent>
#include <QFont>
#include <QLabel>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QPalette>
#include <QShowEvent>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace {
QString formattedBytes(qint64 bytes) {
    constexpr qint64 kibibyte = 1024;
    constexpr qint64 mebibyte = kibibyte * 1024;
    constexpr qint64 gibibyte = mebibyte * 1024;
    if (bytes >= gibibyte) {
        return QStringLiteral("%1 GiB").arg(static_cast<double>(bytes) / gibibyte, 0, 'f', 2);
    }
    if (bytes >= mebibyte) {
        return QStringLiteral("%1 MiB").arg(static_cast<double>(bytes) / mebibyte, 0, 'f', 2);
    }
    if (bytes >= kibibyte) {
        return QStringLiteral("%1 KiB").arg(static_cast<double>(bytes) / kibibyte, 0, 'f', 2);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString modeText(snow_shot::storage::StorageMode mode) {
    using snow_shot::storage::StorageMode;
    switch (mode) {
    case StorageMode::ApplicationData:
        return QStringLiteral("应用数据");
    case StorageMode::Custom:
        return QStringLiteral("自定义目录");
    case StorageMode::Portable:
        return QStringLiteral("便携模式");
    case StorageMode::FutureVersionReadOnly:
        return QStringLiteral("只读（配置版本较新）");
    case StorageMode::Degraded:
    default:
        return QStringLiteral("不可用");
    }
}

QLabel* createStatusValue(adqt::widgets::AdDescriptions* descriptions, const QString& id) {
    auto* value = new QLabel(descriptions);
    value->setObjectName(snow_shot::presentation::settings::generatedObjectName(
        QStringLiteral("settings-status-value"), id));
    value->setAlignment(Qt::AlignRight | Qt::AlignTop);
    value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    value->setWordWrap(true);
    value->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return value;
}

void addStatusItem(adqt::widgets::AdDescriptions* descriptions, const QString& key, QLabel* value) {
    adqt::widgets::AdDescriptions::Item item;
    item.key = key;
    item.contentWidget = value;
    descriptions->addItem(item);
}
} // namespace

StorageStatusSettingsWidget::StorageStatusSettingsWidget(
    snow_shot::presentation::settings::SettingsRuntimeSession& runtimeSession, QWidget* parent)
    : SettingsCustomWidget(parent), m_runtimeSession(runtimeSession),
      m_colorScheme(snow_shot::presentation::styles::ThemeManager::instance().themeColorScheme()) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

#ifdef Q_OS_WIN
    m_directoryButton = new adqt::widgets::AdButton(this);
    m_directoryButton->setButtonStyle(adqt::widgets::AdButton::ButtonStyle::Outline);
    m_directoryButton->setSizeClass(adqt::widgets::AdButton::SizeClass::Medium);
    m_directoryButton->setObjectName(QStringLiteral("settings-storage-directory-choose"));
    auto* directoryRow = snow_shot::presentation::components::createSettingItemRow(
        this, m_colorScheme.metricAlias, &m_directoryTitle, &m_directoryDescription,
        m_directoryButton, QStringLiteral("settings-storage-directory-row"));
    m_directoryTitle->setObjectName(QStringLiteral("settings-storage-directory-title"));
    m_directoryDescription->setObjectName(QStringLiteral("settings-storage-directory-location"));
    m_directoryDescription->setWordWrap(true);
    m_directoryDescription->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(directoryRow);
    layout->addSpacing(m_colorScheme.metricAlias.marginLG);
    connect(m_directoryButton, &QAbstractButton::clicked, this,
            &StorageStatusSettingsWidget::openDirectoryDialog);
    connect(&m_runtimeSession,
            &snow_shot::presentation::settings::SettingsRuntimeSession::directoryChangeProgress,
            this, [this](const snow_shot::storage::StorageDirectoryProgress& progress) {
                m_directoryProgress = progress;
                updateDirectoryProgress();
            });
    connect(&m_runtimeSession,
            &snow_shot::presentation::settings::SettingsRuntimeSession::directoryChangeFinished,
            this, &StorageStatusSettingsWidget::finishDirectoryChange);
#endif
    m_descriptions = new adqt::widgets::AdDescriptions(this);
    m_descriptions->setObjectName(QStringLiteral("settings-storage-status-descriptions"));
    m_descriptions->setBordered(false);
    m_descriptions->setColumn(1);
    m_refreshButton = new adqt::widgets::AdButton(m_descriptions);
    m_refreshButton->setObjectName(QStringLiteral("settings-storage-status-refresh"));
    m_refreshButton->setButtonStyle(adqt::widgets::AdButton::ButtonStyle::Text);
    m_refreshButton->setSizeClass(adqt::widgets::AdButton::SizeClass::Small);
    m_refreshButton->setIconRef(adqt::icons::antd::outlined::Reload());
    m_descriptions->setExtraWidget(m_refreshButton);
    m_totalValue = createStatusValue(m_descriptions, QStringLiteral("total"));
    m_recordingTempValue = createStatusValue(m_descriptions, QStringLiteral("recording-temp"));
    m_otherValue = createStatusValue(m_descriptions, QStringLiteral("other"));
    m_diagnosticsValue = createStatusValue(m_descriptions, QStringLiteral("diagnostics"));
    m_logLocationValue = createStatusValue(m_descriptions, QStringLiteral("log-location"));
    m_logStatusValue = createStatusValue(m_descriptions, QStringLiteral("log-status"));
    m_locationValue = createStatusValue(m_descriptions, QStringLiteral("location"));
    m_modeValue = createStatusValue(m_descriptions, QStringLiteral("mode"));
    m_errorValue = createStatusValue(m_descriptions, QStringLiteral("error"));
    addStatusItem(m_descriptions, QStringLiteral("total"), m_totalValue);
    addStatusItem(m_descriptions, QStringLiteral("recordingTemp"), m_recordingTempValue);
    addStatusItem(m_descriptions, QStringLiteral("other"), m_otherValue);
    addStatusItem(m_descriptions, QStringLiteral("diagnostics"), m_diagnosticsValue);
    addStatusItem(m_descriptions, QStringLiteral("logLocation"), m_logLocationValue);
    addStatusItem(m_descriptions, QStringLiteral("logStatus"), m_logStatusValue);
    addStatusItem(m_descriptions, QStringLiteral("location"), m_locationValue);
    addStatusItem(m_descriptions, QStringLiteral("mode"), m_modeValue);
    addStatusItem(m_descriptions, QStringLiteral("error"), m_errorValue);
    layout->addWidget(m_descriptions);
    connect(m_refreshButton, &QAbstractButton::clicked, this,
            [this]() { m_runtimeSession.refreshStorageStatus(); });
    connect(&m_runtimeSession,
            &snow_shot::presentation::settings::SettingsRuntimeSession::storageStateChanged, this,
            [this](const snow_shot::storage::StorageStatus& status) { syncStatus(status); });

    retranslateUi();
    syncStatus(m_runtimeSession.storageStatus());
    applyTheme(m_colorScheme);
}

void StorageStatusSettingsWidget::applyTheme(
    const snow_shot::presentation::styles::ThemeColorScheme& scheme) {
    m_colorScheme = scheme;
    const QVector<QLabel*> valueLabels{m_totalValue,       m_recordingTempValue, m_otherValue,
                                       m_locationValue,    m_modeValue,          m_errorValue,
                                       m_diagnosticsValue, m_logLocationValue,   m_logStatusValue};
    QVector<QLabel*> labels = valueLabels;
    if (m_directoryModal)
        labels << m_directoryProgressLabel;
    for (QLabel* label : labels) {
        QFont font = label->font();
        font.setPixelSize(scheme.metricAlias.fontSize);
        font.setWeight(QFont::Normal);
        label->setFont(font);
        QPalette palette = label->palette();
        palette.setColor(QPalette::WindowText, scheme.map.colorText);
        label->setPalette(palette);
    }
    if (m_directoryTitle) {
        snow_shot::presentation::components::applySettingItemTheme(m_directoryTitle,
                                                                   m_directoryDescription, scheme);
    }
    QPalette errorPalette = m_errorValue->palette();
    errorPalette.setColor(QPalette::WindowText, m_errorValue->property("hasError").toBool()
                                                    ? scheme.map.colorError
                                                    : scheme.map.colorTextSecondary);
    m_errorValue->setPalette(errorPalette);
    update();
}

void StorageStatusSettingsWidget::retranslateUi() {
    if (m_directoryButton) {
        m_directoryTitle->setText(QStringLiteral("存储目录"));
        m_directoryButton->setText(QStringLiteral("选择目录"));
        m_directoryButton->setAccessibleName(QStringLiteral("选择存储目录"));
        m_directoryDescription->setText(
            QStringLiteral("当前存储位置：%1")
                .arg(
                    QDir::toNativeSeparators(m_runtimeSession.storageStatus().effectiveDirectory)));
    }
    if (m_directoryModal) {
        m_directoryModal->setWindowTitle(QStringLiteral("存储目录"));
        m_directoryModal->setAcceptText(QStringLiteral("确定"));
        m_directoryModal->setRejectText(QStringLiteral("取消"));
        m_directoryField->setLabel(QStringLiteral("存储目录"));
        m_directoryInput->setAccessibleName(QStringLiteral("存储目录"));
        m_directoryInput->lineEdit()->setAccessibleName(QStringLiteral("存储目录"));
        m_directoryInput->setBrowseButtonText(QStringLiteral("选择存储目录"));
        m_restoreDirectoryButton->setText(QStringLiteral("恢复默认目录"));
        m_restoreDirectoryButton->setAccessibleName(m_restoreDirectoryButton->text());
        m_migrateField->setLabel(QStringLiteral("迁移现有数据"));
        m_migrateSwitch->setAccessibleName(QStringLiteral("迁移现有数据"));
        if (!m_directoryField->errorMessages().isEmpty())
            static_cast<void>(m_directoryField->validate());
        updateDirectoryProgress();
    }
    if (m_directoryConfirmation) {
        m_directoryConfirmation->setWindowTitle(QStringLiteral("更改存储目录？"));
        m_directoryConfirmation->setText(
            m_migrateSwitch->isChecked()
                ? QStringLiteral(
                      "现有数据将迁移至 %1。切换后将从旧目录删除已校验的文件。是否继续？")
                      .arg(m_directoryInput->text())
                : QStringLiteral("设置将复制至 %1。其他应用数据将保留在旧目录中。是否继续？")
                      .arg(m_directoryInput->text()));
        m_directoryConfirmation->setAcceptText(QStringLiteral("继续"));
        m_directoryConfirmation->setRejectText(QStringLiteral("取消"));
    }
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("diagnostics")),
                                 QStringLiteral("日志和崩溃报告"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("logLocation")),
                                 QStringLiteral("日志位置"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("logStatus")),
                                 QStringLiteral("诊断状态"));
    m_diagnosticsValue->setAccessibleName(QStringLiteral("日志和崩溃报告磁盘用量"));
    m_logLocationValue->setAccessibleName(QStringLiteral("实际日志位置"));
    m_logStatusValue->setAccessibleName(QStringLiteral("诊断状态"));
    m_descriptions->setTitle(QStringLiteral("应用存储用量"));
    m_refreshButton->setText(QStringLiteral("刷新"));
    m_refreshButton->setAccessibleName(QStringLiteral("刷新存储用量"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("total")),
                                 QStringLiteral("应用总存储"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("recordingTemp")),
                                 QStringLiteral("屏幕录制临时文件"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("other")),
                                 QStringLiteral("其他文件"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("location")),
                                 QStringLiteral("存储位置"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("mode")),
                                 QStringLiteral("存储模式"));
    m_descriptions->setItemLabel(m_descriptions->indexOf(QStringLiteral("error")),
                                 QStringLiteral("最近错误"));
    m_totalValue->setAccessibleName(QStringLiteral("应用总存储用量"));
    m_recordingTempValue->setAccessibleName(QStringLiteral("屏幕录制临时文件磁盘用量"));
    m_otherValue->setAccessibleName(QStringLiteral("其他应用数据磁盘用量"));
    m_locationValue->setAccessibleName(QStringLiteral("当前存储位置"));
    m_modeValue->setAccessibleName(QStringLiteral("当前存储模式"));
    m_errorValue->setAccessibleName(QStringLiteral("最近的存储错误"));
}

void StorageStatusSettingsWidget::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
        syncStatus(m_runtimeSession.storageStatus());
    }
}

void StorageStatusSettingsWidget::showEvent(QShowEvent* event) {
    SettingsCustomWidget::showEvent(event);
    // Repeated show events (flipping between settings pages) reuse the cached
    // usage snapshot; the refresh button performs an unconditional rescan.
    m_runtimeSession.refreshStorageStatusIfStale();
}

void StorageStatusSettingsWidget::syncStatus(const snow_shot::storage::StorageStatus& status) {
    if (m_restoreDirectoryButton)
        m_restoreDirectoryButton->setEnabled(status.writeAvailable && !status.directoryChanging &&
                                             !status.paths.defaultDirectory.isEmpty() &&
                                             !status.paths.isDefault(status.effectiveDirectory));
    if (m_directoryButton) {
        m_directoryButton->setEnabled(status.writeAvailable && !status.directoryChanging);
        m_directoryDescription->setText(
            QStringLiteral("当前存储位置：%1")
                .arg(QDir::toNativeSeparators(status.effectiveDirectory)));
    }
    const snow_shot::storage::AppStorageUsage& usage = status.appUsage;
    m_totalValue->setText(usage.scanning ? QStringLiteral("正在扫描…")
                                         : formattedBytes(usage.totalBytes()));
    m_recordingTempValue->setText(formattedBytes(usage.recordingTempBytes));
    m_otherValue->setText(formattedBytes(usage.otherBytes));
    m_diagnosticsValue->setText(formattedBytes(usage.diagnosticsBytes));
    m_logLocationValue->setText(status.diagnostics.directory.isEmpty()
                                    ? QStringLiteral("不可用")
                                    : status.diagnostics.directory);
    QString diagnosticsState = !status.diagnostics.loggingAvailable
                                   ? QStringLiteral("文件日志不可用")
                               : status.diagnostics.crashCaptureAvailable
                                   ? QStringLiteral("文件日志和崩溃捕获已启用")
                                   : QStringLiteral("文件日志已启用；崩溃捕获不可用");
    if (!status.diagnostics.fallbackReason.isEmpty())
        diagnosticsState += u'\n' + status.diagnostics.fallbackReason;
    if (!status.diagnostics.lastError.isEmpty())
        diagnosticsState += u'\n' + status.diagnostics.lastError;
    m_logStatusValue->setText(diagnosticsState);
    m_locationValue->setText(status.effectiveDirectory.isEmpty() ? QStringLiteral("不可用")
                                                                 : status.effectiveDirectory);
    m_modeValue->setText(modeText(status.effectiveMode));
    QString latestError = status.lastConfigurationError;
    if (latestError.isEmpty()) {
        latestError = status.fallbackReason;
    }
    const bool hasError = !latestError.isEmpty();
    m_errorValue->setProperty("hasError", hasError);
    m_errorValue->setText(hasError ? latestError : QStringLiteral("无"));
    m_refreshButton->setEnabled(!usage.scanning && !status.cacheClearing);
    applyTheme(m_colorScheme);
}

void StorageStatusSettingsWidget::openDirectoryDialog() {
#ifdef Q_OS_WIN
    using namespace adqt::widgets;
    namespace fields = snow_shot::presentation::components::form_fields;
    if (m_directoryModal)
        return;
    auto* modal = new AdModal(this);
    m_directoryModal = modal;
    modal->setObjectName(QStringLiteral("settings-storage-directory-modal"));
    modal->setMode(AdModal::Mode::Overlay);
    modal->setOwnerWindow(window());
    modal->setCentered(true);
    modal->setPreferredWidth(580);
    modal->setCloseOnMaskClick(false);
    modal->setClosePolicy(AdModal::ClosePolicy::Manual);
    modal->setStandardButtons(AdModal::StandardButton::Ok | AdModal::StandardButton::Cancel);
    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* form = new AdForm(body);
    fields::configureForm(form);
    m_directoryForm = form;
    m_directoryForm->setObjectName(QStringLiteral("storage-directory-form"));
    fields::Options fieldOptions;
    fieldOptions.parent = m_directoryForm;
    fieldOptions.form = form;
    fieldOptions.commitPolicy = fields::CommitPolicy::Explicit;
    fields::Metadata directoryMetadata;
    directoryMetadata.id = QStringLiteral("directory");
    directoryMetadata.label = {"存储目录"};
    const auto directoryField = fields::directoryPath(directoryMetadata, fieldOptions);
    m_directoryInput = directoryField.editor;
    m_directoryInput->setObjectName(QStringLiteral("storage-directory-path-input"));
    m_directoryInput->lineEdit()->setObjectName(QStringLiteral("storage-directory-input"));
    m_directoryInput->browseButton()->setObjectName(QStringLiteral("storage-directory-browse"));
    directoryField.field->syncValue(
        QDir::toNativeSeparators(m_runtimeSession.storageStatus().effectiveDirectory));
    m_directoryField = directoryField.item();
    m_directoryField->setObjectName(QStringLiteral("storage-directory-field"));
    m_restoreDirectoryButton = new AdButton(m_directoryField);
    m_restoreDirectoryButton->setObjectName(QStringLiteral("storage-directory-restore-default"));
    m_restoreDirectoryButton->setButtonStyle(AdButton::ButtonStyle::Link);
    m_restoreDirectoryButton->setSizeClass(AdButton::SizeClass::Small);
    m_directoryField->setLabelAccessoryWidget(m_restoreDirectoryButton);
    m_directoryField->setValidateOnChange(false);
    m_directoryField->setFormValidator([this](const QVariant& value, AdFormItem*) {
        AdFormItem::ValidationResult result;
        const auto status = m_runtimeSession.storageStatus();
        const auto validation = status.paths.validateChange(
            status.effectiveDirectory, QDir::fromNativeSeparators(value.toString().trimmed()));
        if (!validation.success) {
            result.status = AdFormItem::ValidateStatus::Error;
            result.errors.push_back(validation.error);
        }
        return result;
    });
    fields::Metadata migrateMetadata;
    migrateMetadata.id = QStringLiteral("migrate");
    migrateMetadata.label = {"迁移现有数据"};
    const auto migrateField = fields::switchField(migrateMetadata, fieldOptions);
    m_migrateSwitch = migrateField.editor;
    m_migrateSwitch->setObjectName(QStringLiteral("storage-directory-migrate"));
    migrateField.field->syncValue(true);
    m_migrateField = migrateField.item();
    m_migrateField->setObjectName(QStringLiteral("storage-directory-migrate-field"));
    form->setInitialValues(form->values());
    form->resetFields();
    layout->addWidget(m_directoryForm);
    m_directoryError = new AdAlert(body);
    m_directoryError->setObjectName(QStringLiteral("storage-directory-error"));
    m_directoryError->setSeverity(AdAlert::Severity::Error);
    m_directoryError->hide();
    layout->addWidget(m_directoryError);
    m_directoryProgressBody = new QWidget(body);
    auto* progressLayout = new QVBoxLayout(m_directoryProgressBody);
    auto* spin = new AdSpin(m_directoryProgressBody);
    spin->setObjectName(QStringLiteral("storage-directory-spinner"));
    spin->setSpinning(true);
    progressLayout->addWidget(spin, 0, Qt::AlignHCenter);
    m_directoryProgressLabel = new QLabel(m_directoryProgressBody);
    m_directoryProgressLabel->setObjectName(QStringLiteral("storage-directory-progress"));
    m_directoryProgressLabel->setWordWrap(true);
    m_directoryProgressLabel->setAlignment(Qt::AlignCenter);
    progressLayout->addWidget(m_directoryProgressLabel);
    layout->addWidget(m_directoryProgressBody);
    m_directoryProgressBody->hide();
    modal->setContentWidget(body);
    modal->setInitialFocusWidget(m_directoryInput->lineEdit());
    const auto selectDirectory = [this, field = directoryField.field](const QString& directory) {
        if (directory.isEmpty())
            return;
        field->syncValue(QDir::toNativeSeparators(directory));
        field->notifyEdited();
        m_directoryField->resetValidation();
        m_directoryError->hide();
    };
    connect(m_restoreDirectoryButton, &QAbstractButton::clicked, this, [this, selectDirectory] {
        selectDirectory(m_runtimeSession.storageStatus().paths.defaultDirectory);
    });
    connect(m_directoryInput, &DirectoryPathInput::browseRequested, this, [this, selectDirectory] {
        selectDirectory(QFileDialog::getExistingDirectory(
            m_directoryModal->contentWidget()->window(), QStringLiteral("选择存储目录"),
            m_directoryInput->text()));
    });
    connect(modal, &AdModal::closeRequested, this, [this, modal](AdModal::CloseReason reason) {
        if (m_directoryBusy || m_directoryConfirmation)
            return;
        if (reason != AdModal::CloseReason::OkAction) {
            modal->reject();
            return;
        }
        if (!m_directoryField->validate()) {
            m_directoryInput->lineEdit()->setFocus();
            return;
        }
        m_directoryError->setText(QString());
        m_directoryError->hide();
        auto* confirmation = snow_shot::presentation::modal_window::createConfirmation(
            modal->contentWidget(), modal->contentWidget()->window());
        m_directoryConfirmation = confirmation;
        confirmation->setObjectName(QStringLiteral("storage-directory-confirmation"));

        confirmation->setAcceptAccentRole(AdButton::AccentRole::Danger);
        retranslateUi();
        connect(confirmation, &AdModal::accepted, this, [this] {
            const QString directory = m_directoryInput->text();
            const bool migrate = m_migrateSwitch->isChecked();
            setDirectoryBusy(true);
            m_directoryProgress = {};
            updateDirectoryProgress();
            QTimer::singleShot(0, this, [this, directory, migrate] {
                const auto result = m_runtimeSession.changeStorageDirectory(directory, migrate);
                if (!result.success)
                    finishDirectoryChange({false, result.error, {}});
            });
        });
        connect(confirmation, &AdModal::finished, this,
                [this](AdModal::DialogCode) { m_directoryConfirmation = nullptr; });
        confirmation->setOpen(true);
    });
    connect(modal, &AdModal::finished, this, [this, modal](AdModal::DialogCode) {
        if (m_directoryConfirmation)
            m_directoryConfirmation->reject();
        m_directoryModal = nullptr;
        m_directoryForm = nullptr;
        m_directoryField = nullptr;
        m_migrateField = nullptr;
        m_directoryInput = nullptr;
        m_restoreDirectoryButton = nullptr;
        m_migrateSwitch = nullptr;
        m_directoryError = nullptr;
        m_directoryProgressBody = nullptr;
        m_directoryProgressLabel = nullptr;
        m_directoryBusy = false;
        modal->deleteLater();
    });
    retranslateUi();
    syncStatus(m_runtimeSession.storageStatus());
    body->ensurePolished();
    const auto children = body->findChildren<QWidget*>();
    for (auto it = children.crbegin(); it != children.crend(); ++it) {
        (*it)->ensurePolished();
        if ((*it)->layout())
            (*it)->layout()->activate();
    }
    body->layout()->activate();
    modal->setOpen(true);
#endif
}

void StorageStatusSettingsWidget::setDirectoryBusy(bool busy) {
    m_directoryBusy = busy;
    if (!m_directoryModal)
        return;
    m_directoryModal->acceptButton()->setEnabled(!busy);
    m_directoryModal->rejectButton()->setEnabled(!busy);
    m_directoryModal->setCloseButtonVisible(!busy);
    m_directoryModal->setCloseOnEscape(!busy);
    m_directoryModal->setCloseOnMaskClick(false);
    m_directoryForm->setVisible(!busy);
    m_directoryError->setVisible(!busy && !m_directoryError->text().isEmpty());
    m_directoryProgressBody->setVisible(busy);
}

void StorageStatusSettingsWidget::updateDirectoryProgress() {
    if (!m_directoryProgressLabel)
        return;
    using Stage = snow_shot::storage::StorageDirectoryProgress::Stage;
    QString text;
    switch (m_directoryProgress.stage) {
    case Stage::Preparing:
        text = QStringLiteral("正在准备迁移…");
        break;
    case Stage::Switching:
        text = QStringLiteral("正在切换存储目录…");
        break;
    case Stage::Cleaning:
        text = QStringLiteral("正在删除旧文件 — %1/%2")
                   .arg(m_directoryProgress.completed)
                   .arg(m_directoryProgress.total);
        break;
    case Stage::Verifying:
        text = QStringLiteral("正在校验数据 — %1/%2")
                   .arg(m_directoryProgress.completed)
                   .arg(m_directoryProgress.total);
        break;
    case Stage::Copying:
        text = m_directoryProgress.category == u"logs" ? QStringLiteral("正在迁移日志 — %1/%2")
                                                       : QStringLiteral("正在迁移其他数据 — %1/%2");
        text = text.arg(m_directoryProgress.completed).arg(m_directoryProgress.total);
        break;
    }
    m_directoryProgressLabel->setText(text);
}

void StorageStatusSettingsWidget::finishDirectoryChange(
    const snow_shot::storage::StorageDirectoryChangeResult& result) {
    if (!m_directoryModal || !m_directoryBusy)
        return;
    using namespace adqt::widgets;
    AdMessage::Request message;
    if (result.success) {
        message.content =
            result.warning.isEmpty() ? QStringLiteral("存储迁移完成") : result.warning;
        for (auto* field :
             m_directoryForm
                 ->findChildren<snow_shot::presentation::components::form_fields::FormField*>()) {
            field->notifyCommitted();
        }
        m_directoryBusy = false;
        m_directoryModal->accept();
        if (result.warning.isEmpty())
            AdMessageService::success(std::move(message), window());
        else
            AdMessageService::warning(std::move(message), window());
        syncStatus(m_runtimeSession.storageStatus());
    } else {
        setDirectoryBusy(false);
        message.content =
            result.error + (result.warning.isEmpty() ? QString() : u'\n' + result.warning);
        m_directoryError->setText(message.content);
        m_directoryError->show();
        AdMessageService::error(std::move(message), window());
    }
}
