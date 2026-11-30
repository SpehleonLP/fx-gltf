// ------------------------------------------------------------
// Copyright(c) 2018 Jesse Yurkovich
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// See the LICENSE file in the repo root for full license information.
// ------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iosfwd>
#include <optional>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>
#include <filesystem>

#include "raw_extras.h"
#define GLTF_SAVE 1

#if (defined(__cplusplus) && __cplusplus >= 201703L) || (defined(_HAS_CXX17) && _HAS_CXX17 == 1)
#define FX_GLTF_HAS_CPP_17
#include <string_view>
#endif

#ifndef JSON_ERROR
#define JSON_ERROR
struct JsonError
{
	std::string file;
	std::string what;
};
#endif

struct load_record;
namespace Schema { struct Set; }

namespace fx
{
namespace base64
{
    namespace detail
    {
        // clang-format off
        constexpr std::array<char, 64> EncodeMap =
        {
            'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
            'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
            'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
            'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'
        };

        constexpr std::array<char, 256> DecodeMap =
        {
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 62, -1, -1, -1, 63,
            52, 53, 54, 55, 56, 57, 58, 59, 60, 61, -1, -1, -1, -1, -1, -1,
            -1,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14,
            15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, -1, -1, -1, -1, -1,
            -1, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40,
            41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
            -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
        };
        // clang-format on
    } // namespace detail

#if defined(FX_GLTF_HAS_CPP_17)
    bool TryDecode(std::string_view in, std::vector<uint8_t> & out);
#else
    bool TryDecode(std::string const& in, std::vector<uint8_t> & out);
#endif
} // namespace base64

namespace gltf
{
    namespace detail
    {
        struct ChunkHeader
        {
            uint32_t chunkLength{};
            uint32_t chunkType{};
        };

        struct GLBHeader
        {
            uint32_t magic{};
            uint32_t version{};
            uint32_t length{};

            ChunkHeader jsonHeader{};
        };

        constexpr uint32_t DefaultMaxBufferCount = 8;
        constexpr uint32_t DefaultMaxMemoryAllocation = 1024 * 1024 * 1024;
        constexpr std::size_t HeaderSize{ sizeof(GLBHeader) };
        constexpr std::size_t ChunkHeaderSize{ sizeof(ChunkHeader) };
        constexpr uint32_t GLBHeaderMagic = 0x46546c67u;
        // Our lf_glb CBOR variant. Same GLB header + BIN framing as a standard GLB;
        // only the file magic differs, so the loader distinguishes the two by the
        // first 4 bytes and decodes the structural chunk as CBOR instead of JSON.
        // Little-endian target: this u32 equals the bytes 'C','B','O','R' in file order.
        constexpr uint32_t GLBHeaderMagicCBOR = 0x524f4243u;
        constexpr uint32_t GLBChunkJSON = 0x4e4f534au;
        constexpr uint32_t GLBChunkBIN = 0x004e4942u;

        constexpr char const * const MimetypeApplicationOctet = "data:application/octet-stream;base64";
        constexpr char const * const MimetypeImagePNG = "data:image/png;base64";
        constexpr char const * const MimetypeImageJPG = "data:image/jpeg;base64";
	}

	class invalid_gltf_document : public std::runtime_error
    {
    public:
        explicit invalid_gltf_document(char const * message)
            : std::runtime_error(message)
        {
        }

        invalid_gltf_document(char const * message, std::string_view const& extra)
            : std::runtime_error(CreateMessage(message, extra).c_str())
        {
        }

    private:
        std::string CreateMessage(char const * message, std::string_view const& extra)
        {
            return std::string(message).append(" : ").append(extra);
        }
    };

	struct Buffer;
	struct DataContext;
	struct Document;
	struct ReadQuotas;

	// The directory a document's external uris resolve against, and the directory they may reach. A
	// document file's own path and a directory are both paths, and taking one for the other reads a
	// level off, so the root is minted from what the caller has: the document's file (Of) or a
	// directory (Directory). Either reaches only below that directory, as a file the user picked
	// does (owner 11-29); Within widens the reach to the package or source tree that holds it.
	class document_root
	{
	public:
		static document_root Of(std::filesystem::path const& documentFilePath);
		static document_root Directory(std::filesystem::path const& directory);

