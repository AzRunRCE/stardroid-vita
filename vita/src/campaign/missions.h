#pragma once
// The campaign's missions (vita_missions.h, made by prepare.py from missions.json), their
// six episodes, and the missions won, kept in a text file, one id per line. Like on
// Android every mission can be played; those won are ticked.
#include "vita_missions.h"
#include <cstdio>
#include <set>
#include <string>
#include <vector>

namespace vita_campaign {

using vita_missions::Mission;

inline const Mission* find_mission(int code) {
	for (const Mission& m : vita_missions::kMissions)
		if (m.code == code) return &m;
	return nullptr;
}

struct Episode {
	const char* name;  // the menu's own words
	bool expansion;
	int race;          // campaign race: 0 Zerg, 1 Terran, 2 Protoss
};

inline const Episode kEpisodes[] = {
	{"Episode I : Terran", false, 1},
	{"Episode II : Zerg", false, 0},
	{"Episode III : Protoss", false, 2},
	{"Episode IV : Protoss", true, 2},
	{"Episode V : Terran", true, 1},
	{"Episode VI : Zerg", true, 0},
};

// The missions of an episode that the menu lists, in order (alternative maps are hidden:
// they are reached by the mission before them).
inline std::vector<const Mission*> episode_missions(const Episode& e) {
	std::vector<const Mission*> out;
	for (const Mission& m : vita_missions::kMissions)
		if (m.expansion == e.expansion && m.campaign_race == e.race && !m.hidden) out.push_back(&m);
	return out;
}

// After a victory: the scenario the map named (Set Next Scenario), else the next in order.
inline const Mission* next_mission(const Mission& current, const std::string& next_name) {
	std::string base = next_name.substr(next_name.find_last_of('/') + 1);
	for (const char* ext : {".scm", ".scx"})
		if (base.size() > 4 && base.compare(base.size() - 4, 4, ext) == 0) base.resize(base.size() - 4);
	if (!base.empty())
		for (const Mission& m : vita_missions::kMissions) {
			std::string prefix = m.prefix;
			if (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
			if (m.expansion == current.expansion && m.code != current.code && prefix.substr(prefix.find_last_of('/') + 1) == base) return &m;
		}
	return current.next ? find_mission(current.next) : nullptr;
}

class Progress {
	std::string path;
	std::set<std::string> won;

public:
	explicit Progress(std::string file) : path(std::move(file)) {
		if (FILE* f = fopen(path.c_str(), "r")) {
			char line[64];
			while (fgets(line, sizeof line, f)) {
				std::string id = line;
				while (!id.empty() && (id.back() == '\n' || id.back() == '\r' || id.back() == ' ')) id.pop_back();
				for (const Mission& m : vita_missions::kMissions)
					if (id == m.id) won.insert(id);
			}
			fclose(f);
		}
	}

	bool completed(const Mission& m) const { return won.count(m.id) != 0; }

	void complete(const Mission& m) {
		if (!won.insert(m.id).second) return;
		const std::string temporary = path + ".new";
		FILE* f = fopen(temporary.c_str(), "w");
		if (!f) return;
		for (const auto& id : won) fprintf(f, "%s\n", id.c_str());
		const bool written = fclose(f) == 0;
		if (written) {
			remove(path.c_str());
			rename(temporary.c_str(), path.c_str());
		}
	}

	int count(const Episode& e) const {
		int n = 0;
		for (const Mission* m : episode_missions(e)) n += completed(*m);
		return n;
	}
};

}  // namespace vita_campaign
