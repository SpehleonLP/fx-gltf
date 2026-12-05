#include "gltf_validate.h"
#include "gltf_validate_report.h"
#include "gltf.h"

#include <cstring>
#include <optional>
#include <string_view>

namespace fx::gltf
{

namespace
{

using ComponentType = Accessor::ComponentType;
using Type = Accessor::Type;

bool IsUnsigned(ComponentType type)
{
	return type == ComponentType::UnsignedByte || type == ComponentType::UnsignedShort || type == ComponentType::UnsignedInt;
}

// Int is a name the enum has and glTF does not: the readers that take it disagree on its size.
bool IsKnown(ComponentType type)
{
	return type != ComponentType::Int && Accessor::GetComponentSizeInBytes(type) != 0;
}

uint32_t RestartValue(ComponentType type)
{
	return type == ComponentType::UnsignedByte ? UINT8_MAX : type == ComponentType::UnsignedShort ? UINT16_MAX : UINT32_MAX;
}

// The largest of `count` elements of `lanes` unsigned values each, `stride` bytes apart.
template <typename T>
uint32_t LargestOf(uint8_t const* at, size_t count, size_t stride, size_t lanes)
{
	T largest = 0;
	for (size_t i = 0; i < count; ++i, at += stride)
	{
		T values[4];
		std::memcpy(values, at, sizeof(T) * lanes);
		for (size_t k = 0; k < lanes; ++k)
		{
			largest = std::max(largest, values[k]);
		}
	}
	return largest;
}

uint32_t LargestOf(ComponentType type, uint8_t const* at, size_t count, size_t stride, size_t lanes)
{
	switch (type)
	{
	case ComponentType::UnsignedByte:  return LargestOf<uint8_t>(at, count, stride, lanes);
	case ComponentType::UnsignedShort: return LargestOf<uint16_t>(at, count, stride, lanes);
	default:                           return LargestOf<uint32_t>(at, count, stride, lanes);
	}
}

// What the readers take a named attribute's shape to be. The numbered sets are one name each, and a
// name glTF does not define has no shape anything here relies on.
bool HasShape(std::string_view name, Type type, bool morph)
{
	if (name == "POSITION" || name == "NORMAL")
	{
		return type == Type::Vec3;
	}
	if (name == "TANGENT")
	{
		// A morph target displaces the tangent and keeps its handedness.
		return type == (morph ? Type::Vec3 : Type::Vec4);
	}
	if (name.starts_with("TEXCOORD_"))
	{
		return type == Type::Vec2;
	}
	if (name.starts_with("COLOR_"))
	{
		return type == Type::Vec3 || type == Type::Vec4;
	}
	if (name.starts_with("JOINTS_") || name.starts_with("WEIGHTS_"))
	{
		return type == Type::Vec4;
	}
	return true;
}

template <typename T>
T const* At(std::vector<T> const& array, int64_t index)
{
	return index >= 0 && uint64_t(index) < array.size() ? &array[size_t(index)] : nullptr;
}

// The passes over the tables every glTF-family document shares (DocumentBase). Every pass reads past
// what an earlier one refused: each looks an index up for itself and leaves a bad one to the pass whose
// rule it breaks.
class base_validator
{
public:
	base_validator(DocumentBase const& doc, buffer_bytes bytes, validation_report & report)
		: m_doc(doc), m_hasBytes(bytes == buffer_bytes::Loaded), m_report(report)
	{
	}

	void Run()
	{
		Buffers();
		Views();
		Accessors();
		Textures();
	}

private:
	// `size` bytes at `offset` of view `index`, null when they are not there to read.
	uint8_t const* Bytes(int64_t index, uint64_t offset, uint64_t size) const
	{
		BufferView const* const view = At(m_doc.bufferViews, index);
		Buffer const* const buffer = view ? At(m_doc.buffers, view->buffer) : nullptr;
		if (!m_hasBytes || !buffer || offset + size > view->byteLength || uint64_t{view->byteOffset} + view->byteLength > buffer->data.size())
		{
			return nullptr;
		}
		return buffer->data.data() + view->byteOffset + offset;
	}

