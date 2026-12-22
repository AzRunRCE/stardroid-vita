// PC test of the Vita music (vita/src/music.h): tracks streamed from music.mpq, as the
// console's audio thread mixes them.
//   music_test MUSIC_MPQ [STARCRAFT_CD BROODWAR_CD]
// MUSIC_MPQ: built by vita/music_mpq.py. The CDs' archives (INSTALL.EXE): the same tracks
// read from them when music.mpq is absent.
#include "../../native/runtime.cpp"
#include "../src/music_archive.h"
#include <chrono>
#include <cmath>
#include <thread>

using namespace vita_music;

static int failures = 0;
static std::mutex log_mutex;
static std::vector<std::string> said;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

static std::vector<uint8_t> decoded(const std::string& name) {
	const auto data = read_asset(7, name);
	return std::vector<uint8_t>(data.begin(), data.end());
}

// A whole track in memory, as a Source.
struct Whole final : Source {
	std::vector<uint8_t> bytes;
	size_t size() const override { return bytes.size(); }
	void read(uint8_t* out, size_t offset, size_t n) override { memcpy(out, bytes.data() + offset, n); }
};

static size_t frames_of(const std::string& name) {
	Whole w;
	w.bytes = decoded(name);
	const Format f = read_format(w);
	return f.size / size_t(f.channels * f.bits / 8);
}

// The audio thread: blocks of 128 frames at rate until done() or the time runs out.
template<typename Done>
static bool mix_until(Player& player, int rate, Done done, double seconds = 30, std::vector<int16_t>* kept = nullptr, float volume = 1) {
	std::vector<int16_t> block(128 * 2);
	const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
	while (!done()) {
		if (std::chrono::steady_clock::now() > end) return false;
		std::fill(block.begin(), block.end(), 0);
		const int made = player.mix(block.data(), 128, rate, volume);
		if (made < 128) std::this_thread::sleep_for(std::chrono::milliseconds(1));  // let it read ahead
		if (kept) kept->insert(kept->end(), block.begin(), block.begin() + made * 2);
	}
	return true;
}

static bool playlists_ok() {
	using List = std::vector<std::string>;
	return title_tracks() == List{"music\\title.wav"} && ready_room(2) == List{"music\\prdyroom.wav"}
		&& battle(0) == List{"music\\zerg1.wav", "music\\zerg2.wav", "music\\zerg3.wav"}
		&& ending(1, true) == List{"music\\tvict.wav"} && ending(2, false) == List{"music\\pdefeat.wav"};
}

