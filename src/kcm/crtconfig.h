// SPDX-License-Identifier: GPL-2.0-or-later
// Settings page shown in System Settings > Desktop Effects > CRT Glass.
#pragma once

#include "../crtpresets.h"

#include <KCModule>

#include <QStringList>

#include <utility>
#include <vector>

class KColorButton;
class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;
class QSpinBox;
class QLineEdit;
class QWidget;

class CrtEffectConfig : public KCModule
{
    Q_OBJECT

public:
    CrtEffectConfig(QObject *parent, const KPluginMetaData &data);

    void load() override;
    void save() override;
    void defaults() override;

private:
    struct Row
    {
        const CrtGlass::ParamInfo *info;
        QSlider *slider;
        QLabel *value;
    };

    void presetChosen();
    void showParams(const CrtGlass::Params &params);
    void showValue(const Row &row);
    CrtGlass::Params currentParams() const;
    QString currentPreset() const;
    QStringList disabledScreens() const;
    bool retroArchMode() const;
    QString normalizedGameApps() const;
    QString currentShaderPreset() const;
    void selectShaderPreset(const QString &preset);
    void browseShaderPreset();
    void updateModeWidgets();
    void updateState();

    QComboBox *m_mode = nullptr;
    QWidget *m_builtinRow = nullptr;
    QWidget *m_retroArchRows = nullptr;
    QComboBox *m_shaderPreset = nullptr; // data: preset as stored in kwinrc
    QSpinBox *m_pixelSize = nullptr;
    QLabel *m_shaderStatus = nullptr;
    std::vector<QWidget *> m_builtinBoxes;
    QComboBox *m_preset = nullptr;
    QLabel *m_modified = nullptr;
    KColorButton *m_tint = nullptr;
    QComboBox *m_fullscreen = nullptr; // data: CrtGlass::FullscreenMode as int
    QLineEdit *m_gameApps = nullptr;
    std::vector<Row> m_rows;
    std::vector<std::pair<QString, QCheckBox *>> m_screens; // output name, "show on" box

    QString m_savedPreset;
    CrtGlass::Params m_savedParams;
    CrtGlass::FullscreenMode m_savedFullscreen = CrtGlass::kFullscreenDefault;
    QString m_savedGameApps;
    QStringList m_savedDisabledScreens;
    bool m_savedRetroArch = false;
    QString m_savedShaderPreset;
    int m_savedPixelSize = 1;
    bool m_updating = false;
};
