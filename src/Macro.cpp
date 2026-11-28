#include "Macro.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace geode::prelude;

namespace echo {

    void Macro::clear() {
        inputs.clear();
    }

    void Macro::truncateFrom(uint32_t frame) {
        auto it = std::lower_bound(
            inputs.begin(), inputs.end(), frame,
            [](Input const& in, uint32_t f) { return in.frame < f; }
        );
        inputs.erase(it, inputs.end());
    }

    size_t Macro::indexAtOrAfter(uint32_t frame) const {
        auto it = std::lower_bound(
            inputs.begin(), inputs.end(), frame,
            [](Input const& in, uint32_t f) { return in.frame < f; }
        );
        return static_cast<size_t>(it - inputs.begin());
    }

    Result<> Macro::save(std::string const& path) const {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            return Err("Could not open the file for writing");
        }
        out << "echo3 " << fps << "\n";
        for (auto const& in : inputs) {
            out << in.frame << " " << in.sub << " " << in.button << " " << (in.down ? 1 : 0) << " "
                << (in.player2 ? 1 : 0) << "\n";
        }
        out.flush();
        if (!out.good()) {
            return Err("Failed while writing the file");
        }
        return Ok();
    }

    static bool jsonFlag(matjson::Value const& v) {
        if (v.isBool()) {
            return v.asBool().unwrapOr(false);
        }
        return v.asInt().unwrapOr(0) != 0;
    }

    static Result<Macro> loadMhrJson(std::string const& text) {
        auto parsed = matjson::Value::parse(text);
        if (parsed.isErr()) {
            return Err("Invalid JSON macro");
        }
        auto root = std::move(parsed).unwrap();
        if (!root.isObject() || !root.contains("events")) {
            return Err("JSON file is not a supported macro");
        }

        double fps = 60.0;
        if (root.contains("meta")) {
            auto const& meta = root["meta"];
            if (meta.isObject() && meta.contains("fps")) {
                fps = meta["fps"].asDouble().unwrapOr(60.0);
            }
        }
        if (!(fps > 0.0)) {
            return Err("Macro has an invalid FPS");
        }
        double const scale = 240.0 / fps;

        auto events = root["events"].asArray();
        if (events.isErr()) {
            return Err("Macro has no event list");
        }

        Macro macro;
        macro.fps = 240.f;
        for (auto const& ev : events.unwrap()) {
            if (!ev.isObject() || !ev.contains("frame") || !ev.contains("down")) {
                continue;
            }
            Input in;
            auto frame = ev["frame"].asDouble().unwrapOr(0.0);
            in.frame = static_cast<uint32_t>(std::llround(frame * scale));
            in.down = jsonFlag(ev["down"]);
            in.button = 1;
            in.player2 = ev.contains("p2") && jsonFlag(ev["p2"]);
            macro.inputs.push_back(in);
        }
        std::stable_sort(macro.inputs.begin(), macro.inputs.end(), [](Input const& a, Input const& b) {
            return a.frame != b.frame ? a.frame < b.frame : a.sub < b.sub;
        });
        return Ok(std::move(macro));
    }

    Result<Macro> Macro::load(std::string const& path) {
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open()) {
            return Err("Could not open the file");
        }
        std::stringstream buffer;
        buffer << file.rdbuf();
        std::string text = buffer.str();

        auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            return Err("The file is empty");
        }
        if (text[first] == '{') {
            return loadMhrJson(text);
        }

        std::istringstream in(text);
        std::string head;
        in >> head;

        Macro macro;
        macro.fps = 240.f;

        if (head == "echo2" || head == "echo3") {
            bool const hasSub = head == "echo3";
            float fps = 0.f;
            if (!(in >> fps) || !(fps > 0.f)) {
                return Err("Macro header is invalid");
            }
            double const scale = 240.0 / fps;
            while (true) {
                uint32_t frame = 0, sub = 0;
                int button = 1, down = 0, p2 = 0;
                if (!(in >> frame)) break;
                if (hasSub && !(in >> sub)) break;
                if (!(in >> button >> down >> p2)) break;
                Input input;
                input.frame = static_cast<uint32_t>(std::llround(frame * scale));
                input.sub = sub;
                input.button = (button >= 1 && button <= 3) ? button : 1;
                input.down = down != 0;
                input.player2 = p2 != 0;
                macro.inputs.push_back(input);
            }
        }
        else {
            // legacy Echo / plain text: first value is the fps
            char* end = nullptr;
            double fps = std::strtod(head.c_str(), &end);
            if (end == head.c_str() || !(fps > 0.0)) {
                return Err("Unrecognised macro format");
            }
            double const scale = 240.0 / fps;
            uint32_t frame = 0;
            int down = 0, p2 = 0;
            while (in >> frame >> down >> p2) {
                Input input;
                input.frame = static_cast<uint32_t>(std::llround(frame * scale));
                input.button = 1;
                input.down = down != 0;
                input.player2 = p2 != 0;
                macro.inputs.push_back(input);
            }
        }

        std::stable_sort(macro.inputs.begin(), macro.inputs.end(), [](Input const& a, Input const& b) {
            return a.frame != b.frame ? a.frame < b.frame : a.sub < b.sub;
        });
        return Ok(std::move(macro));
    }

    std::string macroDir() {
        return Mod::get()->getSaveDir().string() + "/macros";
    }

    std::string sanitizeName(std::string name) {
        std::string out;
        for (char c : name) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                c == '_' || c == '-' || c == ' ') {
                out.push_back(c);
            }
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        while (!out.empty() && out.front() == ' ') out.erase(out.begin());
        return out;
    }

    std::vector<std::string> listMacros() {
        std::vector<std::string> names;
        auto dir = macroDir();
        (void)utils::file::createDirectoryAll(dir);
        auto entries = utils::file::readDirectory(dir);
        if (entries.isErr()) {
            return names;
        }
        for (auto const& entry : entries.unwrap()) {
            std::string full = entry.string();
            auto slash = full.find_last_of("/\\");
            std::string file = slash == std::string::npos ? full : full.substr(slash + 1);
            auto dot = file.find_last_of('.');
            if (dot == std::string::npos) {
                continue;
            }
            std::string ext = file.substr(dot);
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (ext == ".echo" || ext == ".txt" || ext == ".json") {
                names.push_back(file);
            }
        }
        std::sort(names.begin(), names.end());
        return names;
    }

}