	void Extent(document_path const& at, int64_t index, uint64_t offset, uint64_t size)
	{
		BufferView const* const view = At(m_doc.bufferViews, index);
		if (view && offset + size > view->byteLength)
		{
			m_report.Fail(at, std::format("ends at byte {} of bufferView {}, which has {}", offset + size, index, view->byteLength));
		}
	}

	void Buffers()
	{
		if (!m_hasBytes)
		{
			return;
		}
		std::vector<bool> used(m_doc.buffers.size());
		auto const use = [&](int64_t index)
		{
			BufferView const* const view = At(m_doc.bufferViews, index);
			if (view && At(m_doc.buffers, view->buffer))
			{
				used[size_t(view->buffer)] = true;
			}
		};
		for (Accessor const& accessor : m_doc.accessors)
		{
			use(accessor.bufferView);
			if (!accessor.sparse.empty())
			{
				use(accessor.sparse.indices.bufferView);
				use(accessor.sparse.values.bufferView);
			}
		}
		for (Image const& image : m_doc.images)
		{
			use(image.bufferView);
		}

		for (size_t i = 0; i < m_doc.buffers.size(); ++i)
		{
			Buffer const& buffer = m_doc.buffers[i];
			// A buffer nothing filled stands in for bytes an extension decodes, so it may stay empty
			// while nothing reads it.
			bool const isPlaceholder = buffer.uri.empty() && buffer.data.empty();
			if (buffer.data.size() < buffer.byteLength && (used[i] || !isPlaceholder))
			{
				m_report.Fail(kDocumentRoot("buffers", i), std::format("holds {} bytes, less than its byteLength of {}",
					buffer.data.size(), buffer.byteLength));
			}
		}
	}

	void Views()
	{
		for (size_t i = 0; i < m_doc.bufferViews.size(); ++i)
		{
			document_path const at = kDocumentRoot("bufferViews", i);
			BufferView const& view = m_doc.bufferViews[i];
			m_report.Required(at("buffer"), view.buffer, m_doc.buffers.size(), "buffers");
			Buffer const* const buffer = At(m_doc.buffers, view.buffer);
			uint64_t const end = uint64_t{view.byteOffset} + view.byteLength;
			if (buffer && end > buffer->byteLength)
			{
				m_report.Fail(at, std::format("ends at byte {} of buffer {}, which has {}", end, view.buffer, buffer->byteLength));
			}
			if (view.byteStride > BufferView::kMaxByteStride)
			{
				m_report.Fail(at("byteStride"), std::format("{} passes glTF's {}", view.byteStride, BufferView::kMaxByteStride));
			}
		}
	}

	void Accessors()
	{
		m_largest.resize(m_doc.accessors.size());
		for (size_t i = 0; i < m_doc.accessors.size(); ++i)
		{
			document_path const at = kDocumentRoot("accessors", i);
			Accessor const& accessor = m_doc.accessors[i];
			m_report.Optional(at("bufferView"), accessor.bufferView, m_doc.bufferViews.size(), "bufferViews");

			bool const knownComponent = IsKnown(accessor.componentType);
			bool const knownType = Accessor::GetNoComponentsInType(accessor.type) != 0;
			if (!knownComponent)
			{
				m_report.Fail(at("componentType"), std::format("{} is not a component type", int(accessor.componentType)));
			}
			if (!knownType)
			{
				m_report.Fail(at("type"), std::format("{} is not an element type", int(accessor.type)));
			}
			if (!knownComponent || !knownType)
			{
				continue;
			}

			uint32_t const element = uint32_t(accessor.GetTypeSizeInBytes());
			if (BufferView const* const view = At(m_doc.bufferViews, accessor.bufferView))
			{
				uint32_t const stride = view->byteStride ? view->byteStride : element;
				if (stride < element)
				{
					m_report.Fail(at, std::format("has elements of {} bytes, {} bytes apart in bufferView {}", element, stride, accessor.bufferView));
				}
				uint64_t const size = accessor.count ? uint64_t{accessor.count - 1} * std::max(stride, element) + element : 0;
				Extent(at, accessor.bufferView, accessor.byteOffset, size);
			}
			Sparse(at, accessor, element);
		}
	}

