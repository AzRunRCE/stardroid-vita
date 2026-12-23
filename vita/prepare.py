#!/usr/bin/env python3
"""Prepare the shared engine, then apply the few fixes the Vita toolchain needs.

prepare_native.py rewrites native-engine/ from the pinned sources on every run,
so the fixes below are always applied to a known state.
"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UTIL = 'native-engine/util.h'
UI = 'native-engine/ui/ui.h'


def read(path):
    # prepare_native.py writes CRLF on Windows; the edits below use LF everywhere.
    return (ROOT / path).read_bytes().decode('utf-8').replace('\r\n', '\n')


def write(path, text):
    (ROOT / path).write_bytes(text.encode('utf-8'))


def replace(path, old, new):
    text = read(path)
    if text.count(old) != 1:
        raise SystemExit('%s: expected exactly one match for %r, found %d'
                         % (path, old, text.count(old)))
    write(path, text.replace(old, new))


def replace_between(path, start, end, new):
    """Replace from `start` up to, not including, the next `end`."""
    text = read(path)
    if text.count(start) != 1:
        raise SystemExit('%s: expected exactly one match for %r, found %d'
                         % (path, start, text.count(start)))
    begin = text.index(start)
    write(path, text[:begin] + new + text[text.index(end, begin):])


def fix_integer_widths():
    # newlib/ARM makes the 8-bit "fast" types 32 bits wide; every platform the
    # engine was validated on keeps them at 8. The fixed-point simulation types
    # are built on these aliases, so use the exact width instead.
    replace(UTIL, 'std::conditional<bits <= 8, std::int_fast8_t,',
            'std::conditional<bits <= 8, std::int8_t,')
    replace(UTIL, 'std::conditional<bits <= 8, std::uint_fast8_t,',
            'std::conditional<bits <= 8, std::uint8_t,')


def stop_full_sound_blocks():
    # The English CD's briefing of "The New Dominion" (Zerg 3) has a voice whose compressed
    # block holds more samples than the block has room for. The original's decoder stops
    # there, with the block complete; the engine refused the file, and the mission with it.
    path = 'native-engine/data_loading.h'
    text = read(path)
    old = 'if (output_size - out_pos < 2) error("decompress_adpcm: attempt to write past end");'
    if text.count(old) != 3:
        raise SystemExit('%s: expected three full-block checks, found %d' % (path, text.count(old)))
    write(path, text.replace(old, 'if (output_size - out_pos < 2) return out_pos;'))


def use_fast_drawing():
    """Route the per-pixel loops to vita/src/fast_draw.h."""
    write(UI, '#include "../../vita/src/fast_draw.h"\n' + read(UI))
    replace_between(UI, '\tif (offset_x == 0 && offset_y == 0 && width == 32 && height == 32) {\n\t\tdraw_tile<false>',
                    '}\n\n',
                    '\tvita_fast::draw_tile(img, megatile_index, dst, pitch, offset_x, offset_y, width, height);\n')
    replace_between(UI, '\t\tfor (int sy = 0; sy != (int)screen_height; ++sy) {\n\t\t\tint my = screen_pos.y + sy - 16;',
                    '\t}\n\n\t// Is a sprite\'s tile explored by fog_player?',
                    '''\t\tconst int black = vita_fast::uniform_level(dark);
\t\tvita_fast::parallel_rows((int)screen_height, 16, [&](int from, int to) {
\t\t\tfor (int sy = from; sy != to; ++sy) {
\t\t\t\tconst int my = screen_pos.y + sy - 16;           // tile centers sit at +16
\t\t\t\tconst int gy = std::max(0, std::min((my >> 5) - base_ty, gh - 2));
\t\t\t\tconst uint8_t* g0 = &fog_level_grid[(size_t)gy * gw];
\t\t\t\tvita_fast::fog_row(data + (size_t)sy * data_pitch, (int)screen_width, screen_pos.x - 16,
\t\t\t\t\tbase_tx, gw, g0, g0 + gw, my & 31, dark, black);
\t\t\t}
\t\t});
''')
    # Rows of tiles are independent as long as creep edges stay inside their tile.
    replace(UI, '''\tvoid draw_tiles(uint8_t* data, size_t data_pitch) {

\t\tauto screen_tile = screen_tile_bounds();

''', '''\tvoid draw_tiles(uint8_t* data, size_t data_pitch) {
\t\tconst auto bounds = screen_tile_bounds();
\t\tbool independent = true;
\t\tfor (auto& frame : tileset_img.creep_grp.frames)
\t\t\tif ((int)frame.offset.x < 0 || (int)frame.offset.y < 0
\t\t\t\t|| frame.offset.x + frame.size.x > 32 || frame.offset.y + frame.size.y > 32) independent = false;
\t\tif (!independent) return draw_tile_rows(data, data_pitch, bounds);
\t\tvita_fast::parallel((int)(bounds.to.y - bounds.from.y), [&](int row) {
\t\t\tauto one = bounds;
\t\t\tone.from.y += row;
\t\t\tone.to.y = one.from.y + 1;
\t\t\tdraw_tile_rows(data, data_pitch, one);
\t\t});
\t}

\tvoid draw_tile_rows(uint8_t* data, size_t data_pitch, rect_t<xy_t<size_t>> screen_tile) {

''')
    # The minimap read two tables and divided (in software on this CPU) per pixel.
    replace(UI, '\tvirtual void draw_minimap(uint8_t* data, size_t data_pitch) {\n',
            '''\ta_vector<uint8_t> minimap_tile_colors;   // one per megatile, for the current tileset
\ta_vector<uint16_t> minimap_columns;

\tvirtual void draw_minimap(uint8_t* data, size_t data_pitch) {
''')
    replace_between(UI, '\t\tsize_t pitch = data_pitch - mw;\n\t\tuint8_t fog_mask = ',
                    '\t\tfor (size_t i = 12; i != 0;) {\n\t\t\t--i;\n\t\t\tfor (unit_t* u : ptr(st.player_units[i])) {\n\t\t\t\tif (!unit_visble_on_minimap(u)) continue;',
                    '''\t\tif (minimap_tile_colors.size() != tileset_img.vx4.size()) {
\t\t\tminimap_tile_colors.clear();
\t\t\tfor (auto& megatile : tileset_img.vx4) {
\t\t\t\tconst size_t entry = megatile.images[0] / 2;
\t\t\t\tminimap_tile_colors.push_back(entry >= tileset_img.vr4.size() ? (uint8_t)0
\t\t\t\t\t: reinterpret_cast<const uint8_t*>(tileset_img.vr4[entry].bitmap.data())[55]);
\t\t\t}
\t\t}
\t\tminimap_columns.resize(mw);
\t\tfor (size_t x = 0; x != mw; ++x) minimap_columns[x] = (uint16_t)(x * tw / mw);
\t\tconst uint8_t fog_mask = fog_player >= 0 ? (uint8_t)(1 << fog_player) : 0;
\t\tconst uint8_t* dark = tileset_img.dark_pcx.data.data();
\t\tsize_t previous_ty = 0;
\t\tfor (size_t y = 0; y != mh; ++y, p += data_pitch) {
\t\t\tconst size_t ty = y * th / mh;
\t\t\tif (y != 0 && ty == previous_ty) {
\t\t\t\tmemcpy(p, p - data_pitch, mw);
\t\t\t\tcontinue;
\t\t\t}
\t\t\tprevious_ty = ty;
\t\t\tconst auto* row_tiles = &st.tiles[ty * tw];
\t\t\tconst auto* row_index = &st.tiles_mega_tile_index[ty * tw];
\t\t\tconst uint8_t* row_creep = &creep_random_tile_indices[ty * tw];
\t\t\tfor (size_t x = 0; x != mw; ++x) {
\t\t\t\tconst size_t tx = minimap_columns[x];
\t\t\t\tconst auto& tile = row_tiles[tx];
\t\t\t\tuint8_t out = (uint8_t)tileset_img.minimap_flat_color;
\t\t\t\tif (minimap_terrain) {
\t\t\t\t\tsize_t index = row_index[tx];
\t\t\t\t\tif (tile.flags & tile_t::flag_has_creep) index = game_st.cv5.at(1).mega_tile_index[row_creep[tx]];
\t\t\t\t\tout = minimap_tile_colors.at(index);
\t\t\t\t}
\t\t\t\tif (fog_player >= 0) {
\t\t\t\t\tconst int level = (tile.visible & fog_mask) == 0 ? 31 : (tile.explored & fog_mask) == 0 ? fog_level : 0;
\t\t\t\t\tout = dark[256 * level + out];
\t\t\t\t}
\t\t\t\tp[x] = out;
\t\t\t}
\t\t}

''')
    replace(UI, '\t\ttileset_img = all_tileset_img.at(game_st.tileset_index);\n',
            '\t\ttileset_img = all_tileset_img.at(game_st.tileset_index);\n\t\tminimap_tile_colors.clear();\n')
    # Tiles are opaque: clearing the canvas first only matters past the map edges.
    replace(UI, '\t\tmemset(data, 0, indexed_surface->pitch * indexed_surface->h);\n', '''\t\tconst auto covered = screen_tile_bounds();
\t\tif ((int)covered.to.x * 32 - screen_pos.x < (int)screen_width || (int)covered.to.y * 32 - screen_pos.y < (int)screen_height)
\t\t\tmemset(data, 0, indexed_surface->pitch * indexed_surface->h);
''')
    for call, name in (('draw_tiles(data, indexed_surface->pitch);', 'Tiles'),
                       ('draw_sprites(data, indexed_surface->pitch);', 'Sprites'),
                       ('if (fog_player >= 0) draw_fog(data, indexed_surface->pitch);', 'Fog'),
                       ('draw_callback(data, indexed_surface->pitch);', 'Overlays'),
                       ('\tdraw_minimap(data, indexed_surface->pitch);', 'Minimap')):
        replace(UI, '\t\t' + call + '\n',
                '\t\t' + '{ vita_fast::PassTimer timer(vita_fast::kPass' + name + '); ' + call.strip() + ' }\n')
    # The Vita host reads the indexed canvas itself, which saves three full-screen
    # RGBA passes. Off by default, so every other caller keeps its framebuffer.
    replace(UI, '\tvoid draw_image_queue() {\n',
            '\tbool host_reads_indexed = false;\n\n\tvoid draw_image_queue() {\n')
    replace(UI, '\t\trgba_surface->fill(0, 0, 0, 255);\n\t\tindexed_surface->blit(&*rgba_surface, 0, 0);\n',
            '\t\tif (host_reads_indexed) return;\n\n'
            '\t\trgba_surface->fill(0, 0, 0, 255);\n\t\tindexed_surface->blit(&*rgba_surface, 0, 0);\n')


def add_hud_hooks():
    """What vita/src/hud/hud.h needs from the engine: the minimap inside the console's
    128 pixel box, and wireframes in palette indices as well as RGBA."""
    replace(UI, '\tbool minimap_terrain = true;\n',
            '\tbool minimap_terrain = true;\n\tint minimap_box_x = -1, minimap_box_y = 0;  // the host\'s minimap box, if any\n')
    replace(UI, '\t\tint map_screen_x = 4;\n\t\tint map_screen_y = screen_height - 4 - minimap_height;\n',
            '\t\tint map_screen_x = minimap_box_x >= 0 ? minimap_box_x + (128 - (int)minimap_width) / 2 : 4;\n'
            '\t\tint map_screen_y = minimap_box_x >= 0 ? minimap_box_y + (128 - (int)minimap_height) / 2\n'
            '\t\t\t: (int)screen_height - 4 - (int)minimap_height;\n')
    sandbox = 'native-engine/web/sandbox.h'
    # The console only reads wire_indexed: it turns wire_rgba off (the tests still read it).
    replace(sandbox, '\ta_vector<uint8_t> wire_index, wire_rgba;\n',
            '\ta_vector<uint8_t> wire_index, wire_rgba;\n\ta_vector<uint8_t> wire_indexed;  // palette indices, 0 = clear\n'
            '\tbool wire_rgba_wanted = true;\n')
    replace(sandbox, '        wire_rgba.assign(box*box*4,0);\n',
            '        if(wire_rgba_wanted)wire_rgba.assign(box*box*4,0);\n        wire_indexed.assign(box*box,0);\n')
    replace(sandbox, '            uint8_t* o=&wire_rgba[p*4];\n',
            '            wire_indexed[p]=(uint8_t)palette;\n            if(!wire_rgba_wanted)continue;\n'
            '            uint8_t* o=&wire_rgba[p*4];\n')
    replace(sandbox, '\t\treturn wire_rgba.data();\n',
            '\t\treturn wire_rgba_wanted ? wire_rgba.data() : wire_indexed.data();\n')


def write_command_maps():
    """commands.json (Android's command card layout) as C++ tables for vita/src/hud/hud.h."""
    import json
    maps = json.loads((ROOT / 'app/src/main/assets/native/commands.json').read_text(encoding='utf-8'))

    def text(value):
        return json.dumps(str(value))  # plain ASCII names: also a valid C string

    out = ['// Generated by vita/prepare.py from app/src/main/assets/native/commands.json.',
           '#pragma once', 'namespace vita_commands {',
           'struct Named { const char* name; int value; };',
           'struct Numbered { int key; int value; };',
           'struct Training { int type, unit, slot; };',
           'struct Required { int key; const char* name; };']
    for name, key in (('kOrderIcons', 'orderIcons'), ('kSlots', 'slots')):
        out.append('inline const Named %s[] = {%s};' % (name, ', '.join(
            '{%s, %d}' % (text(k), v) for k, v in maps[key].items())))
    for name, key in (('kBuildSlots', 'buildSlots'), ('kUpgradeSlots', 'upgradeSlots'),
                      ('kResearchSlots', 'researchSlots'), ('kRequirementUnits', 'requirementUnits')):
        out.append('inline const Numbered %s[] = {%s};' % (name, ', '.join(
            '{%d, %d}' % (int(k), v) for k, v in maps[key].items())))
    out.append('inline const Training kTraining[] = {%s};' % ', '.join(
        '{%d, %d, %d}' % (int(t), int(u), s) for t, units in maps['trainingSlots'].items()
        for u, s in units.items()))
    out.append('inline const Required kRequirementTech[] = {%s};' % ', '.join(
        '{%d, %s}' % (int(k), text(v)) for k, v in maps['requirementTech'].items()))
    out.append('}  // namespace vita_commands')
    write('native-engine/vita_commands.h', '\n'.join(out) + '\n')


def write_missions():
    """missions.json (the campaign, in episode order) as a C++ table for vita/src/campaign/."""
    import json
    missions = json.loads((ROOT / 'missions.json').read_text(encoding='utf-8'))
    out = ['// Generated by vita/prepare.py from missions.json, in episode order.',
           '#pragma once', 'namespace vita_missions {',
           'struct Mission {',
           '\tint code; const char* id; const char* title;',
           '\tint race, campaign_race, player, number, next;',
           '\tbool expansion, hidden;',
           '\tconst char* prefix;',
           '};',
           'inline const Mission kMissions[] = {']
    for m in missions:
        out.append('\t{%d, %s, %s, %d, %d, %d, %d, %d, %s, %s, %s},' % (
            m['code'], json.dumps(m['id']), json.dumps(m['title']), m['race'],
            m.get('campaignRace', m['race']), m['player'],
            m['number'] if isinstance(m['number'], int) else 0, m.get('next', 0),  # 0: the secret mission
            'true' if m['game'] == 'broodwar' else 'false', 'true' if m['hidden'] else 'false',
            json.dumps(m['prefix'])))
    out.append('};')
    out.append('}  // namespace vita_missions')
    write('native-engine/vita_missions.h', '\n'.join(out) + '\n')


def edit_region(path, start, end, edits):
    """Apply (old, new, count) replacements between `start` and the next `end`."""
    text = read(path)
    if text.count(start) != 1:
        raise SystemExit('%s: expected exactly one match for %r, found %d'
                         % (path, start, text.count(start)))
    begin = text.index(start)
    stop = text.index(end, begin)
    region = text[begin:stop]
    for old, new, count in edits:
        if region.count(old) != count:
            raise SystemExit('%s: expected %d match(es) for %r after %r, found %d'
                             % (path, count, old, start, region.count(old)))
        region = region.replace(old, new)
    write(path, text[:begin] + region + text[stop:])


def band_sprites():
    """Draw the sprites pass in horizontal bands on the three cores (fast_draw.h Band).
    Every function of the pass takes a band (0, the whole screen, by default)."""
    clip = ('\t\tconst int clip_top = band ? vita_bands[band].top : 0;\n'
            '\t\tconst int clip_bottom = band ? vita_bands[band].bottom : (int)screen_height;\n')
    frame_clip = [
        ('if (screen_x >= (int)screen_width || screen_y >= (int)screen_height) return;',
         'if (screen_x >= (int)screen_width || screen_y >= clip_bottom) return;', 1),
        ('if (screen_x + (int)width <= 0 || screen_y + (int)height <= 0) return;',
         'if (screen_x + (int)width <= 0 || screen_y + (int)height <= clip_top) return;', 1),
        ('\t\tif (screen_y < 0) {\n\t\t\toffset_y = -screen_y;\n\t\t}',
         '\t\tif (screen_y < clip_top) {\n\t\t\toffset_y = clip_top - screen_y;\n\t\t}', 1),
        ('height = std::min(height, screen_height - screen_y);',
         'height = std::min(height, (size_t)(clip_bottom - screen_y));', 1),
    ]
    # A frame cut by a band only loses rows, which draw_frame's row loop skips by
    # itself: the per-pixel bounds check is for a frame cut on the left or right.
    edit_region(UI, 'template<typename remap_F = no_remap>\nvoid draw_frame(', 'struct apm_t {', [
        ('if (offset_x == 0 && offset_y == 0 && width == frame.size.x && height == frame.size.y) {',
         'if (offset_x == 0 && width == frame.size.x) {', 2),
    ])
    replace(UI, '\ta_vector<uint8_t> temporary_warp_texture_buffer;\n',
            '\ta_vector<uint8_t> temporary_warp_texture_buffer;\n'
            '\tvita_fast::Band vita_bands[vita_fast::kBands + 1];\n'
            '\ta_vector<std::pair<int, int>> vita_extents;  // rows of each sorted sprite\n'
            '\tint vita_circle_top = 0, vita_circle_bottom = 0;\n')
    edit_region(UI, '\tvoid draw_image(const image_t* image, uint8_t* data, size_t data_pitch, size_t color_index, bool cloak_shimmer = false) {\n',
                '\ta_vector<const unit_t*> current_selection_sprites_set', frame_clip + [
        ('bool cloak_shimmer = false) {\n', 'bool cloak_shimmer = false, int band = 0) {\n' + clip, 1),
        ('\t\t\timage_draw_queue.push_back(image);', '\t\t\tif (band <= 1) image_draw_queue.push_back(image);', 1),
        ('int top=std::max(0,screen_y), bottom=std::min(int(screen_height),screen_y+int(height));',
         'int top=std::max(clip_top,screen_y), bottom=std::min(clip_bottom,screen_y+int(height));', 1),
        ('temporary_cloak_background', 'vita_bands[band].cloak', 3),
        ('temporary_warp_texture_buffer', 'vita_bands[band].warp', 4),
    ])
    edit_region(UI, '\tvoid draw_selection_circle(const sprite_t* sprite, const unit_t* u, uint8_t* data, size_t data_pitch) {\n',
                '\tvoid draw_health_bars(', frame_clip + [
        ('size_t data_pitch) {\n', 'size_t data_pitch, int band = 0) {\n' + clip, 1),
    ])
    edit_region(UI, '\tvoid draw_health_bars(const sprite_t* sprite, const unit_t* u, uint8_t* data, size_t data_pitch) {\n',
                '\tvirtual void draw_sprite(', [
        ('size_t data_pitch) {\n', 'size_t data_pitch, int band = 0) {\n' + clip
         + '\t\tconst auto& owner = vita_bands[band];\n', 1),
        ('if (screen_x + width <= 0 || screen_y + height <= 0) return;',
         'if (screen_x + width <= 0 || screen_y + height <= 0) return;\n'
         '\t\tif (screen_y >= clip_bottom || screen_y + height <= clip_top) return;', 1),
        ('memset(', 'vita_fast::band_memset(owner, ', 6),
        ('*dst = c;', 'if (owner.owns(dst)) *dst = c;', 2),
    ])
    edit_region(UI, '\tvirtual void draw_sprite(const sprite_t* sprite, uint8_t* data, size_t data_pitch) {\n',
                '\t// Copy a structure/resource', [
        ('size_t data_pitch) {\n', 'size_t data_pitch, int band = 0) {\n', 1),
        ('draw_image(image,data,data_pitch,st.players[sprite->owner].color,true);',
         'draw_image(image,data,data_pitch,st.players[sprite->owner].color,true,band);', 1),
        ('draw_selection_circle(sprite, draw_selection_u, data, data_pitch);',
         'draw_selection_circle(sprite, draw_selection_u, data, data_pitch, band);', 1),
        ('draw_image(image, data, data_pitch, st.players[sprite->owner].color);',
         'draw_image(image, data, data_pitch, st.players[sprite->owner].color, false, band);', 1),
        ('draw_health_bars(sprite, draw_health_bars_u, data, data_pitch);',
         'draw_health_bars(sprite, draw_health_bars_u, data, data_pitch, band);', 1),
    ])
    edit_region(UI, '\tvirtual void draw_fog_snapshot(const sprite_t* live, uint8_t* data, size_t data_pitch) {\n',
                '\ta_vector<std::pair<uint32_t, const sprite_t*>> sorted_sprites;', [
        ('size_t data_pitch) {\n', 'size_t data_pitch, int band = 0) {\n', 1),
        ('draw_selection_circle(live, selected, data, data_pitch);',
         'draw_selection_circle(live, selected, data, data_pitch, band);', 1),
        ('draw_image(&image, data, data_pitch, st.players[live->owner].color);',
         'draw_image(&image, data, data_pitch, st.players[live->owner].color, false, band);', 1),
    ])
    replace(UI, '''\t\tdraw_psi_fields(data,data_pitch);
\t\tfor (auto& v : sorted_sprites) {
\t\t\tif (fog_hidden_sprite[v.second->index]) continue;
\t\t\tif (fog_player >= 0) {
\t\t\t\tif (!sprite_position_explored(v.second)) continue;
\t\t\t\tif (fog_frozen_sprite[v.second->index]) { draw_fog_snapshot(v.second, data, data_pitch); continue; }
\t\t\t}
\t\t\tdraw_sprite(v.second, data, data_pitch);
\t\t}
''', '''\t\tdraw_psi_fields(data,data_pitch);
\t\tauto draw_one = [&](const sprite_t* s, int band) {
\t\t\tif (fog_hidden_sprite[s->index]) return;
\t\t\tif (fog_player >= 0) {
\t\t\t\tif (!sprite_position_explored(s)) return;
\t\t\t\tif (fog_frozen_sprite[s->index]) { draw_fog_snapshot(s, data, data_pitch, band); return; }
\t\t\t}
\t\t\tdraw_sprite(s, data, data_pitch, band);
\t\t};
\t\tif (!vita_fast::band_sprites) {
\t\t\tfor (auto& v : sorted_sprites) draw_one(v.second, 0);
\t\t} else {
\t\t\t// The rows each sprite may touch, so that a band skips the others: its images,
\t\t\t// and below it a selection circle, target ring or health bars. Frozen fog
\t\t\t// copies are never skipped.
\t\t\tif (vita_circle_top == vita_circle_bottom) {
\t\t\t\tfor (size_t i = 0; i != 20; ++i) {
\t\t\t\t\tauto* grp = global_st.image_grp[(size_t)ImageTypes::IMAGEID_Selection_Circle_22pixels + i];
\t\t\t\t\tif (!grp || grp->frames.empty()) continue;
\t\t\t\t\tauto& frame = grp->frames.at(0);
\t\t\t\t\tconst int top = int(frame.offset.y) - int(grp->height / 2);
\t\t\t\t\tvita_circle_top = std::min(vita_circle_top, top);
\t\t\t\t\tvita_circle_bottom = std::max({vita_circle_bottom, top + int(frame.size.y), int(frame.size.y) / 2 + 16});
\t\t\t\t}
\t\t\t}
\t\t\tvita_extents.resize(sorted_sprites.size());
\t\t\tfor (size_t k = 0; k != sorted_sprites.size(); ++k) {
\t\t\t\tconst sprite_t* s = sorted_sprites[k].second;
\t\t\t\tauto& e = vita_extents[k];
\t\t\t\tif (fog_frozen_sprite[s->index]) { e = {-0x7fffffff - 1, 0x7fffffff}; continue; }
\t\t\t\tconst int base = s->position.y - screen_pos.y + s->sprite_type->selection_circle_vpos;
\t\t\t\te = {base + vita_circle_top - 2, base + vita_circle_bottom + 2};
\t\t\t\tfor (auto* image : ptr(s->images)) {
\t\t\t\t\tif (i_flag(image, image_t::flag_hidden)) continue;
\t\t\t\t\tconst int y = get_image_map_position(image).y - screen_pos.y;
\t\t\t\t\te.first = std::min(e.first, y);
\t\t\t\t\te.second = std::max(e.second, y + (int)image->grp->frames.at(image->frame_index).size.y);
\t\t\t\t}
\t\t\t}
\t\t\tvita_fast::set_bands(vita_bands, data, data_pitch, (int)screen_height);
\t\t\tvita_fast::parallel(vita_fast::kBands, [&](int i) {
\t\t\t\tvita_fast::BandTimer timer(i);
\t\t\t\tconst auto& band = vita_bands[i + 1];
\t\t\t\tfor (size_t k = 0; k != sorted_sprites.size(); ++k)
\t\t\t\t\tif (vita_extents[k].second > band.top && vita_extents[k].first < band.bottom)
\t\t\t\t\t\tdraw_one(sorted_sprites[k].second, i + 1);
\t\t\t});
\t\t\tvita_fast::add_band_times(vita_fast::kBands);
\t\t}
''')
    sandbox = 'native-engine/web/sandbox.h'
    replace(sandbox, '''\tvoid draw_sprite(const sprite_t* sprite, uint8_t* data, size_t data_pitch) override {
\t\tdraw_target_flash(sprite, data, data_pitch);
\t\tui_functions::draw_sprite(sprite, data, data_pitch);
\t}
\tvoid draw_fog_snapshot(const sprite_t* sprite, uint8_t* data, size_t data_pitch) override {
\t\t// An explored tile alone does not reveal a building constructed out of sight.
\t\tif (!fog_snapshots.at(sprite->index).valid) return;
\t\tdraw_target_flash(sprite, data, data_pitch);
\t\tui_functions::draw_fog_snapshot(sprite, data, data_pitch);
\t}''', '''\tvoid draw_sprite(const sprite_t* sprite, uint8_t* data, size_t data_pitch, int band = 0) override {
\t\tdraw_target_flash(sprite, data, data_pitch, band);
\t\tui_functions::draw_sprite(sprite, data, data_pitch, band);
\t}
\tvoid draw_fog_snapshot(const sprite_t* sprite, uint8_t* data, size_t data_pitch, int band = 0) override {
\t\t// An explored tile alone does not reveal a building constructed out of sight.
\t\tif (!fog_snapshots.at(sprite->index).valid) return;
\t\tdraw_target_flash(sprite, data, data_pitch, band);
\t\tui_functions::draw_fog_snapshot(sprite, data, data_pitch, band);
\t}''')
    replace(sandbox, '\tvoid draw_target_flash(const sprite_t* sprite, uint8_t* data, size_t data_pitch) {\n',
            '\tvoid draw_target_flash(const sprite_t* sprite, uint8_t* data, size_t data_pitch, int band = 0) {\n')
    replace(sandbox, '\t\t\t\tdraw_selection_ring(t, flash_color(), data, data_pitch);\n',
            '\t\t\t\tdraw_selection_ring(t, flash_color(), data, data_pitch, band);\n')
    edit_region(sandbox, '\tvoid draw_selection_ring(const unit_t* u, uint8_t color, uint8_t* data, size_t data_pitch) {\n',
                '\t\tdraw_frame(frame, false, dst, data_pitch, offset_x, offset_y, width, height, remap);', [
        ('size_t data_pitch) {\n', 'size_t data_pitch, int band = 0) {\n' + clip, 1),
        ('if (screen_x >= (int)screen_width || screen_y >= (int)screen_height) return;',
         'if (screen_x >= (int)screen_width || screen_y >= clip_bottom) return;', 1),
        ('if (screen_x + (int)width <= 0 || screen_y + (int)height <= 0) return;',
         'if (screen_x + (int)width <= 0 || screen_y + (int)height <= clip_top) return;', 1),
        ('if (screen_y < 0) offset_y = -screen_y;', 'if (screen_y < clip_top) offset_y = clip_top - screen_y;', 1),
        ('height = std::min(height, screen_height - screen_y);',
         'height = std::min(height, (size_t)(clip_bottom - screen_y));', 1),
    ])


def time_game_steps():
    """Time the main parts of a game step (timers.h), for the PERF lines."""
    engine = 'native-engine/bwgame.h'
    write(engine, '#include "../vita/src/timers.h"\n' + read(engine))
    replace(engine, '\t\tupdate_units();\n\t\tupdate_bullets();\n\t\tupdate_thingies();\n\t}\n',
            '\t\t{ vita_fast::StepTimer timer(vita_fast::kSimUnits); update_units(); }\n'
            '\t\t{ vita_fast::StepTimer timer(vita_fast::kSimBullets); update_bullets(); }\n'
            '\t\t{ vita_fast::StepTimer timer(vita_fast::kSimThingies); update_thingies(); }\n\t}\n')
    replace(engine, '\t\tprocess_frame();\n\t\tprocess_triggers();\n',
            '\t\tprocess_frame();\n'
            '\t\t{ vita_fast::StepTimer timer(vita_fast::kSimTriggers); process_triggers(); }\n')
    replace(engine, '\t\tpathfinder_find_short_path(pf, target, target_region);\n',
            '\t\t{ vita_fast::StepTimer timer(vita_fast::kSimShortPath); pathfinder_find_short_path(pf, target, target_region); }\n')


def fast_short_paths():
    """The short path search (pathfinder_find_short_path), half of a battle's game step,
    made faster with the same steps and the same paths (short_path.h). PC bench,
    Challenger and weave, 240 s of the arena: identical game state, search 19-22 % faster.
    - no allocation (~120 per search): the visited areas already stop at 129 columns of
      10 intervals, and the other buffers keep their memory from one search to the next
      (the game runs on one thread);
    - inserting a visited column moves 8 bytes per column, not its intervals;
    - a node is found by its position in a table, not by walking all the nodes;
    - the units around each node come from what the search already read (below)."""
    engine = 'native-engine/bwgame.h'
    write(engine, '#include "../vita/src/short_path.h"\n' + read(engine))
    intervals = 'vita_fast::pooled_vector<std::pair<int, int>, 10, 128 + 1>'
    edit_region(engine, '\tvoid pathfinder_find_short_path(pathfinder& pf, xy target,',
                '\t\tbool has_found_goal = false;\n', [
        ('\t\tpf_search w;\n', '\t\tstatic pf_search w;\n', 1),
        ('\t\tstatic_vector<node_t, 250> all_nodes;\n',
         '\t\tstatic_vector<node_t, 250> all_nodes;\n'
         '\t\tstatic vita_fast::position_table<node_t, 512> node_at;  // all but the first\n'
         '\t\tnode_at.reset();\n', 1),
        ('\t\tstruct visited {\n\t\t\tint x;\n\t\t\ta_vector<std::pair<int, int>> y;\n\t\t};\n\n'
         '\t\ta_vector<visited> pf_area_visited;\n',
         '\t\tstruct visited {\n\t\t\tint x;\n\t\t\t%s y;\n\t\t};\n\n'
         '\t\tstatic vita_fast::fixed_vector<visited, 128 + 1> pf_area_visited;\n'
         '\t\tpf_area_visited.clear();\n'
         '\t\t%s::reset();\n' % (intervals, intervals), 1),
    ])
    replace(engine, '''\
\t\t\t\tnode_t* n = nullptr;
\t\t\t\tfor (auto i = std::next(all_nodes.begin()); i != all_nodes.end(); ++i) {
\t\t\t\t\tif (i->pos == v.pos) {
\t\t\t\t\t\tn = &*i;
\t\t\t\t\t\tbreak;
\t\t\t\t\t}
\t\t\t\t}
\t\t\t\tif (!n) {
\t\t\t\t\tall_nodes.emplace_back();
\t\t\t\t\tn = &all_nodes.back();
''', '''\
\t\t\t\tnode_t* n = node_at.find(v.pos.x, v.pos.y);
\t\t\t\tif (!n) {
\t\t\t\t\tall_nodes.emplace_back();
\t\t\t\t\tn = &all_nodes.back();
\t\t\t\t\tnode_at.add(v.pos.x, v.pos.y, n);
''')
    # pf_add_local_units scanned the unit finder around every node of the search, and
    # read each unit it met. The unit finder does not change during a search: each of
    # its four scans now keeps, for the whole search, the edges it found in the rows or
    # columns it has covered, in the unit finder's order, and only reads the new ones.
    replace_between(engine, '\t\tauto pf_add_local_units = [&]() {\n', '\t\tauto pf_local_edges_find = ', '''\
\t\tstruct unit_edge {
\t\t\tint value, from, to;
\t\t};
\t\tstruct unit_edges {
\t\t\tbool valid = false;
\t\t\tint lo = 0, hi = 0;  // the values covered
\t\t\ta_vector<unit_edge> items, more;
\t\t};
\t\tstatic unit_edges edges_to_y, edges_from_x, edges_from_y, edges_to_x;
\t\tedges_to_y.valid = edges_from_x.valid = edges_from_y.valid = edges_to_x.valid = false;
\t\t// The entries of finder with a value in [lo, hi] that are the given edge of a unit the
\t\t// search must go around, with the unit's extent on the other axis.
\t\tauto cover_unit_edges = [&](unit_edges& e, const auto& finder, bool vertical, bool to, int lo, int hi) {
\t\t\tauto add = [&](a_vector<unit_edge>& out, int from_value, int to_value) {
\t\t\t\tauto cmp_l = [&](auto& a, int b) {
\t\t\t\t\treturn a.value < b;
\t\t\t\t};
\t\t\t\tfor (auto i = std::lower_bound(finder.begin(), finder.end(), from_value, cmp_l); i != finder.end() && i->value <= to_value; ++i) {
\t\t\t\t\tauto& bb = i->u->unit_finder_bounding_box;
\t\t\t\t\tconst int edge = vertical ? (to ? bb.to.y : bb.from.y) : (to ? bb.to.x : bb.from.x);
\t\t\t\t\tif (i->value != edge) continue;
\t\t\t\t\tif (i->u != w.target_unit && !pathfinder_unit_can_collide_with(pf, i->u)) continue;
\t\t\t\t\tif (vertical) out.push_back({i->value, bb.from.x, bb.to.x});
\t\t\t\t\telse out.push_back({i->value, bb.from.y, bb.to.y});
\t\t\t\t}
\t\t\t};
\t\t\tif (lo > hi) return;
\t\t\tif (!e.valid) {
\t\t\t\te.items.clear();
\t\t\t\tadd(e.items, lo, hi);
\t\t\t\te.lo = lo;
\t\t\t\te.hi = hi;
\t\t\t\te.valid = true;
\t\t\t\treturn;
\t\t\t}
\t\t\tif (lo < e.lo) {
\t\t\t\te.more.clear();
\t\t\t\tadd(e.more, lo, e.lo - 1);
\t\t\t\te.items.insert(e.items.begin(), e.more.begin(), e.more.end());
\t\t\t\te.lo = lo;
\t\t\t}
\t\t\tif (hi > e.hi) {
\t\t\t\tadd(e.items, e.hi + 1, hi);
\t\t\t\te.hi = hi;
\t\t\t}
\t\t};
\t\tauto first_unit_edge = [&](unit_edges& e, int lo) {
\t\t\treturn std::lower_bound(e.items.begin(), e.items.end(), lo, [&](const unit_edge& a, int b) {
\t\t\t\treturn a.value < b;
\t\t\t});
\t\t};

\t\tauto pf_add_local_units = [&]() {
\t\t\t{
\t\t\t\tconst int lo = w.cur_pos_min.y - w.inner[0] - 1, hi = w.cur_pos.y - w.inner[0] - 1;
\t\t\t\tcover_unit_edges(edges_to_y, st.unit_finder_y, true, true, lo, hi);
\t\t\t\tfor (auto i = first_unit_edge(edges_to_y, lo); i != edges_to_y.items.end() && i->value <= hi; ++i) {
\t\t\t\t\tregions_t::contour c;
\t\t\t\t\tc.v[0] = i->value;
\t\t\t\t\tc.v[1] = i->from;
\t\t\t\t\tc.v[2] = i->to;
\t\t\t\t\tc.dir = 0;
\t\t\t\t\tc.flags = 0x3d;
\t\t\t\t\tif (c.v[1] + w.inner[1] <= w.cur_pos_max.x && c.v[2] + w.inner[3] >= w.cur_pos_min.x) {
\t\t\t\t\t\tpf_add_local_edge(0, c);
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t\t{
\t\t\t\tconst int lo = w.cur_pos.x - w.inner[1], hi = w.cur_pos_max.x - w.inner[1] + 1;
\t\t\t\tcover_unit_edges(edges_from_x, st.unit_finder_x, false, false, lo, hi);
\t\t\t\tfor (auto i = first_unit_edge(edges_from_x, lo); i != edges_from_x.items.end() && i->value <= hi; ++i) {
\t\t\t\t\tregions_t::contour c;
\t\t\t\t\tc.v[0] = i->value;
\t\t\t\t\tc.v[1] = i->from;
\t\t\t\t\tc.v[2] = i->to;
\t\t\t\t\tc.dir = 1;
\t\t\t\t\tc.flags = 0x32;
\t\t\t\t\tif (c.v[1] + w.inner[2] <= w.cur_pos_max.y && c.v[2] + w.inner[0] >= w.cur_pos_min.y) {
\t\t\t\t\t\tpf_add_local_edge(1, c);
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t\t{
\t\t\t\tconst int lo = w.cur_pos.y - w.inner[2], hi = w.cur_pos_max.y - w.inner[2] + 1;
\t\t\t\tcover_unit_edges(edges_from_y, st.unit_finder_y, true, false, lo, hi);
\t\t\t\tfor (auto i = first_unit_edge(edges_from_y, lo); i != edges_from_y.items.end() && i->value <= hi; ++i) {
\t\t\t\t\tregions_t::contour c;
\t\t\t\t\tc.v[0] = i->value;
\t\t\t\t\tc.v[1] = i->from;
\t\t\t\t\tc.v[2] = i->to;
\t\t\t\t\tc.dir = 2;
\t\t\t\t\tc.flags = 0x3d;
\t\t\t\t\tif (c.v[1] + w.inner[1] <= w.cur_pos_max.x && c.v[2] + w.inner[3] >= w.cur_pos_min.x) {
\t\t\t\t\t\tpf_add_local_edge(2, c);
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t\t{
\t\t\t\tconst int lo = w.cur_pos_min.x - w.inner[3] - 1, hi = w.cur_pos.x - w.inner[3] - 1;
\t\t\t\tcover_unit_edges(edges_to_x, st.unit_finder_x, false, true, lo, hi);
\t\t\t\tfor (auto i = first_unit_edge(edges_to_x, lo); i != edges_to_x.items.end() && i->value <= hi; ++i) {
\t\t\t\t\tregions_t::contour c;
\t\t\t\t\tc.v[0] = i->value;
\t\t\t\t\tc.v[1] = i->from;
\t\t\t\t\tc.v[2] = i->to;
\t\t\t\t\tc.dir = 3;
\t\t\t\t\tc.flags = 0x32;
\t\t\t\t\tif (c.v[1] + w.inner[2] <= w.cur_pos_max.y && c.v[2] + w.inner[0] >= w.cur_pos_min.y) {
\t\t\t\t\t\tpf_add_local_edge(3, c);
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t};

''')


def stop_above_console():
    """The world is not drawn in the rows the console hides from side to side (its opaque
    pixels and the minimap's box): about a fifth of the screen on the Vita. The host sets
    vita_drawn_height each frame (hud.h Hud::hidden_from); the tiles, sprites and fog stop
    there. What stays below is last frame's: the console covers all of it before the frame
    is shown. -1, the default, draws the whole screen."""
    replace(UI, '    int hud_bottom_inset = 0;\n',
            '    int hud_bottom_inset = 0;\n'
            '\tint vita_drawn_height = -1;  // the rows the world is drawn in, from the top (-1: all)\n'
            '\tint drawn_height() const {\n'
            '\t\treturn vita_drawn_height < 0 ? (int)screen_height : std::min(vita_drawn_height, (int)screen_height);\n'
            '\t}\n')
    edit_region(UI, '\tvoid draw_tiles(uint8_t* data, size_t data_pitch) {\n', '\tvoid draw_tile_rows(', [
        ('\t\tconst auto bounds = screen_tile_bounds();\n',
         '\t\tauto bounds = screen_tile_bounds();\n'
         '\t\tconst size_t drawn_to = size_t(std::max(0, screen_pos.y + drawn_height() + 31)) / 32u;\n'
         '\t\tif (bounds.to.y > drawn_to) bounds.to.y = std::max(bounds.from.y, drawn_to);\n', 1),
    ])
    edit_region(UI, '\tvoid draw_fog(uint8_t* data, size_t data_pitch) {\n', '\tbool sprite_position_explored(', [
        ('vita_fast::parallel_rows((int)screen_height, 16,', 'vita_fast::parallel_rows(drawn_height(), 16,', 1),
    ])
    edit_region(UI, '\tvoid draw_sprites(uint8_t* data, size_t data_pitch) {\n', '\tvoid fill_rectangle(', [
        ('vita_fast::set_bands(vita_bands, data, data_pitch, (int)screen_height);',
         'vita_fast::set_bands(vita_bands, data, data_pitch, drawn_height());', 1),
    ])


def main():
    environment = dict(os.environ, PYTHONUTF8='1', PYTHONDONTWRITEBYTECODE='1')
    subprocess.run([sys.executable, str(ROOT / 'scripts/prepare_native.py')],
                   check=True, env=environment)
    fix_integer_widths()
    stop_full_sound_blocks()
    use_fast_drawing()
    band_sprites()
    time_game_steps()
    fast_short_paths()
    add_hud_hooks()
    stop_above_console()
    write_command_maps()
    write_missions()
    print('Vita engine source prepared')


if __name__ == '__main__':
    main()
