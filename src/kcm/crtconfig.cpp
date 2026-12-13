// SPDX-License-Identifier: GPL-2.0-or-later
#include "crtconfig.h"
#include "../retroarch.h"

#include <KColorButton>
#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
#include <QSpinBox>
#include <QLineEdit>
#include <QVBoxLayout>

#include <cmath>

K_PLUGIN_CLASS(CrtEffectConfig)

namespace
{

QColor tintToColor(const QVector3D &tint)
{
    return QColor::fromRgbF(std::clamp(tint.x(), 0.0f, 1.0f), std::clamp(tint.y(), 0.0f, 1.0f), std::clamp(tint.z(), 0.0f, 1.0f));
}

QVector3D colorToTint(const QColor &color)
{
    return QVector3D(float(color.redF()), float(color.greenF()), float(color.blueF()));
}

int stepsFor(const CrtGlass::ParamInfo &info)
{
    return int(std::lround((info.max - info.min) / info.step));
}

float sliderToValue(const CrtGlass::ParamInfo &info, int position)
{
    const float scale = std::pow(10.0f, float(info.decimals));
    return std::round((info.min + float(position) * info.step) * scale) / scale;
}

int valueToSlider(const CrtGlass::ParamInfo &info, float value)
{
    return std::clamp(int(std::lround((value - info.min) / info.step)), 0, stepsFor(info));
}

void reloadEffect()
{
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                          QStringLiteral("/Effects"),
                                                          QStringLiteral("org.kde.kwin.Effects"),
                                                          QStringLiteral("reconfigureEffect"));
    message << QStringLiteral("crt");
    QDBusConnection::sessionBus().send(message);
}

// Stores a preset relative to its shader folder when possible, so configs survive
// RetroArch moving between /usr/share and ~/.config.
QString storedPresetName(const QString &path)
{
    for (const QString &folder : CrtGlass::shaderFolders()) {
        if (path.startsWith(folder + QLatin1Char('/'))) {
            return path.mid(folder.size() + 1);
        }
    }
    return path;
}

KConfigGroup configGroup()
{
    return KSharedConfig::openConfig(QStringLiteral("kwinrc"))->group(QLatin1String(CrtGlass::kGroup));
}

} // namespace

