// exodus_compare_images REFERENCE IMAGE [HEATMAP]: exit code 0 if they match.
#include "image_compare.h"
#include "platform/image_io.h"

#include <cstdio>

int main(int argc, char** argv) {
    using namespace exo;
    if (argc != 3 && argc != 4) {
        std::fprintf(stderr, "usage: exodus_compare_images REFERENCE IMAGE [HEATMAP]\n");
        return 2;
    }
    auto reference = test::loadPng(argv[1]), actual = test::loadPng(argv[2]);
    for (auto* image : {&reference, &actual})
        if (!image->ok()) {
            std::fprintf(stderr, "%s\n", image->error().c_str());
            return 2;
        }
    test::Image heatmap;
    auto difference = test::compareImages(*reference, *actual, {}, &heatmap);
    if (!difference) {
        std::fprintf(stderr, "%s\n", difference.error().c_str());
        return 1;
    }
    std::printf("%s: %s\n", difference->pass ? "match" : "DIFFERENT", difference->describe().c_str());
    if (argc == 4 && !difference->pass)
        if (const Status s = savePng(argv[3], heatmap.size, heatmap.rgba); !s)
            std::fprintf(stderr, "%s\n", s.error().c_str());
    return difference->pass ? 0 : 1;
}
