#include "GdSim.hpp"

#include <algorithm>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <unordered_map>

namespace echo::gdsim {

    namespace {

        constexpr double kDt = 1.0 / 240.0;
        constexpr float kSection = 100.f;

        // x speed per speed setting: 0.5x, 1x, 2x, 3x, 4x
        constexpr double kSpeedX[5] = {251.16007972276924, 311.580093712804, 387.42014039710523, 468.0001388338566, 576.00020058307177};
        // fall acceleration for the cube
        constexpr double kCubeFall[5] = {-2747.52, -2794.1082, -2786.4, -2799.36, -2799.36};
        constexpr double kCubeJump[5] = {573.481728, 603.7217172, 616.681728, 606.421728, 606.421728};
        // ship: speed above which the weaker acceleration is used
        constexpr double kShipKnee[5] = {101.541492, 103.485494592, 103.377492, 103.809492, 103.809492};

        enum class Ride : uint8_t { Cube, Ship, Ball, Ufo, Wave };
        enum class Kind : uint8_t { Block, Spike, Saw, Orb, Pad, Gravity, Vehicle, Size, Speed, Breakable, Slope, SlopeHaz, Stop };

        enum class OrbKind : uint8_t { Yellow, Blue, Pink, Red, Green, Black };
        enum class PadKind : uint8_t { Yellow, Blue, Pink, Red };

        struct Obj {
            Kind kind = Kind::Block;
            uint8_t sub = 0;       // orb / pad kind, vehicle, speed index, gravity (1 = upside down), size (1 = mini)
            bool padDown = false;  // pad that points downwards
            float x = 0, y = 0;
            float hw = 0, hh = 0;  // half extents (radius in hw for saws)
            float c = 1, s = 0;    // cos / sin of the hazard rotation
            bool rotated = false;
            uint8_t orient = 0;    // slopes: 0 up-right ... 3, see slopeOrient()
        };

        struct Box {
            float x, y, hw, hh;
        };

        // ---------------------------------------------------------------- geometry

        bool overlapAabb(Box const& a, Box const& b) {
            return std::abs(a.x - b.x) <= a.hw + b.hw && std::abs(a.y - b.y) <= a.hh + b.hh;
        }

        bool overlapObj(Box const& p, Obj const& o) {
            if (!o.rotated) {
                return std::abs(p.x - o.x) <= p.hw + o.hw && std::abs(p.y - o.y) <= p.hh + o.hh;
            }
            float dx = o.x - p.x;
            float dy = o.y - p.y;
            float ac = std::abs(o.c);
            float as = std::abs(o.s);
            if (std::abs(dx) > p.hw + o.hw * ac + o.hh * as) return false;
            if (std::abs(dy) > p.hh + o.hw * as + o.hh * ac) return false;
            if (std::abs(dx * o.c + dy * o.s) > o.hw + p.hw * ac + p.hh * as) return false;
            if (std::abs(-dx * o.s + dy * o.c) > o.hh + p.hw * as + p.hh * ac) return false;
            return true;
        }

        bool overlapSaw(Box const& p, Obj const& o) {
            float cx = std::clamp(o.x, p.x - p.hw, p.x + p.hw);
            float cy = std::clamp(o.y, p.y - p.hh, p.y + p.hh);
            float dx = o.x - cx;
            float dy = o.y - cy;
            return dx * dx + dy * dy <= o.hw * o.hw;
        }

        // GD keeps velocity in steps of 1/54 and rounds the fraction to thousandths.
        double roundVel(double v) {
            double n = v / 54.0;
            double whole = std::trunc(n);
            if (n != whole) {
                n = std::round((n - whole) * 1000.0) / 1000.0 + whole;
            }
            return n * 54.0;
        }

        // ---------------------------------------------------------------- level

        struct Section {
            std::vector<int> others, blocks, hazards;
        };

        struct StartInfo {
            int speed = 1;
            bool mini = false;
            bool flipped = false;
            int mode = 0;
            float x = 0, y = 15;
        };

        struct World {
            std::vector<Obj> objs;
            std::vector<Section> sections;
            float length = 0;
            StartInfo start;
            int unsupportedMode = -1;
        };

        struct IdInfo {
            Kind kind;
            float w, h;
            uint8_t sub = 0;
            bool ok = false;
        };

        bool inRanges(int id, std::initializer_list<std::pair<int, int>> r) {
            for (auto const& p : r) {
                if (id >= p.first && id <= p.second) return true;
            }
            return false;
        }

        bool oneOf(int id, std::initializer_list<int> list) {
            for (int v : list) {
                if (id == v) return true;
            }
            return false;
        }

