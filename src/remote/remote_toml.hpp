// ngb-remote SETTING get/set on settings.toml text (RC16 B1): "section.key" addresses `key = value` under [section].
// Text-level and minimal on purpose: the caller validates the result with the real loader (settings::load_from_file)
// before it writes it, so a bad value never reaches the file. Pure; host-testable.
#pragma once

#include <string>

namespace ngb::remote {

// The raw value text of section.key ("balanced", "\"deko3d\"", "1.5"); false when absent.
bool toml_get(const std::string& text, const std::string& dotted_key, std::string* value);
// A copy of `text` with section.key set to `value` (raw TOML: quote strings yourself). An existing key keeps its line
// position; a missing key is appended to its section; a missing section is appended at the end. False on a bad key.
bool toml_set(const std::string& text, const std::string& dotted_key, const std::string& value, std::string* out);
// "deko3d" -> "\"deko3d\""; numbers, true/false and already-quoted text pass through.
std::string toml_value_literal(const std::string& v);

}  // namespace ngb::remote