CrtEffectConfig::CrtEffectConfig(QObject *parent, const KPluginMetaData &data)
    : KCModule(parent, data)
{
    auto *root = new QVBoxLayout(widget());

    // Shader choice: our own CRT Glass shader, or any RetroArch preset via librashader.
    auto *presetBox = new QGroupBox(QStringLiteral("Look"), widget());
    auto *lookLayout = new QFormLayout(presetBox);
    m_mode = new QComboBox(presetBox);
    m_mode->addItem(QStringLiteral("CRT Glass (built-in, light)"), QStringLiteral("builtin"));
    m_mode->addItem(QStringLiteral("RetroArch shader (same shaders as ShaderGlass)"), QStringLiteral("retroarch"));
    lookLayout->addRow(QStringLiteral("Shader:"), m_mode);
    connect(m_mode, &QComboBox::currentIndexChanged, this, [this]() {
        updateModeWidgets();
        updateState();
    });

    m_builtinRow = new QWidget(presetBox);
    auto *presetLayout = new QHBoxLayout(m_builtinRow);
    presetLayout->setContentsMargins(0, 0, 0, 0);
    lookLayout->addRow(QStringLiteral("Preset:"), m_builtinRow);
    m_preset = new QComboBox(presetBox);
    for (const CrtGlass::Preset &preset : CrtGlass::presets()) {
        m_preset->addItem(QString::fromLatin1(preset.label), QString::fromLatin1(preset.name));
    }
    presetLayout->addWidget(m_preset, 1);
    m_modified = new QLabel(QStringLiteral("<i>(adjusted)</i>"), presetBox);
    presetLayout->addWidget(m_modified);
    auto *resetButton = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-undo")), QStringLiteral("Back to preset"), presetBox);
    resetButton->setToolTip(QStringLiteral("Drop your slider changes and use the preset as designed"));
    presetLayout->addWidget(resetButton);

    m_retroArchRows = new QWidget(presetBox);
    auto *retroForm = new QFormLayout(m_retroArchRows);
    retroForm->setContentsMargins(0, 0, 0, 0);
    auto *shaderRow = new QWidget(m_retroArchRows);
    auto *shaderLayout = new QHBoxLayout(shaderRow);
    shaderLayout->setContentsMargins(0, 0, 0, 0);
    m_shaderPreset = new QComboBox(shaderRow);
    for (const CrtGlass::KnownShader &known : CrtGlass::knownShaders()) {
        if (!CrtGlass::resolveShaderPreset(QString::fromLatin1(known.preset)).isEmpty()) {
            m_shaderPreset->addItem(QString::fromLatin1(known.label), QString::fromLatin1(known.preset));
        }
    }
    shaderLayout->addWidget(m_shaderPreset, 1);
    auto *browse = new QPushButton(QIcon::fromTheme(QStringLiteral("document-open")), QStringLiteral("Other…"), shaderRow);
    browse->setToolTip(QStringLiteral("Pick any RetroArch .slangp preset"));
    shaderLayout->addWidget(browse);
    retroForm->addRow(QStringLiteral("RetroArch preset:"), shaderRow);
    m_pixelSize = new QSpinBox(m_retroArchRows);
    m_pixelSize->setRange(1, CrtGlass::kMaxPixelSize);
    m_pixelSize->setSuffix(QStringLiteral("×"));
    m_pixelSize->setToolTip(QStringLiteral("Shrinks the desktop before the shader, so each desktop pixel becomes a bigger CRT pixel. "
                                           "2× suits 1440p and 4K screens; 1× keeps text sharpest."));
    retroForm->addRow(QStringLiteral("Pixel size:"), m_pixelSize);
    m_shaderStatus = new QLabel(m_retroArchRows);
    m_shaderStatus->setWordWrap(true);
    m_shaderStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    retroForm->addRow(m_shaderStatus);
    lookLayout->addRow(m_retroArchRows);
    root->addWidget(presetBox);

    connect(m_shaderPreset, &QComboBox::currentIndexChanged, this, [this]() {
        updateModeWidgets();
        updateState();
    });
    connect(browse, &QPushButton::clicked, this, &CrtEffectConfig::browseShaderPreset);
    connect(m_pixelSize, &QSpinBox::valueChanged, this, &CrtEffectConfig::updateState);

    connect(m_preset, &QComboBox::currentIndexChanged, this, &CrtEffectConfig::presetChosen);
    connect(resetButton, &QPushButton::clicked, this, &CrtEffectConfig::presetChosen);

    // Sliders, grouped like the shader stages. Indices refer to CrtGlass::paramTable().
    struct Section
    {
        const char *title;
        int first;
        int last;
        int column;
        bool withTint;
        bool withWarning;
    };
    static constexpr Section sections[] = {
        {"Tube", 0, 3, 0, false, false},
        {"Scanlines and phosphor mask", 4, 7, 0, false, false},
        {"Glow and glass", 8, 11, 1, false, false},
        {"Colour", 12, 14, 1, true, false},
        {"Animation", 15, 16, 0, false, true},
    };
    static_assert(CrtGlass::kParamCount == 17, "update the sections above");

    auto *grid = new QGridLayout;
    root->addLayout(grid);
    int nextRow[2] = {0, 0};
    const auto &table = CrtGlass::paramTable();

    for (const Section &section : sections) {
        auto *box = new QGroupBox(QString::fromLatin1(section.title), widget());
        auto *form = new QFormLayout(box);
        for (int i = section.first; i <= section.last; ++i) {
            const CrtGlass::ParamInfo &info = table[i];
            auto *rowWidget = new QWidget(box);
            auto *rowLayout = new QHBoxLayout(rowWidget);
            rowLayout->setContentsMargins(0, 0, 0, 0);
            auto *slider = new QSlider(Qt::Horizontal, rowWidget);
            slider->setRange(0, stepsFor(info));
            slider->setMinimumWidth(160);
            auto *value = new QLabel(rowWidget);
            value->setMinimumWidth(value->fontMetrics().horizontalAdvance(QStringLiteral("000.000")));
            value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            rowLayout->addWidget(slider, 1);
            rowLayout->addWidget(value);
            form->addRow(QString::fromLatin1(info.label) + QLatin1Char(':'), rowWidget);

            m_rows.push_back({&info, slider, value});
            const Row row = m_rows.back();
            connect(slider, &QSlider::valueChanged, this, [this, row]() {
                showValue(row);
                updateState();
            });
        }
        if (section.withTint) {
            m_tint = new KColorButton(box);
            m_tint->setToolTip(QStringLiteral("Phosphor colour used when Monochrome is above 0"));
            form->addRow(QStringLiteral("Tint:"), m_tint);
            connect(m_tint, &KColorButton::changed, this, &CrtEffectConfig::updateState);
        }
        if (section.withWarning) {
            auto *warning = new QLabel(QStringLiteral("Grain and flicker redraw the screen every frame. "
                                                      "Keep flicker low if you are sensitive to flashing."),
                                       box);
            warning->setWordWrap(true);
            form->addRow(warning);
        }
        grid->addWidget(box, nextRow[section.column]++, section.column);
        m_builtinBoxes.push_back(box);
    }

    // Behaviour.
    auto *behaviourBox = new QGroupBox(QStringLiteral("Behaviour"), widget());
    auto *behaviourLayout = new QVBoxLayout(behaviourBox);
    auto *fullscreenForm = new QFormLayout;
    behaviourLayout->addLayout(fullscreenForm);
    m_fullscreen = new QComboBox(behaviourBox);
    m_fullscreen->addItem(QStringLiteral("Keep the CRT look"), int(CrtGlass::FullscreenMode::Keep));
    m_fullscreen->addItem(QStringLiteral("Turn off for games only"), int(CrtGlass::FullscreenMode::Games));
    m_fullscreen->addItem(QStringLiteral("Turn off for every fullscreen window"), int(CrtGlass::FullscreenMode::All));
    m_fullscreen->setToolTip(QStringLiteral("When the effect is off, the screen shows the window untouched, so games keep "
                                            "their full frame rate and lowest latency. Videos and browsers keep the CRT look "
                                            "with \"games only\"."));
    fullscreenForm->addRow(QStringLiteral("Fullscreen windows:"), m_fullscreen);
    m_gameApps = new QLineEdit(behaviourBox);
    m_gameApps->setPlaceholderText(QStringLiteral("e.g. minecraft, supertuxkart"));
    m_gameApps->setToolTip(QStringLiteral("Steam games (Proton too), Wine programs and gamescope are recognised by themselves. "
                                          "List other games here by window class, comma-separated; a part of the name is enough. "
                                          "`crt-glass status` shows the class of a fullscreen window."));
    m_gameApps->setClearButtonEnabled(true);
    fullscreenForm->addRow(QStringLiteral("Also count as games:"), m_gameApps);
    connect(m_fullscreen, &QComboBox::currentIndexChanged, this, [this]() {
        m_gameApps->setEnabled(m_fullscreen->currentData().toInt() == int(CrtGlass::FullscreenMode::Games));
        updateState();
    });
    connect(m_gameApps, &QLineEdit::textChanged, this, &CrtEffectConfig::updateState);

    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.size() > 1) {
        behaviourLayout->addWidget(new QLabel(QStringLiteral("Show on:"), behaviourBox));
        for (QScreen *screen : screens) {
            QString label = screen->name();
            const QString model = QString(screen->manufacturer() + QLatin1Char(' ') + screen->model()).trimmed();
            if (!model.isEmpty()) {
                label += QStringLiteral(" (%1)").arg(model);
            }
            auto *box = new QCheckBox(label, behaviourBox);
            behaviourLayout->addWidget(box);
            m_screens.emplace_back(screen->name(), box);
            connect(box, &QCheckBox::toggled, this, &CrtEffectConfig::updateState);
        }
    }
    auto *shortcuts = new QLabel(QStringLiteral("Meta+Ctrl+C toggles the effect, Meta+Ctrl+X cycles presets. "
                                                "Change them in System Settings > Keyboard > Shortcuts > KWin."),
                                 behaviourBox);
    shortcuts->setWordWrap(true);
    behaviourLayout->addWidget(shortcuts);
    grid->addWidget(behaviourBox, nextRow[1]++, 1);

    root->addStretch(1);
}

