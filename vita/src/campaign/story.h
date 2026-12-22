#pragma once
// A campaign mission's story: port of NativeCampaign.java. The map (CHK) owns the
// briefing (MBRF triggers: texts, the four portraits, voices and their timing); during the
// mission the engine reports transmissions, texts and sounds (text_query 5), shown and
// heard from here. Included after native/runtime.cpp.
#include "../hud/art.h"
#include "saves.h"
#include <cstdlib>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace vita_campaign {

constexpr int kVoiceChannel = 62;  // the mixer channel of briefing and transmission voices

// Plays a recording of the mission on the voice channel; its length in ms, 0 if none.
inline int play_voice(int index) {
	const auto& b = mission_sound(index);
	if (b.empty()) return 0;
	const int id = naudio::add(b.data(), b.size());
	naudio::play(id, kVoiceChannel, 128, 0);
	std::lock_guard<std::mutex> lock(naudio::mutex);
	auto clip = naudio::clips.back();  // the voice keeps it
	naudio::clips.pop_back();
	return clip && clip->rate && clip->channels ? int(1000.0 * clip->pcm.size() / clip->channels / clip->rate) : 0;
}

// A sound effect of the mission (the Play WAV action), once at a time.
inline void play_effect(int index) {
	if (index <= 0 || naudio::effect_playing(index)) return;
	const auto& b = mission_sound(index);
	if (!b.empty()) naudio::play_effect(naudio::wav(b.data(), b.size()), index);
}

inline bool voice_playing() { return naudio::playing(kVoiceChannel); }

class Story {
public:
	struct Action {
		int type = 0, text = 0, sound = 0, duration = 0, slot = 0, adjustment = 0, unit = 0, modifier = 0;
	};

	std::vector<std::string> strings;  // [0] is empty, then the map's own strings
	std::vector<Action> actions;       // the briefing, in order
	std::string objectives, message, next;
	int portraits[4] = {-1, -1, -1, -1};  // unit types, -1: empty
	int talking = -1;                     // the slot speaking
	double remaining = 0;                 // ms before the next briefing action
	bool transmission = false;            // a briefing transmission is under way
	double transmission_position = 0, transmission_duration = 0;
	int spoken_length = 0;                // ms of its recording
	double message_duration = 0;
	int message_revision = 0;             // changes with every new text

	Story(const uint8_t* chk, size_t size, int player) {
		std::map<std::string, vita_art::Bytes> sections;  // the last one of a name counts
		for (size_t p = 0; p + 8 <= size;) {
			const uint32_t length = uint32_t(chk[p + 4]) | uint32_t(chk[p + 5]) << 8 | uint32_t(chk[p + 6]) << 16 | uint32_t(chk[p + 7]) << 24;
			const size_t n = std::min<size_t>(length, size - p - 8);  // a player's map may end inside its last section
			sections[std::string(reinterpret_cast<const char*>(chk + p), 4)].assign(chk + p + 8, chk + p + 8 + n);
			if (n < length) break;
			p += 8 + n;
		}
		strings.assign(1, "");
		if (sections.count("STR ")) {
			const auto table = vita_art::tbl(sections["STR "]);
			strings.insert(strings.end(), table.begin(), table.end());
		}
		const vita_art::Bytes& b = sections["MBRF"];
		const vita_art::Bytes& forces = sections["FORC"];
		for (size_t t = 0; t + 2400 <= b.size(); t += 2400) {
			// Players 0-11 (2372+), all players (17), forces (18-21).
			bool any = false;
			for (int j = 0; j != 27; ++j) any |= b[t + 2372 + j] != 0;
			const int force = player < int(forces.size()) ? forces[size_t(player)] & 3 : 0;
			if (any && !b[t + 2372 + size_t(player)] && !b[t + 2372 + 17] && !b[t + 2372 + 18 + size_t(force)]) continue;
			for (size_t p = t + 320; p < t + 2368; p += 32) {
				const int type = b[p + 26];
				if (type == 0) break;
				if (b[p + 28] & 2) continue;  // disabled
				Action a;
				a.type = type;
				a.text = int(vita_art::u32(b, p + 4));
				a.sound = int(vita_art::u32(b, p + 8));
				a.duration = int(vita_art::u32(b, p + 12));
				a.slot = int(vita_art::u32(b, p + 16));
				a.adjustment = int(vita_art::u32(b, p + 20));
				a.unit = vita_art::u16(b, p + 24);
				a.modifier = b[p + 27];
				actions.push_back(a);
				if (type == 4) objectives = text(a.text);
			}
		}
	}

