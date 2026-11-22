#include "kre_dds.h"
#include "fx/gltf_tables.h"
#include <optional>
#include <string_view>

namespace KRE
{

char const* MimeForStorage(DdsStorage storage)
{
	switch(storage)
	{
	case DdsStorage::Raw:              return "image/dds";
	case DdsStorage::Lz4:              return "image/dds+lz4";
	case DdsStorage::DeinterleavedLz4: return "image/dds+lz4x";
	}
	return "image/dds";
}

std::optional<DdsStorage> StorageFromMime(std::string_view mime)
{
	if(mime == "image/dds")      return DdsStorage::Raw;
	//	Our own downgraded output names the image with MSFT's spelling; both denote
	//	a plain DDS, so this is the same storage under a different name.
	if(mime == kMsftDdsMime)     return DdsStorage::Raw;
	if(mime == "image/dds+lz4")  return DdsStorage::Lz4;
	if(mime == "image/dds+lz4x") return DdsStorage::DeinterleavedLz4;
	return std::nullopt;
}

}

namespace {

//	One char per output channel, in r,g,b,a order. Upper and lower case are the
//	same source channel: the mask is a permutation, not a case-sensitive token,
//	and authored files use both spellings.
char SwizzleToChar(Rhi::ComponentSwizzle s)
{
	switch(s)
	{
	case Rhi::ComponentSwizzle::Zero: return '0';
	case Rhi::ComponentSwizzle::One:  return '1';
	case Rhi::ComponentSwizzle::R:    return 'r';
	case Rhi::ComponentSwizzle::G:    return 'g';
	case Rhi::ComponentSwizzle::B:    return 'b';
	case Rhi::ComponentSwizzle::A:    return 'a';
	}
	return 'r';
}

//	Returns false for anything outside the alphabet so the caller can report the
//	offending mask rather than silently substituting a channel.
bool CharToSwizzle(char c, Rhi::ComponentSwizzle& out)
{
	switch(c)
	{
	case '0':           out = Rhi::ComponentSwizzle::Zero; return true;
	case '1':           out = Rhi::ComponentSwizzle::One;  return true;
	case 'r': case 'R': out = Rhi::ComponentSwizzle::R;    return true;
	case 'g': case 'G': out = Rhi::ComponentSwizzle::G;    return true;
	case 'b': case 'B': out = Rhi::ComponentSwizzle::B;    return true;
	case 'a': case 'A': out = Rhi::ComponentSwizzle::A;    return true;
	default: return false;
	}
}

}  // namespace

namespace KRE
{

//	Exposed because the sidecar parser needs the same spelling with a real error on
//	failure, and a second implementation of a permutation parser is exactly how two
//	spellings drift apart.
std::optional<Rhi::ComponentMapping> ParseMask(std::string_view mask)
{
	std::string s(mask);

	//	3 chars means opaque: alpha is not stored, so it reads as 1.
	if(s.size() == 3)
		s.push_back('1');

	if(s.size() != 4)
		return std::nullopt;

	Rhi::ComponentMapping out;
	if(!CharToSwizzle(s[0], out.r) || !CharToSwizzle(s[1], out.g)
	|| !CharToSwizzle(s[2], out.b) || !CharToSwizzle(s[3], out.a))
		return std::nullopt;

	return out;
}

namespace
{

//	Both codecs refuse what they do not know, and their rows skip it with a warning: an unknown
//	storage stays Raw, and a malformed mask stays disengaged, so a hand-broken file keeps the
//	format's own remap rather than gaining a third behaviour.
const Schema::TextCodec k_storage{
	[](std::string_view text, void* out)
	{
		auto const parsed = StorageFromMime(text);
		if(parsed)
		{
			*static_cast<DdsStorage*>(out) = *parsed;
		}
		return parsed.has_value();
	},
	[](void const* in, std::string& out)
	{
		out = MimeForStorage(*static_cast<DdsStorage const*>(in));
	},
	"KRE_texture_dds storage"
};

using Swizzle = std::optional<Rhi::ComponentMapping>;
const Schema::TextCodec k_swizzle{
	[](std::string_view text, void* out)
	{
		auto const parsed = ParseMask(text);
		if(parsed)
		{
			*static_cast<Swizzle*>(out) = parsed;
		}
		return parsed.has_value();
	},
	[](void const* in, std::string& out)
	{
		out.clear();
		if(auto const& swizzle = *static_cast<Swizzle const*>(in))
		{
			out = { SwizzleToChar(swizzle->r), SwizzleToChar(swizzle->g), SwizzleToChar(swizzle->b), SwizzleToChar(swizzle->a) };
		}
	},
	"[01rgbaRGBA]{3,4} swizzle mask"
};

const Schema::Field k_textureDdsFields[] = {
	FX_ROW(texture_dds, source, Int32, .required = true),
	FX_ROW(texture_dds, uncompressedSize, UInt32),
	FX_ROW(texture_dds, storage, Text, .items = Schema::ItemPolicy::SkipWithWarning, .text = &k_storage),
	FX_ROW(texture_dds, swizzle, Text, .items = Schema::ItemPolicy::SkipWithWarning, .text = &k_swizzle),
};

}

//	A dds using none of our additions IS an MSFT_texture_dds, so it is written as one (see
//	Extensions::Texture): that is what keeps KRE_texture_dds out of extensionsRequired and lets a
//	stock viewer open the asset. The choice is per-texture and does not depend on the output encoding.
const Schema::Set kTextureDdsSet{ k_textureDdsFields, &fx::gltf::kDefault<texture_dds>, "KRE_texture_dds",
	Schema::UnknownKeys::Ignore,
	[](void const* in)
	{
		auto const& dds = *static_cast<texture_dds const*>(in);
		return dds.empty() || dds.IsPlainDds();
	} };

}  // namespace KRE