void CrtEffectConfig::load()
{
    // System Settings keeps kwinrc cached for its whole life; crt-glass and the
    // Meta+Ctrl+X shortcut change it behind its back. Read the file again so the
    // page shows, and later saves on top of, what is really there.
    KSharedConfig::openConfig(QStringLiteral("kwinrc"))->reparseConfiguration();
    const KConfigGroup group = configGroup();
    m_savedParams = CrtGlass::readParams(group, &m_savedPreset);
    m_savedFullscreen = CrtGlass::readFullscreenMode(group);
    m_savedGameApps = CrtGlass::readGameApps(group).join(QStringLiteral(", "));
    m_savedDisabledScreens = group.readEntry(CrtGlass::kDisabledScreensKey, QStringList());
    m_savedRetroArch = group.readEntry(CrtGlass::kModeKey, QStringLiteral("builtin")) == QLatin1String("retroarch");
    m_savedShaderPreset = group.readEntry(CrtGlass::kShaderPresetKey, QString::fromLatin1(CrtGlass::kDefaultShaderPreset));
    m_savedPixelSize = std::clamp(group.readEntry(CrtGlass::kPixelSizeKey, 1), 1, CrtGlass::kMaxPixelSize);

    m_updating = true;
    m_mode->setCurrentIndex(m_savedRetroArch ? 1 : 0);
    selectShaderPreset(m_savedShaderPreset);
    m_pixelSize->setValue(m_savedPixelSize);
    m_preset->setCurrentIndex(std::max(0, m_preset->findData(m_savedPreset)));
    showParams(m_savedParams);
    m_fullscreen->setCurrentIndex(m_fullscreen->findData(int(m_savedFullscreen)));
    m_gameApps->setText(m_savedGameApps);
    m_gameApps->setEnabled(m_savedFullscreen == CrtGlass::FullscreenMode::Games);
    for (const auto &[name, box] : m_screens) {
        box->setChecked(!m_savedDisabledScreens.contains(name));
    }
    m_updating = false;

    KCModule::load();
    updateModeWidgets();
    updateState();
}

