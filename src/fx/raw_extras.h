#pragma once
// The `extensions` and `extras` every glTF struct may carry, kept as the document spells them. The
// typed extensions are read out of these and merged back into them (fx/extensions), so a key nothing
// here knows survives a load and a save.

#include "Schema/schema_raw.h"

namespace fx::gltf
{

struct raw_extras
{
	Schema::raw_value extensions;
	Schema::raw_value extras;

	bool empty() const { return extensions.empty() && extras.empty(); }
	bool operator==(raw_extras const& b) const
	{
		return Schema::RawEqual(extensions, b.extensions) && Schema::RawEqual(extras, b.extras);
	}
};

}
