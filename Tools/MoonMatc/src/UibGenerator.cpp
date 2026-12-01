// The uniform side of the descriptor sets: see UibGenerator.h. The engine's blocks, the std140
// walk of a material's parameters and the engine globals live here; the GLSL text they turn into
// belongs to CodeGenerator.

#include "UibGenerator.h"

#include <algorithm>
#include <cctype>
#include <sstream>

#include <Rendering/Data/EngineDescriptorSets.h>

#include "SibGenerator.h"
#include "TextUtils.h"

namespace Moon::Matc
{
	using Block = Rendering::Data::BufferInterfaceBlock;
	using BlockType = Rendering::Data::BufferInterfaceBlock::Type;

	BlockType ParameterBlockType(ParameterType p_type)
	{
		switch (p_type)
		{
		case ParameterType::Bool: return BlockType::BOOL;
		case ParameterType::Bool2: return BlockType::BOOL2;
		case ParameterType::Bool3: return BlockType::BOOL3;
		case ParameterType::Bool4: return BlockType::BOOL4;
		case ParameterType::Int: return BlockType::INT;
		case ParameterType::Int2: return BlockType::INT2;
		case ParameterType::Int3: return BlockType::INT3;
		case ParameterType::Int4: return BlockType::INT4;
		case ParameterType::UInt: return BlockType::UINT;
		case ParameterType::UInt2: return BlockType::UINT2;
		case ParameterType::UInt3: return BlockType::UINT3;
		case ParameterType::UInt4: return BlockType::UINT4;
		case ParameterType::Float: return BlockType::FLOAT;
		case ParameterType::Float2: return BlockType::FLOAT2;
		case ParameterType::Float3: return BlockType::FLOAT3;
		case ParameterType::Float4: return BlockType::FLOAT4;
		case ParameterType::Mat2: return BlockType::MAT2;
		case ParameterType::Mat3: return BlockType::MAT3;
		case ParameterType::Mat4: return BlockType::MAT4;
		default: return BlockType::FLOAT;
		}
	}

	// ---- the engine's blocks ---------------------------------------------------------------

	/** The per-view block (filament's set 0): what the camera and the frame decide, uploaded once
	 * per view by EngineBufferRenderFeature. Field for field the C++ mirror in
	 * MoonRender/include/Core/Rendering/EngineUBO.h, whose static_asserts pin the same offsets. */
	const Block& UibGenerator::EngineUbo()
	{
		static const Block block = Block::Builder()
			.Name("EngineUBO")
			.Field("ubo_View", BlockType::MAT4)
			.Field("ubo_Projection", BlockType::MAT4)
			.Field("ubo_ViewPos", BlockType::FLOAT3)
			.Field("ubo_CameraType", BlockType::INT)
			.Field("ubo_Time", BlockType::FLOAT)
			.Field("ubo_ScreenWidth", BlockType::INT)
			.Field("ubo_ScreenHeight", BlockType::INT)
			.Field("ubo_enableClip", BlockType::INT)
			.Field("ubo_plane", BlockType::FLOAT4)
			.Field("ubo_MirroPlaneMatrix", BlockType::MAT4)
			.Build();
		return block;
	}

	/** The per-view reflection probe data IBL.glsl reads: parallax correction and the IBL
	 * brightness. The only engine block with an instance name, because its fields (`position`,
	 * `brightness`) are too generic to be globals. */
	const Block& UibGenerator::ReflectionUbo()
	{
		static const Block block = Block::Builder()
			.Name("ReflectionUBO")
			.InstanceName("ubo_ReflectionProbeData")
			.Field("position", BlockType::FLOAT4)
			.Field("rotation", BlockType::MAT4)
			.Field("boxCenter", BlockType::FLOAT4)
			.Field("boxHalfExtents", BlockType::FLOAT4)
			.Field("brightness", BlockType::FLOAT)
			.Field("boxProjection", BlockType::BOOL)
			.Field("local", BlockType::BOOL)
			.Build();
		return block;
	}

	/** The per-renderable block (filament's set 1): the matrices that change from one drawable to
	 * the next, uploaded before each draw. */
	const Block& UibGenerator::ObjectUbo()
	{
		static const Block block = Block::Builder()
			.Name("ObjectUBO")
			.Field("ubo_Model", BlockType::MAT4)
			.Field("ubo_UserMatrix", BlockType::MAT4)
			.Build();
		return block;
	}

	const Block* UibGenerator::Find(std::string_view p_name)
	{
		if (p_name == "EngineUBO") { return &EngineUbo(); }
		if (p_name == "ReflectionUBO") { return &ReflectionUbo(); }
		if (p_name == "ObjectUBO") { return &ObjectUbo(); }
		return nullptr;
	}

