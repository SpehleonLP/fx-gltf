#pragma once
// How a validation pass over a glTF document says what is wrong with it.

#include "gltf.h"
#include "gltf_validate.h"
#include "Support/load_record.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fx::gltf
{

// Where a pass is in the document, spelled out only when something there is wrong. A path points at its
// parent, so a name longer than one key lives as long as the expression that spells it: at("a")("b").
struct document_path
{
	static constexpr size_t kNoIndex = SIZE_MAX;

	document_path const* parent{nullptr};
	char const* key{nullptr}; // null at the root
	size_t index{kNoIndex};   // kNoIndex where the key is no array

	document_path operator()(char const* name, size_t at = kNoIndex) const { return { this, name, at }; }

	std::vector<std::string> Segments() const
	{
		std::vector<std::string> path;
		for (document_path const* at = this; at != nullptr; at = at->parent)
		{
			if (at->index != kNoIndex)
			{
				path.push_back(IndexSegment(at->index));
			}
			if (at->key)
			{
				path.emplace_back(at->key);
			}
		}
		std::reverse(path.begin(), path.end());
		return path;
	}
};

inline constexpr document_path kDocumentRoot{};

inline char const* NameOf(Accessor::Type type)
{
	char const* const names[] = { "no type", "SCALAR", "VEC2", "VEC3", "VEC4", "MAT2", "MAT3", "MAT4" };
	return size_t(type) < std::size(names) ? names[size_t(type)] : "no type";
}

class validation_report
{
public:
	explicit validation_report(load_record & record) : m_record(record) {}

	void Fail(document_path const& at, std::string && text)
	{
		if (m_breaks++ < kMaxValidationEntries)
		{
			PushEntry(m_record.validation, load_severity::Error, at.Segments(), 0, 0, std::move(text));
		}
	}

	void Required(document_path const& at, int64_t index, size_t size, char const* what)
	{
		if (index < 0 || uint64_t(index) >= size)
		{
			Fail(at, std::format("{} is not one of the document's {} {}", index, size, what));
		}
	}

	void Optional(document_path const& at, int64_t index, size_t size, char const* what)
	{
		if (index != -1)
		{
			Required(at, index, size, what);
		}
	}

	// A material's reference to a texture: an index among the document's `textures` when set, and a
	// texCoord naming a UV set, which glTF numbers from 0. Every reader of the reference (the decode,
	// the cook's UV-pair and transform reads) takes texCoord as an index on this check.
	void TextureReference(document_path const& at, Material::Texture const& texture, size_t textures)
	{
		Optional(at("index"), texture.index, textures, "textures");
		if (texture.texCoord < 0)
		{
			Fail(at("texCoord"), std::format("{} names no UV set", texture.texCoord));
		}
	}

	// Whether an accessor has the shape `wanted` names, which is what `has` says.
	bool Shape(document_path const& at, Accessor const& accessor, bool has, char const* wanted)
	{
		if (!has)
		{
			Fail(at, std::format("is {} of component type {}, not {}", NameOf(accessor.type), int(accessor.componentType), wanted));
		}
		return has;
	}

	// Whether the pass found nothing; says what the list leaves out.
	[[nodiscard]] bool Finish()
	{
		if (m_breaks > kMaxValidationEntries)
		{
			PushEntry(m_record.validation, load_severity::Error, {}, 0, 0,
				std::format("{} more problems are not listed", m_breaks - kMaxValidationEntries));
		}
		return m_breaks == 0;
	}

private:
	load_record & m_record;
	size_t m_breaks{0};
};

// Each material's five core texture slots, against a document of `textures` textures. Validate runs it
// over a Document; ValidateTextureIndices over a document Validate cannot take.
void MaterialTextureIndices(std::span<Material const> materials, size_t textures, validation_report & report);

}