		// The same directory, reaching anything below `holder`, which contains it.
		document_root Within(std::filesystem::path const& holder) const;

		std::filesystem::path const& path() const { return _path; }
		std::filesystem::path const& within() const { return _within; }

	private:
		document_root(std::filesystem::path&& path, std::filesystem::path&& within) : _path(std::move(path)), _within(std::move(within)) {}

		std::filesystem::path _path;
		std::filesystem::path _within;
	};

	namespace detail
	{
		// The one rule for an external uri, buffer or image (owner 11-29): an RFC 3986 relative
		// reference, the UTF-8 text the parse decoded, names the file below root.path(). nullopt for
		// an empty uri, an absolute path, a scheme, or a reference whose real path (`..` and symlinks
		// resolved) leaves root.within().
		std::optional<std::filesystem::path> ResolveRelativeUri(document_root const& root, std::string_view uri);

		// The file a uri reads (owner 11-29): ResolveRelativeUri's file when one is there; else the one
		// regular file of that file name in the subdirectories of root.within(), for every document,
		// below its own root only (a package's folder, or the directory of a file opened by itself; desk
		// 11-29). The search enters no directory symlink, and a file is judged as the direct hit is, by
		// its real path. nullopt, with `why` naming the uri (and every candidate, when there are
		// several), when the uri is refused or no single file answers it.
		std::optional<std::filesystem::path> LocateUriFile(document_root const& root, std::string_view uri, std::string & why);

		// glTF 2.0 URIs are percent-encoded (RFC 3986 §2.1). nullopt on a '%' not followed by two
		// hex digits: the parse refuses such a uri rather than reading past it.
		std::optional<std::string> PercentDecodeUri(std::string_view uri);

		// RFC 3986 §3.1: `scheme ":"` at the start of the raw text, scheme = ALPHA *( ALPHA / DIGIT /
		// "+" / "-" / "." ). "C:/x" has scheme "C"; "./a:b" and "dir/x:y" have none.
		bool HasUriScheme(std::string_view reference);

		// What the parse stores for a uri field. The reference is split BEFORE anything is decoded
		// (RFC 3986 §2.4), so an encoded delimiter stays data:
		//  - with a scheme: `data:` is decoded whole, anything else is kept verbatim for the reader
		//    to refuse by name;
		//  - without: cut at the first '?' or '#', decode the path, and prepend "./" when the decoded
		//    first segment holds a ':' (§4.2), so "a%3Ab" is the file "a:b" and not scheme "a".
		// nullopt on a malformed escape in the part that is decoded.
		std::optional<std::string> DecodeUriReference(std::string_view raw);

		// The whole of a file laid out as a GLB.
		[[nodiscard]] std::optional<std::vector<std::byte>> ReadGlbBytes(std::istream & input, ReadQuotas const& readQuotas, load_record & record);
		[[nodiscard]] bool LoadBuffers(std::vector<Buffer> & buffers, DataContext const& dataContext, load_record & record);
		// What a save refuses in a document's buffers, every problem named; nullopt when it can be saved.
		[[nodiscard]] std::optional<JsonError> ValidateBuffers(std::vector<Buffer> const& buffers, bool useBinaryFormat, std::string const& documentFilePath);

		// Reads a document's structure, JSON text or CBOR bytes, through its table, and writes one.
		[[nodiscard]] bool ReadStructure(std::string_view bytes, bool isCbor, void * document, Schema::Set const& set, load_record & record);
		// A file laid out as a GLB under another magic (a sprite, a particle system): reads its JSON chunk,
		// then loads `buffers`, a member of `document`, from its BIN chunk; null leaves them unloaded.
		[[nodiscard]] bool ReadContainer(std::span<std::byte const> binary, uint32_t Magic, void * document, Schema::Set const& set, std::vector<Buffer> * buffers, std::optional<document_root> const& bufferRoot, ReadQuotas const& readQuotas, load_record & record);
		[[nodiscard]] std::optional<JsonError> WriteStructure(void const* document, Schema::Set const& set, bool useCbor, bool pretty, std::string & bytes, std::string const& file);
		[[nodiscard]] std::optional<JsonError> Save(void const* document, Schema::Set const& set, std::vector<Buffer> const& buffers, std::string const& documentFilePath, bool useBinaryFormat, uint32_t Magic);
    } // namespace detail