void CrtEffectConfig::save()
{
    const QString presetName = currentPreset();
    const CrtGlass::Params &base = CrtGlass::findPreset(presetName).params;
    const CrtGlass::Params params = currentParams();

    KConfigGroup group = configGroup();
    group.writeEntry(CrtGlass::kPresetKey, presetName);
    // Only values that differ from the preset are stored, so the file stays readable
    // and `crt-glass reset` keeps working.
    for (const CrtGlass::ParamInfo &info : CrtGlass::paramTable()) {
        const float value = params.*info.field;
        if (CrtGlass::sameValue(info, value, base.*info.field)) {
            group.deleteEntry(info.key);
        } else {
            group.writeEntry(info.key, QString::number(value, 'f', info.decimals));
        }
    }
    if (CrtGlass::sameTint(params.tint, base.tint)) {
        group.deleteEntry(CrtGlass::kTintKey);
    } else {
        group.writeEntry(CrtGlass::kTintKey, CrtGlass::tintToString(params.tint));
    }
    const auto fullscreen = CrtGlass::FullscreenMode(m_fullscreen->currentData().toInt());
    group.writeEntry(CrtGlass::kFullscreenModeKey, CrtGlass::fullscreenModeName(fullscreen));
    group.deleteEntry(CrtGlass::kFullscreenKey);
    const QString gameApps = normalizedGameApps();
    if (gameApps.isEmpty()) {
        group.deleteEntry(CrtGlass::kGameAppsKey);
    } else {
        group.writeEntry(CrtGlass::kGameAppsKey, gameApps.split(QStringLiteral(", ")));
    }
    const QStringList disabled = disabledScreens();
    if (disabled.isEmpty()) {
        group.deleteEntry(CrtGlass::kDisabledScreensKey);
    } else {
        group.writeEntry(CrtGlass::kDisabledScreensKey, disabled);
    }
    const bool retroArch = retroArchMode();
    const QString shaderPreset = currentShaderPreset();
    group.writeEntry(CrtGlass::kModeKey, retroArch ? QStringLiteral("retroarch") : QStringLiteral("builtin"));
    if (shaderPreset == QLatin1String(CrtGlass::kDefaultShaderPreset)) {
        group.deleteEntry(CrtGlass::kShaderPresetKey);
    } else {
        group.writeEntry(CrtGlass::kShaderPresetKey, shaderPreset);
    }
    group.writeEntry(CrtGlass::kPixelSizeKey, m_pixelSize->value());
    group.sync();

    m_savedPreset = presetName;
    m_savedParams = params;
    m_savedFullscreen = fullscreen;
    m_savedGameApps = gameApps;
    m_savedDisabledScreens = disabled;
    m_savedRetroArch = retroArch;
    m_savedShaderPreset = shaderPreset;
    m_savedPixelSize = m_pixelSize->value();

    KCModule::save();
    reloadEffect();
    updateState();
}