	void Sparse(document_path const& parent, Accessor const& accessor, uint32_t element)
	{
		Accessor::Sparse const& sparse = accessor.sparse;
		if (sparse.empty())
		{
			return;
		}
		document_path const at = parent("sparse");
		document_path const indices = at("indices");
		document_path const values = at("values");
		m_report.Required(indices("bufferView"), sparse.indices.bufferView, m_doc.bufferViews.size(), "bufferViews");
		m_report.Required(values("bufferView"), sparse.values.bufferView, m_doc.bufferViews.size(), "bufferViews");
		bool const knownIndex = IsUnsigned(sparse.indices.componentType);
		if (!knownIndex)
		{
			m_report.Fail(indices("componentType"), std::format("{} is not an unsigned component type", int(sparse.indices.componentType)));
		}
		if (sparse.count < 0 || uint32_t(sparse.count) > accessor.count)
		{
			m_report.Fail(at("count"), std::format("{} is not among the accessor's {} elements", sparse.count, accessor.count));
			return;
		}
		uint64_t const count = uint64_t(sparse.count);
		Extent(values, sparse.values.bufferView, sparse.values.byteOffset, count * element);
		if (!knownIndex)
		{
			return;
		}
		uint32_t const size = uint32_t(Accessor::GetComponentSizeInBytes(sparse.indices.componentType));
		Extent(indices, sparse.indices.bufferView, sparse.indices.byteOffset, count * size);

		uint8_t const* const bytes = Bytes(sparse.indices.bufferView, sparse.indices.byteOffset, count * size);
		int64_t previous = -1;
		for (uint64_t i = 0; bytes && i < count; ++i)
		{
			uint32_t const index = LargestOf(sparse.indices.componentType, bytes + i * size, 1, size, 1);
			if (index >= accessor.count || int64_t{index} <= previous)
			{
				m_report.Fail(indices, index >= accessor.count
					? std::format("index {} of {} is past the accessor's {} elements", index, i, accessor.count)
					: std::format("index {} of {} does not follow {}", index, i, previous));
				return;
			}
			previous = index;
		}
	}

public:
	// The largest value an accessor of unsigned values holds, none when it has no elements or its bytes
	// are not there. The readers differ in whether they substitute a sparse accessor's values, so both
	// what it stores and what it substitutes count. Read once for however many uses an accessor has.
	std::optional<uint32_t> Largest(size_t index)
	{
		Accessor const& accessor = m_doc.accessors[index];
		size_t const lanes = size_t(Accessor::GetNoComponentsInType(accessor.type));
		size_t const element = size_t(accessor.GetTypeSizeInBytes());
		if (!m_hasBytes || !accessor.count || lanes == 0 || lanes > 4)
		{
			return {};
		}
		if (m_largest[index])
		{
			return m_largest[index];
		}
		uint32_t largest = 0;
		if (BufferView const* const view = At(m_doc.bufferViews, accessor.bufferView))
		{
			size_t const stride = view->byteStride ? view->byteStride : element;
			uint8_t const* const bytes = Bytes(accessor.bufferView, accessor.byteOffset, uint64_t{accessor.count - 1} * stride + element);
			if (!bytes)
			{
				return {};
			}
			largest = LargestOf(accessor.componentType, bytes, accessor.count, stride, lanes);
		}
		if (accessor.sparse.count > 0)
		{
			size_t const count = size_t(accessor.sparse.count);
			uint8_t const* const bytes = Bytes(accessor.sparse.values.bufferView, accessor.sparse.values.byteOffset, uint64_t{count} * element);
			if (!bytes)
			{
				return {};
			}
			largest = std::max(largest, LargestOf(accessor.componentType, bytes, count, element, lanes));
		}
		m_largest[index] = largest;
		return largest;
	}

private:

	void Textures()
	{
		for (size_t i = 0; i < m_doc.images.size(); ++i)
		{
			m_report.Optional(kDocumentRoot("images", i)("bufferView"), m_doc.images[i].bufferView, m_doc.bufferViews.size(), "bufferViews");
		}
		for (size_t i = 0; i < m_doc.textures.size(); ++i)
		{
			document_path const at = kDocumentRoot("textures", i);
			m_report.Optional(at("sampler"), m_doc.textures[i].sampler, m_doc.samplers.size(), "samplers");
			m_report.Optional(at("source"), m_doc.textures[i].source, m_doc.images.size(), "images");
		}
	}