    namespace defaults
    {
        constexpr std::array<float, 16> IdentityMatrix{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
        constexpr std::array<float, 4> IdentityRotation{ 0, 0, 0, 1 };
        constexpr std::array<float, 4> IdentityVec4{ 1, 1, 1, 1 };
        constexpr std::array<float, 3> IdentityVec3{ 1, 1, 1 };
        constexpr std::array<float, 3> NullVec3{ 0, 0, 0 };
        constexpr float IdentityScalar = 1;
        constexpr float FloatSentinel = 10000;

        constexpr bool AccessorNormalized = false;

        constexpr float MaterialAlphaCutoff = 0.5f;
        constexpr bool MaterialDoubleSided = false;
    } // namespace defaults

    using Attributes = std::unordered_map<std::string, uint32_t>;

    struct NeverEmpty
    {
        bool empty() const noexcept
        {
            return false;
        }
    };
	
	struct AccessorBlueprint
    {
		enum class ComponentType : uint16_t
        {
            None = 0,
            Byte = 5120,
            UnsignedByte = 5121,
            Short = 5122,
            UnsignedShort = 5123,
			Int = 5124,
            UnsignedInt = 5125,
            Float = 5126
        };

        enum class Type : uint8_t
        {
            None,
            Scalar,
            Vec2,
            Vec3,
            Vec4,
            Mat2,
            Mat3,
            Mat4
        };

		static int32_t GetComponentSizeInBytes(ComponentType componentType)
		{
			switch(componentType)
			{
			default:							return 0;
			case ComponentType::Byte:			return 1;
			case ComponentType::UnsignedByte:	return 1;
			case ComponentType::Short:			return 2;
			case ComponentType::UnsignedShort:	return 2;
			case ComponentType::Int:			return 4;
			case ComponentType::UnsignedInt:	return 4;
			case ComponentType::Float:			return 4;
			}
		}
		static int32_t GetNoComponentsInType(Type type)
		{
			switch(type)
			{
			default:			return 0;
			case Type::Scalar:	return 1;
			case Type::Vec2:	return 2;
			case Type::Vec3:	return 3;
			case Type::Vec4:	return 4;
			case Type::Mat2:	return 4;
			case Type::Mat3:	return 9;
			case Type::Mat4:	return 16;
			}
		}
		static int32_t GetTypeSizeInBytes(Type type, ComponentType componentType)  { return GetNoComponentsInType(type) * GetComponentSizeInBytes(componentType); }

		inline int32_t GetComponentSizeInBytes() const { return GetComponentSizeInBytes(componentType); }
		inline int32_t GetNoComponentsInType() const { return GetNoComponentsInType(type); }
		inline int32_t GetTypeSizeInBytes() const { return GetTypeSizeInBytes(type, componentType); }
		inline uint32_t byteLength() const { return GetTypeSizeInBytes(type, componentType) * count; }

        int32_t bufferView{ -1 };
        uint32_t byteOffset{};
        uint32_t count{};
        bool normalized{ defaults::AccessorNormalized };

        ComponentType componentType{ ComponentType::None };
        Type type{ Type::None };
	};
	
    struct Accessor : public AccessorBlueprint
    {
	typedef AccessorBlueprint::ComponentType ComponentType;
	typedef AccessorBlueprint::Type Type;
		
        struct Sparse
        {
            struct Indices : NeverEmpty
            {
                uint32_t bufferView{};
                uint32_t byteOffset{};
                ComponentType componentType{ ComponentType::None };

                raw_extras extensionsAndExtras{};
            };

            struct Values : NeverEmpty
            {
                uint32_t bufferView{};
                uint32_t byteOffset{};

