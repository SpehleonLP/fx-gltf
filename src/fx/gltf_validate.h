#pragma once

#include <cstddef>
#include <cstdint>

struct load_record;

namespace fx::gltf
{

struct Document;

// Whether the buffers' bytes are in the document: the rules about what the bytes say hold only then.
enum class buffer_bytes : uint8_t { Skipped, Loaded };

// Validate lists this many breaks and then says how many it left out.
inline constexpr size_t kMaxValidationEntries = 50;

// Whether every index in the document names something, every extent holds its bytes, and every count,
// type and value a reader takes on trust is what it takes it for; an optional index may be -1. Every
// break is an Error in `record.validation` under its path. The loaders return no document that fails
// this, so a reader of a loaded one checks an optional index against -1 and nothing else. This is
// safety, not conformance: what no reader relies on is not looked at. What an extension says is
// ExtensionsAndExtras::Unpack's to validate.
[[nodiscard]] bool Validate(Document const& doc, buffer_bytes bytes, load_record & record);

}