	const std::string& text(int id) const {
		static const std::string none;
		return id > 0 && size_t(id) < strings.size() ? strings[size_t(id)] : none;
	}

	// The briefing from the start (also its Replay button).
	void replay() {
		index = 0;
		remaining = text_remaining = 0;
		talking = -1;
		for (int& p : portraits) p = -1;
		show("", 0);
		transmission = false;
		transmission_position = transmission_duration = 0;
		naudio::stop(kVoiceChannel);
	}

	void enter_mission() {
		index = actions.size();
		remaining = text_remaining = 0;
		message_until = 0;
		transmission = false;
		transmission_position = transmission_duration = 0;
		talking = -1;
		for (int& p : portraits) p = -1;
		mission_voice = mission_text = 0;
		pending.clear();
		messages.clear();
		show("", 0);
		naudio::stop(kVoiceChannel);
	}

	bool briefing_over() const { return index >= actions.size() && remaining <= 0 && !transmission; }

	// The briefing, `dt` ms later.
	void tick(double dt) {
		if (text_remaining > 0) {
			text_remaining -= dt;
			if (text_remaining <= 0) show("", 0);
		}
		if (transmission) {
			const double position = naudio::position_ms(kVoiceChannel);
			transmission_position = position >= 0 ? position : std::max(double(spoken_length), transmission_position + dt);
			remaining = transmission_duration - transmission_position;
		} else remaining -= dt;
		if (remaining > 0) return;
		if (transmission) {
			naudio::stop(kVoiceChannel);
			show("", 0);
		}
		transmission = false;
		talking = -1;
		for (int guard = 0; guard < 256 && index < actions.size(); ++guard) {
			const Action& a = actions[index++];
			const int slot = std::max(0, std::min(3, a.slot));
			switch (a.type) {
			case 1:  // wait
				remaining = a.duration;
				return;
			case 2:  // play WAV
				if (voice_playing()) {
					--index;
					return;
				}
				play_voice(a.sound);
				break;
			case 3:  // text message
				show(text(a.text), a.duration);
				text_remaining = a.duration;
				break;
			case 4:  // mission objectives
				objectives = text(a.text);
				break;
			case 5:  // show portrait
				portraits[slot] = a.unit;
				break;
			case 6:  // hide portrait
				portraits[slot] = -1;
				break;
			case 7:  // display speaking portrait
				talking = slot;
				remaining = a.duration;
				return;
			case 8: {  // transmission
				if (voice_playing()) {
					--index;
					return;
				}
				talking = slot;
				text_remaining = 0;
				const int length = a.sound == 0 ? 0 : play_voice(a.sound);
				const int base = length > 0 ? length : a.duration;
				remaining = base;
				if (a.modifier == 7) remaining = a.adjustment;
				else if (a.modifier == 8) remaining += a.adjustment;
				else if (a.modifier == 9) remaining -= a.adjustment;
				// A timer in the map may make the speech longer, never cut its recording.
				remaining = std::max(1.0, std::max(double(base), remaining));
				show(text(a.text), remaining);
				transmission = true;
				spoken_length = length;
				transmission_duration = remaining;
				transmission_position = 0;
				return;
			}
			}
		}
	}

	// The mission: what the engine reported since the last call. After the game steps.
	void poll() {
		const int frame = value_query(8, 0);
		const char* rows = text_query(5);
		for (const char* row = rows; *row;) {
			const char* end = strchr(row, '\n');
			if (!end) end = row + strlen(row);
			long f[5] = {};
			int n = 0;
			for (const char* p = row; n != 5 && p < end; ++n) {
				char* after = nullptr;
				f[n] = strtol(p, &after, 10);
				if (after == p) break;
				p = after < end && *after == '\t' ? after + 1 : end;
			}
			row = *end ? end + 1 : end;
			if (n < 5) continue;
			const int type = int(f[0]), id = int(f[1]), wav = int(f[2]), duration = int(f[3]), unit = int(f[4]);
			if (type == 41) {  // the next scenario
				next = text(id);
				for (auto& c : next) c = c == '\\' ? '/' : char(tolower(static_cast<unsigned char>(c)));
			}
			if (type == 8) play_effect(wav);
			if (type == 7) {  // transmission
				Action speech;
				speech.text = id;
				speech.sound = wav;
				speech.duration = duration;
				speech.unit = unit;
				// Triggers follow the game's speed and voices real time: a line waits
				// for the recording before it.
				if (wav > 0 && (voice_playing() || !pending.empty())) {
					if (pending.size() < 128) pending.push_back(speech);
				} else present(speech, frame);
			}
			if (type == 9) add_message(text(id), frame + std::max(duration, 6500) / 42.0);
		}
		if (!voice_playing() && !pending.empty()) {
			present(pending.front(), frame);
			pending.pop_front();
		}
		for (size_t i = messages.size(); i-- > 0;)
			if (frame > messages[i].second) {
				if (voice_playing() && messages[i].first == text(mission_text)) continue;
				messages.erase(messages.begin() + long(i));
			}
		message.clear();
		for (auto& m : messages) message += (message.empty() ? "" : "\n") + m.first;
		if (frame > message_until && !voice_playing()) talking = -1;
		const int goals = atoi(text_query(6));  // its first field: the objectives' string
		if (goals > 0) objectives = text(goals);
	}

