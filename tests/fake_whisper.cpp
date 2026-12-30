// Stands in for the speech recognizer in the tests: checks what it is given and "hears" always the same.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

int main(int argc, char** argv)
{
    std::map<std::string, std::string> options;
    for (int i = 1; i + 1 < argc; ++i)
        if (argv[i][0] == '-') options[argv[i]] = argv[i + 1];
    char header[44] = {};
    FILE* wav = std::fopen(options["-f"].c_str(), "rb");
    FILE* model = std::fopen(options["-m"].c_str(), "rb");
    if (!wav || !model || std::fread(header, 1, 44, wav) != 44) return 2;
    std::uint32_t rate = 0, bytes = 0;
    std::uint16_t channels = 0;
    std::memcpy(&rate, header + 24, 4);
    std::memcpy(&channels, header + 22, 2);
    std::memcpy(&bytes, header + 40, 4);
    std::fclose(wav);
    std::fclose(model);
    if (rate != 16000 || channels != 1 || bytes < 5 * 32000 || bytes > 7 * 32000 || options["-l"] != "auto") return 3;
    std::fprintf(stderr, "whisper_print_progress_callback: progress =  50%%\n");
    FILE* out = std::fopen((options["-of"] + ".json").c_str(), "wb");
    if (!out) return 4;
    std::fprintf(out, "{\"transcription\": [");
    struct { const char* text; int from, to; } words[] = {{"", 0, 10}, {" Hello", 10, 400}, {" there.", 400, 1900}, {" This", 1900, 2500}, {" is", 2500, 2700}, {" a", 2700, 2800}, {" test.", 2800, 4000}, {" Thank", 5000, 5400}, {" you.", 5400, 5800}};
    bool first = true;
    for (const auto& w : words) {
        std::fprintf(out, "%s{\"offsets\": {\"from\": %d, \"to\": %d}, \"text\": \"%s\"}", first ? "" : ", ", w.from, w.to, w.text);
        first = false;
    }
    std::fprintf(out, "]}");
    std::fclose(out);
}