        IdInfo lookup(int id) {
            auto solid = [](float w, float h) { return IdInfo{Kind::Block, w, h, 0, true}; };
            auto spike = [](float w, float h) { return IdInfo{Kind::Spike, w, h, 0, true}; };
            auto saw = [](float r) { return IdInfo{Kind::Saw, r, r, 0, true}; };

            // ---- solid blocks
            if (inRanges(id, {{1, 4}, {6, 7}, {63, 63}, {69, 72}, {74, 78}, {81, 83}, {90, 96}, {116, 119}, {121, 122},
                              {146, 146}, {160, 163}, {165, 169}, {173, 173}, {175, 175}, {207, 210}, {212, 213},
                              {247, 250}, {252, 258}, {260, 261}, {263, 265}, {267, 272}, {274, 275}, {467, 467},
                              {469, 471}, {1203, 1204}, {1209, 1210}, {1221, 1222}, {1226, 1226}})) return solid(30, 30);
            if (oneOf(id, {64, 195, 206, 220, 661, 1155, 1156, 1157, 1208, 1910})) return solid(15, 15);
            if (oneOf(id, {40, 147, 215, 369, 370, 1903, 1904, 1905})) return solid(30, 14);
            if (oneOf(id, {170, 171, 172, 174, 192})) return solid(30, 21);
            if (oneOf(id, {468, 475, 1260})) return solid(30, 1.5f);
            if (oneOf(id, {62, 65, 66, 68})) return solid(30, 16);
            if (oneOf(id, {1202, 1262})) return solid(30, 3);
            if (oneOf(id, {1220, 1264})) return solid(30, 6);
            if (oneOf(id, {196, 219, 1911})) return solid(15, 8);
            if (id == 204) return solid(8, 15);
            if (oneOf(id, {662, 663, 664})) return solid(30, 15);
            if (id == 1561) return solid(30, 10);
            if (id == 1567) return solid(15, 10);
            if (id == 1566) return solid(12, 12);
            if (id == 1565) return solid(17, 17);
            if (id == 1227) return solid(30, 7);
            if (id == 328) return solid(22, 22);
            if (id == 197) return solid(22, 21);
            if (id == 194) return solid(21, 21);
            if (id == 176) return solid(14, 21);
            if (id == 1562) return solid(30, 2);
            if (id == 1343) return solid(25, 3);
            if (id == 1340) return solid(27, 2);
            if (id == 34) return solid(37, 23);
            if (id == 143) return IdInfo{Kind::Breakable, 30, 30, 0, true};

            // ---- spikes and other hazards (hitbox size in level units)
            if (oneOf(id, {720, 991, 1731, 1733})) return spike(2.40039063f, 3.20001221f);
            if (oneOf(id, {61, 446, 1719, 1728})) return spike(9, 7.2f);
            if (oneOf(id, {365, 667, 1716, 1730})) return spike(9, 6);
            if (oneOf(id, {392, 458, 459})) return spike(2.6f, 4.8f);
            if (oneOf(id, {8, 144, 177, 216})) return spike(6, 12);
            if (oneOf(id, {103, 145, 218})) return spike(4, 7.6f);
            if (oneOf(id, {39, 205, 217})) return spike(6, 5.6f);
            if (oneOf(id, {768, 1727})) return spike(4.5f, 5.2f);
            if (oneOf(id, {447, 1729})) return spike(5.2f, 7.2f);
            if (oneOf(id, {135, 1711})) return spike(14.1f, 20);
            if (oneOf(id, {422, 1726})) return spike(6, 4.4f);
            if (oneOf(id, {244, 1721})) return spike(6, 6.8f);
            if (oneOf(id, {243, 1720})) return spike(6, 7.2f);
            if (oneOf(id, {421, 1725})) return spike(9, 5.2f);
            if (oneOf(id, {9, 1715})) return spike(9, 10.8f);
            if (oneOf(id, {989, 1732})) return spike(9, 12);
            if (id == 1714) return spike(11.4f, 16.4f);
            if (id == 1712) return spike(13.5f, 22.4f);
            if (oneOf(id, {368, 1722})) return spike(9, 4);
            if (id == 1713) return spike(11.7f, 20);
            if (id == 178) return spike(6, 6.4f);
            if (id == 919) return spike(25, 6);
            if (id == 179) return spike(4, 8);

            // ---- saw blades (radius)
            if (oneOf(id, {88, 186, 740, 1705})) return saw(32.3f);
            if (oneOf(id, {89, 1706})) return saw(21.6f);
            if (id == 98) return saw(12);
            if (id == 183) return saw(15.66f);
            if (id == 184) return saw(20.4f);
            if (id == 185) return saw(2.85f);
            if (oneOf(id, {187, 741})) return saw(21.96f);
            if (oneOf(id, {188, 742})) return saw(12.6f);
            if (oneOf(id, {397, 1708})) return saw(28.9f);
            if (oneOf(id, {398, 1709})) return saw(17.44f);
            if (oneOf(id, {399, 1710})) return saw(12.9f);
            if (oneOf(id, {675, 1734})) return saw(32);
            if (oneOf(id, {676, 1735})) return saw(17.51f);
            if (oneOf(id, {677, 1736})) return saw(12.48f);
            if (id == 678) return saw(30.4f);
            if (id == 679) return saw(18.54f);
            if (id == 680) return saw(10.8f);
            if (id == 918) return saw(24);
            if (oneOf(id, {1582, 1583})) return saw(4);
            if (id == 1619) return saw(25);
            if (id == 1620) return saw(15);
            if (id == 1707) return saw(12);
            if (inRanges(id, {{1701, 1703}})) return saw(6);

            // ---- pads and orbs
            if (id == 35) return IdInfo{Kind::Pad, 25, 4, static_cast<uint8_t>(PadKind::Yellow), true};
            if (id == 140) return IdInfo{Kind::Pad, 25, 5, static_cast<uint8_t>(PadKind::Pink), true};
            if (id == 67) return IdInfo{Kind::Pad, 25, 6, static_cast<uint8_t>(PadKind::Blue), true};
            if (id == 36) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Yellow), true};
            if (id == 84) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Blue), true};
            if (id == 141) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Pink), true};
            if (id == 1333) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Red), true};
            if (id == 1022) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Green), true};
            if (id == 1330) return IdInfo{Kind::Orb, 36, 36, static_cast<uint8_t>(OrbKind::Black), true};

            // ---- portals
            if (id == 12) return IdInfo{Kind::Vehicle, 34, 86, 0, true};
            if (id == 13) return IdInfo{Kind::Vehicle, 34, 86, 1, true};
            if (id == 47) return IdInfo{Kind::Vehicle, 34, 86, 2, true};
            if (id == 111) return IdInfo{Kind::Vehicle, 34, 86, 3, true};
            if (id == 660) return IdInfo{Kind::Vehicle, 34, 86, 4, true};
            // robot, spider and dual portals: not simulated
            if (oneOf(id, {745, 1331, 286, 287})) return IdInfo{Kind::Stop, 34, 86, 0, true};
            if (id == 10) return IdInfo{Kind::Gravity, 25, 75, 0, true};
            if (id == 11) return IdInfo{Kind::Gravity, 25, 75, 1, true};
            if (id == 99) return IdInfo{Kind::Size, 31, 90, 0, true};
            if (id == 101) return IdInfo{Kind::Size, 31, 90, 1, true};
            if (id == 200) return IdInfo{Kind::Speed, 35, 44, 0, true};
            if (id == 201) return IdInfo{Kind::Speed, 33, 56, 1, true};
            if (id == 202) return IdInfo{Kind::Speed, 51, 56, 2, true};
            if (id == 203) return IdInfo{Kind::Speed, 65, 56, 3, true};
            if (id == 1334) return IdInfo{Kind::Speed, 69, 56, 4, true};

            // ---- slopes (30x30 and 60x30), the hazard variants kill
            if (oneOf(id, {289, 294, 299, 305, 309, 315, 321, 326, 331, 337, 343, 349, 353, 371, 483, 492, 651, 665,
                           673, 709, 711, 726, 728, 886, 1338, 1341, 1344, 1723, 1743, 1745, 1747, 1749, 1906})) {
                return IdInfo{Kind::Slope, 30, 30, 0, true};
            }
            if (oneOf(id, {363, 1717})) return IdInfo{Kind::SlopeHaz, 30, 30, 0, true};
            if (oneOf(id, {291, 295, 301, 307, 311, 317, 323, 327, 333, 339, 345, 351, 355, 367, 372, 484, 493, 652, 666,
                           674, 710, 712, 727, 729, 887, 1339, 1342, 1345, 1724, 1744, 1746, 1748, 1750, 1907})) {
                return IdInfo{Kind::Slope, 60, 30, 0, true};
            }
            if (oneOf(id, {364, 366, 1718})) return IdInfo{Kind::SlopeHaz, 60, 30, 0, true};
            return IdInfo{};
        }

        float num(std::unordered_map<int, std::string> const& m, int key, float def) {
            auto it = m.find(key);
            if (it == m.end()) {
                return def;
            }
            char* end = nullptr;
            float v = std::strtof(it->second.c_str(), &end);
            return end == it->second.c_str() ? def : v;
        }

        void readStart(std::unordered_map<std::string, std::string> const& kv, StartInfo& st) {
            auto get = [&](char const* key, int def) {
                auto it = kv.find(key);
                return it == kv.end() ? def : std::atoi(it->second.c_str());
            };
            // the level stores 1x as 0 and 0.5x as 1
            int sp = get("kA4", 0);
            st.speed = sp == 0 ? 1 : (sp == 1 ? 0 : std::clamp(sp, 0, 4));
            st.mini = get("kA3", 0) != 0;
            st.flipped = get("kA11", 0) != 0;
            st.mode = get("kA2", 0);
        }

        bool buildWorld(std::string const& text, World& w, std::string& err) {
            std::stringstream all(text);
            std::string seg;
            bool first = true;

            while (std::getline(all, seg, ';')) {
                if (first) {
                    first = false;
                    std::unordered_map<std::string, std::string> kv;
                    std::stringstream ss(seg);
                    std::string k, v;
                    while (std::getline(ss, k, ',') && std::getline(ss, v, ',')) {
                        kv[k] = v;
                    }
                    readStart(kv, w.start);
                    continue;
                }

                std::unordered_map<int, std::string> f;
                {
                    std::stringstream ss(seg);
                    std::string k, v;
                    while (std::getline(ss, k, ',') && std::getline(ss, v, ',')) {
                        int key = std::atoi(k.c_str());
                        if (key > 0) {
                            f[key] = v;
                        }
                    }
                }
                int id = static_cast<int>(num(f, 1, 0));
                if (id == 31) {
                    // start position object carries its own settings
                    std::unordered_map<std::string, std::string> kv;
                    std::stringstream ss(seg);
                    std::string k, v;
                    while (std::getline(ss, k, ',') && std::getline(ss, v, ',')) {
                        kv[k] = v;
                    }
                    readStart(kv, w.start);
                    w.start.x = num(f, 2, 0);
                    w.start.y = num(f, 3, 15);
                    continue;
                }

                auto info = lookup(id);
                if (!info.ok) {
                    continue;
                }

                Obj o;
                o.kind = info.kind;
                o.sub = info.sub;
                o.x = num(f, 2, 0);
                o.y = num(f, 3, 0);
                float deg = num(f, 6, 0);
                float scale = num(f, 32, 1) ;
                float sx = scale * num(f, 128, 1);
                float sy = scale * num(f, 129, 1);
                float width = info.w * sx;
                float height = info.h * sy;

                bool blockLike = o.kind == Kind::Block || o.kind == Kind::Breakable || o.kind == Kind::Slope || o.kind == Kind::SlopeHaz;
                if (blockLike) {
                    // blocks are never rotated, a quarter turn swaps the sides
                    if (static_cast<int>(std::abs(deg)) % 180 != 0) {
                        std::swap(width, height);
                    }
                    if (id == 468 && height == 5.f) {
                        height -= 3.5f;
                    }
                    if (o.kind == Kind::Slope || o.kind == Kind::SlopeHaz) {
                        bool fx = num(f, 4, 0) == 1.f;
                        bool fy = num(f, 5, 0) == 1.f;
                        int ori = static_cast<int>(deg / 90.f);
                        if (fx && fy) ori += 2;
                        else if (fx) ori += 1;
                        else if (fy) ori += 3;
                        ori %= 4;
                        if (ori < 0) ori += 4;
                        o.orient = static_cast<uint8_t>(ori);
                    }
                }
                else if (o.kind == Kind::Saw) {
                    width = info.w * sx;
                    height = width;
                }
                else {
                    float theta = -deg * 3.14159265f / 180.f;
                    o.c = std::cos(theta);
                    o.s = std::sin(theta);
                    o.rotated = std::abs(std::fmod(deg, 90.f)) > 0.001f || (static_cast<int>(std::abs(deg)) % 180 == 90);
                    if (o.rotated && std::abs(std::fmod(deg, 90.f)) <= 0.001f) {
                        // a quarter turn is just swapped sides
                        std::swap(width, height);
                        o.rotated = false;
                        o.c = 1;
                        o.s = 0;
                    }
                }
                o.hw = width * 0.5f;
                o.hh = height * 0.5f;
                if (o.kind == Kind::Saw) {
                    o.hw = info.w * sx;   // radius
                    o.hh = o.hw;
                }
                if (o.kind == Kind::Pad) {
                    bool flipY = num(f, 5, 0) == 1.f;
                    float r = std::fmod(std::abs(deg), 360.f);
                    bool turned = r > 90.f && r < 270.f;
                    o.padDown = flipY != turned;
                }

                int idx = static_cast<int>(w.objs.size());
                w.objs.push_back(o);

                size_t sec = static_cast<size_t>(std::max(0.f, o.x / kSection));
                if (sec >= w.sections.size()) {
                    w.sections.resize(sec + 1);
                }
                auto& s = w.sections[sec];
                if (blockLike) {
                    s.blocks.push_back(idx);
                }
                else if (o.kind == Kind::Spike || o.kind == Kind::Saw) {
                    s.hazards.push_back(idx);
                }
                else {
                    s.others.push_back(idx);
                }
                if (o.x > w.length) {
                    w.length = o.x + 100.f;
                }
            }

            if (w.objs.empty()) {
                err = "The level has no objects the simulator knows";
                return false;
            }
            if (w.start.mode > 4) {
                w.unsupportedMode = w.start.mode;
            }
            return true;
        }

        // ---------------------------------------------------------------- player

        struct Used {
            int id;
            std::shared_ptr<Used const> next;
        };

        bool wasUsed(std::shared_ptr<Used const> const& list, int id) {
            for (auto n = list.get(); n; n = n->next.get()) {
                if (n->id == id) return true;
            }
            return false;
        }

        // things that happen at the very start of the next tick
        enum class ActKind : uint8_t { None, WaveSize, ClearSlope, EjectUp, EjectDown };
        struct Action {
            ActKind kind = ActKind::None;
            double v = 0;
        };

        struct State {
            float x = 0, y = 15;
            double vy = 0, ay = 0;
            double time = 0;
            float size = 30;
            float floorY = 0, ceilY = 1e9f;
            int speed = 1;
            int coyote = 0;
            uint32_t frame = 0;
            Ride ride = Ride::Cube;
            bool dead = false;
            bool grounded = true;
            bool button = false, input = false, buffer = false, vbuf = false;
            bool upside = false, mini = false;
            bool gravPortal = false;
            bool velOverride = false;
            bool roundV = true;
            bool stopped = false;
            int slope = -1;              // object index of the slope we are on
            double slopeSince = 0;
            bool snapDown = false;
            Action acts[3];
            int nActs = 0;
            std::shared_ptr<Used const> used;

            float half() const { return size * 0.5f; }
            Box box() const { return {x, y, half(), half()}; }
            float grav(float v) const { return upside ? -v : v; }
            double gravD(double v) const { return upside ? -v : v; }
            void act(ActKind k, double v = 0) {
                if (nActs < 3) {
                    acts[nActs++] = {k, v};
                }
            }
        };

        // y of the lowest / highest point of an object, measured in the player's own gravity
        float gBottom(State const& s) { return s.upside ? -(s.y + s.half()) : s.y - s.half(); }
        float gTop(State const& s) { return s.upside ? -(s.y - s.half()) : s.y + s.half(); }
        float gFloor(State const& s) { return s.upside ? -s.ceilY : s.floorY; }
        float gCeil(State const& s) { return s.upside ? -s.floorY : s.ceilY; }

        float vehicleBounds(Ride r) {
            switch (r) {
                case Ride::Cube: return 1e9f;
                case Ride::Ship: return 300.f;
                case Ride::Ball: return 240.f;
                case Ride::Ufo: return 300.f;
                case Ride::Wave: return 300.f;
            }
            return 1e9f;
        }

        State initialState(World const& w) {
            State s;
            s.x = w.start.x;
            s.speed = w.start.speed;
            s.mini = w.start.mini;
            s.size = s.mini ? 18.f : 30.f;
            s.upside = w.start.flipped;
            switch (w.start.mode) {
                case 1: s.ride = Ride::Ship; break;
                case 2: s.ride = Ride::Ball; break;
                case 3: s.ride = Ride::Ufo; break;
                case 4: s.ride = Ride::Wave; s.size = s.mini ? 6.f : 10.f; break;
                default: s.ride = Ride::Cube; break;
            }
            s.floorY = 0;
            float b = vehicleBounds(s.ride);
            s.ceilY = b >= 1e8f ? 1e9f : b;
            s.y = std::max(w.start.y, s.half());
            s.grounded = true;
            return s;
        }

        // orbs: rows are [mini][speed], one table per kind and vehicle family
        double orbSpeed(OrbKind k, Ride r, bool mini, int speed) {
            static constexpr double yellowCube[2][4] = {{573.48, 603.72, 616.68, 606.42}, {458.784, 482.976, 481.734, 485.136}};
            static constexpr double yellowBall[2][4] = {{401.435993, 422.60399, 431.67599, 424.493993}, {321.148795, 338.08319, 345.34079, 339.59519}};
            static constexpr double blueCube[2][4] = {{-229.392, -241.488, -246.672, -242.568}, {-183.519, -193.185, -197.343, -194.049}};
            static constexpr double blueBall[2][4] = {{-160.574397, -169.0416, -172.6704, -169.7976}, {-128.463298, -135.2295, -138.1401, -135.8343}};
            static constexpr double pinkCube[2][4] = {{412.884, 434.7, 443.988, 436.644}, {330.318, 347.76, 355.212, 349.272}};
            static constexpr double pinkShip[2][4] = {{212.166, 223.398, 228.15, 224.37}, {169.776, 178.686, 182.52, 179.496}};
            static constexpr double pinkBall[2][4] = {{309.090595, 325.42019, 332.37539, 326.85659}, {247.287596, 260.3286, 265.923, 261.5004}};
            static constexpr double pinkUfo[2][4] = {{240.84, 253.584, 258.984, 254.718}, {192.672, 202.824, 207.198, 203.742}};
            static constexpr double redCube[2][4] = {{779.976, 821.448, 839.43, 825.174}, {621.702, 654.858, 669.222, 657.828}};
            static constexpr double redShip[2][4] = {{569.754, 599.994, 612.954, 602.694}, {637.902, 671.814, 686.286, 674.838}};
            static constexpr double redBall[2][4] = {{530.928, 559.278, 571.482, 561.816}, {423.36, 446.04, 455.76, 448.092}};
            static constexpr double redUfo[2][4] = {{577.962, 608.85, 622.026, 611.604}, {615.762, 648.648, 662.742, 651.564}};
            static constexpr double greenCube[2][4] = {{562.032, 592.056, 605.07, 594.756}, {447.336, 471.312, 481.734, 485.136}};
            static constexpr double greenShip[2][4] = {{406.08, 427.248, 432.0, 429.138}, {326.592, 343.548, 350.784, 345.06}};
            static constexpr double greenBall[2][4] = {{394.47, 415.638, 424.71, 417.528}, {314.172, 331.074, 331.074, 332.586}};
            static constexpr double greenUfo[2][4] = {{432.0, 432.0, 432.0, 432.0}, {450.576, 474.768, 485.136, 476.928}};
            int m = mini ? 1 : 0;
            int i = std::min(speed, 3);
            switch (k) {
                case OrbKind::Yellow: return r == Ride::Ball ? yellowBall[m][i] : yellowCube[m][i];
                case OrbKind::Blue: return r == Ride::Ball ? blueBall[m][i] : blueCube[m][i];
                case OrbKind::Pink:
                    return r == Ride::Ship ? pinkShip[m][i] : r == Ride::Ball ? pinkBall[m][i] : r == Ride::Ufo ? pinkUfo[m][i] : pinkCube[m][i];
                case OrbKind::Red:
                    return r == Ride::Ship ? redShip[m][i] : r == Ride::Ball ? redBall[m][i] : r == Ride::Ufo ? redUfo[m][i] : redCube[m][i];
                case OrbKind::Green:
                    return r == Ride::Ship ? greenShip[m][i] : r == Ride::Ball ? greenBall[m][i] : r == Ride::Ufo ? greenUfo[m][i] : greenCube[m][i];
                case OrbKind::Black: return -810.0;
            }
            return 0;
        }

        double padSpeed(PadKind k, Ride r, bool mini, int speed) {
            bool slow = speed == 0;
            switch (k) {
                case PadKind::Yellow:
                    if (r == Ride::Ball) return mini ? 414.7200165 : 518.4000206;
                    if (r == Ride::Ufo) return slow ? (mini ? 458.784 : 573.48) : (mini ? 691.2 : 432.0);
                    return mini ? 691.2 : 864.0;
                case PadKind::Blue: {
                    if (r == Ride::Cube || r == Ride::Wave) return mini ? -276.48 : -345.6;
                    if (r == Ride::Ball) return slow ? (mini ? -128.463298 : -160.574397) : (mini ? -165.888007 : -207.360008);
                    if (r == Ride::Ship && mini && speed >= 3) return -165.888;
                    return slow ? (mini ? -183.519 : -229.392) : (mini ? -276.48 : -345.6);
                }
                case PadKind::Pink:
                    if (r == Ride::Ship) return mini ? 241.92 : 302.4;
                    if (r == Ride::Ball) return mini ? 290.304012 : 362.880014;
                    if (r == Ride::Ufo) return mini ? 276.48 : 345.6;
                    return mini ? 449.28 : 561.6;
                case PadKind::Red:
                    if (r == Ride::Ship) return mini ? 656.64 : 544.32;
                    if (r == Ride::Ball) return mini ? 518.4000206 : 648.00002575;
                    if (r == Ride::Ufo) return mini ? 677.376 : 518.4;
                    return mini ? 864.0 : 1080.0;
            }
            return 0;
        }

        void setVel(State& s, double v, bool override) {
            s.velOverride = override;
            s.vy = v * (s.mini ? 0.8 : 1.0);
            if (v != 0) {
                s.grounded = false;
            }
        }

        // ---------------------------------------------------------------- slopes

        // which way a slope faces for a player of the given gravity (0 up, 1 down, 2 inverted up, 3 inverted down)
        int slopeOrient(Obj const& o, bool upside) {
            int r = o.orient;
            if (upside) {
                static constexpr int flip[4] = {3, 2, 1, 0};
                // 0<->3, 1<->2
                r = flip[r];
            }
            return r;
        }

        double slopeAngle(Obj const& o) {
            double a = std::atan((2.0 * o.hh) / (2.0 * o.hw));
            return (o.orient == 1 || o.orient == 3) ? -a : a;
        }

        double slopeExpectedY(Obj const& o, State const& s, bool hazard) {
            double ang = slopeAngle(o);
            double ydist = (o.orient < 2 ? 1.0 : -1.0) * (s.size / 2.f) / std::cos(static_cast<float>(ang));
            float left = o.x - o.hw;
            float bottom = o.y - o.hh;
            float top = o.y + o.hh;
            float h = 2.f * o.hh;
            float posRel = (h / (2.f * o.hw)) * (s.x - left);
            double y;
            if (ang > 0) {
                y = bottom + std::min<double>(posRel + ydist, h + s.size / 2.0);
            }
            else {
                y = top - std::min<double>(posRel - ydist, h + s.size / 2.0);
            }
            if (hazard) {
                y += o.orient > 1 ? -4 : 4;
            }
            return y;
        }

        // ---------------------------------------------------------------- one physics tick

        struct Stepper {
            World const& w;
            explicit Stepper(World const& world) : w(world) {}

            void clearSlope(State& s) const {
                s.slope = -1;
                s.slopeSince = 0;
                s.snapDown = false;
            }

            Obj const& slopeObj(State const& s) const { return w.objs[s.slope]; }

            void collideBlock(State& s, State const& prev, Obj const& o, bool breakable, int idx, int const* pots, int nPots) const {
                if (s.upside != prev.upside && !s.gravPortal) {
                    return;
                }
                float clip = (s.ride == Ride::Ship || s.ride == Ride::Ufo) ? 7.f : 10.f;
                float bottom = gBottom(s);
                float bTop = s.upside ? -(o.y - o.hh) : o.y + o.hh;
                float bBottom = s.upside ? -(o.y + o.hh) : o.y - o.hh;

                if (s.slope >= 0 && slopeAngle(slopeObj(s)) > 0) {
                    bottom = bottom + static_cast<float>(std::sin(slopeAngle(slopeObj(s))) * s.size / 2.0);
                    clip = 7.f;
                    if (bTop - bottom < 2.f) {
                        return;
                    }
                }
                for (int i = 0; i < nPots; ++i) {
                    Obj const& sl = w.objs[pots[i]];
                    float blockComp = sl.orient < 2 ? o.y + o.hh : o.y - o.hh;
                    float slopeComp = sl.orient < 2 ? sl.y - sl.hh : sl.y + sl.hh;
                    if (blockComp - slopeComp < 2.f) {
                        return;
                    }
                }

                bool padHitBefore = !prev.grounded && prev.vy <= 0 && s.vy > 0;
                Box inner{s.x, s.y, 4.5f, 4.5f};
                Obj ob = o;
                ob.rotated = false;
                if (overlapObj(inner, ob)) {
                    if (breakable) {
                        s.used = std::make_shared<Used>(Used{idx, s.used});
                    }
                    else {
                        s.dead = true;
                    }
                    return;
                }
                if (s.ride != Ride::Wave && bTop - bottom <= clip && (padHitBefore || s.vy <= 0 || s.gravPortal)) {
                    s.y = s.grav(bTop) + s.grav(s.size * 0.5f);
                    if (!padHitBefore) {
                        s.grounded = true;
                    }
                    if (s.slope >= 0 && slopeAngle(slopeObj(s)) < 0) {
                        clearSlope(s);
                    }
                }
                else if (s.ride == Ride::Ship || s.ride == Ride::Ufo || s.ride == Ride::Ball) {
                    if (gTop(s) - bBottom <= clip - 1.f && s.vy > 0) {
                        s.y = s.grav(bBottom) - s.grav(s.size * 0.5f);
                        s.vy = 0;
                    }
                }
            }

            void collideSlope(State& s, State const& prev, Obj const& o, int idx, int* pots, int& nPots) const {
                if (nPots < 16) {
                    pots[nPots++] = idx;
                }
                double expY = slopeExpectedY(o, s, false);
                if (o.orient < 2 && expY <= s.y) return;
                if (o.orient >= 2 && expY >= s.y) return;
                float slBottom = s.upside ? -(o.y + o.hh) : o.y - o.hh;
                float slTop = s.upside ? -(o.y - o.hh) : o.y + o.hh;
                if (s.ride == Ride::Cube && gTop(s) - slBottom < 16.f) return;

                if (s.ride == Ride::Wave) {
                    s.dead = true;
                    return;
                }
                float left = o.x - o.hw;
                int go = slopeOrient(o, s.upside);
                if (prev.slope < 0 && go == 1 && s.vy <= 0 && s.x - left < 0) {
                    s.y = s.grav(slTop + s.size / 2.f);
                    s.grounded = true;
                    return;
                }
                if (prev.slope < 0 && go == 2 && s.vy >= 0 && s.x - left < 0) {
                    s.y = s.grav(slBottom - s.size / 2.f);
                    s.vy = 0;
                    return;
                }

                bool take = s.slope < 0;
                if (!take) {
                    Obj const& ps = slopeObj(s);
                    // the stored slope no longer applies, is the same one, or this one is higher
                    bool touching = overlapObj(s.box(), ps);
                    take = !touching || s.slope == idx
                        || (slopeOrient(ps, s.upside) == go && s.grav(static_cast<float>(expY)) > s.grav(static_cast<float>(slopeExpectedY(ps, s, false))));
                }
                if (!take) {
                    return;
                }
                bool hasSlope = prev.slope >= 0;
                double pAngle = std::atan((prev.vy * kDt) / (kSpeedX[s.speed] * kDt));
                if (slopeOrient(o, prev.upside) > 1) {
                    pAngle = -pAngle;
                }
                double ang = slopeAngle(o);
                bool projected = o.orient == 1 ? (pAngle * 5.0 <= ang) : (pAngle <= ang);
                bool snapDn = o.orient == 1 && s.vy > 0 && s.x - left > 0;
                bool attach = hasSlope ? s.vy <= 0 : (projected || snapDn);
                if (attach) {
                    s.grounded = true;
                    s.slope = idx;
                    if (snapDn && !hasSlope) {
                        s.vy = 0;
                        s.y = (o.y + o.hh) + s.size / 2.f;
                        s.snapDown = true;
                    }
                    if (s.slopeSince == 0) {
                        s.slopeSince = prev.time;
                    }
                }
            }

            void collideSlopeHazard(State& s, Obj const& o) const {
                double expY = slopeExpectedY(o, s, true);
                if (o.orient < 2 && expY <= s.y) return;
                if (o.orient >= 2 && expY >= s.y) return;
                s.dead = true;
            }

            bool touchesSlopeHazard(State const& s, Obj const& o) const {
                Box hb{s.x, s.y, s.half(), s.half() + 4.f};
                if (!overlapObj(hb, o)) {
                    return false;
                }
                double expY = slopeExpectedY(o, s, true);
                return o.orient < 2 ? expY > s.y : expY < s.y;
            }

            // after movement: keep the player glued to / eject from the slope it is on
            void slopeCalc(State& s, State const& prev) const {
                Obj const& o = slopeObj(s);
                int go = slopeOrient(o, prev.upside);
                float top = o.y + o.hh;
                float slTop = s.upside ? -(o.y - o.hh) : top;
                double ang = slopeAngle(o);
                float h = 2.f * o.hh, wdt = 2.f * o.hw;

                if (go == 0) {
                    if (!overlapObj(s.box(), o)) {
                        s.act(ActKind::ClearSlope);
                    }
                    float prevBottom = prev.upside ? -(s.y + s.half()) : s.y - s.half();
                    (void)prevBottom;
                    // bottom of the previous position against this slope's top
                    float pb = prev.upside ? -(prev.y + prev.half()) : prev.y - prev.half();
                    float sTopPrev = prev.upside ? -(o.y - o.hh) : top;
                    if (pb != sTopPrev) {
                        double e = slopeExpectedY(o, s, false);
                        s.y = static_cast<float>(prev.upside ? std::min<double>(s.y, e) : std::max<double>(s.y, e));
                    }
                    float bot = gBottom(s);
                    if (s.grounded && (bot == slTop || (bot > slTop && false))) {
                        double vel = 0.9 * std::min(1.12 / s.gravD(ang), 1.54) * (h * kSpeedX[s.speed] / wdt);
                        double t = std::clamp(10.0 * (s.time - s.slopeSince), 0.4, 1.0);
                        if (s.ride == Ride::Ball || s.ride == Ride::Ship) vel *= 0.75;
                        if (s.ride == Ride::Ufo) vel *= 0.7499;
                        vel *= t;
                        s.act(ActKind::EjectUp, vel);
                    }
                }
                else if (go == 1) {
                    if (s.vy > 0) {
                        s.act(ActKind::ClearSlope);
                    }
                    float pb = prev.upside ? -(prev.y + prev.half()) : prev.y - prev.half();
                    float prevTop = prev.upside ? -(o.y - o.hh) : top;
                    if (pb != prevTop || s.snapDown) {
                        State pst = prev;
                        s.y = std::max<float>(s.y, static_cast<float>(slopeExpectedY(o, pst, false)));
                        s.y = static_cast<float>(std::max<double>(std::min<double>(s.y, slopeExpectedY(o, s, false)), o.y - s.size / 2.0));
                    }
                    if (s.y + s.half() <= o.y) {
                        static constexpr double falls[4] = {226.044054, 280.422108, 348.678108, 421.200108};
                        double vel = -falls[std::min(s.speed, 3)] * (h / wdt);
                        s.vy = 0;
                        s.act(ActKind::EjectDown, vel);
                    }
                }
                else if (go == 2) {
                    if (s.vy < 0) {
                        s.act(ActKind::ClearSlope);
                        return;
                    }
                    s.vy = 0;
                    float slBottomTop = s.upside ? -(o.y - o.hh) : top;
                    if (s.grav(s.y) < slBottomTop) {
                        s.y = s.grav(std::max<float>(s.grav(s.y), s.grav(static_cast<float>(slopeExpectedY(o, s, false)))));
                    }
                    if (s.grav(s.y) >= slBottomTop) {
                        s.y = s.grav(slBottomTop);
                        s.vy = roundVel(prev.ay * kDt);
                        s.act(ActKind::ClearSlope);
                    }
                }
            }

            // ---- portals, orbs and pads
            void enterVehicle(State& s, State const& prev, Ride next) const {
                Ride old = prev.ride;
                s.size = s.mini ? 18.f : 30.f;
                if (old == Ride::Wave) {
                    s.vy *= 0.9;
                }
                s.ride = next;
                switch (next) {
                    case Ride::Cube:
                        if (old != Ride::Ball) s.vy = s.vy / 2.0;
                        if (old == Ride::Wave) s.vy = s.vy / 2.0;
                        if (old == Ride::Ship && s.input) s.buffer = true;
                        break;
                    case Ride::Ship:
                        s.vy = (old == Ride::Ufo || old == Ride::Wave) ? s.vy / 4.0 : s.vy / 2.0;
                        break;
                    case Ride::Ball:
                        if (s.input) s.vbuf = true;
                        if (old == Ride::Ship || old == Ride::Ufo) s.vy = s.vy / 2.0;
                        break;
                    case Ride::Ufo:
                        if ((old == Ride::Ship || old == Ride::Wave) && s.input) s.buffer = true;
                        s.vy = s.vy / (old == Ride::Ship ? 4.0 : 2.0);
                        break;
                    case Ride::Wave:
                        s.act(ActKind::WaveSize);
                        break;
                }
            }

            void collideEffect(State& s, State const& prev, Obj const& o, int idx) const {
                auto markUsed = [&]() { s.used = std::make_shared<Used>(Used{idx, s.used}); };
                switch (o.kind) {
                    case Kind::Orb: {
                        if (s.buffer || (prev.buffer && !s.button) || (s.ride == Ride::Ball && s.vbuf)) {
                            s.buffer = false;
                            s.vbuf = false;
                            markUsed();
                            auto k = static_cast<OrbKind>(o.sub);
                            if (s.ride != Ride::Wave) {
                                if (k == OrbKind::Black) {
                                    s.vy = -810.0;
                                }
                                else {
                                    s.vy = orbSpeed(k, s.ride, s.mini, s.speed);
                                    s.grounded = false;
                                    if (k == OrbKind::Green) {
                                        s.velOverride = true;
                                    }
                                }
                            }
                            if (k == OrbKind::Blue || k == OrbKind::Green) {
                                s.upside = !s.upside;
                            }
                            if (s.ride == Ride::Ball) {
                                s.input = false;
                            }
                        }
                        break;
                    }
                    case Kind::Pad: {
                        auto k = static_cast<PadKind>(o.sub);
                        if (k == PadKind::Blue) {
                            if (o.padDown != s.upside) {
                                return;
                            }
                            if (s.upside != prev.upside) {
                                return;
                            }
                            s.upside = !s.upside;
                            if (s.ride == Ride::Wave) {
                                s.vy = -s.vy;
                            }
                        }
                        if (s.ride != Ride::Wave) {
                            s.vy = padSpeed(k, s.ride, s.mini, s.speed);
                        }
                        s.grounded = false;
                        s.gravPortal = false;
                        markUsed();
                        break;
                    }
                    case Kind::Gravity: {
                        markUsed();
                        bool up = o.sub == 1;
                        if (up != s.upside) {
                            s.vy = -s.vy / 2.0;
                            s.upside = up;
                            s.gravPortal = true;
                        }
                        break;
                    }
                    case Kind::Size:
                        markUsed();
                        s.mini = o.sub == 1;
                        break;
                    case Kind::Speed:
                        markUsed();
                        s.speed = o.sub;
                        break;
                    case Kind::Vehicle: {
                        markUsed();
                        Ride next = static_cast<Ride>(o.sub);
                        if (next != s.ride) {
                            enterVehicle(s, prev, next);
                        }
                        float bounds = vehicleBounds(next);
                        float cap = std::min(bounds, 1e6f);
                        s.floorY = std::max(0.f, 30.f * std::ceil((o.y - (cap / 2.f + 30.f)) / 30.f));
                        s.ceilY = bounds >= 1e8f ? 1e9f : s.floorY + bounds;
                        break;
                    }
                    default:
                        break;
                }
            }

            bool touchesEffect(State const& s, State const& prev, Obj const& o, int idx) const {
                if (wasUsed(s.used, idx)) {
                    return false;
                }
                if (overlapObj(s.box(), o)) {
                    return true;
                }
                // orbs can still be clicked one tick after the player has left them
                return o.kind == Kind::Orb && overlapObj(prev.box(), o);
            }

            State step(State const& prev, bool press) const {
                State s = prev;
                s.frame++;
                s.time += kDt;
                s.x = static_cast<float>(s.x + kSpeedX[s.speed] * kDt);
                s.y = static_cast<float>(s.y + s.gravD(s.vy) * kDt);
                s.grounded = false;
                s.velOverride = false;
                s.gravPortal = false;
                s.roundV = true;

                if (s.button != press) {
                    s.button = press;
                    s.input = press;
                    s.buffer = press;
                }

                // actions queued by the previous tick
                for (int i = 0; i < s.nActs; ++i) {
                    Action a = s.acts[i];
                    switch (a.kind) {
                        case ActKind::WaveSize: s.size = s.mini ? 6.f : 10.f; break;
                        case ActKind::ClearSlope: clearSlope(s); break;
                        case ActKind::EjectUp: s.vy = roundVel(a.v); clearSlope(s); break;
                        case ActKind::EjectDown: s.vy = a.v; clearSlope(s); break;
                        default: break;
                    }
                }
                s.nActs = 0;

                int pots[16];
                int nPots = 0;

                // a downhill slope keeps the player grounded
                if (s.slope >= 0 && slopeOrient(slopeObj(s), s.upside) == 1) {
                    s.grounded = true;
                }

                size_t cur = static_cast<size_t>(std::clamp(static_cast<int>(s.x / kSection), 0, static_cast<int>(w.sections.size()) - 1));
                Section const* secs[3] = {nullptr, nullptr, nullptr};
                if (!w.sections.empty()) {
                    if (cur > 0) secs[0] = &w.sections[cur - 1];
                    secs[1] = &w.sections[cur];
                    if (cur + 1 < w.sections.size()) secs[2] = &w.sections[cur + 1];
                }

                // portals, orbs and pads, in level order
                for (auto sec : secs) {
                    if (!sec) continue;
                    for (int idx : sec->others) {
                        if (s.dead || s.stopped) break;
                        Obj const& o = w.objs[idx];
                        if (o.kind == Kind::Stop) {
                            if (overlapObj(s.box(), o)) {
                                s.stopped = true;
                            }
                            continue;
                        }
                        if (touchesEffect(s, prev, o, idx)) {
                            collideEffect(s, prev, o, idx);
                        }
                    }
                }
                // blocks and slopes, last to first
                for (int i = 2; i >= 0; --i) {
                    if (!secs[i] || s.dead || s.stopped) continue;
                    for (auto it = secs[i]->blocks.rbegin(); it != secs[i]->blocks.rend(); ++it) {
                        if (s.dead) break;
                        int idx = *it;
                        Obj const& o = w.objs[idx];
                        switch (o.kind) {
                            case Kind::Block:
                                if (overlapObj(s.box(), o)) collideBlock(s, prev, o, false, idx, pots, nPots);
                                break;
                            case Kind::Breakable:
                                if (!wasUsed(s.used, idx) && overlapObj(s.box(), o)) collideBlock(s, prev, o, true, idx, pots, nPots);
                                break;
                            case Kind::Slope:
                                if (overlapObj(s.box(), o)) collideSlope(s, prev, o, idx, pots, nPots);
                                break;
                            case Kind::SlopeHaz:
                                if (touchesSlopeHazard(s, o)) {
                                    collideSlopeHazard(s, o);
                                }
                                break;
                            default:
                                break;
                        }
                    }
                }
                // spikes and saws
                for (auto sec : secs) {
                    if (!sec) continue;
                    for (int idx : sec->hazards) {
                        if (s.dead || s.stopped) break;
                        Obj const& o = w.objs[idx];
                        bool hit = o.kind == Kind::Saw ? overlapSaw(s.box(), o) : overlapObj(s.box(), o);
                        if (hit) {
                            s.dead = true;
                        }
                    }
                }
                if (s.dead || s.stopped) {
                    return s;
                }

                post(s, prev);
                return s;
            }

            void post(State& s, State const& prev) const {
                if (s.mini != prev.mini) {
                    s.size = s.mini ? s.size * 0.6f : s.size / 0.6f;
                }

                if (gBottom(s) <= gFloor(s) && !s.velOverride && s.vy <= 0) {
                    s.y = s.grav(gFloor(s)) + s.grav(s.size * 0.5f);
                    s.grounded = true;
                }

                if (s.y > 1476.3f || (s.upside && s.y - s.half() < s.floorY)) {
                    s.dead = true;
                    return;
                }

                float prevBottomNow = prev.upside ? -(s.y + s.half()) : s.y - s.half();
                float prevFloor = prev.upside ? -prev.ceilY : prev.floorY;
                if (prevBottomNow > prevFloor && s.upside == prev.upside && !s.grounded && s.vy <= 0) {
                    if (prev.grounded && !prev.input) {
                        s.coyote = 0;
                    }
                    s.coyote++;
                }
                else {
                    s.coyote = INT_MAX;
                }

                switch (s.ride) {
                    case Ride::Cube: cubeUpdate(s, prev); break;
                    case Ride::Ship: shipUpdate(s); break;
                    case Ride::Ball: ballUpdate(s, prev); break;
                    case Ride::Ufo: ufoUpdate(s); break;
                    case Ride::Wave: s.ay = 0; s.buffer = false; break;
                }

                if (!s.velOverride) {
                    double newVel = s.vy + s.ay * kDt;
                    if (!s.grounded && prev.grounded && ((!s.input && (prev.button || !s.button)) || s.buffer)
                        && prevBottomNow > prevFloor && s.size == prev.size) {
                        s.y = static_cast<float>(s.y + roundVel(prev.gravD(prev.ay) * kDt) * kDt);
                        if (s.gravPortal && s.ride != Ride::Ship) {
                            newVel = -newVel;
                        }
                        if (s.vy == 0) {
                            newVel += roundVel(prev.ay * kDt);
                        }
                    }
                    s.vy = newVel;
                }
                if (s.roundV) {
                    s.vy = roundVel(s.vy);
                }

                if (s.slope >= 0) {
                    slopeCalc(s, prev);
                }

                clampVehicle(s);
            }

            void clampVehicle(State& s) const {
                switch (s.ride) {
                    case Ride::Cube: {
                        if (s.vy < -810.0) s.vy = -810.0;
                        float innerTop = s.upside ? -(s.y - 4.5f) : s.y + 4.5f;
                        if (innerTop >= gCeil(s)) s.dead = true;
                        break;
                    }
                    case Ride::Ship:
                    case Ride::Ufo: {
                        if (s.ride == Ride::Ship) {
                            s.buffer = false;
                        }
                        double lo = s.mini ? -406.566 : -345.6;
                        double hi = s.mini ? 508.248 : 432.0;
                        s.vy = std::clamp(s.vy, lo, hi);
                        if (s.ride == Ride::Ufo) {
                            s.input = s.button;
                        }
                        if (gTop(s) > gCeil(s)) {
                            if (s.vy > 0) setVel(s, 0, false);
                            s.y = s.grav(gCeil(s)) - s.grav(s.size * 0.5f);
                        }
                        break;
                    }
                    case Ride::Ball: {
                        s.vy = std::clamp(s.vy, -810.0, 810.0);
                        if (s.grav(s.y) >= gCeil(s) && s.vy > 0) {
                            setVel(s, 0, true);
                            if (s.input) s.upside = !s.upside;
                        }
                        break;
                    }
                    case Ride::Wave: {
                        float top = s.grav(s.y + s.grav(s.size));
                        float bottom = s.grav(s.y - s.grav(s.size));
                        s.vy = (s.input ? 1.0 : -1.0) * kSpeedX[s.speed] * (s.mini ? 2.0 : 1.0);
                        if (bottom <= gFloor(s)) {
                            s.y = s.grav(gFloor(s) + s.size);
                            if (bottom == gFloor(s) && !s.input) s.vy = 0;
                        }
                        else if (top >= gCeil(s)) {
                            s.y = s.grav(gCeil(s) - s.size);
                            if (top == gCeil(s) && s.input) s.vy = 0;
                        }
                        break;
                    }
                }
            }

            void cubeUpdate(State& s, State const& prev) const {
                s.ay = kCubeFall[s.speed];
                if (s.gravPortal && s.gravD(s.vy) > 350 && s.speed > 1) {
                    s.ay -= 6.48;
                }
                bool jump = false;
                if (s.grounded) {
                    if (s.input) {
                        jump = true;
                    }
                    else {
                        setVel(s, 0, true);
                    }
                    s.buffer = false;
                }
                if (s.upside && s.input && s.coyote < 10) {
                    jump = true;
                    s.buffer = false;
                }
                if (jump) {
                    if (s.slope >= 0 && slopeObj(s).orient == 0) {
                        Obj const& o = slopeObj(s);
                        double t = std::clamp(10.0 * (s.time - s.slopeSince), 0.4, 1.0);
                        double v = 0.9 * std::min(1.12 / slopeAngle(o), 1.54) * (o.hh * kSpeedX[s.speed] / o.hw);
                        setVel(s, 0.25 * t * v + kCubeJump[s.speed], prev.input);
                    }
                    else {
                        setVel(s, kCubeJump[s.speed], prev.input);
                    }
                    s.grounded = false;
                }
            }

            void shipUpdate(State& s) const {
                s.buffer = false;
                if (s.grounded) {
                    setVel(s, 0, !s.input);
                }
                double knee = s.gravD(kShipKnee[s.speed]);
                if (s.input) {
                    s.ay = s.vy <= knee ? (s.mini ? 1643.5872 : 1397.0491) : (s.mini ? 1314.86976 : 1117.64328);
                }
                else {
                    s.ay = s.vy >= knee ? (s.mini ? -1577.85408 : -1341.1719) : (s.mini ? -1051.8984 : -894.11464);
                }
                if (s.grav(s.y) >= gCeil(s)) {
                    setVel(s, 0, false);
                }
            }

            void ballUpdate(State& s, State const& prev) const {
                if (!prev.velOverride || prev.slope >= 0) {
                    s.ay = -1676.46672;
                }
                if (!s.input) {
                    s.vbuf = false;
                }
                bool jump = false;
                if (s.grounded) {
                    if (s.input && (prev.buffer || !prev.input || s.vbuf)) {
                        jump = true;
                    }
                    else {
                        setVel(s, 0, true);
                    }
                    s.buffer = false;
                }
                else if (s.buffer && s.coyote < (s.upside ? 16 : 1)) {
                    jump = true;
                }
                if (jump) {
                    static constexpr double jumpV[5] = {-172.044007, -181.11601, -185.00401, -181.92601, -181.92601};
                    double nv = jumpV[s.speed];
                    if (s.slope >= 0 && slopeObj(s).orient == 0) {
                        Obj const& o = slopeObj(s);
                        nv -= s.gravD(0.300000001 * roundVel(0.16875 * std::min(1.12 / slopeAngle(o), 1.54) * (o.hh * kSpeedX[s.speed] / o.hw)));
                    }
                    s.upside = !s.upside;
                    setVel(s, nv, prev.buffer || s.vbuf);
                    s.vbuf = false;
                    s.buffer = false;
                    s.input = false;
                    s.roundV = false;
                }
            }

            void ufoUpdate(State& s) const {
                if (s.buffer) {
                    s.vy = std::max(s.vy, s.mini ? 358.992 : 371.034);
                    s.velOverride = true;
                    s.buffer = false;
                    s.grounded = false;
                }
                else {
                    if (s.vy > s.gravD(kShipKnee[s.speed])) {
                        s.ay = s.mini ? -1969.92 : -1671.84;
                    }
                    else {
                        s.ay = s.mini ? -1308.96 : -1114.56;
                    }
                    if (s.grounded) {
                        setVel(s, 0, true);
                    }
                    if (s.button) {
                        s.input = false;
                    }
                }
            }
        };

        // ---------------------------------------------------------------- search

        struct Decision {
            std::vector<Toggle> plan;
            uint32_t death;
            uint32_t nextK;
            size_t nextH;
            uint32_t t0;
        };

        constexpr uint32_t kHolds[] = {0, 1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 18, 22, 26, 32, 40, 52, 70};
        constexpr size_t kHoldCount = sizeof(kHolds) / sizeof(kHolds[0]);

    }   // namespace

    // ====================================================================== SimSearch

    SimSearch& SimSearch::get() {
        static SimSearch instance;
        return instance;
    }

    SimSearch::~SimSearch() {
        m_cancel = true;
        if (m_thread.joinable()) {
            m_thread.join();
        }
    }

    void SimSearch::start(std::string levelString, double timeLimitSec) {
        if (m_running) {
            return;
        }
        if (m_thread.joinable()) {
            m_thread.join();
        }
        m_cancel = false;
        m_hasResult = false;
        m_progress = 0.0;
        m_ticks = 0;
        m_tries = 0;
        m_running = true;
        {
            std::lock_guard<std::mutex> g(m_lock);
            m_note = "Reading the level";
            m_result = SimResult{};
        }
        m_thread = std::thread([this, text = std::move(levelString), timeLimitSec]() mutable {
            this->work(std::move(text), timeLimitSec);
        });
    }

    void SimSearch::cancel() {
        m_cancel = true;
    }

    SimResult SimSearch::takeResult() {
        std::lock_guard<std::mutex> g(m_lock);
        m_hasResult = false;
        return std::move(m_result);
    }

    std::string SimSearch::status() {
        std::lock_guard<std::mutex> g(m_lock);
        char buf[160];
        std::snprintf(buf, sizeof(buf), "%s  %.1f%%  tried %llu  ticks %llu", m_note.c_str(), m_progress.load(),
            static_cast<unsigned long long>(m_tries.load()), static_cast<unsigned long long>(m_ticks.load()));
        return buf;
    }

    void SimSearch::work(std::string levelString, double timeLimitSec) {
        SimResult out;
        auto finish = [&]() {
            {
                std::lock_guard<std::mutex> g(m_lock);
                m_result = std::move(out);
                m_note = "Done";
            }
            m_hasResult = true;
            m_running = false;
        };

        World world;
        std::string err;
        if (!buildWorld(levelString, world, err)) {
            out.failed = true;
            out.note = err;
            finish();
            return;
        }
        out.length = world.length;
        if (world.unsupportedMode >= 0) {
            out.stopped = true;
            out.note = "The level starts in a game mode the simulator does not support (cube, ship, ball, ufo and wave are supported)";
            finish();
            return;
        }

        Stepper stepper(world);
        auto const t0 = std::chrono::steady_clock::now();
        auto timeUp = [&]() {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > timeLimitSec;
        };

        std::vector<State> hist;
        hist.reserve(1 << 15);
        hist.push_back(initialState(world));
        std::vector<Toggle> plan;
        std::vector<Decision> stack;
        std::vector<Toggle> bestPlan;
        uint32_t bestTick = 0;
        float bestX = 0;
        uint64_t ticks = 0;
        constexpr uint32_t kAhead = 90;
        constexpr uint32_t kBack = 260;
        constexpr size_t kMaxStack = 600;
        constexpr uint32_t kMaxTicks = 240u * 60u * 12u;

        {
            std::lock_guard<std::mutex> g(m_lock);
            m_note = "Searching";
        }

        enum class Phase { Forward, Search };
        Phase phase = Phase::Forward;
        uint32_t death = 0, k = 0;
        size_t h = 0;
        bool stopped = false;
        bool done = false;
        std::string stopNote;

        auto remember = [&](State const& s) {
            if (s.frame > bestTick) {
                bestTick = s.frame;
                bestX = s.x;
                bestPlan = plan;
            }
        };

        while (!done) {
            if (m_cancel) {
                out.failed = true;
                out.note = "Cancelled";
                break;
            }
            if (timeUp()) {
                out.failed = true;
                out.note = "Time limit reached";
                break;
            }

            if (phase == Phase::Forward) {
                // run until death, the end or something unsupported (in batches to stay responsive)
                for (int batch = 0; batch < 4096; ++batch) {
                    State s = stepper.step(hist.back(), hist.back().button);
                    ticks++;
                    if (s.stopped) {
                        remember(hist.back());
                        stopped = true;
                        stopNote = "Reached an object the simulator can't handle";
                        done = true;
                        break;
                    }
                    if (s.dead) {
                        remember(hist.back());
                        death = static_cast<uint32_t>(hist.size() - 1);   // the step that killed us
                        k = 0;
                        h = 0;
                        phase = Phase::Search;
                        break;
                    }
                    hist.push_back(s);
                    if (s.x >= world.length) {
                        remember(s);
                        out.completed = true;
                        done = true;
                        break;
                    }
                    if (hist.size() > kMaxTicks) {
                        out.failed = true;
                        out.note = "Tick limit reached";
                        done = true;
                        break;
                    }
                }
                m_progress = std::min(100.0, static_cast<double>(hist.back().x) / std::max(1.f, world.length) * 100.0);
                m_ticks = ticks;
                continue;
            }

            // ---- search: try one click pattern ending before `death`
            if (k > kBack || k > death) {
                if (stack.empty()) {
                    out.failed = true;
                    out.note = "No way past tick " + std::to_string(death);
                    break;
                }
                Decision d = std::move(stack.back());
                stack.pop_back();
                plan = std::move(d.plan);
                death = d.death;
                k = d.nextK;
                h = d.nextH;
                hist.resize(d.t0 + 1);
                continue;
            }

            uint32_t const at = death - k;
            uint32_t const hold = kHolds[h];
            uint32_t const candK = k;
            (void)candK;
            if (++h >= kHoldCount) {
                h = 0;
                ++k;
            }

            State const& base = hist[at];
            bool const flipTo = !base.button;
            std::vector<State> trial;
            trial.reserve(kAhead + 64);
            State cur = base;
            bool ok = true;
            bool reachedEnd = false;
            bool hitStop = false;
            uint32_t const target = death + kAhead;
            for (uint32_t t = at; t < target; ++t) {
                bool press = cur.button;
                if (t == at) press = flipTo;
                else if (hold > 0 && t == at + hold) press = !flipTo;
                State nxt = stepper.step(cur, press);
                ticks++;
                if (nxt.stopped) {
                    hitStop = true;
                    break;
                }
                if (nxt.dead) {
                    ok = false;
                    break;
                }
                trial.push_back(nxt);
                cur = nxt;
                if (cur.x >= world.length) {
                    reachedEnd = true;
                    break;
                }
            }
            m_tries++;
            m_ticks = ticks;
            if (!ok) {
                continue;
            }

            // commit: keep everything before `at`, then the trial path
            Decision dec;
            dec.plan = plan;
            dec.death = death;
            dec.nextK = k;
            dec.nextH = h;
            dec.t0 = at;
            stack.push_back(std::move(dec));
            if (stack.size() > kMaxStack) {
                stack.erase(stack.begin());
            }

            while (!plan.empty() && plan.back().tick >= at) {
                plan.pop_back();
            }
            plan.push_back({at, flipTo});
            if (hold > 0) {
                plan.push_back({at + hold, !flipTo});
            }
            hist.resize(at + 1);
            for (auto& st : trial) {
                hist.push_back(std::move(st));
            }
            remember(hist.back());
            m_progress = std::min(100.0, static_cast<double>(hist.back().x) / std::max(1.f, world.length) * 100.0);

            if (reachedEnd) {
                out.completed = true;
                done = true;
            }
            else if (hitStop) {
                stopped = true;
                stopNote = "Reached an object the simulator can't handle";
                done = true;
            }
            else {
                phase = Phase::Forward;
            }
        }

        out.simTicks = ticks;
        if (out.completed) {
            out.toggles = plan;
            out.ticks = static_cast<uint32_t>(hist.size());
            out.x = hist.back().x;
            out.note = "Level completed in the simulator";
        }
        else {
            out.toggles = bestPlan;
            out.ticks = bestTick;
            out.x = bestX;
            if (stopped) {
                out.stopped = true;
                out.toggles = plan;
                out.ticks = static_cast<uint32_t>(hist.size());
                out.x = hist.back().x;
                out.note = stopNote;
            }
        }
        m_progress = out.completed ? 100.0 : std::min(100.0, static_cast<double>(out.x) / std::max(1.f, world.length) * 100.0);
        finish();
    }

}