	Block UibGenerator::MaterialUbo(const std::vector<Parameter>& p_parameters)
	{
		Block::Builder builder;
		builder.Name("MaterialParams");

		for (const Parameter& parameter : p_parameters)
		{
			if (IsSamplerType(parameter.type))
			{
				continue;
			}
			builder.Field(parameter.name, ParameterBlockType(parameter.type), parameter.count);
		}
		return builder.Build();
	}

	// ---- the material's parameters ---------------------------------------------------------

	/** Assigns the std140 offsets of the parameter block and the texture units of the samplers.
	 *
	 * The block holds every non-sampler parameter in declaration order (engine-owned `ui:false`
	 * ones included: they are still uniforms). The offsets come from the block description the
	 * generated GLSL is emitted from (UibGenerator::MaterialUbo), so what the shader declares and
	 * what a material instance writes cannot disagree; the runtime additionally validates the
	 * driver's block against the package once, when it links a program (see ShaderLoader). */
	void LayoutParameters(MaterialBuilder& p_material)
	{
		// Per-view IBL samplers keep their fixed units; per-material samplers follow them.
		uint32_t samplerBinding =
			Rendering::Data::EngineDescriptorSets::kFirstMaterialTextureSlot;

		for (Parameter& parameter : p_material.parameters)
		{
			if (!IsSamplerType(parameter.type))
			{
				continue;
			}
			parameter.binding = Rendering::Data::EngineDescriptorSets::IsGlobalSampler(parameter.name)
				? Rendering::Data::EngineDescriptorSets::GlobalSamplerUnit(parameter.name)
				: samplerBinding++;
		}

		const Block block = UibGenerator::MaterialUbo(p_material.parameters);
		const std::vector<Block::FieldInfo>& fields = block.GetFields();

		size_t field = 0;
		for (Parameter& parameter : p_material.parameters)
		{
			if (IsSamplerType(parameter.type))
			{
				continue;
			}
			parameter.offset = fields[field].offset;
			parameter.stride = fields[field].stride;
			++field;
		}

		p_material.parameterBlockSize = block.GetSize();
	}

	/** The resources the lit surface prelude reads, added to the material's parameter table.
	 *
	 * filament keeps these outside the material: they are frame/per-view data, declared in the
	 * surface prelude from the engine's own interface blocks. Here the uniform machinery is the
	 * material parameter block plus one texture unit per sampler, so the cheapest way to give a
	 * lit material working declarations (and a runtime that uploads them by name) is to put them
	 * in the same table, marked `ui : false` so the designer never shows them.
	 *
	 * Names are the ones the renderer already sets: the sky pass's IBL cubes, the DFG LUT, the
	 * shadow pass's map and matrix. A material that declares one of them itself keeps its own
	 * declaration - the injection only fills the gap. */
	void InjectEngineGlobals(MaterialBuilder& p_material)
	{
		if (p_material.shadingModel == "unlit" || p_material.domain != "surface")
		{
			return;
		}

		struct Entry
		{
			const char* name;
			const char* type;
		};
		static constexpr Entry kEntries[] = {
			{ "_IrradianceCube",   "samplerCube" },
			{ "_PrefilterCube",    "samplerCube" },
			{ "_BRDFLut",          "sampler2D" },
			{ "_ShadowMap",        "sampler2D" },
			{ "_LightSpaceMatrix", "mat4" },
		};

		for (const Entry& entry : kEntries)
		{
			const bool declared = std::ranges::any_of(p_material.parameters,
				[&entry](const Parameter& p_parameter) { return p_parameter.name == entry.name; });
			if (declared)
			{
				continue;
			}

			Parameter parameter;
			parameter.name = entry.name;
			parameter.type = ParseParameterType(entry.type);
			parameter.ui = false;
			p_material.parameters.push_back(std::move(parameter));
		}
	}

	UboBlockInfo BuildUniformBlock(const MaterialBuilder& p_material)
	{
		UboBlockInfo block;
		block.size = p_material.parameterBlockSize;
		for (const Parameter& parameter : p_material.parameters)
		{
			if (IsSamplerType(parameter.type)) { continue; }

			UniformInfo uniform;
			uniform.name = parameter.name;
			uniform.type = parameter.type;
			uniform.offset = parameter.offset;
			uniform.stride = parameter.stride;
			uniform.count = parameter.count > 0 ? parameter.count : 1u;
			block.uniforms.push_back(std::move(uniform));
		}
		return block;
	}
}
