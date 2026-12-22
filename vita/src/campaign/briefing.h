#pragma once
// The mission briefing (rez/glurdy<t|z|p>.bin, port of NativeSurface.drawBriefing): the
// four portraits on the communication monitors, the transmission text scrolling with the
// voice, the objectives, and the Start, Cancel and Replay buttons. Its palette is the race's
// glue/palr<t|z|p>/ one. The videos of the layout (glue/ready<t|z|p>/*.smk) play where it
// puts them: Terran's projector turning on, then its beam and the planet it shows; the Zerg
// crystal, its glow while Start is chosen, and the drip; the Protoss crystal and its ring.
#include "fit.h"
#include "glue.h"
#include "glue_video.h"
#include "../text.h"
#include "story.h"
#include "../hud/portrait.h"
#include <cmath>
#include <memory>

namespace vita_campaign {

class Briefing {
public:
	enum Action { kNothing, kStart, kCancel, kReplay, kSkip };

	int left = 0, top = 0;  // in fit's canvas: 0
	GlueFit fit;            // the 640x480 screen enlarged to the screen's height
	int hot = kNothing;      // the button the pad would press, drawn lit

	// race: 0 Zerg, 1 Terran, 2 Protoss.
	void load(int race, bool tutorial_mission, int screen_width, int screen_height) {
		const char letter = "ztp"[std::max(0, std::min(2, race))];
		glue.load(std::string("palr") + letter);
		left = top = 0;
		fit.layout(screen_width, screen_height);
		tutorial = tutorial_mission;
		layout = glue_dialog(require(std::string("rez/glurdy") + letter + ".bin"));
		panels.clear();
		panel_order.clear();
		for (const GlueWidget& w : layout) {
			if (w.type != 5 || w.text.empty() || (w.id == 65523 && !tutorial)) continue;
			std::string name = w.text;
			for (auto& ch : name) ch = ch == '\\' ? '/' : char(tolower(static_cast<unsigned char>(ch)));
			const Bytes bytes = read(name);
			if (bytes.empty()) continue;
			const Pcx pcx(bytes);
			panels.emplace_back(w, pcx.image(glue.wpe, true));
			panel_order.push_back(size_t(&w - layout.data()));
			if (w.id >= 9 && w.id <= 12) borders[w.id - 9].reset(new Pcx(pcx));
		}
		const Bytes effect = read(std::string("glue/palr") + letter + "/teffect.pcx");
		glass = effect.empty() ? 138 : Pcx(effect).pixels.size() > 1 ? Pcx(effect).pixels[1] : 138;
		const std::string ready = std::string("glue/ready") + letter + "/" + letter;
		for (int i = 0; i != 4; ++i) {
			const Bytes frame = read(ready + "frame" + std::to_string(i + 1) + ".pcx");
			const Bytes speaker = read(ready + "frameh" + std::to_string(i + 1) + ".pcx");
			frames[i] = frame.empty() ? Image() : Pcx(frame).image(glue.wpe, true);
			speakers[i] = speaker.empty() ? Image() : Pcx(speaker).image(glue.wpe, true);
			portraits[i].load(glue.wpe);
			// The portrait shows through the glass of its monitor's panel.
			const GlueWidget* w = widget(15 + i);
			const GlueWidget* border = widget(9 + i);
			mask[i].clear();
			if (!w) continue;
			mask[i].assign(size_t(w->w) * w->h, 1);
			if (!border || !borders[i]) continue;
			const Pcx& panel = *borders[i];
			for (int y = 0; y != w->h; ++y)
				for (int x = 0; x != w->w; ++x) {
					const int px = w->x + x - border->x, py = w->y + y - border->y;
					mask[i][size_t(y) * w->w + x] = px >= 0 && py >= 0 && px < panel.width && py < panel.height
						&& panel.pixels[size_t(py) * panel.stride + px] == glass;
				}
		}
		revision = -1;
		hot = kStart;
		open_videos();
	}

	const uint8_t* palette() const { return glue.wpe; }

	// On the screen: the 640x480 briefing enlarged to its height, the mission's title in the
	// band at the left.
	void draw(Canvas& screen, const Story& story, const std::string& title, double now, bool paused) {
		Canvas c = fit.canvas();
		c.fill(0, 0, c.width, c.height, glue.black);
		glue.background.draw(c, left, top);
		draw_layout(c, now);
		draw_text(c, story, now);
		if (const GlueWidget* goals = widget(65525)) {
			Canvas box = clip(c, left + goals->x, top + goals->y, goals->w, goals->h);
			glue.small.draw(box, story.objectives, 0, 0, goals->w, 0, 2);
		}
		if (const GlueWidget* label = widget(65535)) glue.label(c, *label, label->text, left, top);
		for (int i = 0; i != 4; ++i) draw_portrait(c, i, story, now, paused);
		button(c, 13, "", kStart);
		button(c, 14, "", kCancel);
		button(c, 20, "", kReplay);
		if (tutorial) button(c, 19, "", kSkip);
		fit.present(screen, &glue.background, glue.wpe, glue.black);
		fit.band_text(screen, glue.dialogue, title, false, false, 2);
	}