void CrtEffectConfig::defaults()
{
    m_updating = true;
    m_preset->setCurrentIndex(0);
    showParams(CrtGlass::presets().front().params);
    m_fullscreen->setCurrentIndex(m_fullscreen->findData(int(CrtGlass::kFullscreenDefault)));
    m_gameApps->clear();
    for (const auto &[name, box] : m_screens) {
        box->setChecked(true);
    }
    m_mode->setCurrentIndex(0);
    selectShaderPreset(QString::fromLatin1(CrtGlass::kDefaultShaderPreset));
    m_pixelSize->setValue(1);
    m_updating = false;

    KCModule::defaults();
    updateModeWidgets();
    updateState();
}

void CrtEffectConfig::presetChosen()
{
    if (m_updating) {
        return;
    }
    m_updating = true;
    showParams(CrtGlass::findPreset(currentPreset()).params);
    m_updating = false;
    updateState();
}

void CrtEffectConfig::showParams(const CrtGlass::Params &params)
{
    const bool wasUpdating = m_updating;
    m_updating = true;
    for (const Row &row : m_rows) {
        row.slider->setValue(valueToSlider(*row.info, params.*row.info->field));
        showValue(row);
    }
    m_tint->setColor(tintToColor(params.tint));
    m_updating = wasUpdating;
}

void CrtEffectConfig::showValue(const Row &row)
{
    row.value->setText(QString::number(sliderToValue(*row.info, row.slider->value()), 'f', row.info->decimals));
}

CrtGlass::Params CrtEffectConfig::currentParams() const
{
    CrtGlass::Params params;
    for (const Row &row : m_rows) {
        params.*row.info->field = sliderToValue(*row.info, row.slider->value());
    }
    params.tint = colorToTint(m_tint->color());
    return params;
}

QString CrtEffectConfig::currentPreset() const
{
    return m_preset->currentData().toString();
}

QString CrtEffectConfig::normalizedGameApps() const
{
    QStringList apps;
    const QStringList entries = m_gameApps->text().split(QLatin1Char(','));
    for (const QString &entry : entries) {
        const QString app = entry.trimmed().toLower();
        if (!app.isEmpty() && !apps.contains(app)) {
            apps << app;
        }
    }
    return apps.join(QStringLiteral(", "));
}

bool CrtEffectConfig::retroArchMode() const
{
    return m_mode->currentData().toString() == QLatin1String("retroarch");
}

QString CrtEffectConfig::currentShaderPreset() const
{
    const QString preset = m_shaderPreset->currentData().toString();
    return preset.isEmpty() ? QString::fromLatin1(CrtGlass::kDefaultShaderPreset) : preset;
}

void CrtEffectConfig::selectShaderPreset(const QString &preset)
{
    int index = m_shaderPreset->findData(preset);
    if (index < 0) {
        m_shaderPreset->addItem(QFileInfo(preset).completeBaseName(), preset);
        index = m_shaderPreset->count() - 1;
    }
    m_shaderPreset->setCurrentIndex(index);
}

void CrtEffectConfig::browseShaderPreset()
{
    QString start = QDir::homePath();
    for (const QString &folder : CrtGlass::shaderFolders()) {
        if (QFileInfo::exists(folder + QStringLiteral("/crt"))) {
            start = folder + QStringLiteral("/crt");
            break;
        }
    }
    const QString file = QFileDialog::getOpenFileName(widget(), QStringLiteral("Choose a RetroArch shader preset"), start,
                                                      QStringLiteral("RetroArch shader presets (*.slangp)"));
    if (!file.isEmpty()) {
        selectShaderPreset(storedPresetName(file));
    }
}