                raw_extras extensionsAndExtras{};
            };

            int32_t count{};
            Indices indices{};
            Values values{};

            raw_extras extensionsAndExtras{};

            bool empty() const noexcept
            {
                return count == 0;
            }
        };

        Sparse sparse{};

        std::string name;
        std::vector<float> max{};
        std::vector<float> min{};

        raw_extras extensionsAndExtras{};
    };

    struct Animation
    {
        struct Channel
        {
            struct Target : NeverEmpty
            {
				enum class Path
				{
					Undefined = -1,
					Translation,
					Rotation,
					Scale,
					Weights
				};

                int32_t node{ -1 };
                Path    path{Target::Path::Translation};

                raw_extras extensionsAndExtras{};
            };

            int32_t sampler{ -1 };
            Target target{};

            raw_extras extensionsAndExtras{};

        };

        struct Sampler
        {
            enum class Type
            {
                Linear,
                Step,
                CubicSpline
            };

            int32_t input{ -1 };
            int32_t output{ -1 };

            Type interpolation{ Sampler::Type::Linear };

            raw_extras extensionsAndExtras{};
        };

        std::string name{};
        std::vector<Channel> channels{};
        std::vector<Sampler> samplers{};

        raw_extras extensionsAndExtras{};
    };

    struct Asset : NeverEmpty
    {
        std::string copyright{};
        std::string generator{};
        std::string minVersion{};
        std::string version{ "2.0" };

        raw_extras extensionsAndExtras{};
    };

    struct Buffer
    {
        uint32_t byteLength{};

        std::string name;
        std::string uri;

        raw_extras extensionsAndExtras{};

        std::vector<uint8_t> data{};

        bool IsEmbeddedResource() const noexcept;
        void SetEmbeddedResource();
    };

    struct BufferView
    {
        enum class TargetType : uint16_t
        {
            None = 0,
            ArrayBuffer = 34962,
            ElementArrayBuffer = 34963
        };

        std::string name;

        int32_t buffer{ -1 };
        uint32_t byteOffset{};
        uint32_t byteLength{};
        uint32_t byteStride{};

        TargetType target{ TargetType::None };

        raw_extras extensionsAndExtras{};
    };

    struct Camera
    {
        enum class Type
        {
            None,
            Orthographic,
            Perspective
        };

        struct Orthographic : NeverEmpty
        {
            float xmag{ defaults::FloatSentinel };
            float ymag{ defaults::FloatSentinel };
            float zfar{ -defaults::FloatSentinel };
            float znear{ -defaults::FloatSentinel };

            raw_extras extensionsAndExtras{};
            bool present{ false }; // the document carried this block
        };

        struct Perspective : NeverEmpty
        {
            float aspectRatio{};
            float yfov{};
            float zfar{std::nanf("")};
            float znear{};

            raw_extras extensionsAndExtras{};
            bool present{ false }; // the document carried this block
        };

        std::string name{};
        Type type{ Type::None };

        Orthographic orthographic;
        Perspective perspective;

        raw_extras extensionsAndExtras{};
    };

    struct Image
    {
        int32_t bufferView{-1};

        std::string name;
        std::string uri;
        std::string mimeType;

        raw_extras extensionsAndExtras{};

        bool IsEmbeddedResource() const noexcept;
    };

    struct Material
    {
        enum class AlphaMode : uint8_t
        {
            Opaque,
            Mask,
            Blend
        };

        struct Texture
        {
            int32_t index{ -1 };
            int32_t texCoord{};

            raw_extras extensionsAndExtras{};

            bool empty() const noexcept
            {
                return index == -1;
            }
			
			bool operator==(Texture const& it) const { 
				return index == it.index 
					&& texCoord == it.texCoord 
					&& extensionsAndExtras == it.extensionsAndExtras;
			}
        };

        struct NormalTexture : Texture
        {
            float scale{ defaults::IdentityScalar };
        };

        struct OcclusionTexture : Texture
        {
            float strength{ defaults::IdentityScalar };
        };

