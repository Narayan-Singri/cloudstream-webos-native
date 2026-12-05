// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/splash_screen.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include <algorithm>

namespace csweb::ui {

using namespace wnk::ui;

struct SplashScreen::Decoder {
    AVFormatContext *fmt = nullptr;
    AVCodecContext *codec = nullptr;
    AVPacket *pkt = nullptr;
    AVFrame *frame = nullptr;
    int stream_idx = -1;
    double frame_step = 1.0 / 24.0;
    bool eof = false;

    ~Decoder() {
        if (frame) av_frame_free(&frame);
        if (pkt) av_packet_free(&pkt);
        if (codec) avcodec_free_context(&codec);
        if (fmt) avformat_close_input(&fmt);
    }

    bool open(const std::string &path) {
        if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0) return false;
        if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
        const AVCodec *dec = nullptr;
        stream_idx = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
        if (stream_idx < 0 || !dec) return false;
        codec = avcodec_alloc_context3(dec);
        if (!codec) return false;
        if (avcodec_parameters_to_context(codec, fmt->streams[stream_idx]->codecpar) < 0) return false;
        if (avcodec_open2(codec, dec, nullptr) < 0) return false;
        const AVRational fr = fmt->streams[stream_idx]->avg_frame_rate;
        if (fr.num > 0 && fr.den > 0) frame_step = static_cast<double>(fr.den) / static_cast<double>(fr.num);
        pkt = av_packet_alloc();
        frame = av_frame_alloc();
        return pkt != nullptr && frame != nullptr;
    }

    bool next_rgba(std::vector<uint8_t> &out, int &w, int &h) {
        if (eof || !codec) return false;
        while (true) {
            const int r = avcodec_receive_frame(codec, frame);
            if (r == 0) {
                w = frame->width;
                h = frame->height;
                out.resize(static_cast<size_t>(w) * h * 4);
                const uint8_t *y_plane = frame->data[0];
                const uint8_t *u_plane = frame->data[1];
                const uint8_t *v_plane = frame->data[2];
                const int ys = frame->linesize[0];
                const int us = frame->linesize[1];
                const int vs = frame->linesize[2];
                for (int j = 0; j < h; ++j) {
                    const uint8_t *yr = y_plane + j * ys;
                    const uint8_t *ur = u_plane + (j >> 1) * us;
                    const uint8_t *vr = v_plane + (j >> 1) * vs;
                    uint8_t *dst = out.data() + static_cast<size_t>(j) * w * 4;
                    for (int i = 0; i < w; ++i) {
                        const int y = yr[i] - 16;
                        const int u = ur[i >> 1] - 128;
                        const int v = vr[i >> 1] - 128;
                        const int c = 298 * std::max(0, y) + 128;
                        const int R = (c + 409 * v) >> 8;
                        const int G = (c - 100 * u - 208 * v) >> 8;
                        const int B = (c + 516 * u) >> 8;
                        dst[i * 4 + 0] = static_cast<uint8_t>(std::clamp(R, 0, 255));
                        dst[i * 4 + 1] = static_cast<uint8_t>(std::clamp(G, 0, 255));
                        dst[i * 4 + 2] = static_cast<uint8_t>(std::clamp(B, 0, 255));
                        dst[i * 4 + 3] = 255;
                    }
                }
                av_frame_unref(frame);
                return true;
            }
            if (r == AVERROR_EOF) {
                eof = true;
                return false;
            }
            if (r != AVERROR(EAGAIN)) return false;

            int rd = 0;
            do {
                av_packet_unref(pkt);
                rd = av_read_frame(fmt, pkt);
            } while (rd >= 0 && pkt->stream_index != stream_idx);
            if (rd < 0) {
                avcodec_send_packet(codec, nullptr);
            } else {
                avcodec_send_packet(codec, pkt);
                av_packet_unref(pkt);
            }
        }
    }
};

SplashScreen::SplashScreen(std::function<void(Ui &)> done) : Screen("CloudStream"), done_(std::move(done)) {
    name = "splash";
    set_background(theme::Color::hex(0x000000FF));
    std::string url = asset_url("brand/splash.mp4");
    if (url.rfind("file://", 0) == 0) url = url.substr(7);
    auto d = std::make_unique<Decoder>();
    if (d->open(url) && d->next_rgba(rgba_, tex_w_, tex_h_)) {
        tex_dirty_ = true;
        next_frame_s_ = d->frame_step;
        dec_ = std::move(d);
    }
}

SplashScreen::~SplashScreen() {
    if (renderer_ != nullptr && texture_ != wnk::render::kNoTexture) {
        renderer_->destroy_texture(texture_);
    }
}

bool SplashScreen::on_back(Ui &) { return true; }

void SplashScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    const float step = std::min(dt, 0.1f);
    elapsed_ += step;
    if (dec_ && elapsed_ >= next_frame_s_) {
        next_frame_s_ += dec_->frame_step;
        if (dec_->next_rgba(rgba_, tex_w_, tex_h_)) tex_dirty_ = true;
    }
    if (!done_) return;
    if (elapsed_ >= kSeconds) {
        auto done = std::move(done_);
        done_ = nullptr;
        done(ui);
    }
}

void SplashScreen::draw(Ui &ui) {
    if (rgba_.empty() || tex_w_ <= 0 || tex_h_ <= 0) return;
    auto &r = ui.renderer();
    if (renderer_ != &r) {
        if (renderer_ != nullptr && texture_ != wnk::render::kNoTexture) renderer_->destroy_texture(texture_);
        renderer_ = &r;
        texture_ = wnk::render::kNoTexture;
        tex_dirty_ = true;
    }
    if (tex_dirty_) {
        if (texture_ == wnk::render::kNoTexture || !r.update_texture(texture_, tex_w_, tex_h_, rgba_.data())) {
            if (texture_ != wnk::render::kNoTexture) r.destroy_texture(texture_);
            texture_ = r.create_texture(tex_w_, tex_h_, rgba_.data());
        }
        tex_dirty_ = false;
    }
    if (texture_ == wnk::render::kNoTexture) return;
    const wnk::Rect f = frame();
    const float w = static_cast<float>(tex_w_);
    const float h = static_cast<float>(tex_h_);
    const wnk::Rect dst{f.x + (f.w - w) * 0.5f, f.y + (f.h - h) * 0.5f, w, h};
    r.draw_image(texture_, dst, ui.fade(wnk::render::kWhite));
}

}  // namespace csweb::ui