	// The mission's story in a saved game (NativeCampaign.save): what it shows, says and
	// waits for. The voice under way goes on from where it was.
	std::vector<uint8_t> save() const {
		SaveWriter w;
		w.str(objectives);
		w.str(next);
		w.i32(talking);
		w.f64(message_until);
		for (int p : portraits) w.i32(p);
		w.u32(uint32_t(messages.size()));
		for (auto& m : messages) {
			w.str(m.first);
			w.f64(m.second);
		}
		w.i32(mission_voice);
		w.i32(mission_text);
		w.f64(voice_playing() ? naudio::position_ms(kVoiceChannel) : -1.0);
		w.u32(uint32_t(pending.size()));
		for (auto& a : pending) {
			w.i32(a.text);
			w.i32(a.sound);
			w.i32(a.duration);
			w.i32(a.unit);
		}
		return w.bytes;
	}

	// After the engine's snapshot is restored.
	void restore(const std::vector<uint8_t>& bytes) {
		enter_mission();
		SaveReader r(bytes.data(), bytes.size());
		objectives = r.str();
		next = r.str();
		talking = r.i32();
		message_until = r.f64();
		for (int& p : portraits) p = r.i32();
		if (talking < -1 || talking > 3) throw std::runtime_error(vita_text::tr("Damaged saved game"));
		const uint32_t lines = r.u32();
		if (lines > 8) throw std::runtime_error(vita_text::tr("Damaged saved game"));
		for (uint32_t i = 0; i != lines; ++i) {
			std::string line = r.str();
			messages.emplace_back(std::move(line), r.f64());
		}
		mission_voice = r.i32();
		mission_text = r.i32();
		const double position = r.f64();
		const uint32_t waiting = r.u32();
		if (waiting > 128) throw std::runtime_error(vita_text::tr("Damaged saved game"));
		for (uint32_t i = 0; i != waiting; ++i) {
			Action a;
			a.text = r.i32();
			a.sound = r.i32();
			a.duration = r.i32();
			a.unit = r.i32();
			pending.push_back(a);
		}
		if (mission_voice > 0 && position >= 0 && play_voice(mission_voice) > 0) {
			std::lock_guard<std::mutex> lock(naudio::mutex);
			auto& voice = naudio::voices[kVoiceChannel];
			if (voice.clip && voice.clip->channels)
				voice.position = std::min(double(voice.clip->pcm.size() / size_t(voice.clip->channels)), position * voice.clip->rate / 1000);
		}
		message.clear();
		for (auto& m : messages) message += (message.empty() ? "" : "\n") + m.first;
	}

	// In the mission: the unit type on the console's monitor, -1 for none.
	int speaker() const { return talking >= 0 ? portraits[talking] : -1; }

private:
	size_t index = 0;
	double text_remaining = 0, message_until = 0;
	int mission_voice = 0, mission_text = 0;
	std::vector<std::pair<std::string, double>> messages;  // with their last frame
	std::deque<Action> pending;  // transmissions waiting for the voice before them

	void show(const std::string& value, double duration) {
		message = value;
		message_duration = duration;
		++message_revision;
	}

	void add_message(const std::string& value, double until) {
		if (value.empty()) return;
		messages.emplace_back(value, until);
		if (messages.size() > 8) messages.erase(messages.begin());
	}

	void present(const Action& a, int frame) {
		int length = 0;
		if (a.sound > 0) {
			mission_voice = a.sound;
			mission_text = a.text;
			length = play_voice(a.sound);
		}
		portraits[0] = a.unit;
		talking = 0;
		const int duration = std::max(length, std::max(0, a.duration));
		add_message(text(a.text), frame + std::max(duration, 6500) / 42.0);
		message_until = frame + std::max(duration, 3000) / 42.0;
	}
};

}  // namespace vita_campaign