	DocumentBase const& m_doc;
	bool m_hasBytes;
	validation_report & m_report;
	std::vector<std::optional<uint32_t>> m_largest; // one per accessor, filled where it is asked for
};

// The passes over what a gltf::Document adds to the shared tables.
class validator
{
public:
	validator(Document const& doc, buffer_bytes bytes, load_record & record)
		: m_doc(doc), m_report(record), m_base(doc, bytes, m_report)
	{
	}

	bool Run()
	{
		m_base.Run();
		MaterialTextureIndices(m_doc.materials, m_doc.textures.size(), m_report);
		Names();
		Pairings();
		Meshes();
		Nodes();
		Scenes();
		Skins();
		Animations();
		return m_report.Finish();
	}

private:
	std::optional<uint32_t> Largest(size_t index) { return m_base.Largest(index); }

	// Every reader of a name takes it as text that ends at its first NUL (the cook's name pool, file
	// names, the script-facing strings), so a name with one in it reads as a different name than it was
	// authored with and is refused where it enters.
	template <typename T>
	void NamesOf(char const* array, std::vector<T> const& items)
	{
		for (size_t i = 0; i < items.size(); ++i)
		{
			if (items[i].name.find('\0') != std::string::npos)
			{
				m_report.Fail(kDocumentRoot(array, i)("name"), "holds a NUL byte, which no name can");
			}
		}
	}

	void Names()
	{
		NamesOf("materials", m_doc.materials);
		NamesOf("meshes", m_doc.meshes);
		NamesOf("nodes", m_doc.nodes);
		NamesOf("skins", m_doc.skins);
		NamesOf("scenes", m_doc.scenes);
		NamesOf("animations", m_doc.animations);
		NamesOf("images", m_doc.images);
		NamesOf("cameras", m_doc.cameras);
	}

	// A joint number is a place in the joints of whichever skin a node pairs the mesh with, so a mesh's
	// are held against the smallest of them.
	void Pairings()
	{
		m_skins.resize(m_doc.meshes.size(), -1);
		for (Node const& node : m_doc.nodes)
		{
			Skin const* const skin = At(m_doc.skins, node.skin);
			if (!skin || !At(m_doc.meshes, node.mesh))
			{
				continue;
			}
			int64_t & held = m_skins[size_t(node.mesh)];
			if (held == -1 || skin->joints.size() < m_doc.skins[size_t(held)].joints.size())
			{
				held = node.skin;
			}
		}
	}

	void Meshes()
	{
		for (size_t i = 0; i < m_doc.meshes.size(); ++i)
		{
			document_path const at = kDocumentRoot("meshes", i);
			Mesh const& mesh = m_doc.meshes[i];
			for (size_t k = 0; k < mesh.primitives.size(); ++k)
			{
				document_path const path = at("primitives", k);
				Primitive const& primitive = mesh.primitives[k];
				Geometry(path, primitive, m_skins[i]);
				if (primitive.targets.size() != mesh.primitives[0].targets.size())
				{
					m_report.Fail(path("targets"), std::format("has {} morph targets, the mesh's first primitive has {}",
						primitive.targets.size(), mesh.primitives[0].targets.size()));
				}
			}
			Weights(at, mesh.weights, mesh);
		}
	}

	void Weights(document_path const& parent, std::vector<float> const& weights, Mesh const& mesh)
	{
		if (!weights.empty() && weights.size() != MorphTargets(mesh))
		{
			m_report.Fail(parent("weights"), std::format("has {} weights for {} morph targets", weights.size(), MorphTargets(mesh)));
		}
	}

	static size_t MorphTargets(Mesh const& mesh)
	{
		return mesh.primitives.empty() ? 0 : mesh.primitives[0].targets.size();
	}

