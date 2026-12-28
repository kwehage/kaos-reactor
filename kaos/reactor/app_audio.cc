// Audio bands: the band settings of the project, and the audio inputs (source, signal,
// amount) of every effect.
#include "kaos/reactor/app.h"

#include "kaos/reactor/audio_analyzer.h"
#include "kaos/reactor/audio_bands.h"
#include "kaos/reactor/audio_file.h"
#include "kaos/reactor/preview_widget.h"
#include "kaos/reactor/waveform_widget.h"

#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QMediaPlayer>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace kaos::reactor {

static const char* const kPickSliderStyle =
    "QSlider::groove:horizontal {"
    "  background: #2a2a2a; height: 3px; border-radius: 1px; }"
    "QSlider::sub-page:horizontal {"
    "  background: #777; height: 3px; border-radius: 1px; }"
    "QSlider::handle:horizontal {"
    "  background: #999; width: 10px; height: 10px;"
    "  margin: -4px 0; border-radius: 5px; }"
    "QSlider::handle:horizontal:hover { background: #bbb; }";
static const char* const kPickComboStyle =
    "QComboBox { background: #252525; color: #bbb; border: 1px solid #333; font-size: 10px;"
    " padding: 1px 4px; }";

// Combo indices: the sources, then Off for triggers; signals Level, Hit, Accent, or for
// triggers Hit, Accent.
static int SourceIndex(float source) {
    const int s = int(source);
    return s >= 0 && s < kAudioSourceCount ? s : kAudioSourceCount;
}
static int SignalIndex(float signal, bool trigger) {
    const int s = std::clamp(int(signal), 0, kAudioSignalCount - 1);
    return trigger ? std::max(0, s - 1) : s;
}

void App::add_audio_inputs(QVBoxLayout* rows, int row, std::function<AudioPick*(int slot)> pick,
                           std::function<void()> changed, std::vector<int> only_slots) {
    const bool registered = !pick;
    if (!pick) pick = [this, row](int slot) { return &effect_params_.audio_picks[row][slot]; };
    if (!changed)
        changed = [this]() { update_time_label(static_cast<int>(media_player_->position())); };
    bool header = !only_slots.empty();
    std::vector<const AudioRoleSpec*> roles;
    if (only_slots.empty()) {
        for (int i = 0; i < kAudioRoleCount; ++i)
            if (kAudioRoles[i].row == row) roles.push_back(&kAudioRoles[i]);
    } else {
        for (int slot : only_slots)
            if (const AudioRoleSpec* r = FindAudioRole(row, slot)) roles.push_back(r);
    }
    for (const AudioRoleSpec* rp : roles) {
        const AudioRoleSpec& r = *rp;
        if (!header) {
            auto* lbl = new QLabel("Audio");
            lbl->setStyleSheet("color: #666; font-size: 10px; font-weight: bold; padding: 4px 0 0 0;");
            lbl->setToolTip("What each input reacts to: a frequency band (or the whole spectrum, its "
                            "brightness or how fast it changes), and its level, its hits or its "
                            "accents (hits far above the hits around them).");
            rows->addWidget(lbl);
            header = true;
        }
        const bool trigger = r.kind == kRoleTrigger;
        auto* line = new QHBoxLayout();
        line->setSpacing(3);
        auto* label = new QLabel(r.label);
        label->setFixedWidth(72);
        FitRowLabel(label);
        label->setToolTip(r.tip);
        auto* source = new QComboBox();
        for (int s = 0; s < kAudioSourceCount; ++s) source->addItem(AudioSourceName(s));
        if (trigger) source->addItem("Off");
        source->setStyleSheet(kPickComboStyle);
        source->setToolTip(r.tip);
        // Narrow panels squeeze the combos (their text elides) rather than overflow.
        source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        source->setMinimumContentsLength(4);
        source->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        source->setMinimumWidth(44);
        auto* signal = new QComboBox();
        for (int s = trigger ? kSignalHit : kSignalLevel; s < kAudioSignalCount; ++s)
            signal->addItem(AudioSignalName(s));
        signal->setStyleSheet(kPickComboStyle);
        signal->setToolTip(r.tip);
        signal->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        signal->setMinimumContentsLength(3);
        signal->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        signal->setMinimumWidth(36);
        QSlider* amount = nullptr;
        line->addWidget(label);
        line->addWidget(source, 3);
        line->addWidget(signal, 2);
        rows->addLayout(line);
        if (!trigger) {
            // The amount on a second line, under the combos, so they keep room for their text.
            amount = new QSlider(Qt::Horizontal);
            amount->setRange(0, 200);
            amount->setStyleSheet(kPickSliderStyle);
            amount->setToolTip(QString("%1 Amount: 0 to 200%").arg(r.label));
            auto* line2 = new QHBoxLayout();
            line2->setSpacing(3);
            auto* amount_label = new QLabel("amount");
            amount_label->setFixedWidth(72);
            amount_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            amount_label->setStyleSheet("color: #666; font-size: 10px; padding-right: 4px;");
            line2->addWidget(amount_label);
            line2->addWidget(amount, 1);
            rows->addLayout(line2);
        }

        const AudioPick& p = *pick(r.slot);
        source->setCurrentIndex(SourceIndex(p.source));
        signal->setCurrentIndex(SignalIndex(p.signal, trigger));
        if (amount) amount->setValue(int(std::lround(p.amount * 100.f)));
        const int slot = r.slot;
        connect(source, &QComboBox::currentIndexChanged, this, [pick, slot, changed](int i) {
            pick(slot)->source = float(i < kAudioSourceCount ? i : kSourceOff);
            changed();
        });
        connect(signal, &QComboBox::currentIndexChanged, this, [pick, slot, changed, trigger](int i) {
            pick(slot)->signal = float(trigger ? i + 1 : i);
            changed();
        });
        if (amount)
            connect(amount, &QSlider::valueChanged, this, [pick, slot, changed](int v) {
                pick(slot)->amount = float(v) / 100.f;
                changed();
            });
        if (registered) audio_input_uis_.push_back({row, slot, source, signal, amount});
    }
}

