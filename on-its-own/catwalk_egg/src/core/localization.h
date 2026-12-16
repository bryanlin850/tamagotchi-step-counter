// Display localization. English stays the default for existing eggs.
#pragma once

#include <stdint.h>

namespace luna {

enum class Language : uint8_t { English, Slovak };

const char* translate(Language language, const char* english);

}  // namespace luna