	void Geometry(document_path const& at, Primitive const& primitive, int64_t skin)
	{
		m_report.Optional(at("material"), primitive.material, m_doc.materials.size(), "materials");

		std::optional<uint32_t> vertices;
		if (auto const position = primitive.attributes.find("POSITION"); position != primitive.attributes.end())
		{
			if (Accessor const* const accessor = At(m_doc.accessors, position->second))
			{
				vertices = accessor->count;
				if (accessor->min.size() != 3 || accessor->max.size() != 3)
				{
					m_report.Fail(at("attributes")("POSITION"), "has an accessor without a min and a max of 3 values");
				}
			}
		}
		Attributes(at("attributes"), primitive.attributes, false, vertices, skin);
		for (size_t i = 0; i < primitive.targets.size(); ++i)
		{
			Attributes(at("targets", i), primitive.targets[i], true, vertices, -1);
		}

		m_report.Optional(at("indices"), primitive.indices, m_doc.accessors.size(), "accessors");
		if (Accessor const* const accessor = At(m_doc.accessors, primitive.indices))
		{
			Indices(at("indices"), *accessor, size_t(primitive.indices), vertices.value_or(0));
		}
	}

	// `vertices` is what the primitive's other attributes agreed on, the first one seen when it has no
	// POSITION.
	void Attributes(document_path const& at, fx::gltf::Attributes const& attributes, bool morph, std::optional<uint32_t> & vertices, int64_t skin)
	{
		for (auto const& [name, index] : attributes)
		{
			document_path const path = at(name.c_str());
			m_report.Required(path, index, m_doc.accessors.size(), "accessors");
			Accessor const* const accessor = At(m_doc.accessors, index);
			if (!accessor)
			{
				continue;
			}
			if (!HasShape(name, accessor->type, morph))
			{
				m_report.Fail(path, std::format("is {}", NameOf(accessor->type)));
			}
			if (std::string_view(name).starts_with("JOINTS_"))
			{
				Joints(path, *accessor, index, skin);
			}
			if (!vertices)
			{
				vertices = accessor->count;
			}
			if (accessor->count != *vertices)
			{
				m_report.Fail(path, std::format("has {} elements, the primitive has {} vertices", accessor->count, *vertices));
			}
		}
	}

	void Joints(document_path const& at, Accessor const& accessor, size_t index, int64_t skin)
	{
		if (!IsUnsigned(accessor.componentType))
		{
			m_report.Fail(at, std::format("has component type {}, which is not unsigned", int(accessor.componentType)));
			return;
		}
		Skin const* const held = At(m_doc.skins, skin);
		auto const largest = held ? Largest(index) : std::nullopt;
		if (largest && *largest >= held->joints.size())
		{
			m_report.Fail(at, std::format("holds joint {}, skin {} has {}", *largest, skin, held->joints.size()));
		}
	}

	void Indices(document_path const& at, Accessor const& accessor, size_t index, uint32_t vertices)
	{
		if (!m_report.Shape(at, accessor, accessor.type == Type::Scalar && IsUnsigned(accessor.componentType), "an unsigned SCALAR"))
		{
			return;
		}
		// Index data is a deliberate exception to glTF 2.0's accessor rule (owner, 2026-11-29): an index
		// accessor with no bufferView or with a sparse substitution is refused, so every index reader
		// binds or reads the view where it lies and none resolves a copy.
		if (accessor.bufferView < 0)
		{
			m_report.Fail(at, std::format("is accessor {}, which has no bufferView: index data must lie in one", index));
			return;
		}
		if (!accessor.sparse.empty())
		{
			m_report.Fail(at, std::format("is accessor {}, which is sparse: index data is not substituted", index));
			return;
		}
		// The readers take the indices as one array.
		BufferView const* const view = At(m_doc.bufferViews, accessor.bufferView);
		if (view && view->byteStride != 0 && view->byteStride != uint32_t(accessor.GetTypeSizeInBytes()))
		{
			m_report.Fail(at, std::format("is in bufferView {}, whose byteStride of {} spaces the indices", accessor.bufferView, view->byteStride));
			return;
		}
		auto const largest = Largest(index);
		if (largest && *largest == RestartValue(accessor.componentType))
		{
			m_report.Fail(at, std::format("holds {}, the primitive restart value", *largest));
		}
		else if (largest && *largest >= vertices)
		{
			m_report.Fail(at, std::format("holds {}, the primitive has {} vertices", *largest, vertices));
		}
	}