void App::sync_audio_inputs() {
    for (const AudioInputUi& ui : audio_input_uis_) {
        const AudioPick& p = effect_params_.audio_picks[ui.row][ui.slot];
        const bool trigger = ui.amount == nullptr;
        const QSignalBlocker b0(ui.source), b1(ui.signal);
        ui.source->setCurrentIndex(SourceIndex(p.source));
        ui.signal->setCurrentIndex(SignalIndex(p.signal, trigger));
        if (ui.amount) {
            const QSignalBlocker b2(ui.amount);
            ui.amount->setValue(int(std::lround(p.amount * 100.f)));
        }
    }
}

QJsonObject App::PickToJson(const AudioPick& p) {
    return QJsonObject{{"source", AudioSourceKey(int(p.source))},
                       {"signal", AudioSignalKey(int(p.signal))},
                       {"amount", double(p.amount)}};
}

AudioPick App::PickFromJson(const QJsonValue& v, const AudioPick& fallback) {
    if (!v.isObject()) return fallback;
    const QJsonObject o = v.toObject();
    AudioPick p = fallback;
    if (o.contains("source")) p.source = float(AudioSourceFromKey(o["source"].toString().toUtf8().constData()));
    if (o.contains("signal")) p.signal = float(AudioSignalFromKey(o["signal"].toString().toUtf8().constData()));
    p.amount = float(o["amount"].toDouble(double(fallback.amount)));
    return p;
}

QJsonObject App::audio_to_json() const {
    QJsonObject bands;
    QJsonArray  edges;
    for (float e : band_settings_.edges) edges.append(double(e));
    bands["edges"] = edges;
    QJsonObject gaps, sens;
    for (int s = 0; s < kAudioSourceCount; ++s) {
        gaps[AudioSourceKey(s)] = double(band_settings_.hit_gap[s]);
        sens[AudioSourceKey(s)] = double(band_settings_.hit_sensitivity[s]);
    }
    bands["hit_gap"]         = gaps;
    bands["hit_sensitivity"] = sens;
    QJsonObject picks;
    for (int i = 0; i < kAudioRoleCount; ++i) {
        const AudioRoleSpec& r = kAudioRoles[i];
        if (r.row == kAudioParticles) continue;   // saved with each particle system
        picks[QString("%1.%2").arg(r.group, r.key)] = PickToJson(effect_params_.audio_picks[r.row][r.slot]);
    }
    return QJsonObject{{"bands", bands}, {"picks", picks}};
}