	// The button at a point of the screen.
	Action hit(int x, int y) const {
		const int lx = fit.glue_x(x), ly = fit.glue_y(y);
		for (auto [id, action] : {std::pair<int, Action>{13, kStart}, {14, kCancel}, {20, kReplay}, {19, kSkip}}) {
			if (action == kSkip && !tutorial) continue;
			const GlueWidget* w = widget(id);
			if (w && w->contains(lx, ly)) return action;
		}
		return kNothing;
	}

private:
	GluePalette glue;
	std::vector<GlueWidget> layout;
	std::vector<std::pair<GlueWidget, Image>> panels;
	std::vector<size_t> panel_order;  // each panel's place in the layout
	std::unique_ptr<Pcx> borders[4];  // the monitors' panels as read: their glass index
	Image frames[4], speakers[4];
	std::vector<uint8_t> mask[4];     // per portrait: 1 where it shows
	std::vector<uint8_t> scratch;     // a portrait before its mask
	vita_hud::Portrait portraits[4];
	uint8_t glass = 138;
	bool tutorial = false;
	// The transmission text: its lines, and where its scroll is.
	int revision = -1;
	std::vector<std::string> lines;
	std::vector<double> weights;
	double started = 0, scroll = 0, last_draw = -1;
	// The layout's videos (see GlueSmk), in its order: a later one over an earlier one.
	struct Clip {
		GlueVideo video;
		int x = 0, y = 0, id = 0;
		unsigned flags = 0;
		size_t order = 0;  // its widget's place in the layout
	};
	std::vector<std::unique_ptr<Clip>> clips;
	uint8_t dim[256] = {};  // less than half of the light: a video not lit, or fading in
	double videos_since = -1, intro = 0;  // when the screen was first drawn; the one-time videos' length

	void open_videos() {
		clips.clear();
		videos_since = -1;
		intro = 0;
		for (const GlueWidget& w : layout)
			for (const GlueSmk& v : w.videos) {
				std::unique_ptr<Clip> k(new Clip);
				if (!k->video.open(v.name, glue.wpe)) continue;
				k->x = w.x + v.x;
				k->y = w.y + v.y;
				k->id = w.id;
				k->order = size_t(&w - layout.data());
				k->flags = v.flags;
				if (!(v.flags & 4)) intro = std::max(intro, k->video.length());
				clips.push_back(std::move(k));
			}
		for (int i = 0; i != 256; ++i)
			dim[i] = vita_art::nearest(glue.wpe, glue.wpe[i * 4] * 2 / 5, glue.wpe[i * 4 + 1] * 2 / 5, glue.wpe[i * 4 + 2] * 2 / 5);
	}

	// A one-time video still playing where `k` plays (Terran's projector turning on, over its beam).
	bool playing_over(const Clip& k, double t) const {
		for (auto& o : clips)
			if (!(o->flags & 4) && o->x == k.x && o->y == k.y && t < o->video.length()) return true;
		return false;
	}

	// Flags (GlueSmk): 4 a loop, else once from the start; 1 waits for the one-time videos, then
	// fades in; 2 darker while its button is not chosen; 8 only while it is.
	// `t`: ms since the screen was first drawn.
	void draw_clip(Canvas& c, Clip& k, double t) {
		constexpr double kFade = 400;
		const bool lit = k.id == 13 && hot == kStart;
		double ms = t;
		const uint8_t* shade = k.flags & 2 && !lit ? dim : nullptr;
		if (!(k.flags & 4)) {
			if (t >= k.video.length()) return;
		} else if (playing_over(k, t)) {
			return;
		} else if (k.flags & 8) {
			if (!lit) return;
		} else if (k.flags & 1) {
			ms = t - intro;
			if (ms < 0) return;
			if (ms < kFade) shade = dim;
		}
		k.video.draw(c, left + k.x, top + k.y, ms, true, shade);
	}

