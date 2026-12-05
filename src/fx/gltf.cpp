#pragma GCC diagnostic ignored "-Wredundant-move"
#include "gltf.h"
// ------------------------------------------------------------
// Copyright(c) 2018 Jesse Yurkovich
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// See the LICENSE file in the repo root for full license information.
// ------------------------------------------------------------

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "gltf_tables.h"
#include "gltf_validate.h"
#include "Schema/schema_cbor.h"
#include "Schema/schema_json.h"
#include "Support/load_record.h"
#include "fs/fs.h"
#define GLTF_SAVE 1

#if (defined(__cplusplus) && __cplusplus >= 201703L) || (defined(_HAS_CXX17) && _HAS_CXX17 == 1)
#define FX_GLTF_HAS_CPP_17
#include <string_view>
#endif


namespace fx
{
namespace base64
{
    namespace detail
    {
        // clang-format on
    } // namespace detail

     std::string Encode(std::vector<uint8_t> const& bytes)
    {
        const std::size_t length = bytes.size();
        if (length == 0)
        {
            return {};
        }

        std::string out{};
        out.reserve(((length * 4 / 3) + 3) & (~3u)); // round up to nearest 4

        uint32_t value = 0;
        int32_t bitCount = -6;
        for (const uint8_t c : bytes)
        {
            value = (value << 8u) + c;
            bitCount += 8;
            while (bitCount >= 0)
            {
                const uint32_t shiftOperand = bitCount;
                out.push_back(detail::EncodeMap.at((value >> shiftOperand) & 0x3fu));
                bitCount -= 6;
            }
        }

        if (bitCount > -6)
        {
            const uint32_t shiftOperand = bitCount + 8;
            out.push_back(detail::EncodeMap.at(((value << 8u) >> shiftOperand) & 0x3fu));
        }

        while (out.size() % 4 != 0)
        {
            out.push_back('=');
        }

        return out;
    }

#if defined(FX_GLTF_HAS_CPP_17)
     bool TryDecode(std::string_view in, std::vector<uint8_t> & out)
#else
     bool TryDecode(std::string const& in, std::vector<uint8_t> & out)
#endif
    {
        out.clear();

        const std::size_t length = in.length();
        if (length == 0)
        {
            return true;
        }

        if (length % 4 != 0)
        {
            return false;
        }

        out.reserve((length / 4) * 3);

        bool invalid = false;
        uint32_t value = 0;
        int32_t bitCount = -8;
        for (std::size_t i = 0; i < length; i++)
        {
            const uint8_t c = static_cast<uint8_t>(in[i]);
            const char map = detail::DecodeMap.at(c);
            if (map == -1)
            {
                if (c != '=') // Non base64 character
                {
                    invalid = true;
                }
                else
                {
                    // Padding characters not where they should be
                    const std::size_t remaining = length - i - 1;
                    if (remaining > 1 || (remaining == 1 ? in[i + 1] != '=' : false))
                    {
                        invalid = true;
                    }
                }

                break;
            }

            value = (value << 6u) + map;
            bitCount += 6;
            if (bitCount >= 0)
            {
                const uint32_t shiftOperand = bitCount;
                out.push_back(static_cast<uint8_t>(value >> shiftOperand));
                bitCount -= 8;
            }
        }

        if (invalid)
        {
            out.clear();
        }

        return !invalid;
    }
} // namespace base64

namespace gltf
{


	// The one containment rule for every uri read and written (owner 11-29): real paths compared, so a
	// `..` is resolved and a symlink below the root that points out of it is outside the root, whether
	// the uri names the file's path or only its name. weakly_canonical resolves what exists and keeps
	// the rest lexical, so a file still to be written is judged by its directory.
	static bool IsBelow(std::filesystem::path const& file, std::filesystem::path const& root)
	{
		std::error_code ec;
		auto const f = std::filesystem::weakly_canonical(std::filesystem::absolute(file, ec), ec);
		if (ec)
		{
			return false;
		}
		auto const r = std::filesystem::weakly_canonical(std::filesystem::absolute(root, ec), ec);
		auto const relative = f.lexically_relative(r);
		return !ec && !relative.empty() && *relative.begin() != "..";
	}

	document_root document_root::Of(std::filesystem::path const& documentFilePath)
	{
		return Directory(documentFilePath.parent_path());
	}

