#include "bot_engine.hpp"
#include "json.hpp"
#include "types.hpp"

#include <iostream>
#include <string>

namespace {

using namespace pv;

TurnObservation parse_observation(const JsonValue& root) {
    TurnObservation obs;
    obs.turn_id = root.get_int("turn_id", 0);
    obs.depth = root.get_int("depth", 1);
    obs.beat = root.get_int("beat", 1);
    obs.max_beats = root.get_int("max_beats", 100);
    obs.descending = root.get_bool("descending", false);

    if (const auto* p = root.find("player")) {
        obs.player.pos = {p->get_int("x", 0), p->get_int("y", 0)};
        obs.player.hp = p->get_int("hp", 6);
        obs.player.max_hp = p->get_int("max_hp", 6);
        obs.player.facing = p->get_str("facing", "RIGHT");
        obs.player.weapon = p->get_str("weapon", "SHORT_BLADE");
        obs.player.weapon_item = p->get_str("weapon_item", "WeaponDagger");
        obs.player.shovel = p->get_str("shovel", "ShovelBasic");
        obs.player.armor = p->get_str("armor", "");
        obs.player.food = p->get_str("food", "");
        obs.player.foods = p->get_int("foods", 0);
        obs.player.bombs = p->get_int("bombs", 0);
        obs.player.coins = p->get_int("coins", 0);
        obs.player.multiplier = p->get_int("multiplier", 1);
        obs.player.in_water = p->get_bool("in_water", false);
        obs.player.invulnerable = p->get_bool("invulnerable", false);
        obs.player.throw_prepared = p->get_bool("throw_prepared", false);
        obs.player.grabbed = p->get_bool("grabbed", false);
        obs.player.torch = p->get_str("torch", "");
    }

    if (const auto* tiles = root.find("tiles"); tiles && tiles->is_array()) {
        for (const auto& row : tiles->as_array()) {
            Pos pos{row.get_int("x", 0), row.get_int("y", 0)};
            TileCell tc;
            std::string ts = row.get_str("tile", "?");
            tc.tile = ts.empty() ? '?' : ts[0];
            tc.appearance = row.get_str("appearance", "");
            obs.tiles[pos] = std::move(tc);
        }
    }

    if (const auto* vis = root.find("visible"); vis && vis->is_array()) {
        for (const auto& cell : vis->as_array()) {
            const auto& arr = cell.as_array();
            if (arr.size() >= 2) {
                obs.visible.insert({static_cast<int>(arr[0].as_int()), static_cast<int>(arr[1].as_int())});
            }
        }
    }

    if (const auto* mm = root.find("minimap"); mm && mm->is_array()) {
        for (const auto& row : mm->as_array()) {
            Pos pos{row.get_int("x", 0), row.get_int("y", 0)};
            obs.minimap[pos] = row.get_str("kind", "");
        }
    }

    if (const auto* enemies = root.find("enemies"); enemies && enemies->is_array()) {
        for (const auto& row : enemies->as_array()) {
            EnemyInfo e;
            e.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            e.type = row.get_str("type", "UnknownEnemy");
            e.facing = row.get_str("facing", "");
            e.telegraph = row.get_str("telegraph", "");
            e.hp = row.get_int("hp", -1);
            e.max_hp = row.get_int("max_hp", -1);
            e.primed = row.get_bool("primed", false);
            e.headless = row.get_bool("headless", false);
            e.shield = row.get_bool("shield", false);
            e.grabbing = row.get_bool("grabbing", false);
            e.frozen = row.get_bool("frozen", false);
            e.translucent = row.get_bool("translucent", false);
            e.falling = row.get_bool("falling", false);
            obs.enemies.push_back(std::move(e));
        }
    }

    if (const auto* sil = root.find("silhouettes"); sil && sil->is_array()) {
        for (const auto& row : sil->as_array()) {
            obs.silhouettes.push_back({row.get_int("x", 0), row.get_int("y", 0)});
        }
    }

    if (const auto* chests = root.find("chests"); chests && chests->is_array()) {
        for (const auto& row : chests->as_array()) {
            ChestInfo c;
            c.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            c.type = row.get_str("type", "");
            c.container_kind = row.get_str("container_kind", "chest");
            c.locked = row.get_bool("locked", false);
            obs.chests.push_back(std::move(c));
        }
    }

    if (const auto* traps = root.find("traps"); traps && traps->is_array()) {
        for (const auto& row : traps->as_array()) {
            TrapInfo t;
            t.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            t.type = row.get_str("type", "");
            t.direction = row.get_str("direction", "");
            t.visible = (row.get_str("visibility", "") == "visible");
            obs.traps.push_back(std::move(t));
        }
    }

    if (const auto* items = root.find("ground_items"); items && items->is_array()) {
        for (const auto& row : items->as_array()) {
            GroundItem gi;
            gi.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            gi.kind = row.get_str("kind", "");
            gi.native_type = row.get_str("native_type", "");
            gi.weapon = row.get_str("weapon", "");
            gi.item = row.get_str("item", "");
            gi.amount = row.get_int("amount", 0);
            if (gi.native_type.empty() && !gi.item.empty()) {
                gi.native_type = gi.item;
            }
            obs.ground_items.push_back(std::move(gi));
        }
    }

    if (const auto* stock = root.find("shop_stock"); stock && stock->is_array()) {
        for (const auto& row : stock->as_array()) {
            ShopItem si;
            si.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            si.price = row.get_int("price", 999999);
            si.currency = row.get_str("currency", "");
            if (const auto* drop = row.find("drop")) {
                si.kind = drop->get_str("kind", "");
                si.native_type = drop->get_str("native_type", "");
                si.weapon = drop->get_str("weapon", "");
                si.item = drop->get_str("item", "");
                if (si.native_type.empty() && !si.item.empty()) {
                    si.native_type = si.item;
                }
            }
            obs.shop_stock.push_back(std::move(si));
        }
    }

    if (const auto* bombs = root.find("active_bombs"); bombs && bombs->is_array()) {
        for (const auto& row : bombs->as_array()) {
            obs.active_bombs.push_back({row.get_int("x", 0), row.get_int("y", 0)});
        }
    }

    if (const auto* signals = root.find("signals"); signals && signals->is_array()) {
        for (const auto& row : signals->as_array()) {
            SignalInfo s;
            s.pos = {row.get_int("x", 0), row.get_int("y", 0)};
            s.stage = row.get_str("stage", "");
            obs.signals.push_back(std::move(s));
        }
    }

    if (const auto* events = root.find("last_events"); events && events->is_array()) {
        for (const auto& ev : events->as_array()) {
            std::string kind = ev.get_str("kind", "");
            if (kind == "DAMAGE") {
                obs.has_damage_event = true;
                if (const auto* sc = ev.find("source_cell"); sc && sc->is_array() && sc->as_array().size() >= 2) {
                    const auto& arr = sc->as_array();
                    Pos sp{static_cast<int>(arr[0].as_int()), static_cast<int>(arr[1].as_int())};
                    obs.damage_sources.emplace_back(sp, ev.get_str("source_type", ""));
                }
            } else if (kind == "DAMAGE_BLOCKED") {
                obs.has_blocked_damage = true;
            } else if (kind == "TRAP_ARMED") {
                obs.trap_armed_pos.insert({ev.get_int("x", 0), ev.get_int("y", 0)});
            } else if (kind == "TRAP_TRIGGER") {
                obs.trap_triggered_pos.insert({ev.get_int("x", 0), ev.get_int("y", 0)});
                if (ev.get_str("outcome", "") == "BLOCKED") {
                    obs.bounce_blocked_last = true;
                    obs.bounce_plate_last = {ev.get_int("x", 0), ev.get_int("y", 0)};
                }
            }
        }
    }

    return obs;
}

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    pv::BotEngine engine;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        try {
            pv::JsonValue root = pv::parse_json(line);
            std::string type = root.get_str("type", "");
            if (type == "game_over") {
                continue;
            }
            if (type != "turn") {
                // Fallback: if turn_id present, reply WAIT
                if (const auto* tid = root.find("turn_id")) {
                    std::cout << "{\"turn_id\":" << tid->as_int() << ",\"action\":\"WAIT\"}\n" << std::flush;
                }
                continue;
            }
            pv::TurnObservation obs = parse_observation(root);
            std::string action = engine.decide(obs);
            std::cout << "{\"turn_id\":" << obs.turn_id << ",\"action\":\"" << action << "\"}\n" << std::flush;
        } catch (...) {
            // Emergency safe fallback in case of unexpected payload
            constexpr std::string_view key = "\"turn_id\"";
            auto pos = line.find(key);
            if (pos != std::string::npos) {
                auto colon = line.find(':', pos + key.size());
                if (colon != std::string::npos) {
                    auto start = line.find_first_not_of(" \t", colon + 1);
                    if (start != std::string::npos) {
                        int tid = 0;
                        if (std::from_chars(line.data() + start, line.data() + line.size(), tid).ec == std::errc{}) {
                            std::cout << "{\"turn_id\":" << tid << ",\"action\":\"WAIT\"}\n" << std::flush;
                        }
                    }
                }
            }
        }
    }
    return 0;
}
