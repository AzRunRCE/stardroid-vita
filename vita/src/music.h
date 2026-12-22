#pragma once
// The music: the original tracks (music\*.wav: 22 kHz 16-bit PCM, 2 to 47 MB each unpacked)
// read while they play, a few seconds ahead, by a thread of their own. Decoded whole like the
// sounds (floats), a track would take up to 94 MB. The audio thread adds the music to the mix;
// it goes on while the game is paused, as in the original.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <stdexcept>
#include <string>
#include <vector>

namespace vita_music {

// A track file read in pieces.
struct Source {
	virtual ~Source() = default;
	virtual size_t size() const = 0;
	virtual void read(uint8_t* out, size_t offset, size_t n) = 0;  // throws on damaged data
};

// Opens a track (music\terran1.wav...), Brood War's own when expansion; nullptr if absent.
// Called by the music thread only, the previous source closed first.
using Opener = std::function<std::unique_ptr<Source>(const std::string& name, bool expansion)>;

// The original's music, by the player's race (0 Zerg, 1 Terran, 2 Protoss).
inline std::string track(const std::string& name) { return "music\\" + name + ".wav"; }
inline const char* race_name(int race) { return race == 0 ? "zerg" : race == 2 ? "protoss" : "terran"; }
inline std::string race_letter(int race) { return race == 0 ? "z" : race == 2 ? "p" : "t"; }
inline std::vector<std::string> title_tracks() { return {track("title")}; }
// The briefing room.
inline std::vector<std::string> ready_room(int race) { return {track(race_letter(race) + "rdyroom")}; }
// A game: the race's three themes in turn, again and again.
inline std::vector<std::string> battle(int race) {
	std::vector<std::string> out;
	for (int n = 1; n <= 3; ++n) out.push_back(track(race_name(race) + std::to_string(n)));
	return out;
}
// The end of a game, once.
inline std::vector<std::string> ending(int race, bool victory) {
	return {track(race_letter(race) + (victory ? "vict" : "defeat"))};
}

// Where the samples of a PCM WAV are.
struct Format {
	int rate = 0, channels = 0, bits = 0;
	size_t data = 0, size = 0;  // offset and bytes of the samples
};

inline Format read_format(Source& source) {
	auto u16 = [](const uint8_t* p) { return unsigned(p[0] | p[1] << 8); };
	auto u32 = [](const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); };
	uint8_t head[12];
	if (source.size() < 44) throw std::runtime_error("Invalid WAV");
	source.read(head, 0, 12);
	if (memcmp(head, "RIFF", 4) || memcmp(head + 8, "WAVE", 4)) throw std::runtime_error("Invalid WAV");
	Format f;
	unsigned format = 0;
	for (size_t at = 12; at + 8 <= source.size();) {
		uint8_t chunk[24];
		source.read(chunk, at, 8);
		const size_t n = u32(chunk + 4);
		if (n > source.size() - at - 8) throw std::runtime_error("Truncated WAV");
		if (!memcmp(chunk, "fmt ", 4) && n >= 16) {
			source.read(chunk + 8, at + 8, 16);
			format = u16(chunk + 8);
			f.channels = int(u16(chunk + 10));
			f.rate = int(u32(chunk + 12));
			f.bits = int(u16(chunk + 22));
		} else if (!memcmp(chunk, "data", 4)) {
			f.data = at + 8;
			f.size = n;
			break;
		}
		at += 8 + n + (n & 1);
	}
	if (format != 1 || (f.bits != 8 && f.bits != 16) || f.channels < 1 || f.channels > 2 || f.rate < 4000 || f.rate > 96000 || !f.data)
		throw std::runtime_error("Unsupported music WAV");
	f.size -= f.size % size_t(f.channels * f.bits / 8);
	return f;
}

class Player {
public:
	static constexpr int kAhead = 4;  // seconds read ahead at 22 kHz