	document_root document_root::Directory(std::filesystem::path const& directory)
	{
		// A bare file name's directory part is empty: the document is in the working directory.
		std::filesystem::path dir = directory.empty() ? std::filesystem::path(".") : directory;
		return document_root(std::filesystem::path(dir), std::move(dir));
	}

	document_root document_root::Within(std::filesystem::path const& holder) const
	{
		assert(IsBelow(_path, holder) && "Within names a directory that holds the document");
		return document_root(std::filesystem::path(_path), std::filesystem::path(holder));
	}

    namespace detail
    {
		
		std::optional<std::string> PercentDecodeUri(std::string_view uri)
		{
			auto const hex = [](char c) -> int {
				if(c >= '0' && c <= '9') { return c - '0'; }
				if(c >= 'a' && c <= 'f') { return c - 'a' + 10; }
				if(c >= 'A' && c <= 'F') { return c - 'A' + 10; }
				return -1;
			};
			std::string out;
			out.reserve(uri.size());
			for(size_t i = 0; i < uri.size(); ++i)
			{
				if(uri[i] != '%')
				{
					out.push_back(uri[i]);
					continue;
				}
				if(i + 2 >= uri.size())
				{
					return std::nullopt;
				}
				int const hi = hex(uri[i + 1]);
				int const lo = hex(uri[i + 2]);
				if(hi < 0 || lo < 0)
				{
					return std::nullopt;
				}
				out.push_back(char(hi * 16 + lo));
				i += 2;
			}
			return out;
		}

