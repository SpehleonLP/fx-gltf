#pragma once
// The glTF structs' schema tables: what each reads and writes, one row per key. The row macros are
// here because the extension tables (fx/extensions) and the formats that embed fx structs are written
// with them too.

#include "gltf.h"
#include "Schema/schema_table.h"

#include <string>
#include <vector>

namespace fx::gltf
{

// The structs another format's table nests.
extern const Schema::Set kAccessorSet;
extern const Schema::Set kAssetSet;
extern const Schema::Set kBufferSet;
extern const Schema::Set kBufferViewSet;
extern const Schema::Set kImageSet;
extern const Schema::Set kSamplerSet;
extern const Schema::Set kMaterialSet;
extern const Schema::Set kTextureSet;
extern const Schema::Set kMaterialTextureSet;
extern const Schema::Set kMaterialNormalTextureSet;
extern const Schema::Set kDocumentSet;

// The elements of a list of plain values.
extern const Schema::Field kFloatValue;
extern const Schema::Field kInt32Value;
extern const Schema::Field kUInt32Value;
extern const Schema::Field kStringValue;
extern const Schema::Field kRawValue;

// A default instance of every struct, for the writer's omission rule.
template <typename T>
inline const T kDefault{};

// Set::empty for a struct that says itself whether it is there at all.
template <typename T>
bool IsEmpty(void const* in)
{
	return static_cast<T const*>(in)->empty();
}

// Set::finish for a struct whose presence in the document is a value.
template <typename T>
bool MarkPresent(void* out, std::string&)
{
	static_cast<T*>(out)->is_empty = false;
	return true;
}

// Set::finish for a struct with a uri: decoded once, where it is read (see DecodeUriReference), and
// written as it is held. An embedded payload is as long as its file, so it is no Text row, which
// formats the value again to compare it.
template <typename T>
bool DecodeUri(void* out, std::string& why)
{
	std::string & uri = static_cast<T*>(out)->uri;
	auto decoded = detail::DecodeUriReference(uri);
	if(!decoded)
	{
		why = "'" + uri + "' is not a valid percent-encoded uri";
		return false;
	}
	uri = std::move(*decoded);
	return true;
}

// The accessors of a key that is read and never written: the writer always finds the default.
template <typename T, auto M>
consteval Schema::Locator ReadOnly()
{
	return Schema::Locator{ Schema::Rows<T>::template Member<M>().mut,
		[](void const*) -> void const*
		{
			return &(kDefault<T>.*M);
		} };
}

}

// A row of T's table for the member whose name is the key. FX_LIST reads a null element as `{}`: files
// saved before these tables spell an element at its defaults that way.
#define FX_ROW(T, m, k, ...) \
	{ .key = #m, .kind = ::Schema::Kind::k, .at = ::Schema::Rows<T>::Member<&T::m>() __VA_OPT__(,) __VA_ARGS__ }
// Fixed floats (std::array, glm::vec3).
#define FX_FLOATS(T, m, n, ...) FX_ROW(T, m, Array __VA_OPT__(,) __VA_ARGS__, .count = n, .elem = &::fx::gltf::kFloatValue)
// A struct read by `set`, and a list of structs read by `set`.
#define FX_STRUCT(T, m, set, ...) FX_ROW(T, m, Nested __VA_OPT__(,) __VA_ARGS__, .child = &set)
#define FX_LIST(T, m, set, ...) \
	FX_ROW(T, m, Sequence __VA_OPT__(,) __VA_ARGS__, .null_as_empty = true, .child = &set, .container = ::Schema::MakeContainer<decltype(T::m)>())
// A list of plain values.
#define FX_VALUES(T, m, value, ...) \
	FX_ROW(T, m, Sequence __VA_OPT__(,) __VA_ARGS__, .elem = &value, .container = ::Schema::MakeContainer<decltype(T::m)>())
// A nested key whose rows belong to the same struct.
#define FX_GROUP(name, set, ...) { .key = name, .kind = ::Schema::Kind::Nested, .at = ::Schema::Self() __VA_OPT__(,) __VA_ARGS__, .child = &set }
// The two hooks every glTF struct keeps as it came.
#define FX_EXTENSIONS_AND_EXTRAS(T) \
	{ .key = "extensions", .kind = ::Schema::Kind::Raw, \
	  .at = ::Schema::Rows<T>::Member<&T::extensionsAndExtras, &::fx::gltf::raw_extras::extensions>() }, \
	{ .key = "extras", .kind = ::Schema::Kind::Raw, \
	  .at = ::Schema::Rows<T>::Member<&T::extensionsAndExtras, &::fx::gltf::raw_extras::extras>() }