void CrtEffectConfig::updateModeWidgets()
{
    const bool retroArch = retroArchMode();
    static_cast<QFormLayout *>(m_builtinRow->parentWidget()->layout())->setRowVisible(m_builtinRow, !retroArch);
    m_retroArchRows->setVisible(retroArch);
    for (QWidget *box : m_builtinBoxes) {
        box->setVisible(!retroArch);
    }
    if (!retroArch) {
        return;
    }

    // Tell people what is missing rather than failing silently in KWin.
    QString error;
    QString status;
    if (!CrtGlass::SlangChain::runtimeAvailable(&error)) {
        status = QStringLiteral("⚠ %1. Install librashader (Arch: <tt>pacman -S librashader</tt>) to use RetroArch shaders; "
                                "until then the built-in shader is used.")
                     .arg(error.toHtmlEscaped());
    } else if (m_shaderPreset->count() == 0 || CrtGlass::resolveShaderPreset(currentShaderPreset()).isEmpty()) {
        status = QStringLiteral("⚠ No RetroArch shaders found. Install them (Arch: <tt>pacman -S libretro-shaders-slang</tt>) "
                                "or pick a .slangp file with \"Other…\".");
    } else if (!CrtGlass::SlangChain::validatePreset(CrtGlass::resolveShaderPreset(currentShaderPreset()), &error)) {
        status = QStringLiteral("⚠ This preset can't be loaded: %1").arg(error.toHtmlEscaped());
    } else {
        status = QStringLiteral("Heavier presets cost more GPU time, especially at 4K. The first load of a preset takes a moment "
                                "while it compiles.");
    }

    // What KWin itself last reported, for the saved settings.
    QFile report(CrtGlass::statusFile());
    if (m_savedRetroArch && report.open(QIODevice::ReadOnly)) {
        const QStringList lines = QString::fromUtf8(report.readAll()).split(QLatin1Char('\n'));
        if (lines.size() >= 2 && lines.at(0) == QLatin1String("ok")) {
            status += QStringLiteral("<br>✔ KWin: %1").arg(lines.at(1).toHtmlEscaped());
        } else if (lines.size() >= 2 && lines.at(0) == QLatin1String("error")) {
            status += QStringLiteral("<br><b>⚠ KWin: %1</b>").arg(lines.at(1).toHtmlEscaped());
        }
    }
    m_shaderStatus->setText(status);
}

QStringList CrtEffectConfig::disabledScreens() const
{
    // Keep screens that are switched off but not connected right now.
    QStringList disabled;
    for (const QString &name : m_savedDisabledScreens) {
        const bool connected = std::any_of(m_screens.begin(), m_screens.end(), [&name](const auto &entry) {
            return entry.first == name;
        });
        if (!connected) {
            disabled.append(name);
        }
    }
    for (const auto &[name, box] : m_screens) {
        if (!box->isChecked()) {
            disabled.append(name);
        }
    }
    return disabled;
}

void CrtEffectConfig::updateState()
{
    if (m_updating) {
        return;
    }
    const auto sameParams = [](const CrtGlass::Params &a, const CrtGlass::Params &b) {
        for (const CrtGlass::ParamInfo &info : CrtGlass::paramTable()) {
            if (!CrtGlass::sameValue(info, a.*info.field, b.*info.field)) {
                return false;
            }
        }
        return CrtGlass::sameTint(a.tint, b.tint);
    };

    const QString preset = currentPreset();
    const CrtGlass::Params params = currentParams();
    const auto fullscreen = CrtGlass::FullscreenMode(m_fullscreen->currentData().toInt());
    const QString gameApps = normalizedGameApps();
    const CrtGlass::Preset &defaultPreset = CrtGlass::presets().front();

    m_modified->setVisible(!sameParams(params, CrtGlass::findPreset(preset).params));
    QStringList disabled = disabledScreens();
    QStringList savedDisabled = m_savedDisabledScreens;
    disabled.sort();
    savedDisabled.sort();

    const bool retroArch = retroArchMode();
    const QString shaderPreset = currentShaderPreset();
    const int pixelSize = m_pixelSize->value();

    setNeedsSave(preset != m_savedPreset || !sameParams(params, m_savedParams) || fullscreen != m_savedFullscreen || gameApps != m_savedGameApps
                 || disabled != savedDisabled || retroArch != m_savedRetroArch || shaderPreset != m_savedShaderPreset
                 || pixelSize != m_savedPixelSize);
    setRepresentsDefaults(preset == QLatin1String(defaultPreset.name) && sameParams(params, defaultPreset.params)
                          && fullscreen == CrtGlass::kFullscreenDefault && gameApps.isEmpty() && disabled.isEmpty() && !retroArch
                          && shaderPreset == QLatin1String(CrtGlass::kDefaultShaderPreset) && pixelSize == 1);
}

#include "crtconfig.moc"