		bool HasUriScheme(std::string_view reference)
		{
			auto const alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
			if(reference.empty() || !alpha(reference[0]))
			{
				return false;
			}
			for(size_t i = 1; i < reference.size(); ++i)
			{
				char const c = reference[i];
				if(c == ':')
				{
					return true;
				}
				if(!(alpha(c) || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'))
				{
					return false;
				}
			}
			return false;
		}

		std::optional<std::string> DecodeUriReference(std::string_view raw)
		{
			if(HasUriScheme(raw))
			{
				auto const isData = raw.size() >= 5 && (raw[0] == 'd' || raw[0] == 'D') && (raw[1] == 'a' || raw[1] == 'A')
				                 && (raw[2] == 't' || raw[2] == 'T') && (raw[3] == 'a' || raw[3] == 'A') && raw[4] == ':';
				if(!isData)
				{
					return std::string(raw);
				}
				return PercentDecodeUri(raw);
			}
			// Query and fragment are no part of a local file name; an encoded '?' or '#' is.
			auto const path = raw.substr(0, raw.find_first_of("?#"));
			auto decoded = PercentDecodeUri(path);
			if(decoded && decoded->substr(0, decoded->find('/')).find(':') != std::string::npos)
			{
				decoded->insert(0, "./");
			}
			return decoded;
		}

		std::optional<std::filesystem::path> ResolveRelativeUri(document_root const& root, std::string_view uri)
		{
			// The parse already took `data:` out, as an embedded resource.
			if (uri.empty() || uri.front() == '/' || uri.front() == '\\' || HasUriScheme(uri))
			{
				return std::nullopt;
			}
			// glTF uris are UTF-8; a narrow std::string would be read in the locale's encoding.
			std::u8string const utf8(reinterpret_cast<char8_t const*>(uri.data()), uri.size());
			std::filesystem::path file = root.path() / std::filesystem::path(utf8);
			if (!IsBelow(file, root.within()))
			{
				return std::nullopt;
			}
			return file;
		}

		std::optional<std::filesystem::path> LocateUriFile(document_root const& root, std::string_view uri, std::string & why)
		{
			std::string const shown(uri);
			auto file = ResolveRelativeUri(root, uri);
			if (!file)
			{
				why = "uri '" + shown + "' is empty, absolute, names a scheme, or leaves '" + root.within().string() + "', what its document may read";
				return std::nullopt;
			}
			if (fs::type(fs::path::from_std(*file)) == fs::FileType::File)
			{
				return file;
			}
			fs::path const name = fs::path::from_std(file->filename());
			std::vector<std::filesystem::path> found;
			// No directory symlink is followed: list_recursive never enters one. A walk that stops early
			// leaves what it found, as a search that finds nothing does.
			for (fs::entry const& e : fs::list_recursive(fs::path::from_std(root.within()), fs::SkipDenied::Yes))
			{
				if (e.name() != name || e.stat().type != fs::FileType::File)
				{
					continue;
				}
				std::filesystem::path path = e.path().to_std();
				if (IsBelow(path, root.within()))
				{
					found.push_back(std::move(path));
				}
			}
			if (found.size() == 1)
			{
				return std::move(found.front());
			}
			why = "uri '" + shown + "' names no file at '" + file->string() + "'";
			if (found.empty())
			{
				why += ", and no file '" + name.string() + "' is below '" + root.within().string() + "'";
				return std::nullopt;
			}
			std::sort(found.begin(), found.end());
			why += ", and " + std::to_string(found.size()) + " files '" + name.string() + "' are below '" + root.within().string() + "', so none is chosen:";
			for (auto const& f : found)
			{
				why += " '" + f.lexically_relative(root.within()).string() + "'";
			}
			return std::nullopt;
		}

    } // namespace detail

    using Attributes = std::unordered_map<std::string, uint32_t>;

	bool Buffer::IsEmbeddedResource() const noexcept
	{
		return uri.find(detail::MimetypeApplicationOctet) == 0;
	}

	void Buffer::SetEmbeddedResource()
	{
		uri = std::string(detail::MimetypeApplicationOctet).append(",").append(base64::Encode(data));
	}


        bool Image::IsEmbeddedResource() const noexcept
        {
            return uri.find(detail::MimetypeImagePNG) == 0 || uri.find(detail::MimetypeImageJPG) == 0;
        }


    namespace detail
    {


		static void Fail(load_record & record, std::span<std::string const> path, std::string && text)
		{
			PushEntry(record.reading, load_severity::Error, path, 0, 0, std::move(text));
		}

		std::optional<std::vector<std::byte>> ReadGlbBytes(std::istream & input, ReadQuotas const& readQuotas, load_record & record)
		{
			input.seekg(0, input.end);
			std::streamoff const fileSize = input.tellg();
			input.seekg(0, input.beg);
			if (fileSize < 0)
			{
				Fail(record, {}, "cannot read the file");
				return std::nullopt;
			}
			if (std::size_t(fileSize) < HeaderSize)
			{
				Fail(record, {}, "Invalid GLB file");
				return std::nullopt;
			}
			if (std::size_t(fileSize) > readQuotas.MaxFileSize)
			{
				Fail(record, {}, "Quota exceeded : file size > MaxFileSize");
				return std::nullopt;
			}
			std::vector<std::byte> binary(static_cast<std::size_t>(fileSize));
			input.read(reinterpret_cast<char *>(binary.data()), fileSize);
			if (input.gcount() != fileSize)
			{
				Fail(record, {}, "cannot read the file");
				return std::nullopt;
			}
			return binary;
		}

		static std::optional<std::vector<std::byte>> ReadGlbFile(std::string const& path, ReadQuotas const& readQuotas, load_record & record)
		{
			std::ifstream file(path, std::ios::binary);
			if (!file.is_open())
			{
				Fail(record, {}, "cannot open the file");
				return std::nullopt;
			}
			return ReadGlbBytes(file, readQuotas, record);
		}

		static bool DecodeEmbedded(Buffer & buffer, std::span<std::string const> path, load_record & record)
		{
			const std::size_t startPos = std::char_traits<char>::length(detail::MimetypeApplicationOctet) + 1;
			const std::size_t base64Length = buffer.uri.length() - startPos;
			const std::size_t decodedEstimate = base64Length / 4 * 3;
			// Two bytes of room for padding.
			if (buffer.uri.length() < startPos || decodedEstimate > std::size_t(buffer.byteLength) + 2
				|| !base64::TryDecode({ &buffer.uri[startPos], base64Length }, buffer.data))
			{
				Fail(record, path, "Invalid buffer.uri value : malformed base64");
				return false;
			}

			// The estimate above only bounds byteLength from above; consumers bound
			// bufferViews against byteLength, so a shorter decode would be over-read.
			if (buffer.data.size() < buffer.byteLength)
			{
				Fail(record, path, "Invalid buffer.uri value : decoded data is shorter than byteLength");
				return false;
			}
			// Base64 padding can decode up to two bytes past byteLength. A loaded buffer holds exactly
			// byteLength bytes, which Save asserts of every document it is handed.
			buffer.data.resize(buffer.byteLength);
			return true;
		}

		static bool ReadExternal(Buffer & buffer, std::optional<document_root> const& root, std::span<std::string const> path, load_record & record)
		{
			if (!root)
			{
				Fail(record, path, "external buffer in a document with no file: " + buffer.uri);
				return false;
			}
			std::string why;
			auto const filePath = LocateUriFile(*root, buffer.uri, why);
			if (!filePath)
			{
				Fail(record, path, "buffer " + why);
				return false;
			}
			std::ifstream file(*filePath, std::ios::binary);
			if (!file.good())
			{
				Fail(record, path, "buffer uri '" + buffer.uri + "' names no file it can open");
				return false;
			}
			// Held against the file before it sizes an allocation.
			file.seekg(0, file.end);
			std::streamoff const fileSize = file.tellg();
			file.seekg(0, file.beg);
			if (fileSize < 0 || uint64_t(fileSize) < buffer.byteLength)
			{
				Fail(record, path, std::format("'{}' has {} bytes, fewer than byteLength, {}", buffer.uri, std::max<std::streamoff>(fileSize, 0), buffer.byteLength));
				return false;
			}
			buffer.data.resize(buffer.byteLength);
			file.read(reinterpret_cast<char *>(buffer.data.data()), buffer.byteLength);
			if (file.gcount() != std::streamsize(buffer.byteLength))
			{
				Fail(record, path, "cannot read '" + buffer.uri + "'");
				return false;
			}
			return true;
		}

		static bool ReadChunk(Buffer & buffer, DataContext const& dataContext, std::span<std::string const> path, load_record & record)
		{
			auto const binary = dataContext.binaryData;
			uint64_t const start = uint64_t{dataContext.binaryOffset} + ChunkHeaderSize;
			ChunkHeader header;
			if (start <= binary.size())
			{
				std::memcpy(&header, &binary[dataContext.binaryOffset], ChunkHeaderSize);
			}
			if (start > binary.size() || header.chunkType != GLBChunkBIN || header.chunkLength < buffer.byteLength
				|| start + header.chunkLength > binary.size())
			{
				Fail(record, path, "Invalid buffer data");
				return false;
			}
			buffer.data.resize(buffer.byteLength);
			std::memcpy(buffer.data.data(), &binary[start], buffer.byteLength);
			return true;
		}

		bool LoadBuffers(std::vector<Buffer> & buffers, DataContext const& dataContext, load_record & record)
		{
			std::string path[] = { "buffers", {} };
			if (buffers.size() > dataContext.readQuotas.MaxBufferCount)
			{
				Fail(record, std::span(path, 1), "Quota exceeded : number of buffers > MaxBufferCount");
				return false;
			}

			bool ok = true;
			for (std::size_t i = 0; i < buffers.size(); ++i)
			{
				Buffer & buffer = buffers[i];
				path[1] = IndexSegment(i);
				if (buffer.byteLength == 0)
				{
					Fail(record, path, "Invalid buffer.byteLength value : 0");
					ok = false;
				}
				else if (buffer.byteLength > dataContext.readQuotas.MaxBufferByteLength)
				{
					Fail(record, path, "Quota exceeded : buffer.byteLength > MaxBufferByteLength");
					ok = false;
				}
				else if (buffer.IsEmbeddedResource())
				{
					ok &= DecodeEmbedded(buffer, path, record);
				}
				else if (!buffer.uri.empty())
				{
					ok &= ReadExternal(buffer, dataContext.bufferRoot, path, record);
				}
				else if (i != 0)
				{
					Fail(record, path, "Invalid buffer.uri value : only the first buffer may have none (it is the .glb's BIN chunk)");
					ok = false;
				}
				else if (!dataContext.binaryData.empty())
				{
					ok &= ReadChunk(buffer, dataContext, path, record);
				}
				// A first buffer with neither uri nor BIN chunk stays empty: validation refuses it
				// where a view uses it, and an unused one is harmless.
			}
			return ok;
		}

		bool ReadStructure(std::string_view bytes, bool isCbor, void * document, Schema::Set const& set, load_record & record)
		{
			// A chunk is padded up to a 4-byte boundary. CBOR stops at the value's end, so its pad is
			// only bytes not consumed; a JSON chunk's is spaces, or NULs from writers that pad it as they
			// pad the BIN chunk.
			std::size_t consumed = 0;
			return isCbor
				? Schema::ReadCbor(std::as_bytes(std::span(bytes)), document, set, record, nullptr, &consumed)
				: Schema::ReadJson(bytes.substr(0, bytes.find_last_not_of('\0') + 1), document, set, record);
		}

		// What the header of `binary` says of its structure chunk. Every length in it is a claim until held
		// against the bytes actually read, in 64-bit sums: a hostile chunkLength near UINT32_MAX must not
		// wrap past the checks.
		static std::optional<GLBHeader> ReadHeader(std::span<std::byte const> binary)
		{
			GLBHeader header;
			if (binary.size() < HeaderSize)
			{
				return {};
			}
			std::memcpy(&header, binary.data(), HeaderSize);
			if (header.jsonHeader.chunkType != GLBChunkJSON ||
				header.length > binary.size() ||
				uint64_t{header.jsonHeader.chunkLength} + HeaderSize > header.length)
			{
				return {};
			}
			return header;
		}

		static std::string_view StructureChunk(std::span<std::byte const> binary, GLBHeader const& header)
		{
			return std::string_view(reinterpret_cast<char const*>(binary.data()) + HeaderSize, header.jsonHeader.chunkLength);
		}

		bool ReadContainer(std::span<std::byte const> binary, uint32_t Magic, void * document, Schema::Set const& set, std::vector<Buffer> * buffers, std::optional<document_root> const& bufferRoot, ReadQuotas const& readQuotas, load_record & record)
		{
			auto const header = ReadHeader(binary);
			if (!header || header->magic != Magic)
			{
				Fail(record, {}, "Invalid Json header");
				return false;
			}
			return ReadStructure(StructureChunk(binary, *header), false, document, set, record)
				&& (!buffers || LoadBuffers(*buffers, { bufferRoot, readQuotas, binary, header->jsonHeader.chunkLength + HeaderSize }, record));
		}

		std::optional<JsonError> WriteStructure(void const* document, Schema::Set const& set, bool useCbor, bool pretty, std::string & bytes, std::string const& file)
		{
			load_record record;
			record.who = "fx-gltf";
			record.where = file;
			std::vector<std::byte> cbor;
			bool const ok = useCbor
				? Schema::WriteCbor(document, set, cbor, record)
				: Schema::WriteJson(document, set, bytes, pretty, record);
			if (!ok)
			{
				return JsonError{ .file = file, .what = FormatLoadRecord(record) };
			}
			if (useCbor)
			{
				bytes.assign(reinterpret_cast<char const *>(cbor.data()), cbor.size());
			}
			return {};
		}

		static std::optional<Document> Create(std::string_view bytes, bool isCbor, DataContext const& dataContext, std::string const& file, bool skip_buffers, load_record & record)
		{
			std::optional<Document> document(std::in_place);
			if (!ReadStructure(bytes, isCbor, &*document, kDocumentSet, record)
				|| !(skip_buffers || LoadBuffers(document->buffers, dataContext, record))
				|| !Validate(*document, skip_buffers ? buffer_bytes::Skipped : buffer_bytes::Loaded, record))
			{
				return std::nullopt;
			}
			document->name = file;
			return document;
		}

		static std::string ReadText(std::istream & input)
		{
			return std::string(std::istreambuf_iterator<char>(input), {});
		}

        // A refusal, not a precondition: a loaded document saved again reaches these (a .gltf whose
        // buffers are all external uris, saved as .glb, has no buffer for the BIN chunk). Every
        // problem is named, so one save attempt shows them all.
        std::optional<JsonError> ValidateBuffers(const std::vector<Buffer> & buffers, bool useBinaryFormat, std::string const& documentFilePath)
        {
            std::string why;
            auto const fail = [&why](std::string const& text)
            {
                why += why.empty() ? text : "; " + text;
            };

            if (buffers.empty())
            {
                fail("a document must have at least 1 buffer");
            }

            bool foundBinaryBuffer = false;
            for (std::size_t bufferIndex = 0; bufferIndex < buffers.size(); bufferIndex++)
            {
                Buffer const& buffer = buffers[bufferIndex];
                // A document reaching Save was either loaded, and LoadBuffers refuses these two shapes,
                // or built by our own code: so they are programmer errors, not refusals.
                assert(buffer.byteLength != 0 && "a document's buffer has byteLength 0");
                assert((bufferIndex == 0 || !buffer.uri.empty()) && "only the first buffer may have no uri");
                // Not an assert: a loaded first buffer with neither uri nor BIN chunk is kept, empty,
                // when nothing uses it, so a loaded document can reach Save with no data for it.
                if (buffer.byteLength != buffer.data.size())
                {
                    fail("buffers[" + std::to_string(bufferIndex) + "].byteLength is " + std::to_string(buffer.byteLength)
                        + " but its data holds " + std::to_string(buffer.data.size()) + " bytes");
                }

                if (buffer.uri.empty())
                {
                    foundBinaryBuffer = true;
                }
            }

            if (useBinaryFormat && !buffers.empty() && !foundBinaryBuffer)
            {
                fail("no buffer has an empty uri, so none can be the .glb's BIN chunk");
            }

            if (why.empty())
            {
                return std::nullopt;
            }
            return JsonError{ .file = documentFilePath, .what = std::move(why) };
        }

	#ifdef GLTF_SAVE
		std::optional<JsonError> Save(void const* document, Schema::Set const& set, std::vector<Buffer> const& buffers, std::string const& documentFilePath, bool useBinaryFormat, uint32_t Magic)
        {
			// Nothing here throws: the streams keep their default goodbit mask, and each refused open
			// is answered as the save's error. The callers run ValidateBuffers first, so a binary save
			// has a first buffer whose data is its byteLength.
			std::string jsonText;
			if (auto error = WriteStructure(document, set, false, !useBinaryFormat, jsonText, documentFilePath))
			{
				return error;
			}

			std::size_t externalBufferIndex = 0;
			if (useBinaryFormat)
			{
				detail::GLBHeader header{ Magic, 2, 0, { 0, detail::GLBChunkJSON } };
				detail::ChunkHeader binHeader{ 0, detail::GLBChunkBIN };

				Buffer const& binBuffer = buffers.front();
				const uint32_t binPaddedLength = ((binBuffer.byteLength + 3) & (~3u));
				const uint32_t binPadding = binPaddedLength - binBuffer.byteLength;
				binHeader.chunkLength = binPaddedLength;

				header.jsonHeader.chunkLength = ((jsonText.length() + 3) & (~3u));
				const uint32_t headerPadding = static_cast<uint32_t>(header.jsonHeader.chunkLength - jsonText.length());
				header.length = detail::HeaderSize + header.jsonHeader.chunkLength + detail::ChunkHeaderSize + binHeader.chunkLength;

				std::ofstream fileData(documentFilePath, std::ios::binary);
				if (!fileData.good())
				{
					return JsonError{ .file = documentFilePath, .what = "cannot open the file for writing" };
				}

				const char spaces[3] = { ' ', ' ', ' ' };
				const char nulls[3] = { 0, 0, 0 };

				fileData.write(reinterpret_cast<char *>(&header), detail::HeaderSize);
				fileData.write(jsonText.c_str(), jsonText.length());
				fileData.write(&spaces[0], headerPadding);
				fileData.write(reinterpret_cast<char *>(&binHeader), detail::ChunkHeaderSize);
				fileData.write(reinterpret_cast<char const *>(binBuffer.data.data()), binBuffer.byteLength);
				fileData.write(&nulls[0], binPadding);

				fileData.flush();

				externalBufferIndex = 1;
			}
			else
			{
				std::ofstream file(documentFilePath);
				if (!file.is_open())
				{
					return JsonError{ .file = documentFilePath, .what = "cannot open the file for writing" };
				}

				file << jsonText;
				file.flush();
			}

			// The glTF 2.0 spec allows a document to have more than 1 buffer. However, only the first one will be included in the .glb
			// All others must be considered as External/Embedded resources. Process them if necessary...
			document_root const documentRoot = document_root::Of(documentFilePath);
			for (; externalBufferIndex < buffers.size(); externalBufferIndex++)
			{
				Buffer const& buffer = buffers[externalBufferIndex];
				if (!buffer.IsEmbeddedResource())
				{
					std::ofstream fileData(detail::ResolveRelativeUri(documentRoot, buffer.uri).value_or(std::filesystem::path()), std::ios::binary);
					if (!fileData.good())
					{
						return JsonError{ .file = documentFilePath, .what = "cannot write buffers[" + std::to_string(externalBufferIndex) + "].uri '" + buffer.uri + "'" };
					}

					fileData.write(reinterpret_cast<char const *>(buffer.data.data()), buffer.byteLength);
					fileData.flush();
				}
			}

			return {};
        }

#endif
    } // namespace detail

	std::optional<Document> LoadFromText(std::istream & input, std::optional<document_root> const& root, load_record & record, ReadQuotas const& readQuotas)
	{
		return detail::Create(detail::ReadText(input), false, { root, readQuotas }, root ? root->path().string() : std::string(), false, record);
	}

	std::optional<Document> LoadFromText(std::string const& documentFilePath, document_root const& root, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		std::ifstream file(documentFilePath);
		if (!file.is_open())
		{
			detail::Fail(record, {}, "cannot open the file");
			return std::nullopt;
		}
		return detail::Create(detail::ReadText(file), false, { root, readQuotas }, documentFilePath, skip_buffers, record);
	}

	std::optional<Document> LoadFromText(std::string const& documentFilePath, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		return LoadFromText(documentFilePath, document_root::Of(documentFilePath), record, skip_buffers, readQuotas);
	}

	bool LoadExternalBuffers(Document & document, std::string const& documentFilePath, load_record & record, ReadQuotas const& readQuotas)
	{
		return detail::LoadBuffers(document.buffers, { document_root::Of(documentFilePath), readQuotas }, record)
			&& Validate(document, buffer_bytes::Loaded, record);
	}

	// The binary load. Its buffers resolve against root; name is what the document is called. The
	// file overloads pass the file's own directory, the stream overload the root it was given or none.
	static std::optional<Document> LoadGlb(std::vector<std::byte>&& binary, std::optional<document_root> const& root, std::string const& name, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		// Take ownership now: the caller's file buffer must die when this call returns.
		std::vector<std::byte> const owned = std::move(binary);
		auto const header = detail::ReadHeader(owned);
		bool const isCbor = header && header->magic == detail::GLBHeaderMagicCBOR;
		if (!header || (!isCbor && header->magic != detail::GLBHeaderMagic))
		{
			detail::Fail(record, {}, "Invalid GLB header");
			return std::nullopt;
		}

		// Only the structural decode differs; BIN framing (DataContext.binaryOffset
		// below) is identical for both, since chunkLength is the structural chunk's
		// byte count either way.
		return detail::Create(
			detail::StructureChunk(owned, *header),
			isCbor,
			{ root, readQuotas, owned, header->jsonHeader.chunkLength + detail::HeaderSize },
			name,
			skip_buffers,
			record);
	}

	std::optional<Document> LoadFromBinary(std::vector<std::byte>&& binary, std::string const& documentFilePath, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		return LoadGlb(std::move(binary), document_root::Of(documentFilePath), documentFilePath, record, skip_buffers, readQuotas);
	}

	std::optional<Document> LoadFromBinary(std::string const& documentFilePath, document_root const& root, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		auto binary = detail::ReadGlbFile(documentFilePath, readQuotas, record);
		if (!binary)
		{
			return std::nullopt;
		}
		return LoadGlb(std::move(*binary), root, documentFilePath, record, skip_buffers, readQuotas);
	}

	std::optional<Document> LoadFromBinary(std::string const& documentFilePath, load_record & record, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		return LoadFromBinary(documentFilePath, document_root::Of(documentFilePath), record, skip_buffers, readQuotas);
	}

	std::optional<Document> LoadFromBinary(std::istream & input, std::optional<document_root> const& root, load_record & record, ReadQuotas const& readQuotas)
	{
		auto binary = detail::ReadGlbBytes(input, readQuotas, record);
		if (!binary)
		{
			return std::nullopt;
		}
		return LoadGlb(std::move(*binary), root, root ? root->path().string() : std::string(), record, false, readQuotas);
	}

	std::optional<Document> Load(std::filesystem::path const& documentFilePath, load_record & record)
	{
		return Load(documentFilePath, document_root::Of(documentFilePath), record);
	}

	std::optional<Document> Load(std::filesystem::path const& documentFilePath, document_root const& root, load_record & record)
	{
		uint32_t magic = 0;
		{
			std::ifstream stream(documentFilePath, std::ios::binary);
			stream.read(reinterpret_cast<char *>(&magic), sizeof magic);
		}
		// Both binary framings: a cooked .lf_glb carries the CBOR magic.
		if (magic == detail::GLBHeaderMagic || magic == detail::GLBHeaderMagicCBOR)
		{
			return LoadFromBinary(documentFilePath.string(), root, record);
		}
		return LoadFromText(documentFilePath.string(), root, record);
	}

	std::optional<JsonError> Save(Document const & document, std::ostream & output, document_root const& root, bool useBinaryFormat, bool useCbor)
	{
		for (Accessor const& accessor : document.accessors)
		{
			if (accessor.componentType == Accessor::ComponentType::None ||
			    (!accessor.sparse.empty() && accessor.sparse.indices.componentType == Accessor::ComponentType::None))
			{
				return JsonError{.file=root.path().string(),.what="Unknown accessor.componentType value"};
			}
		}

		// There is no way to check if an ostream has been opened in binary mode or not. Just checking
		// if it's "good" is the best we can do from here...
		std::string structure; // CBOR bytes or JSON text
		if (auto error = detail::WriteStructure(&document, kDocumentSet, useBinaryFormat && useCbor, !useBinaryFormat, structure, root.path().string()))
		{
			return error;
		}

		std::size_t externalBufferIndex = 0;
		if (useBinaryFormat)
		{
			detail::GLBHeader header{ useCbor ? detail::GLBHeaderMagicCBOR : detail::GLBHeaderMagic,
									  2, 0, { 0, detail::GLBChunkJSON } };
			detail::ChunkHeader binHeader{ 0, detail::GLBChunkBIN };

			const uint32_t structuralLen = static_cast<uint32_t>(structure.size());

			// A structural-only document (no buffers) still saves: the .glb has an
			// empty BIN chunk rather than indexing a buffer that doesn't exist.
			const bool     hasBuffer = !document.buffers.empty();
			const uint32_t binByteLength = hasBuffer ? document.buffers.front().byteLength : 0;
			const uint32_t binPaddedLength = ((binByteLength + 3) & (~3u));
			const uint32_t binPadding = binPaddedLength - binByteLength;
			binHeader.chunkLength = binPaddedLength;

			header.jsonHeader.chunkLength = ((structuralLen + 3) & (~3u));
			const uint32_t headerPadding = header.jsonHeader.chunkLength - structuralLen;
			header.length = detail::HeaderSize + header.jsonHeader.chunkLength + detail::ChunkHeaderSize + binHeader.chunkLength;

			constexpr std::array<char, 3> spaces = { ' ', ' ', ' ' };
			constexpr std::array<char, 3> nulls = { 0, 0, 0 };

			output.write(reinterpret_cast<char *>(&header), detail::HeaderSize);
			output.write(structure.data(), structuralLen);
			// CBOR pads with zeros, never spaces; JSON pads with spaces (valid whitespace)
			output.write(useCbor ? &nulls[0] : &spaces[0], headerPadding);
			output.write(reinterpret_cast<char *>(&binHeader), detail::ChunkHeaderSize);
			if (hasBuffer)
			{
				Buffer const & binBuffer = document.buffers.front();
				output.write(reinterpret_cast<char const *>(binBuffer.data.data()), binBuffer.byteLength);
			}
			output.write(&nulls[0], binPadding);

			externalBufferIndex = 1;
		}
		else
		{
			output << structure;
		}

		// The glTF 2.0 spec allows a document to have more than 1 buffer. However, only the first one will be included in the .glb
		// All others must be considered as External/Embedded resources. Process them if necessary...
		for (; externalBufferIndex < document.buffers.size(); externalBufferIndex++)
		{
			Buffer const & buffer = document.buffers[externalBufferIndex];
			if (!buffer.IsEmbeddedResource())
			{
				std::ofstream fileData(detail::ResolveRelativeUri(root, buffer.uri).value_or(std::filesystem::path()), std::ios::binary);
				if (!fileData.good())
				{
					return JsonError{.file=root.path().string(),.what="cannot write buffers[" + std::to_string(externalBufferIndex) + "].uri '" + buffer.uri + "'"};
				}

				fileData.write(reinterpret_cast<char const *>(buffer.data.data()), buffer.byteLength);
			}
		}

		return {};
	}
	
#ifdef GLTF_SAVE
    std::optional<JsonError> Save(Document const& document, std::string documentFilePath, bool useBinaryFormat, bool useCbor)
    {
        if (auto error = detail::ValidateBuffers(document.buffers, useBinaryFormat, documentFilePath))
        {
            return error;
        }

        // CBOR framing is only implemented by the ostream Save overload;
        // route through it (instead of the legacy detail::Save path) so useCbor
        // actually takes effect.
        std::ofstream file(documentFilePath, useBinaryFormat ? std::ios::binary : std::ios::out);
        if (!file.is_open())
        {
            return JsonError{.file=documentFilePath,.what="cannot open the file for writing"};
        }

        auto err = Save(document, file, document_root::Of(documentFilePath), useBinaryFormat, useCbor);
        file.flush();
        return err;
    }
#endif
} // namespace gltf


} // namespace fx

#undef FX_GLTF_HAS_CPP_17