	void Nodes()
	{
		std::vector<int64_t> parents(m_doc.nodes.size(), -1);
		for (size_t i = 0; i < m_doc.nodes.size(); ++i)
		{
			document_path const at = kDocumentRoot("nodes", i);
			Node const& node = m_doc.nodes[i];
			m_report.Optional(at("camera"), node.camera, m_doc.cameras.size(), "cameras");
			m_report.Optional(at("mesh"), node.mesh, m_doc.meshes.size(), "meshes");
			m_report.Optional(at("skin"), node.skin, m_doc.skins.size(), "skins");
			for (size_t k = 0; k < node.children.size(); ++k)
			{
				m_report.Required(at("children", k), node.children[k], m_doc.nodes.size(), "nodes");
				if (!At(m_doc.nodes, node.children[k]))
				{
					continue;
				}
				int64_t & parent = parents[size_t(node.children[k])];
				if (parent != -1)
				{
					m_report.Fail(at("children", k), std::format("node {} is already a child of node {}", node.children[k], parent));
					continue;
				}
				parent = int64_t(i);
			}
			if (Mesh const* const mesh = At(m_doc.meshes, node.mesh))
			{
				Weights(at, node.weights, *mesh);
			}
		}

		// Each node has at most one of `parents`, so a cycle is a climb that meets its own steps; a climb
		// stops where an earlier one has been, which keeps the whole of it linear.
		std::vector<size_t> climbed(m_doc.nodes.size(), 0);
		for (size_t i = 0; i < m_doc.nodes.size(); ++i)
		{
			int64_t node = int64_t(i);
			while (node != -1 && climbed[size_t(node)] == 0)
			{
				climbed[size_t(node)] = i + 1;
				node = parents[size_t(node)];
			}
			if (node != -1 && climbed[size_t(node)] == i + 1)
			{
				m_report.Fail(kDocumentRoot("nodes", size_t(node)), "is its own ancestor");
			}
		}
	}

	void Scenes()
	{
		m_report.Optional(kDocumentRoot("scene"), m_doc.scene, m_doc.scenes.size(), "scenes");
		for (size_t i = 0; i < m_doc.scenes.size(); ++i)
		{
			document_path const at = kDocumentRoot("scenes", i);
			for (size_t k = 0; k < m_doc.scenes[i].nodes.size(); ++k)
			{
				m_report.Required(at("nodes", k), m_doc.scenes[i].nodes[k], m_doc.nodes.size(), "nodes");
			}
		}
	}

	void Skins()
	{
		for (size_t i = 0; i < m_doc.skins.size(); ++i)
		{
			document_path const at = kDocumentRoot("skins", i);
			Skin const& skin = m_doc.skins[i];
			m_report.Optional(at("skeleton"), skin.skeleton, m_doc.nodes.size(), "nodes");
			for (size_t k = 0; k < skin.joints.size(); ++k)
			{
				m_report.Required(at("joints", k), skin.joints[k], m_doc.nodes.size(), "nodes");
			}
			if (skin.joints.empty())
			{
				m_report.Fail(at("joints"), "names no node");
			}

			document_path const path = at("inverseBindMatrices");
			m_report.Optional(path, skin.inverseBindMatrices, m_doc.accessors.size(), "accessors");
			Accessor const* const matrices = At(m_doc.accessors, skin.inverseBindMatrices);
			if (!matrices)
			{
				continue;
			}
			m_report.Shape(path, *matrices, matrices->type == Type::Mat4 && matrices->componentType == ComponentType::Float, "a FLOAT MAT4");
			if (matrices->count < skin.joints.size())
			{
				m_report.Fail(path, std::format("has {} matrices for {} joints", matrices->count, skin.joints.size()));
			}
		}
	}

