#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <Rendering/Data/BufferInterfaceBlock.h>

#include "MaterialBuilder.h"

/** The uniform half of the descriptor sets (filament's UibGenerator + BufferInterfaceBlock).
 *
 * Two jobs, in the order a material goes through them:
 *
 *  - **the engine's blocks** - the per-view and per-renderable UBOs the table in
 *    Rendering/Data/EngineDescriptorSets.h names. They used to be `.glsl` files that MoonMatc
 *    spliced into every stage; they are descriptions now, and CodeGenerator turns them into the
 *    same GLSL. One description, one place to add a field;
 *  - **the material's block** - every non-sampler parameter of the material becomes a std140 field
 *    of `MaterialParams` (offsets, strides, block size). UibGenerator.cpp owns that walk, and
 *    UboBlockInfo is what the package stores and what the runtime uses to write a MaterialInstance's
 *    parameter block by name.
 */
namespace Moon::Matc
{
	struct UniformInfo
	{
		std::string name;
		ParameterType type = ParameterType::Unknown;
		uint32_t offset = 0;   // std140 offset inside the block
		uint32_t stride = 0;   // element size (arrays: the padded stride)
		uint32_t count = 1;    // array length, 1 for a plain field
	};

	struct UboBlockInfo
	{
		std::string name = "MaterialParams";
		uint32_t size = 0;     // the block's std140 size, what the runtime allocates
		std::vector<UniformInfo> uniforms;
	};

	/** The engine's uniform blocks, by the name the descriptor-set table uses (filament's
	 * UibGenerator::getPerViewUib / getPerRenderableUib, split per block: this engine's per-view
	 * set carries two of them).
	 *
	 * Each is a plain std140 description; what the shader sees is generated from it, so a field
	 * added here is a field every stage declares, and the C++ mirror in
	 * MoonRender/Core/Rendering/EngineUBO.h is the other half of the same contract. */
	class UibGenerator
	{
	public:
		static const Rendering::Data::BufferInterfaceBlock& EngineUbo();      // per view, slot 0
		static const Rendering::Data::BufferInterfaceBlock& ReflectionUbo();  // per view, slot 1
		static const Rendering::Data::BufferInterfaceBlock& ObjectUbo();      // per renderable, slot 2

		/** The block a descriptor-set binding declares, or nullptr when that binding is not a
		 * block (a texture, or a name this engine does not own). */
		static const Rendering::Data::BufferInterfaceBlock* Find(std::string_view p_name);

		/** The per-material block of a material's parameters, in declaration order: the samplers
		 * are skipped (a sampler cannot be a block member) and the rest are laid out by std140.
		 * LayoutParameters copies the offsets back into the parameters. */
		static Rendering::Data::BufferInterfaceBlock MaterialUbo(const std::vector<Parameter>& p_parameters);
	};

	/** The std140 base type a material parameter is declared as inside a block. */
	Rendering::Data::BufferInterfaceBlock::Type ParameterBlockType(ParameterType p_type);

	/** Assigns the std140 offsets/strides and the sampler units, and writes them back into the
	 * builder's parameters (the package reflects those); BuildUniformBlock reads them back. */
	void LayoutParameters(MaterialBuilder& p_material);

	/** Adds the engine-owned globals (camera, lights, shadow matrix) to the parameter table. */
	void InjectEngineGlobals(MaterialBuilder& p_material);

	/** The uniform block of a laid-out material. */
	UboBlockInfo BuildUniformBlock(const MaterialBuilder& p_material);
}
