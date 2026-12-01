#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/** A uniform (or storage) block's description: its name, its fields and their std140
 * offsets/sizes (filament's BufferInterfaceBlock, the type filabridge shares between the
 * material compiler and the runtime).
 *
 * It exists so a block is *described once*: MoonMatc's UibGenerator declares the engine blocks
 * (per-view, per-renderable, per-material) with it, CodeGenerator turns the description into the
 * GLSL declaration a stage carries, and the runtime can validate the block it uploads against the
 * same description instead of a hand-maintained struct plus a hand-written .glsl file that have to
 * be kept in sync.
 *
 * Header-only on purpose: MoonMatc has the engine's include directory but does not link it, so the
 * description has to be usable from a text tool as well as from the renderer.
 *
 * Deliberately smaller than filament's: no SAMPLER fields (samplers are separate uniforms), no
 * STRUCT fields (a block must hold plain types until something needs a struct), no precision
 * (desktop GL has no precision qualifiers), std140 only. */
namespace Rendering::Data
{
	class BufferInterfaceBlock
	{
	public:
		/** The base types a block field can have (filament's backend::UniformType, minus the ones
		 * a block cannot hold). The std140 size/alignment of each is below. */
		enum class Type : uint8_t
		{
			BOOL,
			BOOL2,
			BOOL3,
			BOOL4,
			INT,
			INT2,
			INT3,
			INT4,
			UINT,
			UINT2,
			UINT3,
			UINT4,
			FLOAT,
			FLOAT2,
			FLOAT3,
			FLOAT4,
			MAT2,
			MAT3,
			MAT4,
		};

		struct FieldInfo
		{
			std::string name;
			Type type = Type::FLOAT;
			/** Array length, 0 when the field is not an array (the same convention a material
			 * parameter uses: 0 is "plain", not "empty"). */
			uint32_t count = 0;
			/** std140 offset of the field inside the block, in bytes. */
			uint32_t offset = 0;
			/** Distance to the next element, in bytes: the type's size for a plain field, the
			 * vec4-padded stride for an array element. */
			uint32_t stride = 0;

			bool IsArray() const { return count > 0; }
		};

		/** Collects the fields and assigns their offsets: what a caller describes is the order and
		 * the types, never the arithmetic. */
		class Builder
		{
		public:
			Builder& Name(std::string p_name);

			/** The name the block's fields are reached through, e.g. `ubo_ReflectionProbeData`.
			 * Empty - the default - declares the block without an instance name, so its fields are
			 * plain globals (`ubo_View`), which is how the engine's blocks are written. */
			Builder& InstanceName(std::string p_instanceName);

			/** Appends a field. p_count > 0 makes it an array of that length. */
			Builder& Field(std::string p_name, Type p_type, uint32_t p_count = 0);

			BufferInterfaceBlock Build() const;

		private:
			struct PendingField
			{
				std::string name;
				Type type = Type::FLOAT;
				uint32_t count = 0;
			};

			std::string m_name;
			std::string m_instanceName;
			std::vector<PendingField> m_fields;
		};

		const std::string& GetName() const { return m_name; }
		const std::string& GetInstanceName() const { return m_instanceName; }
		const std::vector<FieldInfo>& GetFields() const { return m_fields; }

		/** The block's std140 size in bytes, rounded up to 16 (what the runtime allocates). */
		uint32_t GetSize() const { return m_size; }

		bool IsEmpty() const { return m_fields.empty(); }

		/** The byte size of one element of p_type as std140 lays it out (a matrix is its whole
		 * column-padded size: mat3 is 48, not 36). */
		static uint32_t TypeSize(Type p_type);

		/** The std140 base alignment of p_type in bytes. mat2 is the odd one: its columns are
		 * vec2-aligned (8), each padded to 16. */
		static uint32_t TypeAlignment(Type p_type);

	private:
		BufferInterfaceBlock() = default;

		static uint32_t RoundUp(uint32_t p_value, uint32_t p_alignment)
		{
			return (p_value + p_alignment - 1) / p_alignment * p_alignment;
		}

		std::string m_name;
		std::string m_instanceName;
		std::vector<FieldInfo> m_fields;
		uint32_t m_size = 0;
	};