	// The layout's pictures and videos in its order, as the original draws a dialog's controls:
	// the projector's under the Cancel button's frame.
	void draw_layout(Canvas& c, double now) {
		if (videos_since < 0) videos_since = now;
		const double t = now - videos_since;
		size_t k = 0, p = 0;
		for (size_t i = 0; i != layout.size(); ++i) {
			for (; k < clips.size() && clips[k]->order == i; ++k) draw_clip(c, *clips[k], t);
			for (; p < panels.size() && panel_order[p] == i; ++p) panels[p].second.draw(c, left + panels[p].first.x, top + panels[p].first.y);
		}
	}

	const GlueWidget* widget(int id) const {
		for (auto& w : layout) if (w.id == id) return &w;
		return nullptr;
	}

	// BriefingText.weight: how long a line takes to say.
	static double weight(const std::string& line) {
		double result = 1;
		for (unsigned char ch : line) {
			if (ch < 32) continue;
			result += isalnum(ch) ? 1 : strchr(".!?;:", ch) ? 5 : ch == ',' ? 2 : .4;
		}
		return result;
	}

	void draw_text(Canvas& c, const Story& story, double now) {
		const GlueWidget* box = widget(65526);
		if (!box) return;
		constexpr int kLine = 19;
		if (story.message_revision != revision) {
			revision = story.message_revision;
			started = now;
			scroll = 0;
			lines = glue.dialogue.lines(story.message, box->w);
			weights.clear();
			for (auto& line : lines) weights.push_back(weight(line));
		}
		// BriefingText.scroll: one crawl from the end of the first screen to the end of the speech.
		const double position = story.transmission ? story.transmission_position : now - started;
		const double speech = story.transmission && story.spoken_length > 0 ? story.spoken_length : story.message_duration;
		const double distance = std::max(0, int(lines.size()) * kLine - box->h);
		double automatic = 0;
		if (distance > 0 && speech > 0 && position > 0) {
			double total = 0, first = 0;
			for (double w : weights) total += w;
			const int visible = std::max(1, box->h / kLine);
			for (int i = 0; i < std::min(visible, int(weights.size())); ++i) first += weights[size_t(i)];
			const double start = std::max(0.0, first / total * speech - 900), end = std::max(start + 1, speech - 500);
			automatic = distance * std::max(0.0, std::min(1.0, (position - start) / (end - start)));
		}
		const double elapsed = last_draw < 0 ? 0 : std::max(0.0, std::min(100.0, now - last_draw));
		last_draw = now;
		scroll += (automatic - scroll) * (1 - std::exp(-elapsed / 125));
		Canvas area = clip(c, left + box->x, top + box->y, box->w, box->h);
		int y = -int(scroll);
		for (auto& line : lines) {
			if (y > -kLine && y < box->h) glue.dialogue.draw(area, line, 0, y, 0, 0, 2);
			y += kLine;
		}
	}

	void draw_portrait(Canvas& c, int i, const Story& story, double now, bool paused) {
		const GlueWidget* w = widget(15 + i);
		const int type = story.portraits[i];
		const bool talk = story.talking == i && story.remaining > 0;
		portraits[i].target(type, talk);
		if (!w || type < 0 || mask[i].empty()) return;
		// Black where the video does not reach: a portrait is opaque.
		scratch.assign(size_t(w->w) * w->h, glue.black);
		Canvas own{scratch.data(), w->w, w->w, w->h};
		const int scale = 2;
		portraits[i].draw(own, (w->w - vita_hud::Portrait::kWidth * scale) / 2, (w->h - vita_hud::Portrait::kHeight * scale) / 2,
			now, paused, scale, true);
		for (int y = 0; y != w->h; ++y) {
			const int dy = top + w->y + y;
			if (dy < 0 || dy >= c.height) continue;
			for (int x = 0; x != w->w; ++x) {
				const int dx = left + w->x + x;
				if (dx >= 0 && dx < c.width && mask[i][size_t(y) * w->w + x]) c.pixels[size_t(dy) * c.pitch + dx] = scratch[size_t(y) * w->w + x];
			}
		}
		if (frames[i]) frames[i].draw(c, left + w->x, top + w->y);
		if (talk && speakers[i]) speakers[i].draw(c, left + w->x, top + w->y);
	}

	void button(Canvas& c, int id, const std::string& text, int action) {
		const GlueWidget* w = widget(id);
		if (!w) return;
		if (id == 13) {  // the projector: the data's caption (Commencer...) in the buttons' font, under its videos
			GlueWidget caption = *w;
			caption.y += 3;
			caption.h = 60;
			caption.flags = 0x2000000 | 0x200000 | 0x4000;
			glue.label(c, caption, text.empty() ? w->caption() : text, left, top, hot == action);
			return;
		}
		glue.label(c, *w, text.empty() ? w->caption() : text, left, top, hot == action);
	}
};

}  // namespace vita_campaign