	// started: called first by the music thread (its cores, its priority).
	explicit Player(Opener opener, std::function<void(const std::string&)> log = nullptr, std::function<void()> started = nullptr)
		: opener(std::move(opener)), log(std::move(log)), started(std::move(started)), ring(size_t(22050) * kAhead * 2) {
		pthread_attr_t attributes;  // the archive reader's decompression wants more than a default stack
		pthread_attr_init(&attributes);
		pthread_attr_setstacksize(&attributes, 256 * 1024);
		const int failed = pthread_create(&thread, &attributes, entry, this);
		pthread_attr_destroy(&attributes);
		if (failed) throw std::runtime_error("No music thread");
	}

	~Player() {
		{
			std::lock_guard<std::mutex> lock(mutex);
			quit = true;
		}
		wake.notify_all();
		pthread_join(thread, nullptr);
	}

	// Plays the tracks in turn; again from the first when repeat. The same request as the one
	// playing changes nothing (the menu's title goes on from screen to screen).
	void play(const std::vector<std::string>& tracks, bool expansion, bool repeat) {
		{
			std::lock_guard<std::mutex> lock(mutex);
			if (tracks == request.tracks && expansion == request.expansion && repeat == request.repeat && !ended) return;
			request = Request{tracks, expansion, repeat};
			++generation;
			ended = tracks.empty();
		}
		wake.notify_all();
	}

	void stop() { play({}, false, false); }

	// Adds the music to frames of stereo output at rate (the audio thread). Returns the frames
	// it reached: fewer when the reading falls behind (the rest is left as it was).
	int mix(int16_t* out, int frames, int rate, float volume) {
		std::lock_guard<std::mutex> lock(ring_mutex);
		if (ring_generation != generation.load() || !source_rate) return 0;
		const double step = double(source_rate) / rate;
		const size_t capacity = ring.size() / 2;
		int i = 0;
		for (; i < frames && filled >= 2; ++i) {
			const size_t a = read_at, b = (read_at + 1) % capacity;
			const float f = float(fraction);
			for (int k = 0; k != 2; ++k) {
				const float v = (ring[a * 2 + k] * (1 - f) + ring[b * 2 + k] * f) * volume;
				out[i * 2 + k] = int16_t(std::max(-32768.f, std::min(32767.f, out[i * 2 + k] + v)));
			}
			fraction += step;
			while (fraction >= 1 && filled >= 2) {
				fraction -= 1;
				read_at = (read_at + 1) % capacity;
				--filled;
				++consumed;
			}
		}
		if (filled < capacity / 2) wake.notify_all();
		return i;
	}

	// The track being read, for the log and the tests ("" when none).
	std::string current() {
		std::lock_guard<std::mutex> lock(mutex);
		return playing;
	}

	// The frames of the tracks played since the last request (the tests).
	size_t played() {
		std::lock_guard<std::mutex> lock(ring_mutex);
		return consumed;
	}

	// True once tracks without repeat have all been played out.
	bool finished() {
		std::lock_guard<std::mutex> lock(mutex);
		std::lock_guard<std::mutex> ring_lock(ring_mutex);
		return ended && filled < 2;
	}

private:
	struct Request {
		std::vector<std::string> tracks;
		bool expansion = false, repeat = false;
	};

	void say(const std::string& text) {
		if (log) log(text);
	}

	static void* entry(void* self) {
		auto* player = static_cast<Player*>(self);
		if (player->started) player->started();
		player->run();
		return nullptr;
	}

