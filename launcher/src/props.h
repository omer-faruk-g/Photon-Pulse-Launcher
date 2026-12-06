// props.h — basit .properties okuma/yazma (diğer satırlar ve yorumlar korunur). render.properties için.
#pragma once
#include <string>
#include <vector>

#include "platform.h"

namespace hl {

struct Props {
    std::vector<std::string> lines;
    bool        load(const fs::path& p);  // dosya yoksa boş, false
    std::string get(const std::string& key, const std::string& def) const;
    void        set(const std::string& key, const std::string& value);  // varsa satırı değiştirir, yoksa ekler
    bool        save(const fs::path& p) const;
};

} // namespace hl