	void Animations()
	{
		for (size_t i = 0; i < m_doc.animations.size(); ++i)
		{
			document_path const at = kDocumentRoot("animations", i);
			Animation const& animation = m_doc.animations[i];
			for (size_t k = 0; k < animation.samplers.size(); ++k)
			{
				document_path const path = at("samplers", k);
				Animation::Sampler const& sampler = animation.samplers[k];
				m_report.Required(path("input"), sampler.input, m_doc.accessors.size(), "accessors");
				m_report.Required(path("output"), sampler.output, m_doc.accessors.size(), "accessors");
				Accessor const* const input = At(m_doc.accessors, sampler.input);
				if (input)
				{
					m_report.Shape(path("input"), *input, input->type == Type::Scalar && input->componentType == ComponentType::Float, "a FLOAT SCALAR");
				}
				if (input && input->count == 0)
				{
					m_report.Fail(path("input"), "has no keys");
				}
				// A sampler no channel names is read too.
				Accessor const* const output = At(m_doc.accessors, sampler.output);
				if (output && output->type > Type::Vec4)
				{
					m_report.Fail(path("output"), std::format("is {}, which no path takes", NameOf(output->type)));
				}
			}
			for (size_t k = 0; k < animation.channels.size(); ++k)
			{
				Channel(at("channels", k), animation, animation.channels[k]);
			}
		}
	}

	void Channel(document_path const& at, Animation const& animation, Animation::Channel const& channel)
	{
		using Path = Animation::Channel::Target::Path;
		m_report.Required(at("sampler"), channel.sampler, animation.samplers.size(), "samplers");
		m_report.Optional(at("target")("node"), channel.target.node, m_doc.nodes.size(), "nodes");

		Animation::Sampler const* const sampler = At(animation.samplers, channel.sampler);
		Accessor const* const input = sampler ? At(m_doc.accessors, sampler->input) : nullptr;
		Accessor const* const output = sampler ? At(m_doc.accessors, sampler->output) : nullptr;
		if (!input || !output)
		{
			return;
		}

		Path const path = channel.target.path;
		Type const type = path == Path::Weights ? Type::Scalar : path == Path::Rotation ? Type::Vec4 : Type::Vec3;
		if (output->type != type)
		{
			m_report.Fail(at, std::format("has an output of {}, its path takes {}", NameOf(output->type), NameOf(type)));
		}

		uint64_t values = 1;
		if (path == Path::Weights)
		{
			Node const* const node = At(m_doc.nodes, channel.target.node);
			Mesh const* const mesh = node ? At(m_doc.meshes, node->mesh) : nullptr;
			if (!mesh)
			{
				return;
			}
			values = MorphTargets(*mesh);
		}
		if (sampler->interpolation == Animation::Sampler::Type::CubicSpline)
		{
			values *= 3;
		}
		if (output->count != input->count * values)
		{
			m_report.Fail(at, std::format("has {} values for {} keys of {}", output->count, input->count, values));
		}
	}

	Document const& m_doc;
	validation_report m_report;
	base_validator m_base;          // after m_report, whose record it writes
	std::vector<int64_t> m_skins;   // one per mesh: the smallest a node pairs it with, or -1
};

}

void MaterialTextureIndices(std::span<Material const> materials, size_t textures, validation_report & report)
{
	auto const texture = [&](document_path const& parent, char const* key, Material::Texture const& reference)
	{
		report.TextureReference(parent(key), reference, textures);
	};
	for (size_t i = 0; i < materials.size(); ++i)
	{
		document_path const at = kDocumentRoot("materials", i);
		document_path const pbr = at("pbrMetallicRoughness");
		Material const& material = materials[i];
		texture(at, "normalTexture", material.normalTexture);
		texture(at, "occlusionTexture", material.occlusionTexture);
		texture(at, "emissiveTexture", material.emissiveTexture);
		texture(pbr, "baseColorTexture", material.pbrMetallicRoughness.baseColorTexture);
		texture(pbr, "metallicRoughnessTexture", material.pbrMetallicRoughness.metallicRoughnessTexture);
	}
}

bool ValidateBase(DocumentBase const& doc, buffer_bytes bytes, load_record & record)
{
	validation_report report(record);
	base_validator(doc, bytes, report).Run();
	return report.Finish();
}

bool Validate(Document const& doc, buffer_bytes bytes, load_record & record)
{
	return validator(doc, bytes, record).Run();
}

}