void App::audio_from_json(const QJsonObject& o) {
    band_settings_ = AudioBandSettings{};
    const QJsonObject bands = o["bands"].toObject();
    const QJsonArray  edges = bands["edges"].toArray();
    if (edges.size() == kSpectrumBands + 1)
        for (int i = 0; i <= kSpectrumBands; ++i) band_settings_.edges[i] = float(edges[i].toDouble());
    const QJsonObject gaps = bands["hit_gap"].toObject(), sens = bands["hit_sensitivity"].toObject();
    for (int s = 0; s < kAudioSourceCount; ++s) {
        band_settings_.hit_gap[s] = float(gaps[AudioSourceKey(s)].toDouble(band_settings_.hit_gap[s]));
        band_settings_.hit_sensitivity[s] =
            float(sens[AudioSourceKey(s)].toDouble(band_settings_.hit_sensitivity[s]));
    }
    DefaultAudioPicks(effect_params_.audio_picks);
    const QJsonObject picks = o["picks"].toObject();
    for (int i = 0; i < kAudioRoleCount; ++i) {
        const AudioRoleSpec& r = kAudioRoles[i];
        AudioPick& p = effect_params_.audio_picks[r.row][r.slot];
        p = PickFromJson(picks[QString("%1.%2").arg(r.group, r.key)], p);
    }
    sync_audio_inputs();
    sync_audio_bands();
}

// ── Band settings ─────────────────────────────────────────────────────────────

void App::build_audio_bands_section(QVBoxLayout* bl) {
    auto* intro = new QLabel("Every audio input of every effect picks one of these sources, and "
                             "its level, hits or accents.");
    intro->setWordWrap(true);
    intro->setStyleSheet("color: #777; font-size: 10px;");
    bl->addWidget(intro);

    auto spin = [](int lo, int hi, const char* suffix, const QString& tip) {
        auto* sb = new QSpinBox();
        sb->setRange(lo, hi);
        sb->setSuffix(suffix);
        sb->setToolTip(tip);
        sb->setStyleSheet("QSpinBox { background: #252525; color: #bbb; border: 1px solid #333;"
                          " font-size: 10px; }");
        return sb;
    };
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(4);
    grid->setVerticalSpacing(2);
    auto head = [&](int col, const char* text) {
        auto* l = new QLabel(text);
        l->setStyleSheet("color: #666; font-size: 10px;");
        grid->addWidget(l, 0, col);
    };
    head(0, "Source");
    head(1, "From");
    head(2, "Hit gap");
    head(3, "Hit level");
    for (int s = 0; s < kAudioSourceCount; ++s) {
        auto* name = new QLabel(AudioSourceName(s));
        name->setStyleSheet("color: #aaa; font-size: 11px;");
        grid->addWidget(name, s + 1, 0);
        if (s < kSpectrumBands) {
            band_ui_.edges[s] = spin(10, 22000, " Hz",
                QString("Lower edge of %1, and the upper edge of the band below.").arg(AudioSourceName(s)));
            grid->addWidget(band_ui_.edges[s], s + 1, 1);
        }
        band_ui_.gap[s] = spin(10, 2000, " ms", "Shortest time between two hits.");
        grid->addWidget(band_ui_.gap[s], s + 1, 2);
        band_ui_.sensitivity[s] = spin(5, 100, " %",
            "A rise counts as a hit when it reaches this share of the strongest rise within "
            "two thirds of a second. Lower finds more hits.");
        grid->addWidget(band_ui_.sensitivity[s], s + 1, 3);
    }
    auto* top = new QLabel("Top of Highs");
    top->setStyleSheet("color: #aaa; font-size: 11px;");
    grid->addWidget(top, kAudioSourceCount + 1, 0);
    band_ui_.edges[kSpectrumBands] = spin(10, 22000, " Hz", "Upper edge of Highs.");
    grid->addWidget(band_ui_.edges[kSpectrumBands], kAudioSourceCount + 1, 1);
    bl->addLayout(grid);

    band_timer_ = new QTimer(this);
    band_timer_->setSingleShot(true);
    band_timer_->setInterval(600);
    connect(band_timer_, &QTimer::timeout, this, &App::reanalyze_audio);
    band_watcher_ = new QFutureWatcher<AudioAnalysis>(this);
    connect(band_watcher_, &QFutureWatcher<AudioAnalysis>::finished, this, &App::on_reanalysis_done);

    auto edited = [this]() {
        for (int i = 0; i <= kSpectrumBands; ++i)
            band_settings_.edges[i] = float(band_ui_.edges[i]->value());
        // Edges stay in order.
        for (int i = 1; i <= kSpectrumBands; ++i)
            band_settings_.edges[i] = std::max(band_settings_.edges[i], band_settings_.edges[i - 1] + 10.f);
        for (int s = 0; s < kAudioSourceCount; ++s) {
            band_settings_.hit_gap[s]         = float(band_ui_.gap[s]->value()) / 1000.f;
            band_settings_.hit_sensitivity[s] = float(band_ui_.sensitivity[s]->value()) / 100.f;
        }
        band_timer_->start();
    };
    for (QSpinBox* sb : band_ui_.edges) connect(sb, &QSpinBox::valueChanged, this, edited);
    for (QSpinBox* sb : band_ui_.gap) connect(sb, &QSpinBox::valueChanged, this, edited);
    for (QSpinBox* sb : band_ui_.sensitivity) connect(sb, &QSpinBox::valueChanged, this, edited);
    sync_audio_bands();

    auto* spin_note = new QLabel("Spin: what speeds up every spin and flow (Hypnosis, Hypno Rings, "
                                 "the tunnels, mask flow, gradient cycle, layer spin).");
    spin_note->setWordWrap(true);
    spin_note->setStyleSheet("color: #777; font-size: 10px; padding: 8px 0 0 0;");
    bl->addWidget(spin_note);
    add_audio_inputs(bl, kAudioSpin);
}

