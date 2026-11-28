#include "Formats.hpp"

#include <fstream>
#include <sstream>

using namespace geode::prelude;

namespace echo {

    char const* formatName(ExportFormat format) {
        switch (format) {
            case ExportFormat::MhrJson: return "MHR JSON";
            case ExportFormat::Text: return "Plain text";
            case ExportFormat::Csv: return "CSV";
        }
        return "?";
    }

    std::string exportDir() {
        return Mod::get()->getSaveDir().string() + "/exports";
    }

    Result<std::string> exportMacro(Macro const& macro, ExportFormat format) {
        if (macro.inputs.empty()) {
            return Err("The macro is empty");
        }

        std::ostringstream out;
        char const* ext = ".txt";

        switch (format) {
            case ExportFormat::MhrJson: {
                // {"meta":{"fps":240},"events":[{"frame":..,"down":..,"p2":..}]}  (jump events only)
                ext = ".json";
                out << "{\n  \"meta\": {\"fps\": 240.0},\n  \"events\": [\n";
                bool first = true;
                for (auto const& in : macro.inputs) {
                    if (in.button != 1) {
                        continue;
                    }
                    if (!first) {
                        out << ",\n";
                    }
                    first = false;
                    out << "    {\"frame\": " << in.frame << ", \"down\": " << (in.down ? "true" : "false")
                        << ", \"p2\": " << (in.player2 ? "true" : "false") << "}";
                }
                out << "\n  ]\n}\n";
                break;
            }
            case ExportFormat::Text: {
                // first line: ticks per second, then "<frame> <down> <player2>" per line
                ext = ".txt";
                out << "240\n";
                for (auto const& in : macro.inputs) {
                    out << in.frame << " " << (in.down ? 1 : 0) << " " << (in.player2 ? 1 : 0) << "\n";
                }
                break;
            }
            case ExportFormat::Csv: {
                ext = ".csv";
                out << "frame,button,down,player2\n";
                for (auto const& in : macro.inputs) {
                    out << in.frame << "," << in.button << "," << (in.down ? 1 : 0) << "," << (in.player2 ? 1 : 0) << "\n";
                }
                break;
            }
        }

        std::string name = sanitizeName(macro.name.empty() ? "macro" : macro.name);
        if (name.empty()) {
            name = "macro";
        }
        (void)utils::file::createDirectoryAll(exportDir());
        std::string path = exportDir() + "/" + name + ext;

        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file.is_open()) {
            return Err("Could not open the file for writing");
        }
        file << out.str();
        file.flush();
        if (!file.good()) {
            return Err("Failed while writing the file");
        }
        return Ok(path);
    }

}
