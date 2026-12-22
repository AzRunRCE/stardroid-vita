#pragma once
// The music's tracks read from an archive: music.mpq (vita/music_mpq.py), else a CD's own
// (its INSTALL.EXE, StarCraft.mpq or BroodWar.mpq). Included after native/runtime.cpp.
// The archive slot kMusicSlot belongs to the music thread alone.
#include "music.h"
#include <array>

namespace vita_music {

constexpr int kMusicSlot = 8;

// A track of the archive in kMusicSlot, decompressed sector by sector where it is read.
class ArchiveTrack final : public Source {
	using Reader = decltype(std::declval<NativeMPQ&>().mpq.open(bwgame::a_string()));
	Reader file;

public:
	ArchiveTrack(NativeMPQ& archive, const std::string& name) : file(archive.mpq.open(name.c_str())) {}
	size_t size() const override { return file.be.size; }
	void read(uint8_t* out, size_t offset, size_t n) override {
		if (offset > file.be.size || n > file.be.size - offset) throw std::runtime_error("Music read outside the track");
		file.file_position = offset;
		file.get_bytes(out, n);
	}
};

// The archives that may hold the music, "" when absent: music.mpq, StarCraft's CD, Brood War's.
using Archives = std::array<std::string, 3>;

// Where to look for a track, in order: an archive and the track's name there. The expansion's
// own tracks (music_mpq.py puts them under broodwar\) and its CD come first.
inline std::vector<std::pair<std::string, std::string>> places(const std::string& name, bool expansion, const Archives& a) {
	std::vector<std::pair<std::string, std::string>> out;
	if (expansion) out.emplace_back(a[0], "broodwar\\" + name);
	out.emplace_back(a[0], name);
	out.emplace_back(a[expansion ? 2 : 1], name);
	out.emplace_back(a[expansion ? 1 : 2], name);
	return out;
}

// Opens tracks from the archives where() gives (asked for each track: the player may add them).
inline Opener archive_opener(std::function<Archives()> where) {
	auto opened = std::make_shared<std::string>();
	return [where, opened](const std::string& name, bool expansion) -> std::unique_ptr<Source> {
		std::string error;
		for (const auto& place : places(name, expansion, where())) {
			if (place.first.empty()) continue;
			try {
				if (*opened != place.first) {
					opened->clear();
					open_archive(kMusicSlot, place.first);
					*opened = place.first;
				}
				NativeMPQ* archive = readers[kMusicSlot].get();
				if (archive && archive->mpq.file_exists(place.second.c_str()))
					return std::unique_ptr<Source>(new ArchiveTrack(*archive, place.second));
			} catch (const std::exception& e) {
				error = place.first + ": " + e.what();  // a damaged archive: the next one
			}
		}
		if (!error.empty()) throw std::runtime_error(error);
		return nullptr;
	};
}

}  // namespace vita_music