	// ---- BufferInterfaceBlock::TypeSize / TypeAlignment -----------------------------------
	// The std140 rules (GL 4.5 core, §7.6.2.2): scalars are their own size, vec2/vec3/vec4 are
	// 8/12/16 with 8/16/16 alignment, and a matrix is stored as its columns, each padded to 16
	// bytes - which is why mat2 is 32 and mat3 is 48.

	inline uint32_t BufferInterfaceBlock::TypeSize(Type p_type)
	{
		switch (p_type)
		{
		case Type::BOOL: return 4;
		case Type::BOOL2: return 8;
		case Type::BOOL3: return 12;
		case Type::BOOL4: return 16;
		case Type::INT: return 4;
		case Type::INT2: return 8;
		case Type::INT3: return 12;
		case Type::INT4: return 16;
		case Type::UINT: return 4;
		case Type::UINT2: return 8;
		case Type::UINT3: return 12;
		case Type::UINT4: return 16;
		case Type::FLOAT: return 4;
		case Type::FLOAT2: return 8;
		case Type::FLOAT3: return 12;
		case Type::FLOAT4: return 16;
		case Type::MAT2: return 32;
		case Type::MAT3: return 48;
		case Type::MAT4: return 64;
		default: return 4;
		}
	}

	inline uint32_t BufferInterfaceBlock::TypeAlignment(Type p_type)
	{
		switch (p_type)
		{
		case Type::BOOL: return 4;
		case Type::BOOL2: return 8;
		case Type::BOOL3: return 16;
		case Type::BOOL4: return 16;
		case Type::INT: return 4;
		case Type::INT2: return 8;
		case Type::INT3: return 16;
		case Type::INT4: return 16;
		case Type::UINT: return 4;
		case Type::UINT2: return 8;
		case Type::UINT3: return 16;
		case Type::UINT4: return 16;
		case Type::FLOAT: return 4;
		case Type::FLOAT2: return 8;
		case Type::FLOAT3: return 16;
		case Type::FLOAT4: return 16;
		case Type::MAT2: return 8;
		case Type::MAT3: return 16;
		case Type::MAT4: return 16;
		default: return 4;
		}
	}

	// ---- BufferInterfaceBlock::Builder ------------------------------------------------------

	inline BufferInterfaceBlock::Builder& BufferInterfaceBlock::Builder::Name(std::string p_name)
	{
		m_name = std::move(p_name);
		return *this;
	}

	inline BufferInterfaceBlock::Builder& BufferInterfaceBlock::Builder::InstanceName(std::string p_instanceName)
	{
		m_instanceName = std::move(p_instanceName);
		return *this;
	}

	inline BufferInterfaceBlock::Builder& BufferInterfaceBlock::Builder::Field(
		std::string p_name, Type p_type, uint32_t p_count)
	{
		PendingField field;
		field.name = std::move(p_name);
		field.type = p_type;
		field.count = p_count;
		m_fields.push_back(std::move(field));
		return *this;
	}

	inline BufferInterfaceBlock BufferInterfaceBlock::Builder::Build() const
	{
		BufferInterfaceBlock block;
		block.m_name = m_name;
		block.m_instanceName = m_instanceName;

		uint32_t offset = 0;
		for (const PendingField& pending : m_fields)
		{
			const uint32_t size = TypeSize(pending.type);

			FieldInfo field;
			field.name = pending.name;
			field.type = pending.type;
			field.count = pending.count;

			if (pending.count > 0)
			{
				// std140 arrays: the first element starts on a vec4 boundary and the stride is the
				// element rounded up to one, so `float[4]` is 64 bytes, not 16.
				offset = RoundUp(offset, 16);
				field.offset = offset;
				field.stride = RoundUp(size, 16);
				offset += field.stride * pending.count;
			}
			else
			{
				offset = RoundUp(offset, TypeAlignment(pending.type));
				field.offset = offset;
				field.stride = size;
				offset += size;
			}

			block.m_fields.push_back(std::move(field));
		}

		block.m_size = RoundUp(offset, 16);
		return block;
	}
}