        struct PBRMetallicRoughness
        {
            std::array<float, 4> baseColorFactor = { defaults::IdentityVec4 };
            Texture baseColorTexture;

            float roughnessFactor{ defaults::IdentityScalar };
            float metallicFactor{ defaults::IdentityScalar };
            Texture metallicRoughnessTexture;

            raw_extras extensionsAndExtras{};

            bool empty() const
            {
                return baseColorTexture.empty() && metallicRoughnessTexture.empty() && metallicFactor == 1.0f && roughnessFactor == 1.0f && baseColorFactor == defaults::IdentityVec4;
            }
        };

        float alphaCutoff{ defaults::MaterialAlphaCutoff };
        AlphaMode alphaMode{ AlphaMode::Opaque };

        bool doubleSided{ defaults::MaterialDoubleSided };

        NormalTexture normalTexture;
        OcclusionTexture occlusionTexture;
        PBRMetallicRoughness pbrMetallicRoughness;

        Texture emissiveTexture;
        std::array<float, 3> emissiveFactor = { defaults::NullVec3 };

        std::string name;
        raw_extras extensionsAndExtras{};
    };

    struct Primitive
    {
        enum class Mode : uint8_t
        {
            Points = 0,
            Lines = 1,
            LineLoop = 2,
            LineStrip = 3,
            Triangles = 4,
            TriangleStrip = 5,
            TriangleFan = 6
        };

        int32_t indices{ -1 };
        int32_t material{ -1 };

        Mode mode{ Mode::Triangles };

        Attributes attributes{};
        std::vector<Attributes> targets{};

        raw_extras extensionsAndExtras{};
    };

    struct Mesh
    {
        std::string name;

        std::vector<float> weights{};
        std::vector<Primitive> primitives{};

        raw_extras extensionsAndExtras{};
    };

    struct Node
    {
        std::string name;

        int32_t camera{ -1 };
        int32_t mesh{ -1 };
        int32_t skin{ -1 };

        std::array<float, 16> matrix{ defaults::IdentityMatrix };
        std::array<float, 4> rotation{ defaults::IdentityRotation };
        std::array<float, 3> scale{ defaults::IdentityVec3 };
        std::array<float, 3> translation{ defaults::NullVec3 };

        std::vector<int32_t> children{};
        std::vector<float> weights{};

        raw_extras extensionsAndExtras{};
    };

    struct Sampler
    {
        enum class MagFilter : uint16_t
        {
            None,
            Nearest = 9728,
            Linear = 9729
        };

        enum class MinFilter : uint16_t
        {
            None,
            Nearest = 9728,
            Linear = 9729,
            NearestMipMapNearest = 9984,
            LinearMipMapNearest = 9985,
            NearestMipMapLinear = 9986,
            LinearMipMapLinear = 9987
        };

        enum class WrappingMode : uint16_t
        {
            ClampToEdge = 33071,
            MirroredRepeat = 33648,
            Repeat = 10497
        };

        std::string name;

        MagFilter magFilter{ MagFilter::None };
        MinFilter minFilter{ MinFilter::None };

        WrappingMode wrapS{ WrappingMode::Repeat };
        WrappingMode wrapT{ WrappingMode::Repeat };

        raw_extras extensionsAndExtras{};

        bool empty() const noexcept
        {
            return name.empty() && magFilter == MagFilter::None && minFilter == MinFilter::None && wrapS == WrappingMode::Repeat && wrapT == WrappingMode::Repeat && extensionsAndExtras.empty();
        }
    };

    struct Scene
    {
        std::string name;

        std::vector<uint32_t> nodes{};

        raw_extras extensionsAndExtras{};
    };

    struct Skin
    {
        int32_t inverseBindMatrices{ -1 };
        int32_t skeleton{ -1 };

        std::string name;
        std::vector<uint32_t> joints{};

        raw_extras	extensionsAndExtras{};
    };

    struct Texture
    {
        std::string name;

        int32_t sampler{ -1 };
        int32_t source{ -1 };

#ifdef 	CHEETAH
		int32_t texCoords{-1};
#endif

        raw_extras extensionsAndExtras{};
    };