int main(int argc, char** argv) {
	if (argc < 2) {
		printf("music_test MUSIC_MPQ [STARCRAFT_CD BROODWAR_CD]\n");
		return 2;
	}
	const std::string music = argv[1];
	try {
		open_archive(7, music);  // the test's own reader, beside the music thread's slot
		const Archives in_mpq = {music, "", ""};

		// ---- the archive: every track decodes, 22 kHz 16-bit stereo
		{
			int good = 0;
			const char* races[3] = {"terran", "protoss", "zerg"};
			std::vector<std::string> names;
			for (auto* r : races) for (int n = 1; n <= 3; ++n) names.push_back(track(r + std::to_string(n)));
			for (auto* n : {"trdyroom", "prdyroom", "zrdyroom", "tvict", "pvict", "zvict", "tdefeat", "pdefeat", "zdefeat", "title"}) names.push_back(track(n));
			for (auto* r : races) names.push_back("broodwar\\" + track(r + std::string("1")));
			for (const auto& n : names) {
				Whole w;
				w.bytes = decoded(n);
				const Format f = read_format(w);
				good += f.rate == 22050 && f.channels == 2 && f.bits == 16 && f.size + f.data <= w.bytes.size();
			}
			check(good == 22, "music.mpq: " + std::to_string(good) + " of 22 tracks decode, 22 kHz 16-bit stereo");
		}

		// ---- the places: Brood War's own first theme for the expansion, the others shared
		{
			Opener open = archive_opener([&] { return in_mpq; });
			const size_t sc = open(track("terran1"), false)->size(), bw = open(track("terran1"), true)->size();
			const size_t shared = open(track("protoss2"), true)->size();
			check(sc == 26226476 && bw == 47012136 && shared == 26042408, "Brood War's terran1 for the expansion, protoss2 shared");
			check(open("music\\nothere.wav", false) == nullptr, "an absent track opens nothing");
		}

		// ---- streamed in pieces: the same bytes as decoded whole, wherever the reads start
		{
			Opener open = archive_opener([&] { return in_mpq; });
			for (const char* name : {"zdefeat", "title"}) {
				const auto whole = decoded(track(name));
				auto source = open(track(name), false);
				std::vector<uint8_t> piece(40000);
				bool same = source->size() == whole.size();
				size_t at = 0;
				for (int i = 0; same && at < whole.size(); ++i) {
					const size_t n = std::min(whole.size() - at, size_t(i % 3 == 0 ? 16384 : i % 3 == 1 ? 7777 : 39999));
					source->read(piece.data(), at, n);
					same = !memcmp(piece.data(), whole.data() + at, n);
					at += n;
				}
				for (size_t back : {size_t(3), whole.size() / 2, size_t(1000)}) {  // backwards, mid-sector
					const size_t n = std::min<size_t>(5000, whole.size() - back);
					source->read(piece.data(), back, n);
					same = same && !memcmp(piece.data(), whole.data() + back, n);
				}
				check(same, std::string("streamed ") + name + ": " + std::to_string(whole.size()) + " bytes as decoded whole");
			}
		}

		Player player(archive_opener([&] { return in_mpq; }), [](const std::string& text) {
			std::lock_guard<std::mutex> lock(log_mutex);
			said.push_back(text);
		});
		const auto heard = [](const std::string& text) {
			std::lock_guard<std::mutex> lock(log_mutex);
			return std::find(said.begin(), said.end(), text) != said.end();
		};

		// ---- played at its own rate: the samples, unchanged, then the end
		{
			const auto whole = decoded(track("zdefeat"));
			Whole w;
			w.bytes = whole;
			const Format f = read_format(w);
			player.play({track("zdefeat")}, false, false);
			std::vector<int16_t> out;
			const auto start = std::chrono::steady_clock::now();
			const bool ended = mix_until(player, 22050, [&] { return player.finished(); }, 30, &out);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			const size_t frames = f.size / 4;
			bool same = out.size() >= (frames - 1) * 2;
			for (size_t i = 0; same && i != (frames - 1) * 2; ++i)
				same = out[i] == int16_t(whole[f.data + i * 2] | whole[f.data + i * 2 + 1] << 8);
			check(ended && same && player.played() == frames - 1, "zdefeat at 22 kHz: " + std::to_string(frames - 1) + " frames as decoded, then the end ("
				+ std::to_string(int(ms)) + " ms)");
			check(heard("MUSIC " + track("zdefeat")), "the log names the track");
		}

		// ---- at the console's 48 kHz: the next track follows without a gap
		{
			const size_t a = frames_of(track("zvict")), b = frames_of(track("pvict"));
			player.play({track("zvict"), track("pvict")}, false, false);
			std::vector<int16_t> out;
			bool second = false;
			const bool ended = mix_until(player, 48000, [&] {
				second = second || player.current() == track("pvict");
				return player.finished();
			}, 60, &out);
			double sum = 0;
			for (auto v : out) sum += double(v) * v;
			const double rms = out.empty() ? 0 : std::sqrt(sum / double(out.size()));
			const size_t expected = size_t(double(a + b - 1) * 48000 / 22050);
			check(ended && second && player.played() == a + b - 1, "zvict then pvict: " + std::to_string(player.played()) + " frames of " + std::to_string(a + b));
			check(out.size() / 2 >= expected - 256 && out.size() / 2 <= expected + 256 && rms > 300,
				"48 kHz: " + std::to_string(out.size() / 2) + " frames out for " + std::to_string(expected) + ", rms " + std::to_string(int(rms)));
		}

		// ---- a list again and again; the same request goes on; another one starts over
		{
			const size_t frames = frames_of(track("zdefeat"));
			player.play({track("zdefeat")}, false, true);
			const bool looped = mix_until(player, 48000, [&] { return player.played() > frames + 22050; });
			check(looped && !player.finished(), "repeat: zdefeat starts again");
			const size_t before = player.played();
			player.play({track("zdefeat")}, false, true);
			mix_until(player, 48000, [&] { return player.played() > before + 1000; }, 5);
			check(player.played() > before, "the same request goes on where it was");
			player.play(battle(1), false, true);
			const bool switched = mix_until(player, 48000, [&] { return player.current() == track("terran1") && player.played() > 0; }, 5);
			check(switched && player.played() < 22050 * 2, "a new request starts its first track: " + player.current());
		}

		// ---- an absent track is passed; stop is silence
		{
			player.play({"music\\nothere.wav", track("zdefeat")}, false, false);
			const bool next = mix_until(player, 48000, [&] { return player.current() == track("zdefeat"); }, 5);
			check(next && heard("MUSIC music\\nothere.wav: absent"), "an absent track is logged and passed");
			player.stop();
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			std::vector<int16_t> block(128 * 2, 0);
			for (int i = 0; i != 50; ++i) player.mix(block.data(), 128, 48000, 1);
			check(std::all_of(block.begin(), block.end(), [](int16_t v) { return v == 0; }) && player.finished(), "stop: silence");
		}

		// ---- the mix adds to the sounds and clamps
		{
			player.play({track("title")}, false, true);
			mix_until(player, 48000, [&] { return player.played() > 22050 * 3; }, 10);
			std::vector<int16_t> block(128 * 2, 32000);
			const int made = player.mix(block.data(), 128, 48000, 1);
			const bool changed = std::any_of(block.begin(), block.end(), [](int16_t v) { return v != 32000; });
			const bool clamped = std::any_of(block.begin(), block.end(), [](int16_t v) { return v == 32767; });
			check(made == 128 && changed && clamped, "the music is added to the sounds, clamped");
			player.stop();
		}

		// ---- without music.mpq: the CDs' archives
		if (argc >= 4) {
			Opener open = archive_opener([&] { return Archives{"", argv[2], argv[3]}; });
			check(open(track("terran1"), true)->size() == 47012136 && open(track("terran1"), false)->size() == 26226476,
				"from the CDs: each CD's own terran1");
			Opener only_bw = archive_opener([&] { return Archives{"", "", argv[3]}; });
			check(only_bw(track("tvict"), false)->size() == 4235532, "Brood War's CD alone serves StarCraft's tracks");
		}
		check(playlists_ok(), "playlists: title, briefing rooms, games and endings by race");
	} catch (const std::exception& e) {
		printf("ERROR %s\n", e.what());
		return 1;
	}
	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