void App::sync_audio_bands() {
    if (!band_ui_.edges[0]) return;
    for (int i = 0; i <= kSpectrumBands; ++i) {
        const QSignalBlocker b(band_ui_.edges[i]);
        band_ui_.edges[i]->setValue(int(std::lround(band_settings_.edges[i])));
    }
    for (int s = 0; s < kAudioSourceCount; ++s) {
        const QSignalBlocker b0(band_ui_.gap[s]), b1(band_ui_.sensitivity[s]);
        band_ui_.gap[s]->setValue(int(std::lround(band_settings_.hit_gap[s] * 1000.f)));
        band_ui_.sensitivity[s]->setValue(int(std::lround(band_settings_.hit_sensitivity[s] * 100.f)));
    }
}

void App::reanalyze_audio() {
    if (audio_play_path_.isEmpty() || analysis_.empty() || analysis_.bands == band_settings_) return;
    if (band_watcher_->isRunning()) {
        band_pending_ = true;
        return;
    }
    statusBar()->showMessage("Analyzing the bands...");
    AudioAnalyzer::Config cfg;
    cfg.bands = band_settings_;
    band_watcher_->setFuture(QtConcurrent::run([p = audio_play_path_.toStdString(), cfg]() -> AudioAnalysis {
        auto file = AudioFile::load(p);
        if (!file) return {};
        return AudioAnalyzer::analyze(*file, cfg);
    }));
}

void App::on_reanalysis_done() {
    AudioAnalysis a = band_watcher_->result();
    if (!a.empty() && !analysis_.empty() && std::abs(a.duration - analysis_.duration) < 0.05f) {
        a.duration = analysis_.duration;
        analysis_  = std::move(a);
        spin_base_.clear();
        show_analysis();
        update_time_label(static_cast<int>(media_player_->position()));
    }
    if (std::exchange(band_pending_, false)) reanalyze_audio();
}

} // namespace kaos::reactor