	struct DocumentBase
	{
		std::string name;
		std::vector<Texture> textures{};
		std::vector<Sampler> samplers{};
		std::vector<Image>   images{};

		std::vector<Accessor> accessors{};
		std::vector<BufferView> bufferViews{};
		std::vector<Buffer> buffers{};
	};

    struct Document : public DocumentBase
    {
        Asset asset;

        std::vector<Animation> animations{};
        std::vector<Camera> cameras{};
        std::vector<Material> materials{};
        std::vector<Mesh> meshes{};
        std::vector<Node> nodes{};
        std::vector<Scene> scenes{};
        std::vector<Skin> skins{};

        int32_t scene{ -1 };
        std::vector<std::string> extensionsUsed{};
        std::vector<std::string> extensionsRequired{};

        raw_extras extensionsAndExtras{};
    };

    struct ReadQuotas
    {
        uint32_t MaxBufferCount{ detail::DefaultMaxBufferCount };
        uint32_t MaxFileSize{ detail::DefaultMaxMemoryAllocation };
        uint32_t MaxBufferByteLength{ detail::DefaultMaxMemoryAllocation };
    };

	struct DataContext
	{
		// None for a document that came from no file (a network message, a text buffer): it has no
		// directory, so an external buffer in it is refused, not read against the working directory.
		std::optional<document_root> bufferRoot;
		ReadQuotas readQuotas;

		std::span<std::byte const> binaryData{};
		std::size_t binaryOffset{};
	};
	
	// A document that passes Validate (gltf_validate.h), or none and at least one Error in the record.
	// With buffers skipped the document holds no bytes, and nothing about them has been checked.
	[[nodiscard]] std::optional<Document> Load(std::filesystem::path const& documentFilePath, load_record & record);
	// The file overloads with a root read the document's file, its uris reaching what root allows (a
	// package that holds the file). The overloads without one use document_root::Of(documentFilePath).
	[[nodiscard]] std::optional<Document> Load(std::filesystem::path const& documentFilePath, document_root const& root, load_record & record);
	[[nodiscard]] std::optional<Document> LoadFromText(std::string const& documentFilePath, document_root const& root, load_record & record, bool skip_buffers = false, ReadQuotas const& readQuotas = {});
	[[nodiscard]] std::optional<Document> LoadFromBinary(std::string const& documentFilePath, document_root const& root, load_record & record, bool skip_buffers = false, ReadQuotas const& readQuotas = {});
	[[nodiscard]] std::optional<Document> LoadFromText(std::istream & input, std::optional<document_root> const& root, load_record & record, ReadQuotas const& readQuotas = {});
	[[nodiscard]] std::optional<Document> LoadFromText(std::string const& documentFilePath, load_record & record, bool skip_buffers = false, ReadQuotas const& readQuotas = {});

	[[nodiscard]] std::optional<Document> LoadFromBinary(std::istream & input, std::optional<document_root> const& root, load_record & record, ReadQuotas const& readQuotas = {});
	[[nodiscard]] std::optional<Document> LoadFromBinary(std::string const& documentFilePath, load_record & record, bool skip_buffers = false, ReadQuotas const& readQuotas = {});
	[[nodiscard]] std::optional<Document> LoadFromBinary(std::vector<std::byte>&& binary, std::string const& documentFilePath, load_record & record, bool skip_buffers = false, ReadQuotas const& readQuotas = {});

	// Fills a document loaded with its buffers skipped; only then is it one a load would have returned.
	// A failure leaves it part filled.
	[[nodiscard]] bool LoadExternalBuffers(Document & document, std::string const& documentFilePath, load_record & record, ReadQuotas const& readQuotas = {});

	[[nodiscard]] std::optional<JsonError> Save(Document const & document, std::ostream & output, document_root const& root, bool useBinaryFormat, bool useCbor = false);
    [[nodiscard]] std::optional<JsonError> Save(Document const& document, std::string documentFilePath, bool useBinaryFormat, bool useCbor = false);
} // namespace gltf


} // namespace fx

#undef FX_GLTF_HAS_CPP_17
