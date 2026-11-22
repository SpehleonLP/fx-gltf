#pragma once
// How a validation pass over a glTF document says what is wrong with it.

#include "gltf_validate.h"
#include "Support/load_record.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

namespace fx::gltf
{

// Where a pass is in the document, spelled out only when something there is wrong. `key` is null at
// the root, and `index` is kNoIndex where the key is no array.
struct document_path
{
	static constexpr size_t kNoIndex = SIZE_MAX;

	document_path const* parent{nullptr};
	char const* key{nullptr};
	size_t index{kNoIndex};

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

}
