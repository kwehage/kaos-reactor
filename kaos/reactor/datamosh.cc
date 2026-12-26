#include "kaos/reactor/datamosh.h"

#include <QFile>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace kaos::reactor {

static constexpr int kWorkHeight = 1080;   // decoded picture; taller pictures are moshed scaled down

static QShader LoadShader(const char* name) {
    QFile file(QString(":/shaders/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("Cannot open shader resource: %s", name);
    return QShader::fromSerialized(file.readAll());
}

template <class T> static void Drop(T*& p) {
    delete p;
    p = nullptr;
}

float Datamosh::Hash(int id, int salt) {
    uint32_t n = uint32_t(id) * 747796405u + uint32_t(salt) * 2891336453u + 12345u;
    n = ((n >> ((n >> 28u) + 4u)) ^ n) * 277803737u;
    n = (n >> 22u) ^ n;
    return float(n >> 8) * (1.f / 16777216.f);
}

int Datamosh::RoundBlock(float px) {
    return std::clamp(int(std::lround(px / 4.f)) * 4, 4, 128);
}

void Datamosh::start_over() {
    fresh_  = true;
    armed_  = false;
    ep_     = {};
    time_   = 0.f;
    bass_   = 0.f;
    rms_    = 0.f;
}

void Datamosh::refresh() {
    ep_ = {};
}

void Datamosh::release_frame_resources() {
    Drop(import_pipe_);
    Drop(motion_pipe_);
    Drop(decode_pipe_);
    Drop(out_pipe_);
    Drop(import_srb_);
    for (int i = 0; i < 2; ++i) {
        Drop(motion_srb_[i]);
        Drop(out_srb_[i]);
        for (int d = 0; d < 2; ++d)
            for (int h = 0; h < 2; ++h) Drop(decode_srb_[i][d][h]);
        for (Target* t : {&src_[i], &dec_[i], &mv_[i]}) {
            Drop(t->rt);
            Drop(t->tex);
        }
        Drop(hold_src_[i]);
    }
    Drop(hold_mv_);
    Drop(work_rp_);
    Drop(grid_rp_);
    Drop(out_bindings_);
    Drop(out_rt_);
    Drop(out_rp_);
    Drop(out_tex_);
    Drop(ubo_);
    size_     = {};
    scene_id_ = 0;
    fresh_    = true;
}

void Datamosh::release() {
    release_frame_resources();
    Drop(sampler_);
    Drop(mip_sampler_);
    rhi_ = nullptr;
}

void Datamosh::init_frame(const Frame& frame) {
    using B = QRhiShaderResourceBinding;
    const auto FS = B::FragmentStage;

    auto pipeline = [&](const char* frag, QRhiShaderResourceBindings* srb,
                        QRhiRenderPassDescriptor* rp) {
        auto* p = rhi_->newGraphicsPipeline();
        p->setShaderStages({{QRhiShaderStage::Vertex, LoadShader("image.vert.qsb")},
                            {QRhiShaderStage::Fragment, LoadShader(frag)}});
        p->setVertexInputLayout({});
        p->setShaderResourceBindings(srb);
        p->setRenderPassDescriptor(rp);
        p->create();
        return p;
    };

    const double height_px = frame.region.height() * frame.size.height();
    const double width_px  = frame.region.width() * frame.size.width();
    const double scale     = std::min(1.0, kWorkHeight / std::max(1.0, height_px));
    const QSize  work(std::max(4, int(std::lround(width_px * scale))),
                      std::max(4, int(std::lround(height_px * scale))));

    if (size_ != frame.size || work_size_ != work) {
        release_frame_resources();
        size_      = frame.size;
        work_size_ = work;
        grid_size_ = QSize((work.width() + 3) / 4, (work.height() + 3) / 4);
        ubo_ = rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, sizeof(Ubo));
        ubo_->create();
        for (int i = 0; i < 2; ++i) {
            for (Target* t : {&src_[i], &dec_[i]}) {
                t->tex = rhi_->newTexture(QRhiTexture::RGBA16F, work_size_, 1,
                                          QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
                t->tex->create();
                t->rt = rhi_->newTextureRenderTarget({QRhiColorAttachment(t->tex)});
                if (!work_rp_) work_rp_ = t->rt->newCompatibleRenderPassDescriptor();
                t->rt->setRenderPassDescriptor(work_rp_);
                t->rt->create();
            }
            // Mipmapped so the decoder can read the share of intra blocks from the top level.
            mv_[i].tex = rhi_->newTexture(QRhiTexture::RGBA16F, grid_size_, 1,
                                          QRhiTexture::RenderTarget | QRhiTexture::MipMapped |
                                          QRhiTexture::UsedWithGenerateMips |
                                          QRhiTexture::UsedAsTransferSource);
            mv_[i].tex->create();
            mv_[i].rt = rhi_->newTextureRenderTarget({QRhiColorAttachment(mv_[i].tex)});
            if (!grid_rp_) grid_rp_ = mv_[i].rt->newCompatibleRenderPassDescriptor();
            mv_[i].rt->setRenderPassDescriptor(grid_rp_);
            mv_[i].rt->create();
            hold_src_[i] = rhi_->newTexture(QRhiTexture::RGBA16F, work_size_, 1);
            hold_src_[i]->create();
        }
        hold_mv_ = rhi_->newTexture(QRhiTexture::RGBA16F, grid_size_, 1);
        hold_mv_->create();

        out_tex_ = rhi_->newTexture(QRhiTexture::RGBA8, size_, 1,
                                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
        out_tex_->create();
        out_rt_ = rhi_->newTextureRenderTarget({QRhiColorAttachment(out_tex_)});
        out_rp_ = out_rt_->newCompatibleRenderPassDescriptor();
        out_rt_->setRenderPassDescriptor(out_rp_);
        out_rt_->create();
        out_bindings_ = rhi_->newShaderResourceBindings();
        out_bindings_->setBindings({B::sampledTexture(0, FS, out_tex_, sampler_),
                                    B::sampledTexture(1, FS, out_tex_, sampler_)});
        out_bindings_->create();

        for (int i = 0; i < 2; ++i) {
            motion_srb_[i] = rhi_->newShaderResourceBindings();
            motion_srb_[i]->setBindings({B::uniformBuffer(0, FS, ubo_),
                                         B::sampledTexture(1, FS, src_[i].tex, sampler_),
                                         B::sampledTexture(2, FS, src_[1 - i].tex, sampler_),
                                         B::sampledTexture(3, FS, mv_[1 - i].tex, sampler_)});
            motion_srb_[i]->create();
            out_srb_[i] = rhi_->newShaderResourceBindings();
            out_srb_[i]->setBindings({B::sampledTexture(0, FS, dec_[i].tex, sampler_)});
            out_srb_[i]->create();
            for (int d = 0; d < 2; ++d) {
                for (int h = 0; h < 2; ++h) {
                    auto* srb = rhi_->newShaderResourceBindings();
                    srb->setBindings({
                        B::uniformBuffer(0, FS, ubo_),
                        B::sampledTexture(1, FS, dec_[d].tex, sampler_),
                        B::sampledTexture(2, FS, h ? hold_src_[0] : src_[i].tex, sampler_),
                        B::sampledTexture(3, FS, h ? hold_src_[1] : src_[1 - i].tex, sampler_),
                        B::sampledTexture(4, FS, h ? hold_mv_ : mv_[i].tex, sampler_),
                        B::sampledTexture(5, FS, src_[i].tex, sampler_),
                        B::sampledTexture(6, FS, mv_[i].tex, mip_sampler_),
                    });
                    srb->create();
                    decode_srb_[i][d][h] = srb;
                }
            }
        }
        motion_pipe_ = pipeline("datamosh_motion.frag.qsb", motion_srb_[0], grid_rp_);
        decode_pipe_ = pipeline("datamosh_decode.frag.qsb", decode_srb_[0][0][0], work_rp_);
        out_pipe_    = pipeline("datamosh_out.frag.qsb", out_srb_[0], out_rp_);
    }

    Drop(import_pipe_);
    Drop(import_srb_);
    scene_id_      = frame.scene->globalResourceId();
    background_id_ = frame.background->globalResourceId();
    import_srb_ = rhi_->newShaderResourceBindings();
    import_srb_->setBindings({B::uniformBuffer(0, FS, ubo_),
                              B::sampledTexture(1, FS, frame.scene, sampler_),
                              B::sampledTexture(2, FS, frame.background, sampler_)});
    import_srb_->create();
    import_pipe_ = pipeline("datamosh_import.frag.qsb", import_srb_, work_rp_);
}

void Datamosh::begin(State state, int style, bool transition, int id, const EffectParams& p,
                     const Music& music, float height) {
    const float react = std::clamp(p.mosh_react, 0.f, 1.f);
    const float e     = std::clamp(music.rms, 0.f, 1.f);   // the hit itself, not smoothed

    Episode ep;
    ep.state      = state;
    ep.style      = style;
    ep.transition = transition;
    ep.duration   = std::max(0.15f, p.mosh_hold * (1.f + react * (1.6f * e - 0.5f)));
    if (style == kGlitch) ep.duration *= 0.35f;
    if (p.mosh_length_mode > 0.5f) {
        // Tempo synced: so many beats, then (optionally) on to the next bar line, so the
        // clean keyframe lands on a downbeat.
        int beats = std::max(1, int(std::lround(p.mosh_beats)));
        if (style == kGlitch) beats = 1;
        if (p.mosh_bar > 0.5f)
            while ((music.beat_count + beats) % 4 != 0) ++beats;
        ep.beats      = beats;
        ep.start_beat = music.beat_count;
    }
    ep.gain       = p.mosh_vectors * std::max(0.f, 1.f + react * (1.2f * e - 0.4f));
    ep.block      = RoundBlock(std::max(4.f, p.mosh_block) * height / 1080.f *
                               (1.f + 0.75f * react * e));
    ep.seed       = Hash(id, 7) * 16.f;
    ep.centre[0]  = 0.3f + 0.4f * Hash(id, 8);
    ep.centre[1]  = 0.3f + 0.4f * Hash(id, 9);
    const float a = Hash(id, 10) * 6.2831853f;
    ep.wipe[0]    = std::cos(a);
    ep.wipe[1]    = std::sin(a);
    ep.push_time  = time_;
    ep.push_amount = std::clamp(p.mosh_push, 0.f, 2.f) * 8.f * height / 1080.f *
                     (0.3f + 1.4f * bass_ * react);
    ep.capture    = state == kHold;
    ep_ = ep;
}

void Datamosh::handle_events(const EffectParams& p, const Music& music, float height) {
    if (!armed_) {
        last_  = music;
        armed_ = true;
        return;
    }
    const int   mode    = int(p.mosh_mode);      // 0 I-frame drop, 1 P-frame hold, 2 both
    const int   trigger = int(p.mosh_trigger);   // 0 beats, 1 onsets, 2 both, 3 cuts, 4 hits, 5 kicks, 6 chugs
    const float chance  = std::clamp(p.mosh_chance, 0.f, 1.f);
    auto pick_style = [&](int id) {
        const int s = int(p.mosh_style);
        return s >= 0 && s < kStyleCount ? s : std::min(kStyleCount - 1, int(Hash(id, 4) * float(kStyleCount)));
    };
    auto pick_state = [&](int id, State fallback) {
        if (mode == 0) return kDrop;
        if (mode == 1) return kHold;
        return trigger == 2 ? fallback : (Hash(id, 3) < 0.5f ? kDrop : kHold);
    };

    if (music.cut != last_.cut && p.mosh_cuts > 0.5f) {
        // A cut is the keyframe of the next shot: drop it and mosh the old picture into the new.
        const int id    = music.cut * 131 + 17;
        const int style = pick_style(id);
        begin(style == kWipe ? kHold : kDrop, style, true, id, p, music, height);
        ep_.cut = true;
    } else if (ep_.state == kClean) {   // an episode runs to its clean keyframe
        const bool beats  = trigger == 0 || trigger == 2;
        const bool onsets = trigger == 1 || trigger == 2;
        // Hits, kicks and chugs are drop-or-hold triggers like beats.
        const int alt = trigger == 4 ? music.hit : trigger == 5 ? music.kick : trigger == 6 ? music.chug : -1;
        const int alt_last = trigger == 4 ? last_.hit : trigger == 5 ? last_.kick : last_.chug;
        if (alt >= 0 && alt != alt_last && Hash(alt, 5) < chance)
            begin(pick_state(alt, kDrop), pick_style(alt), false, alt, p, music, height);
        else if (beats && music.beat >= 0 && music.beat != last_.beat && Hash(music.beat, 1) < chance)
            begin(pick_state(music.beat, kDrop), pick_style(music.beat), false, music.beat, p, music, height);
        else if (onsets && music.onset >= 0 && music.onset != last_.onset &&
                 Hash(music.onset, 2) < chance)
            begin(pick_state(music.onset, kHold), pick_style(music.onset), false, music.onset, p,
                  music, height);
    }
    last_ = music;
}

float Datamosh::reveal_progress(const EffectParams& p) const {
    if (ep_.state == kClean) return 0.f;
    const float reveal = std::clamp(p.mosh_reveal, 0.f, 1.f);
    float t = ep_.t;
    if (ep_.style == kGlitch) t = std::floor(t * 6.f) / 6.f;
    if (reveal <= 0.001f) return 0.f;
    return std::clamp((t - (1.f - reveal)) / reveal, 0.f, 1.f);
}

void Datamosh::render(QRhi* rhi, QRhiCommandBuffer* cb, const Frame& frame,
                      const EffectParams& p, const Music& music) {
    if (rhi_ && rhi_ != rhi) release();
    rhi_ = rhi;
    if (!sampler_) {
        sampler_ = rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        sampler_->create();
        mip_sampler_ = rhi_->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
                                        QRhiSampler::Nearest, QRhiSampler::ClampToEdge,
                                        QRhiSampler::ClampToEdge);
        mip_sampler_->create();
    }

    const float w = float(frame.size.width()), h = float(frame.size.height());
    const float width_px  = float(frame.region.width()) * w;
    const float height_px = float(frame.region.height()) * h;
    const double scale = std::min(1.0, kWorkHeight / std::max(1.0, double(height_px)));
    const QSize work(std::max(4, int(std::lround(double(width_px) * scale))),
                     std::max(4, int(std::lround(double(height_px) * scale))));
    if (size_ != frame.size || work_size_ != work ||
        scene_id_ != frame.scene->globalResourceId() ||
        background_id_ != frame.background->globalResourceId())
        init_frame(frame);

    const float work_h = float(work_size_.height());
    const float dt     = frame.dt;
    const bool  step   = dt > 0.f || fresh_;
    const float frames = fresh_ ? 1.f : dt * 60.f;   // displayed frames, in 60 fps frames
    const float react  = std::clamp(p.mosh_react, 0.f, 1.f);
    time_ += dt;
    bass_ += (music.bass - bass_) * (1.f - std::exp(-dt * 8.f));
    rms_  += (music.rms - rms_) * (1.f - std::exp(-dt * 8.f));
    if (fresh_) {
        ep_    = {};
        armed_ = false;
    }
    const State before = ep_.state;
    handle_events(p, music, work_h);
    const bool started = ep_.state != kClean && (before == kClean || ep_.t == 0.f);

    // Time since the last beat and onset, from the analysis, so the accents are exact.
    const float fps         = std::max(1.f, music.fps);
    const float period      = std::clamp(music.beat_period, 0.2f, 2.f);
    const float since_beat  = music.beat >= 0 ? float(music.frame - music.beat) / fps : 1e3f;
    const float since_onset = music.onset >= 0 ? float(music.frame - music.onset) / fps : 1e3f;
    // Each beat (or kick, or chug) lurches the vectors, decaying before the next one;
    // onsets give a sharper accent.
    auto pulse_of = [&](int id, float strength) {
        if (id < 0) return 0.f;
        const float since = float(music.frame - id) / fps;
        return (0.4f + 0.6f * std::clamp(strength, 0.f, 1.f)) * std::exp(-since / 0.09f);
    };
    const int accent_src = int(p.mosh_accent);
    float kick     = std::exp(-since_beat / (0.22f * period));
    int   accent_id = music.beat;
    if (accent_src == 1 || accent_src == 3) {
        kick      = pulse_of(music.kick, music.kick_strength);
        accent_id = music.kick;
    }
    if (accent_src == 2 || accent_src == 3) {
        const float c = pulse_of(music.chug, music.chug_strength);
        if (accent_src == 2 || c > kick) {
            kick      = c;
            accent_id = music.chug;
        }
    }
    // A hit (the band slamming back in) is the biggest accent of all.
    const float hit = music.hit >= 0 ? std::exp(-float(music.frame - music.hit) / fps / 0.12f) : 0.f;
    const float accent = std::clamp(music.onset_strength, 0.f, 1.f) * std::exp(-since_onset / 0.07f);
    const float kick_amount = std::clamp(p.mosh_kick, 0.f, 1.f);
    const float pulse  = 1.f + kick_amount * (0.15f + 2.6f * kick - 1.f);
    // Quiet passages calm the mosh down, loud ones open it up.
    const float loudness = 1.f + react * (0.08f + 1.6f * std::clamp(music.rms, 0.f, 1.f) - 1.f);
    const float drive    = std::max(0.f, (pulse + 2.f * kick_amount * hit) * loudness);

    if (ep_.state != kClean && dt > 0.f) {
        if (ep_.beats > 0) {
            const float frac = std::min(since_beat / period, 0.999f);
            ep_.t = (float(music.beat_count - ep_.start_beat) + frac) / float(ep_.beats);
            if (music.beat_count - ep_.start_beat >= ep_.beats) ep_ = {};   // on the beat
        } else {
            // Loud passages (a build, a drop) hold the bloom instead of letting it resolve.
            const float loud  = std::clamp(rms_ * 1.4f, 0.f, 1.f);
            const float speed = std::max(0.2f, 1.f - std::clamp(p.mosh_sustain, 0.f, 1.f) * loud);
            ep_.t += dt * speed / ep_.duration;
            if (ep_.t >= 1.f) ep_ = {};   // a clean keyframe
        }
    }

    const int block = ep_.state == kClean
                        ? RoundBlock(std::max(4.f, p.mosh_block) * work_h / 1080.f)
                        : ep_.block;
    const int blocks_x = (work_size_.width() + block - 1) / block;
    const int blocks_y = (work_size_.height() + block - 1) / block;
    // The cut frame itself is the dropped keyframe; the P-frame held is the one after it,
    // which carries the new shot's motion.
    const bool capture_now = ep_.capture && !ep_.cut;
    const bool held = ep_.state == kHold && !(ep_.capture && ep_.cut);
    const float live_push = std::clamp(p.mosh_push, 0.f, 2.f) * 8.f * work_h / 1080.f *
                            (0.3f + 1.4f * bass_ * react) * drive;

    Ubo u{};
    u.rect[0] = float(frame.region.x());
    u.rect[1] = float(frame.region.y());
    u.rect[2] = float(frame.region.width());
    u.rect[3] = float(frame.region.height());
    u.sizes[0] = float(work_size_.width());
    u.sizes[1] = float(work_size_.height());
    u.sizes[2] = float(blocks_x);
    u.sizes[3] = float(blocks_y);
    u.frame[0] = float(block);
    u.frame[1] = float(held ? kHold : ep_.state == kClean ? kClean : kDrop);
    u.frame[2] = time_;
    u.frame[3] = frames;
    // A held P-frame is applied once per displayed frame; live vectors are per source frame.
    u.mosh[0] = ep_.gain * drive * (held ? frames : 1.f);
    u.mosh[1] = std::clamp(p.mosh_residual, 0.f, 1.f) *
                (1.f + 2.5f * std::clamp(p.mosh_snare, 0.f, 1.f) * accent);
    u.mosh[2] = 0.35f + (0.02f - 0.35f) * std::clamp(p.mosh_intra, 0.f, 1.f);
    u.mosh[3] = std::clamp(p.mosh_compression, 0.f, 1.f);
    u.push[0] = (held ? ep_.push_amount * drive : live_push) * frames;
    u.push[1] = held ? ep_.push_time : time_;
    u.push[2] = ep_.seed;
    u.push[3] = std::max(8.f, 32.f * work_h / 1080.f);
    u.reveal[0] = reveal_progress(p);
    u.reveal[1] = float(ep_.style);
    u.reveal[2] = ep_.wipe[0];
    u.reveal[3] = ep_.wipe[1];
    u.extra[0] = fresh_ ? 1.f : 0.f;
    u.extra[1] = std::floor(time_ * 12.f);
    u.extra[2] = ep_.centre[0];
    u.extra[3] = ep_.centre[1];
    u.grid[0] = float(grid_size_.width());
    u.grid[1] = float(grid_size_.height());
    u.grid[2] = std::floor(std::log2(float(std::max(grid_size_.width(), grid_size_.height()))));
    u.grid[3] = p.mosh_intra > 0.f ? 1.f : 0.f;
    u.cut[0]  = ep_.cut ? 1.f : 0.f;
    u.cut[1]  = 0.9f + 4.f * std::clamp(p.mosh_snare, 0.f, 1.f) * accent;   // block jitter
    {
        // Each accent shoves the picture one way, different every hit, so the eye sees the
        // lurch rather than a general shimmer.
        const float a     = Hash(accent_id, 11) * 6.2831853f;
        const float ha    = Hash(music.hit, 12) * 6.2831853f;
        const float shove = kick_amount * 26.f * work_h / 1080.f * frames * loudness;
        const float big   = kick_amount * 30.f * work_h / 1080.f * frames * hit;
        u.cut[2] = ep_.state == kClean ? 0.f : shove * kick * std::cos(a) + big * std::cos(ha);
        u.cut[3] = ep_.state == kClean ? 0.f : shove * kick * std::sin(a) + big * std::sin(ha);
    }
    debug_ = {ep_.state, u.mosh[0], u.push[0], u.reveal[0], u.mosh[1], started};
    if (step) ep_.cut = false;

    auto pass = [&](QRhiTextureRenderTarget* rt, QRhiGraphicsPipeline* pipe,
                    QRhiShaderResourceBindings* srb, const QRhiViewport& vp,
                    QRhiResourceUpdateBatch* batch) {
        cb->beginPass(rt, QColor(0, 0, 0, 0), {1.0f, 0}, batch);
        cb->setGraphicsPipeline(pipe);
        cb->setViewport(vp);
        cb->setShaderResources(srb);
        cb->draw(6);
        cb->endPass();
    };

    auto* batch = rhi_->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(ubo_, 0, sizeof(Ubo), &u);
    const QRhiViewport work_vp(0.f, 0.f, u.sizes[0], u.sizes[1]);
    if (step) {
        if (!fresh_) src_cur_ = 1 - src_cur_;
        pass(src_[src_cur_].rt, import_pipe_, import_srb_, work_vp, batch);
        batch = nullptr;
        if (fresh_) {   // no previous frame or field yet: this one, standing still
            auto* copy = rhi_->nextResourceUpdateBatch();
            copy->copyTexture(src_[1 - src_cur_].tex, src_[src_cur_].tex);
            cb->resourceUpdate(copy);
            cb->beginPass(mv_[1 - src_cur_].rt, QColor(0, 0, 0, 0), {1.0f, 0});
            cb->endPass();
        }
        pass(mv_[src_cur_].rt, motion_pipe_, motion_srb_[src_cur_],
             QRhiViewport(0.f, 0.f, float(blocks_x), float(blocks_y)), nullptr);
        auto* mips = rhi_->nextResourceUpdateBatch();
        mips->generateMips(mv_[src_cur_].tex);
        if (capture_now) {   // the P-frame to repeat
            mips->copyTexture(hold_src_[0], src_[src_cur_].tex);
            mips->copyTexture(hold_src_[1], src_[1 - src_cur_].tex);
            mips->copyTexture(hold_mv_, mv_[src_cur_].tex);
            ep_.capture = false;
        }
        cb->resourceUpdate(mips);
        pass(dec_[1 - dec_cur_].rt, decode_pipe_, decode_srb_[src_cur_][dec_cur_][held ? 1 : 0],
             work_vp, nullptr);
        dec_cur_ = 1 - dec_cur_;
        fresh_   = false;
    }
    pass(out_rt_, out_pipe_, out_srb_[dec_cur_],
         {float(frame.region.x()) * w, float(frame.region.y()) * h, width_px, height_px}, batch);
}

} // namespace kaos::reactor
