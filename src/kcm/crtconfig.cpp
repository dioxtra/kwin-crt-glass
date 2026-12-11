// SPDX-License-Identifier: GPL-2.0-or-later
#include "crtconfig.h"

#include <KColorButton>
#include <KConfigGroup>
#include <KPluginFactory>
#include <KSharedConfig>

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QSlider>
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

KConfigGroup configGroup()
{
    return KSharedConfig::openConfig(QStringLiteral("kwinrc"))->group(QLatin1String(CrtGlass::kGroup));
}

} // namespace

CrtEffectConfig::CrtEffectConfig(QObject *parent, const KPluginMetaData &data)
    : KCModule(parent, data)
{
    auto *root = new QVBoxLayout(widget());

    // Preset picker.
    auto *presetBox = new QGroupBox(QStringLiteral("Look"), widget());
    auto *presetLayout = new QHBoxLayout(presetBox);
    presetLayout->addWidget(new QLabel(QStringLiteral("Preset:"), presetBox));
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
    root->addWidget(presetBox);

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
    }

    // Behaviour.
    auto *behaviourBox = new QGroupBox(QStringLiteral("Behaviour"), widget());
    auto *behaviourLayout = new QVBoxLayout(behaviourBox);
    m_fullscreen = new QCheckBox(QStringLiteral("Turn off over fullscreen windows (games, video)"), behaviourBox);
    m_fullscreen->setToolTip(QStringLiteral("The screen shows a fullscreen window untouched, so games keep "
                                            "their full frame rate and lowest latency"));
    behaviourLayout->addWidget(m_fullscreen);
    connect(m_fullscreen, &QCheckBox::toggled, this, &CrtEffectConfig::updateState);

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
    const KConfigGroup group = configGroup();
    m_savedParams = CrtGlass::readParams(group, &m_savedPreset);
    m_savedFullscreen = group.readEntry(CrtGlass::kFullscreenKey, CrtGlass::kFullscreenDefault);
    m_savedDisabledScreens = group.readEntry(CrtGlass::kDisabledScreensKey, QStringList());

    m_updating = true;
    m_preset->setCurrentIndex(std::max(0, m_preset->findData(m_savedPreset)));
    showParams(m_savedParams);
    m_fullscreen->setChecked(m_savedFullscreen);
    for (const auto &[name, box] : m_screens) {
        box->setChecked(!m_savedDisabledScreens.contains(name));
    }
    m_updating = false;

    KCModule::load();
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
    group.writeEntry(CrtGlass::kFullscreenKey, m_fullscreen->isChecked());
    const QStringList disabled = disabledScreens();
    if (disabled.isEmpty()) {
        group.deleteEntry(CrtGlass::kDisabledScreensKey);
    } else {
        group.writeEntry(CrtGlass::kDisabledScreensKey, disabled);
    }
    group.sync();

    m_savedPreset = presetName;
    m_savedParams = params;
    m_savedFullscreen = m_fullscreen->isChecked();
    m_savedDisabledScreens = disabled;

    KCModule::save();
    reloadEffect();
    updateState();
}

void CrtEffectConfig::defaults()
{
    m_updating = true;
    m_preset->setCurrentIndex(0);
    showParams(CrtGlass::presets().front().params);
    m_fullscreen->setChecked(CrtGlass::kFullscreenDefault);
    for (const auto &[name, box] : m_screens) {
        box->setChecked(true);
    }
    m_updating = false;

    KCModule::defaults();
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
    const bool fullscreen = m_fullscreen->isChecked();
    const CrtGlass::Preset &defaultPreset = CrtGlass::presets().front();

    m_modified->setVisible(!sameParams(params, CrtGlass::findPreset(preset).params));
    QStringList disabled = disabledScreens();
    QStringList savedDisabled = m_savedDisabledScreens;
    disabled.sort();
    savedDisabled.sort();

    setNeedsSave(preset != m_savedPreset || !sameParams(params, m_savedParams) || fullscreen != m_savedFullscreen
                 || disabled != savedDisabled);
    setRepresentsDefaults(preset == QLatin1String(defaultPreset.name) && sameParams(params, defaultPreset.params)
                          && fullscreen == CrtGlass::kFullscreenDefault && disabled.isEmpty());
}

#include "crtconfig.moc"