	void run() {
		std::unique_ptr<Source> source;
		Format format;
		size_t position = 0, index = 0;
		unsigned seen = 0;
		Request now;
		std::vector<uint8_t> chunk(16384);
		std::vector<int16_t> frames;
		int failures = 0;
		while (true) {
			{
				std::unique_lock<std::mutex> lock(mutex);
				wake.wait_for(lock, std::chrono::milliseconds(200), [&] {
					return quit || seen != generation.load() || (source && room() >= chunk.size()) || (!source && !ended);
				});
				if (quit) return;
				if (seen != generation.load()) {
					seen = generation.load();
					now = request;
					index = 0;
					failures = 0;
					source.reset();
					playing.clear();
					std::lock_guard<std::mutex> ring_lock(ring_mutex);
					read_at = filled = consumed = 0;
					fraction = 0;
					source_rate = 0;
					ring_generation = seen;
				}
				if (ended && !source) continue;
			}
			if (!source) {
				if (now.tracks.empty() || failures >= int(now.tracks.size())) {
					std::lock_guard<std::mutex> lock(mutex);
					if (seen == generation.load()) ended = true;
					continue;
				}
				const std::string& name = now.tracks[index];
				try {
					source = opener(name, now.expansion);
					if (!source) throw std::runtime_error("absent");
					format = read_format(*source);
					position = 0;
					failures = 0;
					say("MUSIC " + name);
					std::lock_guard<std::mutex> lock(mutex);
					playing = name;
				} catch (const std::exception& error) {
					source.reset();
					say("MUSIC " + name + ": " + error.what());
					++failures;
					if (!advance(index, now)) {
						std::lock_guard<std::mutex> lock(mutex);
						if (seen == generation.load()) ended = true;
					}
					continue;
				}
			}
			if (room() < chunk.size()) continue;
			const size_t frame_bytes = size_t(format.channels * format.bits / 8);
			const size_t n = std::min(format.size - position, chunk.size() / 4 * frame_bytes);
			try {
				source->read(chunk.data(), format.data + position, n);
			} catch (const std::exception& error) {
				say("MUSIC " + now.tracks[index] + ": " + error.what());
				position = format.size;
			}
			const size_t count = n / frame_bytes;
			frames.resize(count * 2);
			for (size_t i = 0; i != count; ++i)
				for (int k = 0; k != 2; ++k) {
					const size_t at = i * frame_bytes + size_t(std::min(k, format.channels - 1) * format.bits / 8);
					frames[i * 2 + k] = format.bits == 16 ? int16_t(chunk[at] | chunk[at + 1] << 8) : int16_t((chunk[at] - 128) << 8);
				}
			push(frames, format.rate, seen);
			position += n;
			if (position >= format.size) {
				source.reset();
				std::lock_guard<std::mutex> lock(mutex);
				playing.clear();
				if (!advance(index, now) && seen == generation.load()) ended = true;
			}
		}
	}

	// The next track; false when the list is over.
	static bool advance(size_t& index, const Request& now) {
		if (++index < now.tracks.size()) return true;
		index = 0;
		return now.repeat;
	}

	size_t room() {
		std::lock_guard<std::mutex> lock(ring_mutex);
		return (ring.size() / 2 - filled) * 4;  // in bytes of 16-bit stereo
	}

	void push(const std::vector<int16_t>& frames, int rate, unsigned of) {
		std::lock_guard<std::mutex> lock(ring_mutex);
		if (of != ring_generation) return;
		source_rate = rate;
		const size_t capacity = ring.size() / 2;
		for (size_t i = 0; i * 2 < frames.size() && filled < capacity; ++i) {
			const size_t at = (read_at + filled) % capacity;
			ring[at * 2] = frames[i * 2];
			ring[at * 2 + 1] = frames[i * 2 + 1];
			++filled;
		}
	}

	Opener opener;
	std::function<void(const std::string&)> log;
	std::function<void()> started;
	pthread_t thread;
	std::mutex mutex;  // the request
	std::condition_variable_any wake;
	Request request;
	std::atomic<unsigned> generation{0};
	bool quit = false, ended = true;
	std::string playing;

	std::mutex ring_mutex;  // the samples read ahead
	std::vector<int16_t> ring;
	size_t read_at = 0, filled = 0, consumed = 0;
	double fraction = 0;
	int source_rate = 0;
	unsigned ring_generation = 0;
};

}  // namespace vita_music
